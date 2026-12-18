#include "screen_effect_signal.h"

// 0..1 of the way through, slowing down at the end (cubic ease-out).
static float ease_out(uint64_t ms, uint64_t length_ms)
{
    if (ms >= length_ms)
    {
        return 1.0f;
    }
    float t = static_cast<float>(ms) / static_cast<float>(length_ms);
    float rest = 1.0f - t;
    return 1.0f - rest * rest * rest;
}

// 0..1 of the way from `from_ms` to `to_ms` (straight).
static float between(uint64_t ms, uint64_t from_ms, uint64_t to_ms)
{
    if (ms <= from_ms)
    {
        return 0.0f;
    }
    if (ms >= to_ms)
    {
        return 1.0f;
    }
    return static_cast<float>(ms - from_ms) / static_cast<float>(to_ms - from_ms);
}

static float max_of(float a, float b)
{
    return a > b ? a : b;
}

// The noise's pattern: a new one every 33 ms (about 30 a second, as on a TV).
static float noise_seed(uint64_t ms)
{
    return static_cast<float>((ms / 33) % 256);
}

constexpr uint64_t CONNECTING_IN_MS = 300;      // the noise and the bar come in
constexpr uint64_t CONNECTING_FILLED_MS = 1700; // the bar is full
constexpr uint64_t CONNECTING_OUT_MS = 1900;    // the bar starts going down and off, the noise fades
constexpr float    CONNECTING_NOISE = 0.4f;
constexpr float    CONNECTING_BAR_HEIGHT = 0.18f;

bool screen_effect_connecting_at(uint64_t ms, ScreenEffectParams* params, ScreenEffectCaption* caption)
{
    *caption = ScreenEffectCaption{};
    if (ms >= SCREEN_EFFECT_CONNECTING_MS)
    {
        return false;
    }
    float in = between(ms, 0, CONNECTING_IN_MS);
    float out = between(ms, CONNECTING_OUT_MS, SCREEN_EFFECT_CONNECTING_MS);
    params->noise = max_of(params->noise, CONNECTING_NOISE * in * (1.0f - out));
    params->seed = noise_seed(ms);
    params->tracking_height = CONNECTING_BAR_HEIGHT * ease_out(ms, CONNECTING_IN_MS);
    params->tracking_y = 0.5f + 0.8f * out * out;   // speeding up as it goes
    params->tracking_fill = between(ms, CONNECTING_IN_MS, CONNECTING_FILLED_MS);
    caption->y = params->tracking_y;
    caption->alpha = in * (1.0f - out);
    return true;
}

bool screen_effect_tuning_at(uint64_t ms, ScreenEffectParams* params)
{
    if (ms >= SCREEN_EFFECT_TUNING_MS)
    {
        return false;
    }
    // Two whole rolls, fast first and settling: it ends on a whole number, still.
    params->roll = 2.0f * ease_out(ms, SCREEN_EFFECT_TUNING_MS);
    params->noise = max_of(params->noise, 0.25f * (1.0f - between(ms, 0, SCREEN_EFFECT_TUNING_MS)));
    params->seed = noise_seed(ms);
    return true;
}

bool screen_effect_static_at(uint64_t ms, ScreenEffectParams* params)
{
    if (ms >= SCREEN_EFFECT_STATIC_MS)
    {
        return false;
    }
    // Up fast, then fading back to the picture.
    float in = between(ms, 0, SCREEN_EFFECT_STATIC_MS / 5);
    float out = between(ms, SCREEN_EFFECT_STATIC_MS / 3, SCREEN_EFFECT_STATIC_MS);
    params->noise = max_of(params->noise, CONNECTING_NOISE * in * (1.0f - out));
    params->seed = noise_seed(ms);
    return true;
}

void screen_effect_connecting_held_at(uint64_t ms, uint64_t limit_ms, ScreenEffectParams* params,
                                      ScreenEffectCaption* caption)
{
    // CONNECTING's coming in, then its full middle, held.
    float in = between(ms, 0, CONNECTING_IN_MS);
    params->noise = max_of(params->noise, CONNECTING_NOISE * in);
    params->seed = noise_seed(ms);
    params->tracking_height = CONNECTING_BAR_HEIGHT * ease_out(ms, CONNECTING_IN_MS);
    params->tracking_y = 0.5f;
    params->tracking_fill = 1.0f - between(ms, 0, limit_ms);
    caption->y = params->tracking_y;
    caption->alpha = in;
}

bool screen_effect_connecting_release_at(uint64_t ms, float fill, ScreenEffectParams* params,
                                         ScreenEffectCaption* caption)
{
    // CONNECTING's own end (from CONNECTING_OUT_MS), the bar as it was.
    if (!screen_effect_connecting_at(CONNECTING_OUT_MS + ms, params, caption))
    {
        return false;
    }
    params->tracking_fill = fill;
    return true;
}

uint32_t screen_effect_seconds_left(uint64_t elapsed_ms, uint64_t limit_ms)
{
    if (elapsed_ms >= limit_ms)
    {
        return 0;
    }
    return static_cast<uint32_t>((limit_ms - elapsed_ms + 999) / 1000);
}
