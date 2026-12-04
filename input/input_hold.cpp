// Holding a button for a while as its own action: the timer (input_hold.h).

#include "input_hold.h"

bool input_hold_update(InputHold* hold, bool held, uint64_t now_ms, uint64_t hold_ms)
{
    if (!held)
    {
        input_hold_reset(hold);
        return false;
    }
    if (hold->fired)
    {
        return false;
    }
    if (hold->since_ms == 0)
    {
        hold->since_ms = now_ms == 0 ? 1 : now_ms;   // (0 means "not held")
        return false;
    }
    if (now_ms >= hold->since_ms && now_ms - hold->since_ms >= hold_ms)
    {
        hold->fired = true;
        return true;
    }
    return false;
}

bool input_hold_fired(const InputHold* hold)
{
    return hold->fired;
}

void input_hold_reset(InputHold* hold)
{
    hold->since_ms = 0;
    hold->fired = false;
}

InputTapHoldEvent input_tap_hold_update(InputTapHold* button, bool held, uint64_t now_ms, uint64_t hold_ms)
{
    bool was_down = button->down;
    bool fired_before = input_hold_fired(&button->hold);
    button->down = held;
    if (input_hold_update(&button->hold, held, now_ms, hold_ms))
    {
        return InputTapHoldEvent::hold;
    }
    // Let go before its time: a tap.
    return was_down && !held && !fired_before ? InputTapHoldEvent::tap : InputTapHoldEvent::none;
}
