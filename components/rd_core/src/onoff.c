#include "onoff.h"

#define RETRY_STEP_MS 300
#define GIVE_UP_MS 2000
#define MAX_RETRY 3

void onoff_init(onoff_t *o, bool initial)
{
    o->state = initial;
    o->pending = false;
    o->pending_target = initial;
    o->retries = 0;
    o->start_ms = 0;
    o->deadline_ms = 0;
}

bool onoff_state(const onoff_t *o) { return o->state; }

bool onoff_display_state(const onoff_t *o) { return o->pending ? o->pending_target : o->state; }

bool onoff_set(onoff_t *o, bool target, uint32_t now_ms)
{
    if (o->pending) {
        if (o->pending_target == target) {
            return false;
        }
        o->pending_target = target;
        return true;
    }
    if (o->state == target) {
        return false;
    }
    o->pending = true;
    o->pending_target = target;
    o->retries = 0;
    o->start_ms = now_ms;
    o->deadline_ms = now_ms + RETRY_STEP_MS;
    return true;
}

bool onoff_toggle(onoff_t *o, uint32_t now_ms) { return onoff_set(o, !onoff_display_state(o), now_ms); }

void onoff_remote_update(onoff_t *o, bool state)
{
    o->state = state;
    o->pending = false;
    o->pending_target = state;
    o->retries = 0;
}

bool onoff_tick(onoff_t *o, uint32_t now_ms, bool *rolled_back)
{
    if (!o->pending) {
        return false;
    }
    if ((int32_t)(now_ms - o->start_ms) >= GIVE_UP_MS) {
        if (rolled_back) {
            *rolled_back = o->state;
        }
        o->pending = false;
        o->pending_target = o->state;
        o->retries = 0;
        return true;
    }
    if ((int32_t)(now_ms - o->deadline_ms) >= 0) {
        if (o->retries < MAX_RETRY) {
            o->retries++;
        }
        o->deadline_ms = now_ms + RETRY_STEP_MS;
    }
    return false;
}