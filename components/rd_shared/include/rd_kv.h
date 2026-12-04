/*
 * rd_kv.h — 可扩展键值数组（自恢复配置池）
 *
 * 设计目标（对应 REQ-001 R3）：
 *   - 新增设置项只加一个 id，不改结构体布局、不升主版本
 *   - 旧固件不认识的新 id 在重写时**原样保留**（前向兼容）
 *   - 掉电重启后自动恢复（NVS 持久化）
 *
 * 序列化格式（小端）：
 *   0  char magic[4] = "RDKV"
 *   4  u8  version = 1
 *   5  u8  count
 *   6  u16 reserved
 *   8  entries[count] × { u16 id, u8 type, u8 reserved, u32 value }   (8 B)
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define RD_KV_MAGIC "RDKV"
#define RD_KV_VERSION 1
#define RD_KV_MAX 16
#define RD_KV_BYTES 8

typedef enum {
    RD_KV_TRIGGER_HOLD_SEC = 0x0001, /* 触发动画播完后保持秒数，默认 3 */
    RD_KV_ANIM_FPS = 0x0002,         /* 预留：动画目标帧率 */
    RD_KV_DIM_SEC = 0x0003,          /* 预留：无操作降亮秒数 */
    RD_KV_SLEEP_SEC = 0x0004,        /* 预留：无操作息屏秒数 */
    RD_KV_BL_LEVEL = 0x0005,         /* 预留：背光亮度百分比 */
    RD_KV_UI_RING_R = 0x0010,        /* 状态环半径 */
    RD_KV_UI_RING_W = 0x0011,        /* 状态环线宽 */
    RD_KV_UI_BADGE_ANGLE = 0x0012,   /* 状态点角度（0=12点，顺时针） */
    RD_KV_UI_BADGE_R = 0x0013,       /* 状态点半径 */
    RD_KV_PERSIST_POLICY = 0x0020,   /* 断电记忆策略（与 rd_config 同步） */
    RD_KV_OUTPUT_MODE = 0x0021,      /* 输出模式（LOGIC/RELAY/BOTH，继电器未实现） */
    RD_KV_PANEL_INV = 0x0022,        /* 面板反显（1=开，默认 1） */
    RD_KV_PANEL_BGR = 0x0023,        /* 面板颜色顺序（1=BGR，默认 1） */
} rd_kv_id_t;

typedef enum {
    RD_KV_U32 = 0,
    RD_KV_I32 = 1,
} rd_kv_type_t;

typedef struct {
    uint16_t id;
    uint8_t type;
    uint8_t reserved;
    uint32_t value;
} rd_kv_entry_t;

typedef struct {
    uint8_t count;
    rd_kv_entry_t items[RD_KV_MAX];
} rd_kv_table_t;

void rd_kv_clear(rd_kv_table_t *t);
void rd_kv_seed_defaults(rd_kv_table_t *t);

bool rd_kv_has(const rd_kv_table_t *t, uint16_t id);
bool rd_kv_get(const rd_kv_table_t *t, uint16_t id, uint32_t *out);
bool rd_kv_set(rd_kv_table_t *t, uint16_t id, uint32_t value);

/* 序列化：返回写入字节数，0=失败（容量不足）。 */
int rd_kv_serialize(const rd_kv_table_t *t, uint8_t *buf, int cap);
/* 反序列化：容忍未知 id（原样保留到表里）；返回是否成功。 */
bool rd_kv_deserialize(rd_kv_table_t *t, const uint8_t *buf, int len);