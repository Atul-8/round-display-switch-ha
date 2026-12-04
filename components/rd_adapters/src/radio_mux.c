/*
 * radio_mux.c — 无线电时分切换（s7）：Zigbee ⇄ Wi-Fi（AP 门户 / STA 连外部热点）
 *
 * C5 单射频：并发只在「Zigbee = End Device」时稳定（官方 coex 表 STA+ED=Y，STA+Router=C1），
 * 所以本文件走独占切换：进 Wi-Fi 前先 rd_zb_stop()，退出时重新 rd_zb_start()。
 *
 * 三种模式：
 *   RD_RADIO_ZIGBEE     常态，协议栈在跑
 *   RD_RADIO_WIFI_PORTAL 配网门户：本机开 AP，手机/电脑连上来改设置
 *   （STA 连接复用 PORTAL 状态，用 rd_radio_sta_ip() 取 IP）
 */
#include "radio_if.h"

#include <string.h>

#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "zb_if.h"

#include "captive_dns.h"
#include "cfg_web.h"
#include "esp_http_server.h"
#include "mdns_min.h"

static const char *TAG = "rd_radio";

static rd_radio_mode_t s_mode = RD_RADIO_ZIGBEE;
static rd_portal_hooks_t s_hooks;
static volatile bool s_wifi_up;
static esp_netif_t *s_ap_netif;
static esp_netif_t *s_sta_netif;
static char s_sta_ip[16];
static httpd_handle_t s_httpd;
static esp_timer_handle_t s_timeout_timer;
static bool s_stack_ready;

static esp_err_t ensure_wifi_stack(void);
static void start_mdns(void) { mdns_min_start(); }
static void stop_mdns(void) { mdns_min_stop(); }

static esp_err_t start_httpd(void);
static void stop_httpd(void);
static esp_err_t portal_start(void);
static void portal_stop(void);
static void portal_exit_task(void *arg);

rd_radio_mode_t rd_radio_mode(void) { return s_mode; }
bool rd_radio_wifi_active(void) { return s_wifi_up; }

void rd_radio_set_hooks(const rd_portal_hooks_t *hooks)
{
    if (hooks) {
        s_hooks = *hooks;
    }
}

bool rd_radio_sta_ip(char *buf, int len)
{
    if (!buf || len <= 0 || s_sta_ip[0] == 0) {
        return false;
    }
    strncpy(buf, s_sta_ip, (size_t)len - 1);
    buf[len - 1] = 0;
    return true;
}

/* ---------------- 一次性初始化（netif / 事件循环 / wifi） ---------------- */
static esp_err_t ensure_wifi_stack(void)
{
    if (s_stack_ready) {
        return ESP_OK;
    }
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_netif_init: %s", esp_err_to_name(err));
        return err;
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "event loop: %s", esp_err_to_name(err));
        return err;
    }
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_init: %s", esp_err_to_name(err));
        return err;
    }
    s_stack_ready = true;
    ESP_LOGI(TAG, "wifi stack ready");
    return ESP_OK;
}

/* ---------------- HTTP ---------------- */
static esp_err_t idx_handler(httpd_req_t *req)
{
    bool on = s_hooks.get_on ? s_hooks.get_on() : false;
    char page[1024];
    int n = snprintf(page, sizeof(page),
                     "<!doctype html><meta name=viewport content='width=device-width'>"
                     "<style>body{background:#0b0d12;color:#eaeaea;font:16px system-ui;text-align:center;"
                     "padding:2em}a{display:inline-block;margin:1em;padding:1em 2em;border-radius:12px;"
                     "background:#2a6df4;color:#fff;text-decoration:none}</style>"
                     "<h1>%s</h1><h2>state: %s</h2>"
                     "<a href='/toggle'>Toggle</a><a href='/exit'>Exit</a>"
                     "<p>Zigbee resumes after exit.</p>",
                     s_hooks.device_name ? s_hooks.device_name : "Round Display Switch",
                     on ? "ON" : "OFF");
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, page, n);
}

static esp_err_t toggle_handler(httpd_req_t *req)
{
    if (s_hooks.get_on && s_hooks.set_on) {
        s_hooks.set_on(!s_hooks.get_on());
        /* 状态由应用层异步应用（ctrl 任务 50ms 周期），稍等再渲染，避免页面显示旧值 */
        vTaskDelay(pdMS_TO_TICKS(120));
    }
    return idx_handler(req);
}

static void portal_exit_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(300));
    rd_radio_close_portal();
    vTaskDelete(NULL);
}

/* 各家系统的连通性探针：直接 302 到首页，触发"登录网络"弹窗 */
static esp_err_t probe_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t exit_handler(httpd_req_t *req)
{
    httpd_resp_sendstr(req, "exiting...");
    if (s_timeout_timer) {
        esp_timer_stop(s_timeout_timer);
    }
    xTaskCreate(portal_exit_task, "portal_exit", 3072, NULL, 3, NULL);
    return ESP_OK;
}
static esp_err_t start_httpd(void)
{
    if (s_httpd) {
        return ESP_OK;
    }
    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    hc.lru_purge_enable = true;
    hc.max_uri_handlers = 20; /* 默认 8，我们注册了首页/开关/退出 + 9 个探针 + 通配 */
    hc.uri_match_fn = httpd_uri_match_wildcard; /* 开启通配匹配：未知路径一律走探针重定向 */
    if (httpd_start(&s_httpd, &hc) != ESP_OK) {
        s_httpd = NULL;
        return ESP_FAIL;
    }
    httpd_uri_t u_idx = {.uri = "/", .method = HTTP_GET, .handler = idx_handler};
    httpd_uri_t u_tog = {.uri = "/toggle", .method = HTTP_GET, .handler = toggle_handler};
    httpd_uri_t u_exit = {.uri = "/exit", .method = HTTP_GET, .handler = exit_handler};
    httpd_register_uri_handler(s_httpd, &u_idx);
    httpd_register_uri_handler(s_httpd, &u_tog);
    httpd_register_uri_handler(s_httpd, &u_exit);
    /* 强制门户探针（Android/iOS/Windows/Firefox） */
    static const char *probes[] = {
        "/generate_204", "/gen_204", "/hotspot-detect.html", "/library/test/success.html",
        "/connecttest.txt", "/ncsi.txt", "/redirect", "/canonical.html", "/success.txt",
    };
    for (size_t i = 0; i < sizeof(probes) / sizeof(probes[0]); i++) {
        httpd_uri_t u = {.uri = probes[i], .method = HTTP_GET, .handler = probe_handler};
        httpd_register_uri_handler(s_httpd, &u);
    }
    /* 配置通道 /ws 必须早于通配路由注册（httpd 按注册顺序匹配） */
    cfg_web_attach(s_httpd);
    httpd_uri_t u_any = {.uri = "/*", .method = HTTP_GET, .handler = probe_handler};
    httpd_register_uri_handler(s_httpd, &u_any);
    return ESP_OK;
}

static void stop_httpd(void)
{
    if (s_httpd) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
}

/* ---------------- AP 门户 ---------------- */
static esp_err_t portal_start(void)
{
    esp_err_t err = ensure_wifi_stack();
    if (err != ESP_OK) {
        return err;
    }
    if (!s_ap_netif) {
        s_ap_netif = esp_netif_create_default_wifi_ap();
        if (!s_ap_netif) {
            return ESP_FAIL;
        }
    }
    wifi_config_t wc = {0};
    strncpy((char *)wc.ap.ssid, "RDSwitch-Setup", sizeof(wc.ap.ssid) - 1);
    wc.ap.ssid_len = (uint8_t)strlen("RDSwitch-Setup");
    wc.ap.channel = 6;
    wc.ap.max_connection = 2;
    wc.ap.authmode = WIFI_AUTH_OPEN;
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_AP), TAG, "ap mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &wc), TAG, "ap cfg");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "wifi start");
    s_wifi_up = true;
    if (start_httpd() != ESP_OK) {
        return ESP_FAIL;
    }
    captive_dns_start();
    start_mdns();
    ESP_LOGI(TAG, "portal up: AP 'RDSwitch-Setup' open (ch %d), http://192.168.4.1/", wc.ap.channel);
    return ESP_OK;
}

static void portal_stop(void)
{
    captive_dns_stop();
    stop_mdns();
    stop_httpd();
    if (s_wifi_up) {
        esp_wifi_stop();
        /* 释放 wifi 驱动内存（约 30~40KB）。netif 保留，下次 open 只重建驱动，
           避免早期"重复创建 netif 卡死"的问题（见 ERR-004）。 */
        esp_wifi_deinit();
        s_stack_ready = false;
        s_wifi_up = false;
    }
    ESP_LOGI(TAG, "portal down (heap=%u)", (unsigned)esp_get_free_heap_size());
}

/* ---------------- STA（连电脑/路由器热点） ---------------- */
esp_err_t rd_radio_connect_sta(const char *ssid, const char *pass, int timeout_s, char *ip_out,
                               int ip_len)
{
    if (!ssid || !*ssid) {
        return ESP_ERR_INVALID_ARG;
    }
    ESP_LOGI(TAG, "switch radio: zigbee -> wifi sta (%s)", ssid);
    rd_zb_stop();

    esp_err_t err = ensure_wifi_stack();
    if (err != ESP_OK) {
        return err;
    }
    if (!s_sta_netif) {
        s_sta_netif = esp_netif_create_default_wifi_sta();
        if (!s_sta_netif) {
            return ESP_FAIL;
        }
    }
    wifi_config_t wc = {0};
    strncpy((char *)wc.sta.ssid, ssid, sizeof(wc.sta.ssid) - 1);
    if (pass && *pass) {
        strncpy((char *)wc.sta.password, pass, sizeof(wc.sta.password) - 1);
        wc.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        wc.sta.threshold.authmode = WIFI_AUTH_OPEN;
    }
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "sta mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &wc), TAG, "sta cfg");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "wifi start");
    s_wifi_up = true;
    esp_wifi_connect();

    s_sta_ip[0] = 0;
    esp_netif_ip_info_t ip;
    int waited = 0;
    while (waited < timeout_s * 10) {
        vTaskDelay(pdMS_TO_TICKS(100));
        waited++;
        if (esp_netif_get_ip_info(s_sta_netif, &ip) == ESP_OK && ip.ip.addr != 0) {
            snprintf(s_sta_ip, sizeof(s_sta_ip), IPSTR, IP2STR(&ip.ip));
            break;
        }
    }
    if (s_sta_ip[0] == 0) {
        ESP_LOGW(TAG, "sta connect timeout (%ds)", timeout_s);
        return ESP_ERR_TIMEOUT;
    }
    s_mode = RD_RADIO_WIFI_PORTAL; /* 复用"非 Zigbee"状态 */
    start_mdns();
    start_httpd();
    ESP_LOGI(TAG, "sta connected: ip=%s  open http://%s/", s_sta_ip, s_sta_ip);
    if (ip_out && ip_len > 0) {
        strncpy(ip_out, s_sta_ip, (size_t)ip_len - 1);
        ip_out[ip_len - 1] = 0;
    }
    return ESP_OK;
}

/* ---------------- 门户开关 ---------------- */
static void timeout_cb(void *arg)
{
    (void)arg;
    ESP_LOGW(TAG, "portal timeout -> back to zigbee");
    rd_radio_close_portal();
}

esp_err_t rd_radio_open_portal(int timeout_s)
{
    if (s_mode == RD_RADIO_WIFI_PORTAL) {
        return ESP_OK;
    }
    ESP_LOGI(TAG, "switch radio: zigbee -> wifi portal");
    rd_zb_stop();
    esp_err_t err = portal_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "portal start failed: %s", esp_err_to_name(err));
        portal_stop();
        rd_zb_start(NULL, NULL);
        return err;
    }
    s_mode = RD_RADIO_WIFI_PORTAL;
    if (timeout_s > 0) {
        if (!s_timeout_timer) {
            esp_timer_create_args_t a = {.callback = timeout_cb, .name = "portal_to"};
            esp_timer_create(&a, &s_timeout_timer);
        }
        esp_timer_stop(s_timeout_timer);
        esp_timer_start_once(s_timeout_timer, (uint64_t)timeout_s * 1000000ULL);
    }
    return ESP_OK;
}

void rd_radio_close_portal(void)
{
    if (s_mode != RD_RADIO_WIFI_PORTAL) {
        return;
    }
    ESP_LOGI(TAG, "switch radio: wifi -> zigbee");
    if (s_timeout_timer) {
        esp_timer_stop(s_timeout_timer);
    }
    portal_stop();
    s_sta_ip[0] = 0;
    s_mode = RD_RADIO_ZIGBEE;
    rd_zb_start(NULL, NULL);
}
