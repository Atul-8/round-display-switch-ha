/*
 * rd_types.h — 跨层共享类型（纯 C，可 host 编译，禁止包含任何 esp_* 头）
 *
 * 配置采用「版本化结构 + 数组项」，新增需求只加字段/加数组元素，不改上层调用点。
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define RD_CFG_MAGIC 0x52444331u /* "RDC1" */
#define RD_CFG_VERSION 4
#define RD_GESTURE_BIND_MAX 8
#define RD_SWITCH_EP 10

typedef enum {
    RD_OUTPUT_LOGIC = 0, /* 只上报 HA，不驱动物理输出 */
    RD_OUTPUT_RELAY = 1, /* 驱动本地 GPIO 负载 */
    RD_OUTPUT_BOTH = 2,  /* 两者都做 */
} rd_output_mode_t;

typedef enum {
    RD_PERSIST_RESTORE = 0, /* 恢复断电前状态 */
    RD_PERSIST_ON = 1,
    RD_PERSIST_OFF = 2,
    RD_PERSIST_NONE = 3, /* 不记忆 */
} rd_persist_policy_t;

typedef enum {
    RD_POWER_MAINS = 0,   /* 常供电，ZR */
    RD_POWER_BATTERY = 1, /* 低功耗，ZED */
} rd_power_profile_t;

typedef enum {
    RD_GESTURE_NONE = 0,
    RD_GESTURE_TAP = 1,
    RD_GESTURE_DOUBLE = 2,
    RD_GESTURE_TRIPLE = 3,
    RD_GESTURE_LONG = 4,
} rd_gesture_t;

typedef enum {
    RD_ACTION_NONE = 0,
    RD_ACTION_TOGGLE = 1,
    RD_ACTION_NEXT_SCENE = 2,
    RD_ACTION_SETTINGS = 3,
    RD_ACTION_FACTORY_RESET = 4,
} rd_action_t;

typedef struct {
    uint8_t gesture; /* rd_gesture_t */
    uint8_t action;  /* rd_action_t  */
} rd_gesture_bind_t;

typedef struct {
    uint32_t magic;
    uint8_t version;
    uint8_t output_mode;    /* rd_output_mode_t   */
    uint8_t persist_policy; /* rd_persist_policy_t */
    uint8_t power_profile;  /* rd_power_profile_t */
    uint8_t gesture_count;
    uint8_t anim_fps;
    uint8_t bl_dim_sec;   /* 无操作降亮秒数，0=不降 */
    uint16_t bl_sleep_sec; /* 无操作息屏秒数，0=不息屏 */
    uint8_t relay_gpio;
    uint8_t relay_active_high;
    rd_gesture_bind_t bind[RD_GESTURE_BIND_MAX];
} rd_config_t;

void rd_config_defaults(rd_config_t *cfg);
bool rd_config_valid(const rd_config_t *cfg);
rd_action_t rd_config_action_for(const rd_config_t *cfg, rd_gesture_t g);