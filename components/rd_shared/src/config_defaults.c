#include "rd_types.h"

#include <string.h>

void rd_config_defaults(rd_config_t *cfg)
{
    if (!cfg) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->magic = RD_CFG_MAGIC;
    cfg->version = RD_CFG_VERSION;
    cfg->output_mode = RD_OUTPUT_LOGIC;
    cfg->persist_policy = RD_PERSIST_RESTORE;
    cfg->power_profile = RD_POWER_MAINS;
    cfg->anim_fps = 15;
    cfg->bl_dim_sec = 30;
    cfg->bl_sleep_sec = 0; /* 调试期不息屏 */
    cfg->relay_gpio = 255; /* 未分配 */
    cfg->relay_active_high = 1;

    cfg->gesture_count = 4;
    cfg->bind[0].gesture = RD_GESTURE_DOUBLE;
    cfg->bind[0].action = RD_ACTION_TOGGLE;
    cfg->bind[1].gesture = RD_GESTURE_TAP;
    cfg->bind[1].action = RD_ACTION_NEXT_SCENE;
    cfg->bind[2].gesture = RD_GESTURE_TRIPLE;
    cfg->bind[2].action = RD_ACTION_SETTINGS;
    cfg->bind[3].gesture = RD_GESTURE_LONG;
    cfg->bind[3].action = RD_ACTION_SETTINGS;
}

bool rd_config_valid(const rd_config_t *cfg)
{
    if (!cfg || cfg->magic != RD_CFG_MAGIC || cfg->version != RD_CFG_VERSION) {
        return false;
    }
    if (cfg->gesture_count > RD_GESTURE_BIND_MAX) {
        return false;
    }
    if (cfg->output_mode > RD_OUTPUT_BOTH || cfg->persist_policy > RD_PERSIST_NONE ||
        cfg->power_profile > RD_POWER_BATTERY) {
        return false;
    }
    if (cfg->anim_fps == 0 || cfg->anim_fps > 60) {
        return false;
    }
    return true;
}

rd_action_t rd_config_action_for(const rd_config_t *cfg, rd_gesture_t g)
{
    if (!cfg || g == RD_GESTURE_NONE) {
        return RD_ACTION_NONE;
    }
    for (int i = 0; i < cfg->gesture_count && i < RD_GESTURE_BIND_MAX; i++) {
        if (cfg->bind[i].gesture == (uint8_t)g) {
            uint8_t a = cfg->bind[i].action;
            if (a <= RD_ACTION_FACTORY_RESET) {
                return (rd_action_t)a;
            }
        }
    }
    return RD_ACTION_NONE;
}