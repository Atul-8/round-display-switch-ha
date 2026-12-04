#include "rd_kv.h"

#include <string.h>

static uint16_t rd_u16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void rd_kv_clear(rd_kv_table_t *t)
{
    if (!t) {
        return;
    }
    memset(t, 0, sizeof(*t));
}

void rd_kv_seed_defaults(rd_kv_table_t *t)
{
    if (!t) {
        return;
    }
    if (!rd_kv_has(t, RD_KV_TRIGGER_HOLD_SEC)) {
        rd_kv_set(t, RD_KV_TRIGGER_HOLD_SEC, 3);
    }
}

bool rd_kv_has(const rd_kv_table_t *t, uint16_t id)
{
    if (!t) {
        return false;
    }
    for (int i = 0; i < t->count && i < RD_KV_MAX; i++) {
        if (t->items[i].id == id) {
            return true;
        }
    }
    return false;
}

bool rd_kv_get(const rd_kv_table_t *t, uint16_t id, uint32_t *out)
{
    if (!t) {
        return false;
    }
    for (int i = 0; i < t->count && i < RD_KV_MAX; i++) {
        if (t->items[i].id == id) {
            if (out) {
                *out = t->items[i].value;
            }
            return true;
        }
    }
    return false;
}

bool rd_kv_set(rd_kv_table_t *t, uint16_t id, uint32_t value)
{
    if (!t) {
        return false;
    }
    for (int i = 0; i < t->count && i < RD_KV_MAX; i++) {
        if (t->items[i].id == id) {
            t->items[i].value = value;
            return true;
        }
    }
    if (t->count >= RD_KV_MAX) {
        return false;
    }
    t->items[t->count].id = id;
    t->items[t->count].type = RD_KV_U32;
    t->items[t->count].reserved = 0;
    t->items[t->count].value = value;
    t->count++;
    return true;
}

int rd_kv_serialize(const rd_kv_table_t *t, uint8_t *buf, int cap)
{
    if (!t || !buf) {
        return 0;
    }
    int need = 8 + (int)t->count * RD_KV_BYTES;
    if (cap < need) {
        return 0;
    }
    memcpy(buf, RD_KV_MAGIC, 4);
    buf[4] = RD_KV_VERSION;
    buf[5] = t->count;
    buf[6] = 0;
    buf[7] = 0;
    for (int i = 0; i < t->count; i++) {
        uint8_t *p = buf + 8 + i * RD_KV_BYTES;
        p[0] = (uint8_t)(t->items[i].id & 0xFF);
        p[1] = (uint8_t)(t->items[i].id >> 8);
        p[2] = t->items[i].type;
        p[3] = 0;
        p[4] = (uint8_t)(t->items[i].value & 0xFF);
        p[5] = (uint8_t)((t->items[i].value >> 8) & 0xFF);
        p[6] = (uint8_t)((t->items[i].value >> 16) & 0xFF);
        p[7] = (uint8_t)((t->items[i].value >> 24) & 0xFF);
    }
    return need;
}

bool rd_kv_deserialize(rd_kv_table_t *t, const uint8_t *buf, int len)
{
    if (!t || !buf || len < 8) {
        return false;
    }
    if (memcmp(buf, RD_KV_MAGIC, 4) != 0) {
        return false;
    }
    int count = buf[5];
    if (count > RD_KV_MAX || 8 + count * RD_KV_BYTES > len) {
        return false;
    }
    rd_kv_clear(t);
    for (int i = 0; i < count; i++) {
        const uint8_t *p = buf + 8 + i * RD_KV_BYTES;
        uint16_t id = rd_u16(p);
        /* 未知 id 也保留：将来固件升级前写入的项不能被旧固件抹掉 */
        t->items[i].id = id;
        t->items[i].type = p[2];
        t->items[i].reserved = 0;
        t->items[i].value = rd_u32(p + 4);
        t->count++;
    }
    return true;
}