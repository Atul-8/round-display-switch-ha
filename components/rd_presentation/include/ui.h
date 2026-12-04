/* presentation/ui.h — 屏幕唯一写者（渲染 + 动画 + 状态展示） */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "anim.h"

typedef enum {
    UI_EVT_GESTURE = 0,
    UI_EVT_ONOFF,  /* value=on, aux=1 表示未确认（乐观） */
    UI_EVT_NET,    /* value=1 已入网 */
    UI_EVT_SCENE,  /* value=场景号 */
    UI_EVT_ACTIVITY /* 有触摸：重置息屏计时 */
} ui_evt_type_t;

typedef struct {
    uint8_t type;  /* ui_evt_type_t */
    uint8_t value; /* 事件值 */
    uint8_t aux;   /* 附加标志 */
} ui_evt_t;

typedef struct {
    uint8_t ring_r;       /* 状态环半径（120=贴边） */
    uint8_t ring_w;       /* 线宽 */
    uint8_t badge_angle;  /* 状态点角度：0=12点，顺时针 */
    uint8_t badge_r;      /* 状态点半径 */
} ui_layout_t;

void ui_set_layout(const ui_layout_t *lay);

bool ui_start(void);
bool ui_post(const ui_evt_t *evt);

/* 设置要播放的动画包（NULL = 使用程序化占位角色）。须在 ui_start() 前调用。 */
void ui_set_anim(const anim_blob_t *blob);

/* 触发动画播完后保持多久再回 idle（毫秒）。0 = 立即回。 */
void ui_set_trigger_hold_ms(uint32_t ms);

/* 手动触发一次（调试/API 用），不影响开关状态。 */
void ui_fire_trigger(void);

/* 无操作多少秒后息屏（0=不息屏）。触摸任意位置唤醒。 */
void ui_set_sleep_sec(uint32_t sec);

/* 强制唤醒（触摸会自动调用；API 也可用）。 */
void ui_wake(void);

/* 是否处于息屏状态。 */
bool ui_is_asleep(void);