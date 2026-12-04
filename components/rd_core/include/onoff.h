/*
 * onoff.h — 开关状态机（纯 C，唯一写者语义）
 *
 * 乐观更新：请求 → pending（屏幕立刻显示目标态）→ 收到确认/回报 → confirmed；
 * 超时未确认按退避重发，最终回滚并上报调用方。
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool state;          /* 已确认状态 */
    bool pending;        /* 有未确认的请求 */
    bool pending_target; /* 请求目标值 */
    int retries;         /* 已重发次数 */
    uint32_t start_ms;   /* 请求发起时刻 */
    uint32_t deadline_ms;/* 下一次重发时刻 */
} onoff_t;

void onoff_init(onoff_t *o, bool initial);
bool onoff_state(const onoff_t *o);

/* 请求切到目标态；返回 false 表示与当前请求/状态相同，无动作。 */
bool onoff_set(onoff_t *o, bool target, uint32_t now_ms);
bool onoff_toggle(onoff_t *o, uint32_t now_ms);

/* HA/对端回报的状态（权威）。 */
void onoff_remote_update(onoff_t *o, bool state);

/* 推进重发/超时。返回 true 表示本次发生回滚（*rolled_back 为旧状态）。 */
bool onoff_tick(onoff_t *o, uint32_t now_ms, bool *rolled_back);

/* 屏幕显示用：未确认时显示目标态（乐观）。 */
bool onoff_display_state(const onoff_t *o);