/*
 * cfg_table.c — 配置项注册表（应用层持有）
 *
 * 每新增一个可配置项，只需在这里加一行 + 在 apply_cfg() 里加一个副作用分支。
 * 三条通道（串口 / WebSocket / Zigbee）都通过 cfg_service 读写这张表。
 */
#include "cfg_table.h"

#include <stddef.h>

#include "rd_kv.h"

static const cfg_item_t k_items[] = {
    {RD_KV_TRIGGER_HOLD_SEC, "hold", 0, 60, 3, 1},
    {RD_KV_SLEEP_SEC, "sleep", 0, 3600, 0, 1},
    {RD_KV_DIM_SEC, "dim", 0, 3600, 30, 1},
    {RD_KV_ANIM_FPS, "afps", 1, 60, 20, 0},
    {RD_KV_UI_RING_R, "ring_r", 20, 119, 113, 2},
    {RD_KV_UI_RING_W, "ring_w", 1, 12, 3, 2},
    {RD_KV_UI_BADGE_ANGLE, "badge_a", 0, 359, 0, 0},
    {RD_KV_UI_BADGE_R, "badge_r", 20, 119, 100, 2},
    {RD_KV_PERSIST_POLICY, "persist", 0, 3, 0, 0},
    {RD_KV_OUTPUT_MODE, "output", 0, 2, 0, 0},
    {RD_KV_PANEL_INV, "panel_inv", 0, 1, 1, 0},
    {RD_KV_PANEL_BGR, "panel_bgr", 0, 1, 1, 0},
};

const cfg_item_t *cfg_table_items(void) { return k_items; }
size_t cfg_table_count(void) { return sizeof(k_items) / sizeof(k_items[0]); }