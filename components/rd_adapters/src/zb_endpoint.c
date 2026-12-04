/*
 * zb_endpoint.c ?Zigbee 适配器：端点 10 / Mains Power Outlet(0x0009) / OnOff server? *
 * ?0x0009（ZHA 里进 switch 平台，无需 converter），StartUpOnOff ?ZCL 层负责断电恢复? * 线程安全：所?ZCL 写都?esp_zigbee_lock_acquire()（SDK 明确 API 非线程安全）? */
#include "zb_if.h"

#include <string.h>

#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "rd_types.h"
#include "esp_zigbee.h"
#include "ezbee/zha.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "rd_zb";

static rd_zb_onoff_cb_t s_onoff_cb;
static rd_zb_net_cb_t s_net_cb;
static volatile bool s_started;
static volatile bool s_joined;

/* steering 重试：HA/网关的 permit join 可能晚开，失败了自动重试而不是干等 */
#define STEER_MAX_TRIES 60
#define STEER_RETRY_MS 15000 /* 60 次 ≈ 15 分钟配对窗口 */
static int s_steer_tries;
static volatile bool s_pairing;
static uint64_t s_extpanid;
static uint16_t s_parent;
static uint8_t s_pair_ch;      /* 0 = 全部信道 */
static uint64_t s_trusted;     /* 受信网络 extpan（0 = 未设定） */

static void trust_save(uint64_t v); /* 前置声明：入网回调里要用 */
static void apply_channel_mask_in_task(void *arg);
static esp_timer_handle_t s_steer_timer;

/* BDB 启动入网必须在 Zigbee 任务上下文执行：定时器里只投递，不在定时器任务直接调协议栈 */
static void apply_channel_mask_in_task(void *arg)
{
    (void)arg;
    uint32_t mask = (s_pair_ch >= 11 && s_pair_ch <= 26) ? (1u << s_pair_ch) : 0x07FFF800u;
    ezb_bdb_set_primary_channel_set(mask);
    ESP_LOGW(TAG, "channel filter applied: ch=%u mask=0x%08x", (unsigned)s_pair_ch, (unsigned)mask);
}

static void steer_start_in_zb_task(void *arg)
{
    (void)arg;
    if (s_joined) {
        return;
    }
    apply_channel_mask_in_task(NULL); /* 每次找网前重新应用，避免被 BDB 初始化覆盖 */
    ESP_LOGW(TAG, "steering retry %d/%d (in zb task, ch=%u)", s_steer_tries, STEER_MAX_TRIES,
             (unsigned)s_pair_ch);
    ezb_bdb_start_top_level_commissioning(EZB_BDB_MODE_NETWORK_STEERING);
}

static void steer_retry_cb(void *arg)
{
    (void)arg;
    if (s_joined || s_steer_tries >= STEER_MAX_TRIES) {
        return;
    }
    s_steer_tries++;
    if (esp_zigbee_task_queue_post(steer_start_in_zb_task, NULL) != ESP_OK) {
        ESP_LOGW(TAG, "steering retry %d/%d queue post failed", s_steer_tries, STEER_MAX_TRIES);
    }
}

static void steer_schedule_retry(void)
{
    if (!s_steer_timer) {
        esp_timer_create_args_t a = {.callback = steer_retry_cb, .name = "steer_retry"};
        if (esp_timer_create(&a, &s_steer_timer) != ESP_OK) {
            return;
        }
    }
    esp_timer_stop(s_steer_timer);
    esp_timer_start_once(s_steer_timer, (uint64_t)STEER_RETRY_MS * 1000ULL);
}

#define MANUFACTURER_NAME "\x09" "Seeed"
#define MODEL_NAME_MAX 32
#define MODEL_PREFIX "dafeiyu-c5-sw-"
#define DATE_CODE "\x08" "20251204"
#define SW_BUILD_ID "\x0A" "1.0.0-c5x"   /* 10 字节 */
static char s_model[MODEL_NAME_MAX + 1];
static char s_model_zcl[MODEL_NAME_MAX + 2]; /* ZCL 字符串：1 字节长度 + 内容 */
static const uint8_t k_zcl_version = 3;
static const uint8_t k_app_version = 1;
static const uint8_t k_stack_version = 2;
static const uint8_t k_hw_version = 1;
static const uint8_t k_power_source = 0x01; /* mains */


/* 显式报告：不依赖绑定/上报配置，直接发给协调器（Demo 用，保证网关能收到） */
static void report_to_coordinator(bool on)
{
    ezb_zcl_report_attr_cmd_t cmd = {0};
    cmd.cmd_ctrl.dst_addr.addr_mode = EZB_ADDR_MODE_SHORT;
    cmd.cmd_ctrl.dst_addr.u.short_addr = 0x0000; /* 协调器 */
    cmd.cmd_ctrl.dst_ep = 1;
    cmd.cmd_ctrl.src_ep = RD_SWITCH_EP;
    cmd.cmd_ctrl.cluster_id = EZB_ZCL_CLUSTER_ID_ON_OFF;
    cmd.cmd_ctrl.fc.direction = 1; /* 发往 client 侧 */
    cmd.cmd_ctrl.fc.dis_default_rsp = 1;
    cmd.payload.attr_id = EZB_ZCL_ATTR_ON_OFF_ON_OFF_ID;
    esp_zigbee_lock_acquire(portMAX_DELAY);
    ezb_err_t err = ezb_zcl_report_attr_cmd_req(&cmd);
    esp_zigbee_lock_release();
    ESP_LOGI(TAG, "report -> coordinator: on=%d (err=%d %s)", on, (int)err, err == 0 ? "ok" : "FAIL");
}

static void report_local(bool on)
{
    esp_zigbee_lock_acquire(portMAX_DELAY);
    uint8_t v = on ? 1 : 0;
    ezb_zcl_status_t st = ezb_zcl_set_attr_value(RD_SWITCH_EP, EZB_ZCL_CLUSTER_ID_ON_OFF,
                                                 EZB_ZCL_CLUSTER_SERVER, EZB_ZCL_ATTR_ON_OFF_ON_OFF_ID,
                                                 EZB_ZCL_STD_MANUF_CODE, &v, false);
    esp_zigbee_lock_release();
    ESP_LOGI(TAG, "set_attr(on=%d) -> status=0x%02x", on, (unsigned)st);
    report_to_coordinator(on);
}

void rd_zb_report_onoff(bool on)
{
    if (!s_started) {
        return;
    }
    report_local(on);
}

void rd_zb_factory_reset(void)
{
    ESP_LOGW(TAG, "factory reset: erase NVS + restart");
    nvs_flash_erase();
    esp_restart();
}

static bool app_signal_handler(const ezb_app_signal_t *app_signal)
{
    ezb_app_signal_type_t type = ezb_app_signal_get_type(app_signal);
    switch (type) {
    case EZB_ZDO_SIGNAL_SKIP_STARTUP:
        ESP_LOGI(TAG, "stack skip startup -> initialization");
        ezb_bdb_start_top_level_commissioning(EZB_BDB_MODE_INITIALIZATION);
        break;
    case EZB_BDB_SIGNAL_DEVICE_FIRST_START:
    case EZB_BDB_SIGNAL_DEVICE_REBOOT: {
        ezb_bdb_comm_status_t st = *((ezb_bdb_comm_status_t *)ezb_app_signal_get_params(app_signal));
        if (st == EZB_BDB_STATUS_SUCCESS) {
            if (ezb_bdb_is_factory_new()) {
                ESP_LOGI(TAG, "factory new -> searching for network (steering)");
            s_pairing = true;
            apply_channel_mask_in_task(NULL); /* 开机自动找网也要遵守信道锁定 */
                ezb_bdb_start_top_level_commissioning(EZB_BDB_MODE_NETWORK_STEERING);
            } else {
                s_joined = true;
                ESP_LOGI(TAG, "rejoined network (short 0x%04hx, pan 0x%04hx, ch %d)", ezb_nwk_get_short_address(),
                         ezb_nwk_get_panid(), ezb_nwk_get_current_channel());
                {
                    ezb_extpanid_t ext = {0};
                    ezb_nwk_get_extended_panid(&ext);
                    s_extpanid = ext.u64;
                    s_joined = true;
                    if (s_trusted == 0) {
                        trust_save(s_extpanid);
                    }
                }
                if (s_net_cb) {
                    s_net_cb(true);
                }
            }
        } else {
            ESP_LOGW(TAG, "device start status 0x%02x, retry", st);
        }
    } break;
    case EZB_BDB_SIGNAL_STEERING: {
        ezb_bdb_comm_status_t st = *((ezb_bdb_comm_status_t *)ezb_app_signal_get_params(app_signal));
        if (st == EZB_BDB_STATUS_SUCCESS) {
            s_joined = true;
            s_pairing = false;
            {
                ezb_extpanid_t ext = {0};
                ezb_nwk_get_extended_panid(&ext);
                s_extpanid = ext.u64;
                if (s_trusted == 0) {
                    /* 第一次入网：把你手动批准的网络记下来 */
                    trust_save(s_extpanid);
                    ESP_LOGI(TAG, "trust this network extpan=%016llx", (unsigned long long)s_extpanid);
                } else if (s_extpanid != s_trusted) {
                    ESP_LOGW(TAG, "WRONG NETWORK extpan=%016llx (trusted %016llx) -> leave & retry",
                             (unsigned long long)s_extpanid, (unsigned long long)s_trusted);
                    s_joined = false;
                    s_pairing = true;
                    ezb_bdb_reset_via_local_action();
                    break;
                }
            }
            if (s_steer_timer) {
                esp_timer_stop(s_steer_timer);
            }
            {
                ezb_extpanid_t ext = {0};
                ezb_nwk_get_extended_panid(&ext);
                uint64_t ep = ext.u64;
                ESP_LOGI(TAG, "joined network (short 0x%04hx, pan 0x%04hx, extpan %016llx, ch %d)",
                         ezb_nwk_get_short_address(), ezb_nwk_get_panid(), (unsigned long long)ep,
                         ezb_nwk_get_current_channel());
            }
            report_to_coordinator(false); /* 让网关立刻知道设备存在 */
            if (s_net_cb) {
                s_net_cb(true);
            }
        } else {
            ESP_LOGW(TAG, "steering failed 0x%02x (permit join open?)", st);
            steer_schedule_retry();
        }
    } break;
    case EZB_ZDO_SIGNAL_DEVICE_ANNCE: {
        const ezb_zdo_signal_device_annce_params_t *p = ezb_app_signal_get_params(app_signal);
        ESP_LOGI(TAG, "device announce short 0x%04hx", p->short_addr);
    } break;
    default:
        ESP_LOGD(TAG, "signal %s", ezb_app_signal_to_string(type));
        break;
    }
    return true;
}

static void zcl_action_handler(ezb_zcl_core_action_callback_id_t cb, void *msg)
{
    if (cb == EZB_ZCL_CORE_SET_ATTR_VALUE_CB_ID) {
        ezb_zcl_set_attr_value_message_t *m = (ezb_zcl_set_attr_value_message_t *)msg;
        if (m->info.cluster_id == EZB_ZCL_CLUSTER_ID_ON_OFF) {
            bool on = *(uint8_t *)m->in.attribute.data.value;
            ESP_LOGI(TAG, "remote set onoff -> %d", on);
            if (s_onoff_cb) {
                s_onoff_cb(on, true);
            }
        }
    } else if (cb == EZB_ZCL_CORE_DEFAULT_RSP_CB_ID) {
        ezb_zcl_cmd_default_rsp_message_t *rsp = (ezb_zcl_cmd_default_rsp_message_t *)msg;
        ESP_LOGD(TAG, "default response 0x%02x", rsp->in.status_code);
    }
}

static esp_err_t create_switch_device(void)
{
    ezb_af_device_desc_t dev_desc = ezb_af_create_device_desc();
    ezb_zha_mains_power_outlet_config_t cfg = EZB_ZHA_MAINS_POWER_OUTLET_CONFIG();
    ezb_af_ep_desc_t ep = ezb_zha_create_mains_power_outlet(RD_SWITCH_EP, &cfg);
    if (!ep) {
        return ESP_FAIL;
    }
    ezb_zcl_cluster_desc_t basic = ezb_af_endpoint_get_cluster_desc(ep, EZB_ZCL_CLUSTER_ID_BASIC,
                                                                    EZB_ZCL_CLUSTER_SERVER);
    if (basic) {
        ezb_zcl_basic_cluster_desc_add_attr(basic, EZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID,
                                           (void *)MANUFACTURER_NAME);
        ezb_zcl_basic_cluster_desc_add_attr(basic, EZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID,
                                           (void *)s_model_zcl);
        ezb_zcl_basic_cluster_desc_add_attr(basic, EZB_ZCL_ATTR_BASIC_ZCL_VERSION_ID, &k_zcl_version);
        ezb_zcl_basic_cluster_desc_add_attr(basic, EZB_ZCL_ATTR_BASIC_APPLICATION_VERSION_ID, &k_app_version);
        ezb_zcl_basic_cluster_desc_add_attr(basic, EZB_ZCL_ATTR_BASIC_STACK_VERSION_ID, &k_stack_version);
        ezb_zcl_basic_cluster_desc_add_attr(basic, EZB_ZCL_ATTR_BASIC_HW_VERSION_ID, &k_hw_version);
        ezb_zcl_basic_cluster_desc_add_attr(basic, EZB_ZCL_ATTR_BASIC_DATE_CODE_ID, (void *)DATE_CODE);
        ezb_zcl_basic_cluster_desc_add_attr(basic, EZB_ZCL_ATTR_BASIC_POWER_SOURCE_ID, &k_power_source);
        ezb_zcl_basic_cluster_desc_add_attr(basic, EZB_ZCL_ATTR_BASIC_SW_BUILD_ID_ID, (void *)SW_BUILD_ID);
    }
    ESP_ERROR_CHECK(ezb_af_device_add_endpoint_desc(dev_desc, ep));
    ESP_ERROR_CHECK(ezb_af_device_desc_register(dev_desc));
    ezb_zcl_core_action_handler_register(zcl_action_handler);
    return ESP_OK;
}

/* ---------- 设备名（ModelIdentifier） ---------- */
static void model_refresh_zcl(void)
{
    size_t n = strlen(s_model);
    if (n > MODEL_NAME_MAX) {
        n = MODEL_NAME_MAX;
    }
    s_model_zcl[0] = (char)n;
    memcpy(&s_model_zcl[1], s_model, n);
}

static void model_default(void)
{
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_IEEE802154);
    snprintf(s_model, sizeof(s_model), "%s%02x%02x", MODEL_PREFIX, mac[4], mac[5]);
}

static void model_load(void)
{
    nvs_handle_t h;
    size_t len = sizeof(s_model);
    if (nvs_open("rd_name", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_str(h, "model", s_model, &len) != ESP_OK || s_model[0] == 0) {
            model_default();
        }
        nvs_close(h);
    } else {
        model_default();
    }
    model_refresh_zcl();
}

static void model_save(const char *name)
{
    nvs_handle_t h;
    if (nvs_open("rd_name", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "model", name);
        nvs_commit(h);
        nvs_close(h);
    }
}

void rd_zb_get_model(char *out, size_t n)
{
    if (!out || n == 0) {
        return;
    }
    snprintf(out, n, "%s", s_model[0] ? s_model : MODEL_PREFIX "unknown");
}

esp_err_t rd_zb_set_model(const char *name)
{
    if (!name || !name[0]) {
        return ESP_ERR_INVALID_ARG;
    }
    snprintf(s_model, sizeof(s_model), "%s", name);
    model_refresh_zcl();
    model_save(s_model);
    /* 运行时同步到 ZCL 属性（HA 需重新 interview 才刷新显示） */
    if (s_started) {
        esp_zigbee_lock_acquire(portMAX_DELAY);
        ezb_zcl_set_attr_value(RD_SWITCH_EP, EZB_ZCL_CLUSTER_ID_BASIC, EZB_ZCL_CLUSTER_SERVER,
                               EZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID, EZB_ZCL_STD_MANUF_CODE,
                               s_model_zcl, false);
        esp_zigbee_lock_release();
    }
    ESP_LOGI(TAG, "model name set: %s", s_model);
    return ESP_OK;
}

static void trust_load(void)
{
    nvs_handle_t h;
    if (nvs_open("rd_pair", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u64(h, "extpan", &s_trusted);
        uint8_t ch = 0;
        if (nvs_get_u8(h, "ch", &ch) == ESP_OK) {
            s_pair_ch = ch;
        }
        nvs_close(h);
    }
}

static void trust_save(uint64_t v)
{
    nvs_handle_t h;
    if (nvs_open("rd_pair", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u64(h, "extpan", v);
        nvs_commit(h);
        nvs_close(h);
    }
    s_trusted = v;
}

static void zb_main_task(void *arg)
{
    (void)arg;
    esp_zigbee_config_t config = {
        .device_config =
            {
                /* 作为终端设备（End Device）接入 HA：市电供电，保持接收常开不做休眠 */
                .device_type = EZB_NWK_DEVICE_TYPE_END_DEVICE,
                .install_code_policy = false,
                .zed_config = {.ed_timeout = EZB_NWK_ED_TIMEOUT_64MIN, .keep_alive = 3000},
            },
        .platform_config =
            {
                .storage_partition_name = "nvs",
                .radio_config = {.radio_mode = ESP_ZIGBEE_RADIO_MODE_NATIVE},
            },
    };

    ESP_ERROR_CHECK(esp_zigbee_init(&config));
    ezb_aps_secur_enable_distributed_security(false);
    ezb_app_signal_add_handler(app_signal_handler);
    model_load();
    ESP_ERROR_CHECK(create_switch_device());
    trust_load();
    if (s_pair_ch) {
        rd_zb_pair_set_channel(s_pair_ch);
    }
    ESP_ERROR_CHECK(esp_zigbee_start(false));
    s_started = true;
    ESP_LOGI(TAG, "stack started, endpoint %d (mains power outlet)", RD_SWITCH_EP);
    esp_zigbee_launch_mainloop();
    esp_zigbee_deinit();
    s_started = false; /* 让 rd_zb_stop() 的轮询收敛 */
    vTaskDelete(NULL);
}

esp_err_t rd_zb_start(rd_zb_onoff_cb_t onoff_cb, rd_zb_net_cb_t net_cb)
{
    /* 门户切换后重启协议栈时传 NULL，不能把已注册的回调清空 */
    if (onoff_cb) {
        s_onoff_cb = onoff_cb;
    }
    if (net_cb) {
        s_net_cb = net_cb;
    }
    if (xTaskCreate(zb_main_task, "zb_main", 6144, NULL, 5, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

bool rd_zb_started(void) { return s_started; }
bool rd_zb_joined(void) { return s_joined; }

esp_err_t rd_zb_stop(void)
{
    if (!s_started) {
        return ESP_OK;
    }
    /* stop 会让 mainloop 退出，任务随后自行 deinit + 删除；这里只等它落定 */
    esp_zigbee_lock_acquire(portMAX_DELAY);
    esp_zigbee_stop();
    esp_zigbee_lock_release();
    for (int i = 0; i < 40 && s_started; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    s_joined = false;
    if (s_net_cb) {
        s_net_cb(false);
    }
    ESP_LOGI(TAG, "stack stopped (started=%d)", (int)s_started);
    return s_started ? ESP_ERR_TIMEOUT : ESP_OK;
}
/* ---------------- 配网模式（上位机一键开关） ---------------- */
rd_zb_pair_status_t rd_zb_pair_status(void)
{
    rd_zb_pair_status_t st = {
        .joined = s_joined,
        .pairing = s_pairing,
        .tries = s_steer_tries,
        .max_tries = STEER_MAX_TRIES,
        .short_addr = s_joined ? ezb_nwk_get_short_address() : 0,
        .panid = s_joined ? ezb_nwk_get_panid() : 0,
        .channel = s_joined ? ezb_nwk_get_current_channel() : 0,
        .extpanid = s_extpanid,
        .parent = s_parent,
    };
    return st;
}

esp_err_t rd_zb_pair_start(void)
{
    if (s_joined) {
        ESP_LOGW(TAG, "pair start: 已入网，先退网（清存储并重启）");
        rd_zb_factory_reset();
        return ESP_OK;
    }
    s_steer_tries = 0;
    s_pairing = true;
    if (esp_zigbee_task_queue_post(steer_start_in_zb_task, NULL) != ESP_OK) {
        return ESP_FAIL;
    }
    return ESP_OK;
}

void rd_zb_pair_stop(void)
{
    s_pairing = false;
    s_steer_tries = STEER_MAX_TRIES; /* 关窗口：不再重试 */
    if (s_steer_timer) {
        esp_timer_stop(s_steer_timer);
    }
    ESP_LOGW(TAG, "pair stop: 配网窗口关闭");
}
void rd_zb_pair_set_channel(uint8_t ch)
{
    s_pair_ch = ch;
    nvs_handle_t h;
    if (nvs_open("rd_pair", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "ch", ch);
        nvs_commit(h);
        nvs_close(h);
    }
    uint32_t mask;
    if (ch >= 11 && ch <= 26) {
        mask = 1u << ch;
    } else {
        mask = 0x07FFF800u; /* 11~26 全部 */
    }
    (void)mask;
    esp_zigbee_task_queue_post(apply_channel_mask_in_task, NULL);
    ESP_LOGW(TAG, "pair channel filter set: %s", ch ? "single channel" : "all 11~26");
}

uint64_t rd_zb_pair_trusted(void) { return s_trusted; }

void rd_zb_pair_untrust(void)
{
    trust_save(0);
    ESP_LOGW(TAG, "trusted network cleared");
}
/* ---------------- 主动扫描：列出周围所有网络（用于确认哪个是目标网关） ---------------- */
static void scan_cb(ezb_nwk_active_scan_result_t *r, void *user_ctx)
{
    (void)user_ctx;
    if (!r) {
        printf("scan done\n");
        return;
    }
    printf("scan ch=%u pan=0x%04x extpan=%016llx rssi=%d permit=%d ed=%d router=%d lqi=%u "
           "src=0x%04x stack=%u proto=%u\n",
           (unsigned)r->channel_number, (unsigned)r->panid, (unsigned long long)r->extpanid.u64,
           (int)r->rssi, (int)r->permit_join, (int)r->enddev_capacity, (int)r->router_capacity,
           (unsigned)r->lqa, (unsigned)r->shortaddr, (unsigned)r->stack_profile,
           (unsigned)r->protocol_version);
}

static void scan_start_in_zb_task(void *arg)
{
    (void)arg;
    ezb_nwk_scan_req_t req = {
        .scan_type = EZB_NWK_SCAN_TYPE_ACTIVE,
        .scan_duration = 4,                      /* 每信道约 0.25s */
        .scan_channels = 0x07FFF800u,            /* 11~26 */
        .active_scan_cb = scan_cb,
        .user_ctx = NULL,
    };
    ezb_err_t e = ezb_nwk_scan(&req);
    if (e != 0) {
        printf("scan start failed: %d\n", (int)e);
    }
}

/* 扫描入口：任意任务可调用，内部投递到协议栈任务 */
esp_err_t rd_zb_scan(void)
{
    return esp_zigbee_task_queue_post(scan_start_in_zb_task, NULL) == ESP_OK ? ESP_OK : ESP_FAIL;
}
/* ---------------- 自动配网：周期扫描，发现 permit join 立刻入网 ---------------- */
static volatile bool s_auto_pair;
static bool s_auto_found;
static esp_timer_handle_t s_auto_timer;

static void auto_after_scan(void *arg);

static void auto_scan_cb(ezb_nwk_active_scan_result_t *r, void *user_ctx)
{
    (void)user_ctx;
    if (!r) {
        esp_zigbee_task_queue_post(auto_after_scan, NULL); /* 扫描结束 → 判断是否入网 */
        return;
    }
    bool ch_ok = (s_pair_ch == 0) || (r->channel_number == s_pair_ch);
    printf("auto-pair: beacon pan=0x%04x ch=%u permit=%d ed=%d rssi=%d\n", (unsigned)r->panid,
           (unsigned)r->channel_number, (int)r->permit_join, (int)r->enddev_capacity, (int)r->rssi);
    if (r->permit_join && ch_ok && r->enddev_capacity) {
        s_auto_found = true;
        printf("auto-pair: found open network pan=0x%04x ch=%u rssi=%d\n", (unsigned)r->panid,
               (unsigned)r->channel_number, (int)r->rssi);
    }
}

static void auto_scan_start(void *arg)
{
    (void)arg;
    static int round;
    s_auto_found = false;
    printf("auto-pair: scan round %d\n", ++round);
    ezb_nwk_scan_req_t req = {
        .scan_type = EZB_NWK_SCAN_TYPE_ACTIVE,
        .scan_duration = 2,
        .scan_channels = (s_pair_ch >= 11 && s_pair_ch <= 26) ? (1u << s_pair_ch) : 0x07FFF800u,
        .active_scan_cb = auto_scan_cb,
        .user_ctx = NULL,
    };
    ezb_nwk_scan(&req);
}

static void auto_tick(void *arg)
{
    (void)arg;
    if (!s_auto_pair || s_joined) {
        return;
    }
    esp_zigbee_task_queue_post(auto_scan_start, NULL);
}

/* 扫描结束后由 scan 完成回调触发一次判断：这里用简单轮询代替 */
static void auto_after_scan(void *arg)
{
    (void)arg;
    if (!s_auto_pair || s_joined) {
        return;
    }
    if (s_auto_found) {
        printf("auto-pair: joining (permit join detected)\n");
        steer_start_in_zb_task(NULL);
    }
}

void rd_zb_pair_auto_start(void)
{
    s_auto_pair = true;
    s_steer_tries = 0;
    s_pairing = true;
    if (!s_auto_timer) {
        esp_timer_create_args_t a = {.callback = auto_tick, .name = "auto_pair"};
        esp_timer_create(&a, &s_auto_timer);
    }
    esp_timer_start_periodic(s_auto_timer, 4000000ULL); /* 每 4 秒扫一次 */
    esp_zigbee_task_queue_post(auto_scan_start, NULL);
    printf("auto-pair: started (每 4 秒扫描一次，发现配网即入网)\n");
}

void rd_zb_pair_auto_stop(void)
{
    s_auto_pair = false;
    if (s_auto_timer) {
        esp_timer_stop(s_auto_timer);
    }
    printf("auto-pair: stopped\n");
}