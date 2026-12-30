// Dynamic rate control and the audio latency target, as pure math
// (rate_control.h).

#include "rate_control.h"

#include <cmath>

// PI gains, in units of max_deviation. Proportional 1: a queue twice the
// target asks for the whole max_deviation, as before. Integral: corrects a
// steady error of the whole target in about 20 s, slow enough not to chase
// a single stall.
constexpr double PROPORTIONAL_GAIN = 1.0;
constexpr double INTEGRAL_GAIN     = 0.05;   // per second

static double clamp(double value, double low, double high)
{
    return value < low ? low : (value > high ? high : value);
}

// Up to a whole step, within the floor and the maximum (the last step may be short of either).
static double whole_steps(const RateControl* control, double target_ms)
{
    double step = static_cast<double>(RATE_CONTROL_AUTO_STEP_MS);
    double lowest = std::ceil(static_cast<double>(control->floor_ms) / step) * step;
    return clamp(std::ceil(target_ms / step) * step, lowest, static_cast<double>(RATE_CONTROL_MAX_TARGET_MS));
}

void rate_control_init(RateControl* control, uint32_t target_ms, bool automatic, uint32_t floor_ms)
{
    double max_deviation = control->max_deviation;
    *control = RateControl{};
    control->max_deviation = max_deviation;
    control->automatic = automatic;
    control->floor_ms = floor_ms;
    double wanted = static_cast<double>(target_ms);
    control->target_ms = automatic ? whole_steps(control, wanted)
                                   : clamp(wanted, static_cast<double>(floor_ms), static_cast<double>(RATE_CONTROL_MAX_TARGET_MS));
}

void rate_control_reset(RateControl* control)
{
    control->integral = 0.0;
}

static void raise_target(RateControl* control)
{
    // Several dry pushes in a row are one stall: raise once for it.
    if (control->since_raise < RATE_CONTROL_AUTO_RAISE_HOLD_SECONDS)
    {
        return;
    }
    double raised = whole_steps(control, control->target_ms + RATE_CONTROL_AUTO_STEP_MS);
    control->raises += raised != control->target_ms ? 1 : 0;
    control->target_ms = raised;
    control->since_raise = 0.0;
    control->filled = false;
    if (control->settled && raised - control->settled_ms >= RATE_CONTROL_AUTO_RESUME_MS)
    {
        control->settled = false;
    }
}

// After a quiet stretch: down by half the room it had, or settled where it is.
static void lower_target(RateControl* control)
{
    double room = control->low_water_ms - RATE_CONTROL_AUTO_MARGIN_MS;
    double by = clamp(room / 2.0, 0.0, static_cast<double>(RATE_CONTROL_AUTO_LOWER_MOST_MS));
    double lowered = whole_steps(control, control->target_ms - by);
    if (lowered >= control->target_ms)
    {
        control->settled = true;
        control->settled_ms = control->target_ms;
        return;
    }
    control->lowers++;
    control->target_ms = lowered;
}

// Automatic target: up after an underrun; until it settles, down after a long quiet stretch with room to spare.
static void adjust_target(RateControl* control, double queued_ms, double elapsed_seconds, bool underrun)
{
    control->since_raise += elapsed_seconds;
    if (underrun)
    {
        raise_target(control);
        control->quiet_seconds = 0.0;
        control->low_water_ms = 1e9;
        return;
    }
    if (control->settled)
    {
        // Settled: after a long quiet stretch it looks again (a raise isn't kept for good).
        control->quiet_seconds += elapsed_seconds;
        if (control->quiet_seconds >= RATE_CONTROL_AUTO_RETRY_SECONDS)
        {
            control->settled = false;
            control->quiet_seconds = 0.0;
            control->low_water_ms = 1e9;
        }
        return;
    }
    control->filled = control->filled || control->smoothed_ms >= control->target_ms - RATE_CONTROL_AUTO_STEP_MS;
    if (!control->filled)
    {
        return;
    }
    control->quiet_seconds += elapsed_seconds;
    control->low_water_ms = queued_ms < control->low_water_ms ? queued_ms : control->low_water_ms;
    if (control->quiet_seconds < RATE_CONTROL_AUTO_QUIET_SECONDS)
    {
        return;
    }
    lower_target(control);
    control->quiet_seconds = 0.0;
    control->low_water_ms = 1e9;
}

// (a lost frame is twice the time)
constexpr double STALL_PERIODS = 1.75;

bool rate_control_stalled(double elapsed_seconds, double push_seconds, double period_seconds)
{
    double due = push_seconds > period_seconds ? push_seconds : period_seconds;
    return due > 0.0 && elapsed_seconds > STALL_PERIODS * due;
}

double rate_control_update(RateControl* control, double queued_ms, double elapsed_seconds, bool underrun, bool stalled)
{
    elapsed_seconds = clamp(elapsed_seconds, 0.0, 1.0);   // a long pause isn't a reason to swing
    if (stalled && control->smoothed_ms >= 0.0)
    {
        // The loop stopped: this reading is the stall's, not the speed's. The
        // same correction as before; nothing learned, the target as it was.
        control->since_raise += elapsed_seconds;
        double before = clamp((control->smoothed_ms - control->target_ms) / control->target_ms, -1.0, 1.0);
        return 1.0 + control->max_deviation * clamp(PROPORTIONAL_GAIN * before + control->integral, -1.0, 1.0);
    }
    if (control->automatic)
    {
        adjust_target(control, queued_ms, elapsed_seconds, underrun);
    }

    // Smoothed reading: the raw one jumps by a device buffer at every take.
    if (control->smoothed_ms < 0.0)
    {
        control->smoothed_ms = queued_ms;
    }
    double weight = elapsed_seconds / (RATE_CONTROL_SMOOTHING_SECONDS + elapsed_seconds);
    control->smoothed_ms += weight * (queued_ms - control->smoothed_ms);

    // Error as a fraction of the target: +1 = twice the target, -1 = empty.
    double error = clamp((control->smoothed_ms - control->target_ms) / control->target_ms, -1.0, 1.0);
    double proportional = PROPORTIONAL_GAIN * error;
    // Integral: not on an underrun (a stall, not a speed error), and not while
    // the correction is already at its limit in the same direction (anti-windup).
    bool saturated = (proportional + control->integral >= 1.0 && error > 0.0) ||
                     (proportional + control->integral <= -1.0 && error < 0.0);
    if (!underrun && !saturated)
    {
        control->integral = clamp(control->integral + INTEGRAL_GAIN * error * elapsed_seconds, -1.0, 1.0);
    }
    double correction = clamp(proportional + control->integral, -1.0, 1.0);
    return 1.0 + control->max_deviation * correction;
}
