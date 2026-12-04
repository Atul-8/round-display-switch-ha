/*
 * cfg_service.h — 统一配置服务（core 层，纯逻辑，可 host 测试）
 *
 * 设计：
 *   - 配置项由"表"描述（id/名字/范围/单位），新增一项只加一行
 *   - 所有通道（串口 / Wi-Fi WebSocket / Zigbee）只调用 cfg_get / cfg_set
 *   - cfg_set 成功后向所有订阅者广播 (id, value, src)，各通道据此回显/推送
 *   - 持久化由注入的 store 回调完成（适配层接 NVS 或 KV 池）
 *
 * 线程模型：所有调用必须来自同一任务（本项目的 ctrl/gw 任务）；
 * 通道侧只投递请求到该任务，不在回调里直接改。
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    CFG_SRC_BOOT = 0,
    CFG_SRC_SERIAL,
    CFG_SRC_WEB,
    CFG_SRC_ZIGBEE,
    CFG_SRC_APP, /* 应用内部（例如手势触发）
                    */
} cfg_src_t;

typedef struct {
    uint16_t id;      /* 稳定 id（持久化用） */
    const char *name; /* 通道里用的名字，如 "hold" */
    uint32_t min;
    uint32_t max;
    uint32_t def;      /* 出厂默认 */
    uint8_t unit;      /* 仅展示：0=无 1=秒 2=像素 3=百分比 */
} cfg_item_t;

/* 持久化接口（适配层注入）：读/写单个 id */
typedef uint32_t (*cfg_store_load_fn)(uint16_t id, uint32_t def);
typedef bool (*cfg_store_save_fn)(uint16_t id, uint32_t value);

/* 变更通知：通道订阅后，任何来源的修改都会回调 */
typedef void (*cfg_listener_fn)(uint16_t id, uint32_t value, cfg_src_t src);

void cfg_init(const cfg_item_t *items, size_t count, cfg_store_load_fn load, cfg_store_save_fn save);

/* 注册表访问 */
size_t cfg_count(void);
const cfg_item_t *cfg_item_at(size_t i);
const cfg_item_t *cfg_item_by_id(uint16_t id);
const cfg_item_t *cfg_item_by_name(const char *name);

/* 读写。src 用于广播时区分来源（避免自己改自己还回显） */
bool cfg_get(uint16_t id, uint32_t *out);
bool cfg_set(uint16_t id, uint32_t value, cfg_src_t src);

/* 便捷：按名字 */
bool cfg_get_by_name(const char *name, uint32_t *out);
bool cfg_set_by_name(const char *name, uint32_t value, cfg_src_t src);

/* 订阅（最多 4 个，够三条通道 + 应用） */
bool cfg_subscribe(cfg_listener_fn fn);

const char *cfg_src_name(cfg_src_t src);