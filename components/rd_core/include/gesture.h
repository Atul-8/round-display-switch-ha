/*
 * gesture.h — 触摸手势状态机（纯 C，时间由调用方注入 → 可 host 单测）
 *
 * 时间窗默认值（可调）：
 *   tap 最短 40ms / 最长 350ms；双击间隔 60~300ms（从第一次释放计时）；
 *   长按 700ms；拖动 >25px 取消；上电后 150ms 静默（防手指停留在屏上误触发）。
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "rd_types.h"

typedef struct {
    int tap_min_ms;
    int tap_max_ms;
    int gap_max_ms;
    int long_ms;
    int drag_px;
    int boot_guard_ms;
} gesture_cfg_t;

typedef struct {
    gesture_cfg_t cfg;
    int state;
    uint32_t t_down;
    uint32_t t_release;
    int x0, y0;
    bool moved;
    int taps;
    bool boot_guard_done;
    bool long_fired;
} gesture_t;

void gesture_cfg_default(gesture_cfg_t *cfg);
void gesture_init(gesture_t *g, const gesture_cfg_t *cfg);

/*
 * 喂一个采样点。返回触发的手势数量（0..2），结果写到 out。
 * now_ms 单调递增毫秒；pressed=当前是否按下；x/y 为屏幕坐标。
 * 未按下的空闲采样也要喂（用于超时判定）。
 */
int gesture_feed(gesture_t *g, uint32_t now_ms, bool pressed, int x, int y, rd_gesture_t *out, int out_max);

/* 显式推进超时（无触摸事件时也应在 15~30ms 节拍里调用）。 */
int gesture_tick(gesture_t *g, uint32_t now_ms, rd_gesture_t *out, int out_max);