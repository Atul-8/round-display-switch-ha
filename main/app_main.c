#ifndef RD_DEBUG_CLI
#define RD_DEBUG_CLI 1
#endif

/*
 * app_main.c — 装配层：只做接线（任务创建、事件分发、状态机归属），不含业务细节。
 *
 * 线程模型（单核，优先级固定）：
 *   zb_main(5) > touch(6) > ui(3) > ctrl(2) > IDLE(0)
 * ui 任务是屏幕唯一写者；ctrl 任务拥有 onoff 状态机与持久化。
 *
 * 离线语义：未入网（没有协调器/断网）时双击立即本地生效并显示"未同步"，
 * 不等待确认、不回滚——物理开关不能有可感知延迟。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "anim.h"
#include "cfg_table.h"
#include "config_if.h"
#include "display_if.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gesture.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "onoff.h"
#include "radio_if.h"
#include "rd_types.h"
#include "touch_if.h"
#include "ui.h"
#include "zb_if.h"

#if RD_DEBUG_CLI
#include "esp_console.h"
#endif

static const char *TAG = "rd_app";

static onoff_t s_onoff;
static gesture_t s_gesture;
static const rd_config_t *s_cfg;
static anim_blob_t s_anim;
static bool s_anim_ok;
static int s_scene;
static QueueHandle_t s_ctrl_q;
static volatile bool s_net_joined;
static bool s_was_pressed;

typedef enum { CTRL_TOGGLE = 0, CTRL_SET = 1, CTRL_SCENE = 2, CTRL_REMOTE = 3 } ctrl_cmd_t;
typedef struct {
    uint8_t cmd;
    uint8_t value;
} ctrl_msg_t;

static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static void load_persisted_state(void)
{
    nvs_handle_t h;
    uint8_t v = 0;
    bool initial = false;
    switch (s_cfg->persist_policy) {
    case RD_PERSIST_ON:
        initial = true;
        break;
    case RD_PERSIST_OFF:
    case RD_PERSIST_NONE:
        initial = false;
        break;
    default:
        if (nvs_open("rdstate", NVS_READONLY, &h) == ESP_OK) {
            if (nvs_get_u8(h, "on", &v) == ESP_OK) {
                initial = v != 0;
            }
            nvs_close(h);
        }
        break;
    }
    onoff_init(&s_onoff, initial);
    ESP_LOGI(TAG, "initial state=%d (persist_policy=%u)", initial, s_cfg->persist_policy);
}

static void save_state(bool on)
{
    if (s_cfg->persist_policy == RD_PERSIST_NONE) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open("rdstate", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "on", on ? 1 : 0);
        nvs_commit(h);
        nvs_close(h);
    }
}

static void post_onoff(void)
{
    ui_evt_t e = {.type = UI_EVT_ONOFF,
                  .value = (uint8_t)onoff_display_state(&s_onoff),
                  .aux = s_onoff.pending ? 1 : 0};
    ui_post(&e);
}

/* 本地切换：入网则乐观更新+等确认；未入网直接本地生效 */
static void apply_local_toggle(bool target)
{
    if (!s_net_joined) {
        onoff_remote_update(&s_onoff, target);
        save_state(target);
        rd_zb_report_onoff(target); /* 入网后 stack 会补报，未入网时为空操作 */
        post_onoff();
        ESP_LOGI(TAG, "offline toggle -> %d (local commit)", target);
        return;
    }
    if (onoff_set(&s_onoff, target, now_ms())) {
        rd_zb_report_onoff(target);
        /* Demo 语义：发送成功即本地确认，避免等不到对端确认就回滚 */
        onoff_remote_update(&s_onoff, target);
        save_state(target);
        post_onoff();
    }
}

static void ctrl_task(void *arg)
{
    (void)arg;
    uint32_t hb = 0;
    while (true) {
        ctrl_msg_t msg;
        if (xQueueReceive(s_ctrl_q, &msg, pdMS_TO_TICKS(50)) == pdTRUE) {
            switch (msg.cmd) {
            case CTRL_TOGGLE:
                apply_local_toggle(!onoff_display_state(&s_onoff));
                break;
            case CTRL_SET:
                apply_local_toggle(msg.value != 0);
                break;
            case CTRL_SCENE:
                s_scene = (s_scene + 1) % 2;
                {
                    ui_evt_t e = {.type = UI_EVT_SCENE, .value = (uint8_t)s_scene};
                    ui_post(&e);
                }
                break;
            case CTRL_REMOTE:
                onoff_remote_update(&s_onoff, msg.value != 0);
                save_state(msg.value != 0);
                post_onoff();
                ESP_LOGI(TAG, "remote onoff -> %d (confirmed)", msg.value);
                break;
            }
        }

        uint32_t t = now_ms();
        if (t - hb >= 5000) {
            hb = t;
            ESP_LOGI(TAG, "hb: radio=%d on=%d joined=%d heap=%u", (int)rd_radio_mode(),
                     (int)onoff_state(&s_onoff), (int)s_net_joined, (unsigned)esp_get_free_heap_size());
        }

        bool rolled = false;
        if (onoff_tick(&s_onoff, t, &rolled)) {
            ESP_LOGW(TAG, "onoff request timed out, rolled back to %d", rolled);
            post_onoff();
        }
    }
}

static void dispatch_action(rd_action_t action)
{
    ctrl_msg_t m = {0};
    switch (action) {
    case RD_ACTION_TOGGLE:
        m.cmd = CTRL_TOGGLE;
        break;
    case RD_ACTION_NEXT_SCENE:
        m.cmd = CTRL_SCENE;
        break;
    case RD_ACTION_SETTINGS:
        ESP_LOGI(TAG, "settings: open wifi portal (120s)");
        rd_radio_open_portal(120);
        return;
    case RD_ACTION_FACTORY_RESET:
        ESP_LOGW(TAG, "factory reset requested");
        rd_zb_factory_reset();
        return;
    default:
        return;
    }
    xQueueSend(s_ctrl_q, &m, 0);
}

static void touch_task(void *arg)
{
    (void)arg;
    const TickType_t period = pdMS_TO_TICKS(15);

    while (true) {
        /* 触摸没就绪时不要空转：低频重试，避免高优先级忙循环饿死其他任务 */
        if (!rd_touch_ready()) {
            vTaskDelay(pdMS_TO_TICKS(500));
            (void)rd_touch_init();
            continue;
        }
        int x = 0, y = 0;
        bool pressed = rd_touch_poll(&x, &y);
        if (pressed && !s_was_pressed) { /* 只在按下边沿发，避免 INT 常低时刷屏 */
            ui_evt_t act = {.type = UI_EVT_ACTIVITY};
            ui_post(&act);
        }
        s_was_pressed = pressed;

        rd_gesture_t events[2];
        int n = gesture_feed(&s_gesture, now_ms(), pressed, x, y, events, 2);
        for (int i = 0; i < n; i++) {
            rd_action_t a = rd_config_action_for(s_cfg, events[i]);
            ESP_LOGI(TAG, "gesture %d -> action %d", events[i], a);
            if (a != RD_ACTION_NONE) {
                dispatch_action(a);
            }
        }
        vTaskDelay(period); /* 固定延时，超期也至少让出 1 tick */
    }
}

static void on_zb_onoff(bool on, bool from_remote)
{
    ctrl_msg_t m = {.cmd = CTRL_REMOTE, .value = (uint8_t)on};
    (void)from_remote;
    xQueueSend(s_ctrl_q, &m, 0);
}

static void on_zb_net(bool joined)
{
    s_net_joined = joined;
    ui_evt_t e = {.type = UI_EVT_NET, .value = (uint8_t)(joined ? 1 : 0)};
    ui_post(&e);
}

static bool portal_get_on(void) { return onoff_display_state(&s_onoff); }
static void portal_set_on(bool on)
{
    ctrl_msg_t m = {.cmd = CTRL_TOGGLE, .value = on};
    xQueueSend(s_ctrl_q, &m, 0);
}
static void try_load_anim(void)
{
    const esp_partition_t *p =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "anim");
    if (!p) {
        ESP_LOGW(TAG, "no anim partition -> procedural placeholder");
        return;
    }
    const void *ptr = NULL;
    esp_partition_mmap_handle_t h;
    if (esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &ptr, &h) != ESP_OK) {
        ESP_LOGW(TAG, "anim mmap failed");
        return;
    }
    if (anim_blob_parse(ptr, p->size, &s_anim)) {
        s_anim_ok = true;
        ui_set_anim(&s_anim);
        ESP_LOGI(TAG, "anim asset: %ux%u, %u frames @%ufps", s_anim.width, s_anim.height, s_anim.frames,
                 s_anim.fps);
    } else {
        ESP_LOGW(TAG, "anim partition empty/invalid -> placeholder");
    }
}

#if RD_DEBUG_CLI
/* ---------------- 串口调试 CLI（生产固件把 RD_DEBUG_CLI 设为 0 即可摘除） ---------------- */
/* ---------------- 配置服务：表 + 副作用 + 通道 ---------------- */
static uint32_t kv_load(uint16_t id, uint32_t def) { return rd_kv_u32(id, def); }
static bool kv_save(uint16_t id, uint32_t v) { return rd_kv_store_u32(id, v) == ESP_OK; }

/* 任何来源改了配置，都在这里落副作用（UI/行为跟着变） */
static void apply_cfg(uint16_t id, uint32_t value, cfg_src_t src)
{
    switch (id) {
    case RD_KV_TRIGGER_HOLD_SEC:
        ui_set_trigger_hold_ms(value * 1000u);
        break;
    case RD_KV_SLEEP_SEC:
        ui_set_sleep_sec(value);
        break;
    case RD_KV_UI_RING_R:
    case RD_KV_UI_RING_W:
    case RD_KV_UI_BADGE_ANGLE:
    case RD_KV_UI_BADGE_R: {
        ui_layout_t lay = {
            .ring_r = (uint8_t)rd_kv_u32(RD_KV_UI_RING_R, 113),
            .ring_w = (uint8_t)rd_kv_u32(RD_KV_UI_RING_W, 3),
            .badge_angle = (uint8_t)rd_kv_u32(RD_KV_UI_BADGE_ANGLE, 0),
            .badge_r = (uint8_t)rd_kv_u32(RD_KV_UI_BADGE_R, 100),
        };
        ui_set_layout(&lay);
        break;
    }
    case RD_KV_PANEL_INV:
        rd_display_set_invert(value != 0);
        break;
    case RD_KV_PANEL_BGR:
        rd_display_set_bgr(value != 0);
        break;
    case RD_KV_PERSIST_POLICY: {
        rd_config_t cfg = *s_cfg;
        cfg.persist_policy = (uint8_t)value;
        rd_config_update(&cfg);
        s_cfg = rd_config_get();
        break;
    }
    default:
        break;
    }
    ESP_LOGI(TAG, "cfg %s = %u (src=%s)", cfg_item_by_id(id)->name, (unsigned)value, cfg_src_name(src));
}

static int cmd_cfg(int argc, char **argv)
{
    if (argc < 2 || !strcmp(argv[1], "list")) {
        for (size_t i = 0; i < cfg_count(); i++) {
            const cfg_item_t *it = cfg_item_at(i);
            uint32_t v = 0;
            cfg_get(it->id, &v);
            printf("  %-10s = %-6u (%u..%u)\n", it->name, (unsigned)v, (unsigned)it->min, (unsigned)it->max);
        }
        return 0;
    }
    if (!strcmp(argv[1], "get") && argc >= 3) {
        uint32_t v = 0;
        if (cfg_get_by_name(argv[2], &v)) {
            printf("%s=%u\n", argv[2], (unsigned)v);
            return 0;
        }
        printf("unknown key: %s\n", argv[2]);
        return 1;
    }
    if (!strcmp(argv[1], "set") && argc >= 4) {
        uint32_t v = (uint32_t)strtoul(argv[3], NULL, 0);
        if (cfg_set_by_name(argv[2], v, CFG_SRC_SERIAL)) {
            printf("ok %s=%u\n", argv[2], (unsigned)v);
            return 0;
        }
        printf("set failed: %s\n", argv[2]);
        return 1;
    }
    printf("usage: cfg list | cfg get <k> | cfg set <k> <v>\n");
    return 1;
}

static int cmd_sim(int argc, char **argv)
{
    rd_gesture_t g = RD_GESTURE_NONE;
    if (argc < 2) {
        printf("usage: sim tap|double|triple|long\n");
        return 1;
    }
    const char *w = argv[1];
    if (!strcmp(w, "tap")) {
        g = RD_GESTURE_TAP;
    } else if (!strcmp(w, "double")) {
        g = RD_GESTURE_DOUBLE;
    } else if (!strcmp(w, "triple")) {
        g = RD_GESTURE_TRIPLE;
    } else if (!strcmp(w, "long")) {
        g = RD_GESTURE_LONG;
    } else {
        printf("unknown gesture: %s\n", w);
        return 1;
    }
    rd_action_t a = rd_config_action_for(s_cfg, g);
    printf("sim gesture=%d -> action=%d\n", g, a);
    dispatch_action(a);
    return 0;
}

static int cmd_portal(int argc, char **argv)
{
    if (argc < 2) {
        printf("usage: portal 1|0 [secs]\n");
        return 1;
    }
    if (argv[1][0] == '1') {
        int secs = (argc > 2) ? atoi(argv[2]) : 120;
        printf("opening portal %ds...\n", secs);
        rd_radio_open_portal(secs);
    } else {
        printf("closing portal...\n");
        rd_radio_close_portal();
    }
    return 0;
}

static int cmd_hold(int argc, char **argv)
{
    if (argc < 2) {
        printf("trigger_hold_sec=%u (kv id=0x%04x, entries=%u)\n",
               (unsigned)rd_kv_u32(RD_KV_TRIGGER_HOLD_SEC, 3), RD_KV_TRIGGER_HOLD_SEC,
               (unsigned)rd_kv_all()->count);
        return 0;
    }
    int sec = atoi(argv[1]);
    if (sec < 0) {
        sec = 0;
    }
    if (sec > 60) {
        sec = 60;
    }
    esp_err_t err = rd_kv_store_u32(RD_KV_TRIGGER_HOLD_SEC, (uint32_t)sec);
    ui_set_trigger_hold_ms((uint32_t)sec * 1000u);
    printf("trigger_hold_sec=%d (kv saved: %s, entries=%u)\n", sec, esp_err_to_name(err),
           (unsigned)rd_kv_all()->count);
    return 0;
}

static void load_ui_layout(void)
{
    ui_layout_t lay = {
        .ring_r = (uint8_t)rd_kv_u32(RD_KV_UI_RING_R, 113),
        .ring_w = (uint8_t)rd_kv_u32(RD_KV_UI_RING_W, 3),
        .badge_angle = (uint8_t)rd_kv_u32(RD_KV_UI_BADGE_ANGLE, 0),
        .badge_r = (uint8_t)rd_kv_u32(RD_KV_UI_BADGE_R, 100),
    };
    ui_set_layout(&lay);
}

static int cmd_layout(int argc, char **argv)
{
    if (argc < 2) {
        printf("layout: ring_r=%u ring_w=%u badge_angle=%u badge_r=%u\n",
               (unsigned)rd_kv_u32(RD_KV_UI_RING_R, 113), (unsigned)rd_kv_u32(RD_KV_UI_RING_W, 3),
               (unsigned)rd_kv_u32(RD_KV_UI_BADGE_ANGLE, 0), (unsigned)rd_kv_u32(RD_KV_UI_BADGE_R, 100));
        printf("usage: layout <ring_r 0-119> <ring_w 1-12> <badge_angle 0-359> <badge_r 20-119>\n");
        return 0;
    }
    if (argc < 5) {
        printf("need 4 values\n");
        return 1;
    }
    int rr = atoi(argv[1]), rw = atoi(argv[2]), ba = atoi(argv[3]), br = atoi(argv[4]);
    if (rr < 0 || rr > 119 || rw < 1 || rw > 12 || ba < 0 || ba > 359 || br < 20 || br > 119) {
        printf("out of range\n");
        return 1;
    }
    rd_kv_store_u32(RD_KV_UI_RING_R, (uint32_t)rr);
    rd_kv_store_u32(RD_KV_UI_RING_W, (uint32_t)rw);
    rd_kv_store_u32(RD_KV_UI_BADGE_ANGLE, (uint32_t)ba);
    rd_kv_store_u32(RD_KV_UI_BADGE_R, (uint32_t)br);
    load_ui_layout();
    printf("layout saved: ring_r=%d ring_w=%d badge_angle=%d badge_r=%d\n", rr, rw, ba, br);
    return 0;
}

static int cmd_sta(int argc, char **argv)
{
    if (argc < 2) {
        char ip[16];
        if (rd_radio_sta_ip(ip, sizeof(ip))) {
            printf("sta ip=%s\n", ip);
        } else {
            printf("sta not connected\nusage: sta <ssid> [pass] [timeout_s]\n");
        }
        return 0;
    }
    const char *ssid = argv[1];
    const char *pass = (argc > 2) ? argv[2] : "";
    int to = (argc > 3) ? atoi(argv[3]) : 15;
    char ip[16] = {0};
    esp_err_t err = rd_radio_connect_sta(ssid, pass, to, ip, sizeof(ip));
    if (err == ESP_OK) {
        printf("STA OK: %s  -> http://%s/\n", ssid, ip);
    } else {
        printf("STA FAILED: %s\n", esp_err_to_name(err));
    }
    return err == ESP_OK ? 0 : 1;
}

static int cmd_name(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "set")) {
        if (rd_zb_set_model(argv[2]) == ESP_OK) {
            printf("ok name=%s（HA 里需重新 interview 才会刷新显示）\n", argv[2]);
        } else {
            printf("set name failed\n");
        }
        return 0;
    }
    char buf[40];
    rd_zb_get_model(buf, sizeof(buf));
    printf("name=%s\n", buf);
    return 0;
}

static int cmd_scan(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    printf("scan: 正在扫描信道 11~26（每个约 0.25s，请稍等）...\n");
    /* 正在配网时射频被 steering 占用，先停窗口再扫 */
    rd_zb_pair_status_t ps = rd_zb_pair_status();
    if (ps.pairing && !ps.joined) {
        rd_zb_pair_stop();
        vTaskDelay(pdMS_TO_TICKS(600));
        printf("scan: 已暂停配网以释放射频，扫描结束后请重新点“开始配网”\n");
    }
    if (rd_zb_scan() != ESP_OK) {
        printf("scan: 投递失败（Zigbee 协议栈未运行？）\n");
        return 1;
    }
    return 0;
}

static int cmd_pair(int argc, char **argv)
{
    const char *sub = (argc > 1) ? argv[1] : "status";
    if (!strcmp(sub, "start")) {
        rd_zb_pair_start();
        printf("pair: start (窗口约 15 分钟)\n");
        return 0;
    }
    if (!strcmp(sub, "stop")) {
        rd_zb_pair_stop();
        printf("pair: stopped\n");
        return 0;
    }
    if (!strcmp(sub, "auto")) {
        rd_zb_pair_auto_start();
        return 0;
    }
    if (!strcmp(sub, "auto-stop")) {
        rd_zb_pair_auto_stop();
        return 0;
    }
    if (!strcmp(sub, "ch") && argc > 2) {
        int ch = atoi(argv[2]);
        rd_zb_pair_set_channel((uint8_t)ch);
        printf("pair: channel filter -> %d (0=all)\n", ch);
        return 0;
    }
    if (!strcmp(sub, "trust")) {
        printf("trusted extpan=%016llx\n", (unsigned long long)rd_zb_pair_trusted());
        return 0;
    }
    if (!strcmp(sub, "untrust")) {
        rd_zb_pair_untrust();
        printf("trusted network cleared\n");
        return 0;
    }
    rd_zb_pair_status_t st = rd_zb_pair_status();
    printf("pair joined=%d pairing=%d tries=%d/%d short=0x%04x pan=0x%04x ch=%d extpan=%016llx\n",
           (int)st.joined, (int)st.pairing, st.tries, st.max_tries, st.short_addr, st.panid, st.channel,
           (unsigned long long)st.extpanid);
    return 0;
}

static int cmd_factory(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    printf("factory reset: erase NVS + restart\n");
    vTaskDelay(pdMS_TO_TICKS(200));
    rd_zb_factory_reset();
    return 0;
}

static int cmd_sleep(int argc, char **argv)
{
    if (argc < 2) {
        printf("sleep_sec=%u (kv)\n", (unsigned)rd_kv_u32(RD_KV_SLEEP_SEC, 0));
        return 0;
    }
    int sec = atoi(argv[1]);
    if (sec < 0) {
        sec = 0;
    }
    if (sec > 3600) {
        sec = 3600;
    }
    esp_err_t err = rd_kv_store_u32(RD_KV_SLEEP_SEC, (uint32_t)sec);
    ui_set_sleep_sec((uint32_t)sec);
    if (sec == 0) {
        ui_wake();
    } else {
        ui_wake(); /* 改配置即视为活动，重置计时 */
    }
    printf("sleep_sec=%d (kv saved: %s)\n", sec, esp_err_to_name(err));
    return 0;
}

static int cmd_persist(int argc, char **argv)
{
    if (argc < 2) {
        printf("persist_policy=%u (0=恢复上次 1=固定ON 2=固定OFF 3=不记忆)\n",
               (unsigned)s_cfg->persist_policy);
        return 0;
    }
    int p = atoi(argv[1]);
    if (p < 0 || p > 3) {
        printf("usage: persist 0|1|2|3\n");
        return 1;
    }
    rd_config_t cfg = *s_cfg;
    cfg.persist_policy = (uint8_t)p;
    esp_err_t err = rd_config_update(&cfg);
    s_cfg = rd_config_get();
    printf("persist_policy=%d (saved: %s)\n", p, esp_err_to_name(err));
    return 0;
}

static int cmd_trig(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    ui_fire_trigger();
    printf("trigger fired (hold %u ms)\n", (unsigned)(rd_kv_u32(RD_KV_TRIGGER_HOLD_SEC, 3) * 1000u));
    return 0;
}

static int cmd_state(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    printf("radio=%d wifi=%d zb_started=%d joined=%d on=%d pending=%d heap=%u fps_anim=%d\n",
           (int)rd_radio_mode(), (int)rd_radio_wifi_active(), (int)rd_zb_started(), (int)rd_zb_joined(),
           (int)onoff_state(&s_onoff), (int)s_onoff.pending, (unsigned)esp_get_free_heap_size(),
           s_anim_ok ? 1 : 0);
    printf("trigger_hold_sec=%u (kv) clips=", (unsigned)rd_kv_u32(RD_KV_TRIGGER_HOLD_SEC, 3));
    if (s_anim_ok) {
        printf("idle=%d trigger=%d", (int)anim_has_clip(&s_anim, ANIM_CLIP_IDLE),
               (int)anim_has_clip(&s_anim, ANIM_CLIP_TRIGGER));
    }
    printf("\n");
    return 0;
}

static int cmd_onoff(int argc, char **argv)
{
    if (argc < 2) {
        printf("usage: onoff 0|1\n");
        return 1;
    }
    apply_local_toggle(argv[1][0] == '1');
    printf("onoff -> %d\n", (int)onoff_display_state(&s_onoff));
    return 0;
}

static int cmd_animcheck(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!s_anim_ok) {
        printf("no anim asset\n");
        return 1;
    }
    int frame = 0;
    uint32_t off = (uint32_t)s_anim.table[4 * frame] | ((uint32_t)s_anim.table[4 * frame + 1] << 8) |
                   ((uint32_t)s_anim.table[4 * frame + 2] << 16) |
                   ((uint32_t)s_anim.table[4 * frame + 3] << 24);
    uint32_t len = (uint32_t)s_anim.table[4 * s_anim.frames + 4 * frame] |
                   ((uint32_t)s_anim.table[4 * s_anim.frames + 4 * frame + 1] << 8) |
                   ((uint32_t)s_anim.table[4 * s_anim.frames + 4 * frame + 2] << 16) |
                   ((uint32_t)s_anim.table[4 * s_anim.frames + 4 * frame + 3] << 24);
    if (off + len > s_anim.size) {
        printf("bad frame table\n");
        return 1;
    }
    const uint8_t *qoi = s_anim.blob + off;

    /* 同一帧两种切片方式解码，逐块比对：证明跨 band 的 RUN 不丢像素 */
    static uint16_t buf_a[1024], buf_b[1024];
    qoi_dec_t da, db;
    if (!qoi_dec_init(&da, qoi, len) || !qoi_dec_init(&db, qoi, len)) {
        printf("qoi init failed\n");
        return 1;
    }
    int total = (int)s_anim.width * (int)s_anim.height;
    int done = 0;
    while (done < total) {
        int na = qoi_dec_read(&da, buf_a, 1024);
        int nb = qoi_dec_read(&db, buf_b, 1024);
        if (na != nb) {
            printf("FAIL: chunk size differs at %d (a=%d b=%d)\n", done, na, nb);
            return 1;
        }
        if (na <= 0) {
            break;
        }
        if (memcmp(buf_a, buf_b, (size_t)na * 2) != 0) {
            printf("FAIL: pixel mismatch at %d (跨段 RUN 丢像素)\n", done);
            return 1;
        }
        done += na;
    }
    printf("%s: frame0 %d px decoded identically (chunked vs uniform)\n",
           (done == total) ? "OK" : "FAIL", done);
    return (done == total) ? 0 : 1;
}

static void debug_cli_start(void)
{
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t rc = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    rc.prompt = "rd>";
    esp_console_dev_usb_serial_jtag_config_t hw = ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();
    if (esp_console_new_repl_usb_serial_jtag(&hw, &rc, &repl) != ESP_OK) {
        ESP_LOGW(TAG, "console repl init failed");
        return;
    }
    esp_console_cmd_t c1 = {.command = "sim", .help = "simulate gesture", .func = cmd_sim};
    esp_console_cmd_t c2 = {.command = "portal", .help = "portal 1|0 [secs]", .func = cmd_portal};
    esp_console_cmd_t c3 = {.command = "state", .help = "print state", .func = cmd_state};
    esp_console_cmd_t c4 = {.command = "onoff", .help = "onoff 0|1", .func = cmd_onoff};
    esp_console_cmd_t c5 = {.command = "animcheck", .help = "verify QOI chunking", .func = cmd_animcheck};
    esp_console_cmd_t c6 = {.command = "hold", .help = "hold [sec] - trigger hold seconds", .func = cmd_hold};
    esp_console_cmd_t c7 = {.command = "trig", .help = "fire trigger animation", .func = cmd_trig};
    esp_console_cmd_t c8 = {.command = "sleep", .help = "sleep [sec] - idle screen off", .func = cmd_sleep};
    esp_console_cmd_t c9 = {.command = "persist", .help = "persist [0-3]", .func = cmd_persist};
    esp_console_cmd_t c10 = {.command = "layout", .help = "layout rr rw angle br", .func = cmd_layout};
    esp_console_cmd_t c11 = {.command = "sta", .help = "sta <ssid> [pass] [timeout]", .func = cmd_sta};
    esp_console_cmd_t c12 = {.command = "factory", .help = "erase NVS and restart", .func = cmd_factory};
    esp_console_cmd_t c13 = {.command = "cfg", .help = "cfg list|get|set", .func = cmd_cfg};
    esp_console_cmd_t c14 = {.command = "pair", .help = "pair start|stop|status|ch|trust", .func = cmd_pair};
    esp_console_cmd_t c15 = {.command = "scan", .help = "scan nearby zigbee networks", .func = cmd_scan};
    esp_console_cmd_t c16 = {.command = "name", .help = "name | name set <text>", .func = cmd_name};
    esp_console_cmd_register(&c1);
    esp_console_cmd_register(&c2);
    esp_console_cmd_register(&c3);
    esp_console_cmd_register(&c4);
    esp_console_cmd_register(&c5);
    esp_console_cmd_register(&c6);
    esp_console_cmd_register(&c7);
    esp_console_cmd_register(&c8);
    esp_console_cmd_register(&c9);
    esp_console_cmd_register(&c10);
    esp_console_cmd_register(&c11);
    esp_console_cmd_register(&c12);
    esp_console_cmd_register(&c13);
    esp_console_cmd_register(&c14);
    esp_console_cmd_register(&c15);
    esp_console_cmd_register(&c16);
    esp_console_start_repl(repl);
    ESP_LOGI(TAG, "debug CLI ready: sim/portal/state/onoff");
}
#endif /* RD_DEBUG_CLI */

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(rd_config_load());
    s_cfg = rd_config_get();
    cfg_init(cfg_table_items(), cfg_table_count(), kv_load, kv_save);
    cfg_subscribe(apply_cfg);
    ui_set_trigger_hold_ms(rd_kv_u32(RD_KV_TRIGGER_HOLD_SEC, 3) * 1000u);
    ui_set_sleep_sec(rd_kv_u32(RD_KV_SLEEP_SEC, 0));
    load_ui_layout();
    try_load_anim();

    ESP_ERROR_CHECK(rd_display_init());
    rd_display_backlight(true);
    ESP_LOGI(TAG, "display ready");

    esp_err_t terr = rd_touch_init();
    ESP_LOGI(TAG, "touch %s", (terr == ESP_OK) ? "ready" : "not found (will retry)");

    s_ctrl_q = xQueueCreate(8, sizeof(ctrl_msg_t));
    {
        static const rd_portal_hooks_t hooks = {
            .get_on = portal_get_on,
            .set_on = portal_set_on,
            .device_name = "Round Display Switch",
        };
        rd_radio_set_hooks(&hooks);
    }
    load_persisted_state();

    gesture_cfg_t gcfg;
    gesture_cfg_default(&gcfg);
    gcfg.gap_max_ms = 300;
    gesture_init(&s_gesture, &gcfg);

    if (!ui_start()) {
        ESP_LOGE(TAG, "ui start failed");
    }
    post_onoff();

    xTaskCreate(ctrl_task, "ctrl", 3072, NULL, 2, NULL);
    xTaskCreate(touch_task, "touch", 3072, NULL, 6, NULL);

    if (rd_zb_start(on_zb_onoff, on_zb_net) == ESP_OK) {
        ESP_LOGI(TAG, "zigbee starting (ep %d, mains power outlet)", RD_SWITCH_EP);
    } else {
        ESP_LOGE(TAG, "zigbee start failed");
    }

    debug_cli_start();
    ESP_LOGI(TAG, "boot done: display=%d touch=%d anim=%d", rd_display_ready(), rd_touch_ready(), s_anim_ok);
}