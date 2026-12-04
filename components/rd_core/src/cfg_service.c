#include "cfg_service.h"

#include <string.h>

#define CFG_MAX_ITEMS 32
#define CFG_MAX_LISTENERS 4

static const cfg_item_t *s_items;
static size_t s_count;
static uint32_t s_value[CFG_MAX_ITEMS];
static cfg_store_load_fn s_load;
static cfg_store_save_fn s_save;
static cfg_listener_fn s_listeners[CFG_MAX_LISTENERS];
static size_t s_nlisteners;

static int index_of(uint16_t id)
{
    for (size_t i = 0; i < s_count; i++) {
        if (s_items[i].id == id) {
            return (int)i;
        }
    }
    return -1;
}

void cfg_init(const cfg_item_t *items, size_t count, cfg_store_load_fn load, cfg_store_save_fn save)
{
    s_items = items;
    s_count = count > CFG_MAX_ITEMS ? CFG_MAX_ITEMS : count;
    s_load = load;
    s_save = save;
    s_nlisteners = 0;
    for (size_t i = 0; i < s_count; i++) {
        uint32_t v = s_items[i].def;
        if (s_load) {
            v = s_load(s_items[i].id, s_items[i].def);
        }
        if (v < s_items[i].min) {
            v = s_items[i].min;
        }
        if (v > s_items[i].max) {
            v = s_items[i].max;
        }
        s_value[i] = v;
    }
}

size_t cfg_count(void) { return s_count; }

const cfg_item_t *cfg_item_at(size_t i) { return (i < s_count) ? &s_items[i] : NULL; }

const cfg_item_t *cfg_item_by_id(uint16_t id)
{
    int i = index_of(id);
    return (i >= 0) ? &s_items[i] : NULL;
}

const cfg_item_t *cfg_item_by_name(const char *name)
{
    if (!name) {
        return NULL;
    }
    for (size_t i = 0; i < s_count; i++) {
        if (strcmp(s_items[i].name, name) == 0) {
            return &s_items[i];
        }
    }
    return NULL;
}

bool cfg_get(uint16_t id, uint32_t *out)
{
    int i = index_of(id);
    if (i < 0) {
        return false;
    }
    if (out) {
        *out = s_value[i];
    }
    return true;
}

bool cfg_set(uint16_t id, uint32_t value, cfg_src_t src)
{
    int i = index_of(id);
    if (i < 0) {
        return false;
    }
    if (value < s_items[i].min) {
        value = s_items[i].min;
    }
    if (value > s_items[i].max) {
        value = s_items[i].max;
    }
    if (s_value[i] == value) {
        return true; /* 幂等：不广播，避免通道互相回环 */
    }
    s_value[i] = value;
    if (s_save) {
        s_save(s_items[i].id, value);
    }
    for (size_t k = 0; k < s_nlisteners; k++) {
        if (s_listeners[k]) {
            s_listeners[k](s_items[i].id, value, src);
        }
    }
    return true;
}

bool cfg_get_by_name(const char *name, uint32_t *out)
{
    const cfg_item_t *it = cfg_item_by_name(name);
    return it ? cfg_get(it->id, out) : false;
}

bool cfg_set_by_name(const char *name, uint32_t value, cfg_src_t src)
{
    const cfg_item_t *it = cfg_item_by_name(name);
    return it ? cfg_set(it->id, value, src) : false;
}

bool cfg_subscribe(cfg_listener_fn fn)
{
    if (!fn || s_nlisteners >= CFG_MAX_LISTENERS) {
        return false;
    }
    s_listeners[s_nlisteners++] = fn;
    return true;
}

const char *cfg_src_name(cfg_src_t src)
{
    switch (src) {
    case CFG_SRC_BOOT: return "boot";
    case CFG_SRC_SERIAL: return "serial";
    case CFG_SRC_WEB: return "web";
    case CFG_SRC_ZIGBEE: return "zigbee";
    default: return "app";
    }
}