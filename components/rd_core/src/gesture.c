#include "gesture.h"

#include <string.h>

enum { G_IDLE = 0, G_DOWN, G_WAIT };

void gesture_cfg_default(gesture_cfg_t *cfg)
{
    cfg->tap_min_ms = 40;
    cfg->tap_max_ms = 350;
    cfg->gap_max_ms = 300;
    cfg->long_ms = 700;
    cfg->drag_px = 25;
    cfg->boot_guard_ms = 150;
}

void gesture_init(gesture_t *g, const gesture_cfg_t *cfg)
{
    memset(g, 0, sizeof(*g));
    if (cfg) {
        g->cfg = *cfg;
    } else {
        gesture_cfg_default(&g->cfg);
    }
    g->state = G_IDLE;
}

static bool writable_ev(rd_gesture_t ev) { return ev != RD_GESTURE_NONE; }

static int emit(rd_gesture_t *out, int out_max, int n, rd_gesture_t ev)
{
    if (writable_ev(ev) && n < out_max) {
        out[n++] = ev;
    }
    return n;
}

static rd_gesture_t flush_taps(int taps)
{
    switch (taps) {
    case 1:
        return RD_GESTURE_TAP;
    case 2:
        return RD_GESTURE_DOUBLE;
    default:
        return (taps >= 3) ? RD_GESTURE_TRIPLE : RD_GESTURE_NONE;
    }
}

int gesture_tick(gesture_t *g, uint32_t now, rd_gesture_t *out, int out_max)
{
    if (!g) {
        return 0;
    }
    if (g->state == G_WAIT && (int32_t)(now - g->t_release) > g->cfg.gap_max_ms) {
        int n = emit(out, out_max, 0, flush_taps(g->taps));
        g->taps = 0;
        g->state = G_IDLE;
        return n;
    }
    return 0;
}

int gesture_feed(gesture_t *g, uint32_t now, bool pressed, int x, int y, rd_gesture_t *out, int out_max)
{
    if (!g) {
        return 0;
    }
    int n = 0;

    /* 上电静默：首帧前按住的不算 */
    if (!g->boot_guard_done) {
        if (now >= (uint32_t)g->cfg.boot_guard_ms) {
            g->boot_guard_done = true;
        } else if (pressed) {
            return 0;
        }
    }

    if (g->state == G_IDLE) {
        if (pressed) {
            g->state = G_DOWN;
            g->t_down = now;
            g->x0 = x;
            g->y0 = y;
            g->moved = false;
            g->long_fired = false;
        }
        return 0;
    }

    if (g->state == G_DOWN) {
        if (pressed) {
            int dx = x - g->x0, dy = y - g->y0;
            if (dx * dx + dy * dy > g->cfg.drag_px * g->cfg.drag_px) {
                g->moved = true;
            }
            if (!g->moved && !g->long_fired && g->taps == 0 &&
                (int32_t)(now - g->t_down) >= g->cfg.long_ms) {
                /* 一次按住只触发一次 LONG，直到松手（否则按住期间每 long_ms 重复触发） */
                g->long_fired = true;
                g->state = G_IDLE;
                g->taps = 0;
                n = emit(out, out_max, n, RD_GESTURE_LONG);
            }
            return n;
        }

        /* 释放 */
        int dur = (int32_t)(now - g->t_down);
        g->t_release = now;
        g->state = G_WAIT;

        if (g->moved || dur < g->cfg.tap_min_ms || dur > g->cfg.long_ms) {
            g->taps = 0;
            g->state = G_IDLE;
            return n;
        }
        g->taps++;
        if (g->taps >= 3) {
            n = emit(out, out_max, n, RD_GESTURE_TRIPLE);
            g->taps = 0;
            g->state = G_IDLE;
        }
        return n;
    }

    /* G_WAIT：等下一次按下或超时 */
    if (pressed) {
        g->state = G_DOWN;
        g->t_down = now;
        g->x0 = x;
        g->y0 = y;
        g->moved = false;
        return 0;
    }
    return gesture_tick(g, now, out, out_max);
}