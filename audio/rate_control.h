#pragma once

// Dynamic rate control (DRC) and the audio latency target, as pure math so it
// can be tested without an audio device (audio_output.h uses it).
//
// DRC keeps the audio queue at a target by playing a little faster or slower:
// at most max_deviation (0.5%: a pitch change nobody hears). It's a PI
// controller: the proportional part reacts to the queue now, the integral
// part learns a steady mismatch (the core's frames coming slightly faster or
// slower than the base speed assumes) so the queue sits AT the target instead
// of settling above or below it.
//
// Latency target, fixed or automatic (decided by Andrés 2026-11-13):
//   - fixed: the target stays where it was set;
//   - automatic: starts low, finds a target this machine survives and stays
//     there. Always a multiple of RATE_CONTROL_AUTO_STEP_MS (Andrés,
//     2026-12-20: it went on trying to come down every 30 s for good, at a
//     target that was already as low as it gets):
//       - an underrun (the queue ran dry: a stall longer than the queue)
//         raises it one step;
//       - searching, after RATE_CONTROL_AUTO_QUIET_SECONDS without underruns
//         it comes down half the room the queue had over
//         RATE_CONTROL_AUTO_MARGIN_MS in that time, up to
//         RATE_CONTROL_AUTO_LOWER_MOST_MS (5 ms at a time, one bad moment took
//         six minutes to undo). With no room for a whole step, or at the
//         floor, it has settled;
//       - settled, it doesn't come down at once. Underruns that raised it
//         RATE_CONTROL_AUTO_RESUME_MS or more over where it settled start the
//         search again, and so do RATE_CONTROL_AUTO_RETRY_SECONDS without
//         any: a raise isn't kept for good (Andrés, 2026-12-21: on Android
//         every lost frame left it 8 ms higher, the sound late on the sword);
//       - a stall (the loop stopped longer than a frame: a lost frame, the
//         system busy) doesn't raise it: the queue ran dry because nothing
//         ran, not because the target is too low for this device.
//     The quiet seconds count from when the queue got to the target: while it
//     still fills (the start, after a raise) it looks as if there were no room.
//     Never below the floor (two device buffers + a little, see audio_output)
//     nor above RATE_CONTROL_MAX_TARGET_MS.
//
// The queue reading jumps by a whole device buffer each time the device takes
// one, so the controller works on a smoothed reading (RATE_CONTROL_SMOOTHING_SECONDS).
// The integral part only accumulates while the correction isn't already at
// its limit in that direction (anti-windup): otherwise a long way to the
// target (e.g. right after starting) would wind it up and it would overshoot.

#include <cstdint>

constexpr double   RATE_CONTROL_DEFAULT_MAX_DEVIATION = 0.005;
constexpr uint32_t RATE_CONTROL_MAX_TARGET_MS         = 200;
constexpr uint32_t RATE_CONTROL_AUTO_START_MS         = 40;
constexpr uint32_t RATE_CONTROL_AUTO_STEP_MS          = 8;
constexpr uint32_t RATE_CONTROL_AUTO_LOWER_MOST_MS    = 24;
constexpr uint32_t RATE_CONTROL_AUTO_RESUME_MS        = 24;
constexpr double   RATE_CONTROL_AUTO_QUIET_SECONDS    = 30.0;
constexpr double   RATE_CONTROL_AUTO_MARGIN_MS        = 15.0;
constexpr double   RATE_CONTROL_SMOOTHING_SECONDS     = 0.25;
// One stall can empty the queue on several pushes in a row: after a raise,
// underruns within this time don't raise again.
constexpr double   RATE_CONTROL_AUTO_RAISE_HOLD_SECONDS = 1.0;
// Settled, this long without an underrun: it looks again whether it can come down.
constexpr double   RATE_CONTROL_AUTO_RETRY_SECONDS    = 120.0;

struct RateControl
{
    // Settings
    bool     automatic     = true;
    double   max_deviation = RATE_CONTROL_DEFAULT_MAX_DEVIATION;
    uint32_t floor_ms      = 10;   // the lowest target allowed

    // State
    double   target_ms     = RATE_CONTROL_AUTO_START_MS;
    double   integral      = 0.0;   // the learned steady correction, -1..1 (x max_deviation)
    double   smoothed_ms   = -1.0;  // the smoothed queue (-1 = no reading yet)
    double   quiet_seconds = 0.0;   // since the last underrun or change of target
    double   since_raise   = 1e9;   // seconds since the last automatic raise
    double   low_water_ms  = 1e9;   // the lowest queue seen in that time
    bool     filled        = false; // automatic: the queue got to the target since it last changed
    bool     settled       = false; // automatic: it found its target, and stays
    double   settled_ms    = 0.0;   // where
    uint32_t raises        = 0;     // statistics: automatic target changes
    uint32_t lowers        = 0;
};

// target_ms: where to start (automatic) or stay (fixed). floor_ms: the
// lowest target that makes sense for the device (see audio_output).
void rate_control_init(RateControl* control, uint32_t target_ms, bool automatic, uint32_t floor_ms);

// The loop stopped (a lost frame) before a push: `elapsed_seconds` since the
// last one is well over the time between two. That is `period_seconds`, what
// the frontend expects (a frame; 0: not known), or `push_seconds`, what this
// push plays, when it is longer. The push alone doesn't tell: a stream's frame
// comes in several pieces, and a core's sound per frame may vary.
bool rate_control_stalled(double elapsed_seconds, double push_seconds, double period_seconds);

// Called once per audio push. queued_ms: what's queued now; elapsed_seconds:
// since the previous call; underrun: this push found the queue dry (not
// during a warm-up); stalled: the loop stopped (a lost frame) before this
// push, so a dry queue says nothing about the target and the reading is
// left out. Returns the speed factor to apply on top of the base
// speed: 1 - max_deviation .. 1 + max_deviation (> 1 = play faster).
double rate_control_update(RateControl* control, double queued_ms, double elapsed_seconds, bool underrun, bool stalled);

// Forgets the learned correction (e.g. the base speed changed: the old one
// doesn't apply). The target stays.
void rate_control_reset(RateControl* control);
