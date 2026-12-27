// The VHS look's timing and random life: each mode's knobs over time
// (vhs_effect.h).

#include "vhs_effect.h"

#include <cmath>

constexpr float CONNECTING_NOISE = 0.4f;
constexpr float CONNECTING_SMEAR = 0.5f;
constexpr float BEAM_WHITE = 0.75f;
constexpr float BEAM_DARK = 0.55f;
constexpr float BEAM_START = -0.1f;     // above the picture
constexpr float BEAM_END = 1.45f;       // its trail has left too
constexpr float BARS_ALPHA = 0.9f;
constexpr float SOFT_LEVEL = 0.45f;     // the other tapes against REWIND's
constexpr float FORWARD_TEAR = 0.57f;   // their torn line, heights a second
constexpr float SLOW_TEAR = 0.14f;
constexpr uint64_t SETTLE_MS = 4000;    // CONNECTING's marker goes to the middle and stays
constexpr uint64_t FRAME_MS = 33;       // the noise changes about 30 times a second, as on a TV

// ---------------------------------------------------------------------------
// Random numbers (its own, so a test can repeat them)
// ---------------------------------------------------------------------------

static float random_part(VhsEffect* effect)
{
    effect->random = effect->random * 1664525u + 1013904223u;
    return static_cast<float>(effect->random >> 8) / 16777216.0f;
}

static float random_between(VhsEffect* effect, float low, float high)
{
    return low + (high - low) * random_part(effect);
}

static uint64_t random_ms(VhsEffect* effect, uint64_t low, uint64_t high)
{
    return low + static_cast<uint64_t>(random_part(effect) * static_cast<float>(high - low));
}

static float clamp01(float value)
{
    return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

// ---------------------------------------------------------------------------
// Start and end
// ---------------------------------------------------------------------------

void vhs_effect_start(VhsEffect* effect, VhsMode mode, uint64_t now_ms)
{
    *effect = VhsEffect{};
    effect->mode = mode;
    effect->start_ms = now_ms;
    effect->last_ms = now_ms;
    effect->random = static_cast<uint32_t>(now_ms) * 2654435761u + 1u;
    effect->marker = mode == VhsMode::connecting || mode == VhsMode::signal_back ? random_between(effect, 0.1f, 0.9f) : 1.0f;
    effect->marker_to = effect->marker;
    effect->beam_y = BEAM_START;
    effect->beam_speed = 0.8f;
    effect->beam_wanted = 0.8f;
    effect->beam_turn_ms = 300;
    effect->bars_next_ms = 350;
    effect->fault_next_ms = 500;
}

void vhs_effect_stop(VhsEffect* effect)
{
    *effect = VhsEffect{};
}

void vhs_effect_hold(VhsEffect* effect, VhsMode mode, bool held, uint64_t now_ms)
{
    if (held && effect->mode != mode)
    {
        vhs_effect_start(effect, mode, now_ms);
    }
    else if (held && effect->releasing)
    {
        // Again before it had gone: back in from where it was.
        effect->releasing = false;
        uint64_t shown = static_cast<uint64_t>(effect->level * static_cast<float>(VHS_IN_MS));
        effect->start_ms = now_ms > shown ? now_ms - shown : 0;
        effect->beam_turn_ms = 0;
        effect->bars_next_ms = 350;
        effect->bars_until_ms = 0;
        effect->fault_next_ms = 500;
        effect->fault_until_ms = 0;
    }
    else if (!held && effect->mode == mode && !effect->releasing)
    {
        effect->releasing = true;
        effect->release_ms = now_ms;
        effect->release_level = effect->level;
    }
}

// Its 0..1 now; false once it's over.
static bool level_at(VhsEffect* effect, uint64_t ms, uint64_t now_ms)
{
    if (effect->releasing)
    {
        uint64_t gone = now_ms > effect->release_ms ? now_ms - effect->release_ms : 0;
        effect->level = effect->release_level * (1.0f - static_cast<float>(gone) / static_cast<float>(VHS_OUT_MS));
        return gone < VHS_OUT_MS;
    }
    effect->level = clamp01(static_cast<float>(ms) / static_cast<float>(VHS_IN_MS));
    if (effect->mode == VhsMode::connecting || effect->mode == VhsMode::signal_back)
    {
        if (ms >= VHS_CONNECTING_MS)
        {
            return false;
        }
        float out = static_cast<float>(VHS_CONNECTING_MS - ms) / static_cast<float>(VHS_OUT_MS);
        effect->level = out < effect->level ? out : effect->level;
    }
    return true;
}

// ---------------------------------------------------------------------------
// A lost signal
// ---------------------------------------------------------------------------

// The marker looks for the signal, hopping about, then stays in the middle.
static void move_marker(VhsEffect* effect, uint64_t ms, float seconds)
{
    if (ms >= effect->hop_ms)
    {
        effect->hop_ms = ms + random_ms(effect, 120, 370);
        effect->marker_to = ms >= SETTLE_MS ? 0.5f : random_between(effect, 0.05f, 0.95f);
    }
    // A fifth of the way every 1/30 s, whatever the frame rate.
    effect->marker += (effect->marker_to - effect->marker) * (1.0f - std::pow(0.8f, seconds * 30.0f));
}

// The bright band drifts down at a speed that changes at random: faster,
// slower, almost still, or back up a little.
static void move_beam(VhsEffect* effect, uint64_t ms, float seconds)
{
    if (ms >= effect->beam_turn_ms)
    {
        float dice = random_part(effect);
        bool back = dice < 0.28f && effect->beam_y > 0.2f;
        if (back)
        {
            effect->beam_wanted = -random_between(effect, 0.3f, 0.9f);
            effect->beam_turn_ms = ms + random_ms(effect, 150, 400);
        }
        else
        {
            effect->beam_wanted = dice < 0.42f ? 0.05f : random_between(effect, 0.5f, 1.8f);
            effect->beam_turn_ms = ms + random_ms(effect, 200, 700);
        }
    }
    effect->beam_speed += (effect->beam_wanted - effect->beam_speed) * clamp01(seconds * 12.0f);
    effect->beam_y += effect->beam_speed * seconds;
    effect->beam_y = effect->beam_y < BEAM_START ? BEAM_START : effect->beam_y;
    if (effect->beam_y > BEAM_END)
    {
        effect->beam_y = BEAM_START;
        effect->beam_wanted = random_between(effect, 0.5f, 1.5f);
        effect->beam_speed = effect->beam_wanted;
    }
}

// The signal drops: color bars for a moment, on the whole picture or on one to
// three torn strips, about once a second (never faster: it flashes).
static void drop_signal(VhsEffect* effect, uint64_t ms)
{
    if (ms < effect->bars_next_ms)
    {
        return;
    }
    for (uint32_t i = 0; i < VHS_STRIPS; i++)
    {
        effect->strip_y[i] = 0.0f;
        effect->strip_height[i] = 0.0f;
    }
    if (random_part(effect) < 0.35f)
    {
        effect->strip_height[0] = 1.0f;
    }
    else
    {
        uint32_t strips = 1 + static_cast<uint32_t>(random_part(effect) * static_cast<float>(VHS_STRIPS));
        for (uint32_t i = 0; i < strips && i < VHS_STRIPS; i++)
        {
            effect->strip_y[i] = random_between(effect, 0.0f, 0.9f);
            effect->strip_height[i] = random_between(effect, 0.05f, 0.31f);
        }
    }
    effect->bars_seed = random_between(effect, 0.0f, 250.0f);
    effect->bars_until_ms = ms + random_ms(effect, 150, 550);
    effect->bars_next_ms = effect->bars_until_ms + random_ms(effect, 500, 1600);
}

static void signal_params(VhsEffect* effect, uint64_t ms, float seconds, VhsParams* params)
{
    move_beam(effect, ms, seconds);
    drop_signal(effect, ms);
    params->noise = CONNECTING_NOISE;
    params->smear = CONNECTING_SMEAR;
    params->beam_y = effect->beam_y;
    params->beam_white = BEAM_WHITE;
    params->beam_dark = BEAM_DARK;
    if (ms < effect->bars_until_ms)
    {
        params->bars = BARS_ALPHA;
        params->bars_seed = effect->bars_seed;
        for (uint32_t i = 0; i < VHS_STRIPS; i++)
        {
            params->strip_y[i] = effect->strip_y[i];
            params->strip_height[i] = effect->strip_height[i];
        }
    }
}

// ---------------------------------------------------------------------------
// A worn tape
// ---------------------------------------------------------------------------

// `value` wrapped to 0..size.
static float wrapped(float value, float size)
{
    return value - size * std::floor(value / size);
}

static void tape_params(VhsEffect* effect, uint64_t ms, VhsParams* params)
{
    if (ms >= effect->fault_next_ms)
    {
        effect->fault_y = random_part(effect);
        effect->fault_height = random_between(effect, 0.03f, 0.21f);
        effect->fault_push = random_between(effect, -0.09f, 0.09f);
        effect->fault_hue = random_part(effect) < 0.5f;
        effect->fault_until_ms = ms + random_ms(effect, 60, 360);
        effect->fault_next_ms = ms + random_ms(effect, 350, 1450);
    }
    params->smear = 1.0f;
    params->jitter = 1.0f;
    params->dropouts = 1.0f;
    if (ms < effect->fault_until_ms)
    {
        params->fault_y = effect->fault_y;
        params->fault_height = effect->fault_height;
        params->fault_push = effect->fault_push;
        params->fault_hue = effect->fault_hue;
    }
    // The torn lines move against each other on REWIND; the softer ones have one, thinner.
    // Wrapped before float: the time grows for as long as the key is held.
    float seconds = static_cast<float>(ms % 3600000) / 1000.0f;
    if (effect->mode == VhsMode::rewind)
    {
        params->tear = 0.7f;
        params->tear_height = 0.014f;
        params->tear_y[0] = 1.0f - wrapped(seconds * 0.36f, 1.0f);
        params->tear_y[1] = wrapped(seconds * 0.23f + 0.31f, 1.0f);
    }
    else
    {
        params->level *= SOFT_LEVEL;
        params->tear = 0.5f;
        params->tear_height = 0.009f;
        params->tear_y[0] = wrapped(seconds * (effect->mode == VhsMode::fast_forward ? FORWARD_TEAR : SLOW_TEAR), 1.6f);   // (some of the time off the picture)
    }
}

// ---------------------------------------------------------------------------
// Every frame
// ---------------------------------------------------------------------------

bool vhs_effect_update(VhsEffect* effect, uint64_t now_ms, VhsParams* params)
{
    *params = VhsParams{};
    if (effect->mode == VhsMode::none)
    {
        return false;
    }
    uint64_t ms = now_ms > effect->start_ms ? now_ms - effect->start_ms : 0;
    if (!level_at(effect, ms, now_ms))
    {
        vhs_effect_stop(effect);
        return false;
    }
    // A long stop (the window hidden) counts as a short one.
    uint64_t elapsed = now_ms > effect->last_ms ? now_ms - effect->last_ms : 0;
    float seconds = static_cast<float>(elapsed > 100 ? 100 : elapsed) / 1000.0f;
    effect->last_ms = now_ms;

    params->level = effect->level;
    params->seed = static_cast<float>((ms / FRAME_MS) % 256);
    if (effect->mode == VhsMode::rewind || effect->mode == VhsMode::fast_forward || effect->mode == VhsMode::slow_motion ||
        effect->mode == VhsMode::play)
    {
        tape_params(effect, ms, params);
        return true;
    }
    if (effect->mode != VhsMode::reconnecting)
    {
        move_marker(effect, ms, seconds);
    }
    signal_params(effect, ms, seconds, params);
    return true;
}

uint32_t vhs_seconds_left(uint64_t elapsed_ms, uint64_t limit_ms)
{
    if (elapsed_ms >= limit_ms)
    {
        return 0;
    }
    return static_cast<uint32_t>((limit_ms - elapsed_ms + 999) / 1000);
}
