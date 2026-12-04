/*
 * cfg_web.c — 配置通道：WebSocket（/ws）
 *
 * 协议（纯文本，一行一条，方便上位机与网页共用）：
 *   客户端 -> 设备： list | get <name> | set <name> <value>
 *   设备 -> 客户端： snap <name>=<value> ...   （全量快照）
 *                   val <name>=<value>
 *                   chg <name>=<value> <src>   （任何来源修改后广播）
 *                   err <text>
 *
 * 隔离：本文件只做"文本 <-> cfg_service"的转换，不碰 NVS / UI。
 */
#include "cfg_web.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cfg_service.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "cfg_web";
#define WS_MAX_CLIENTS 4

static httpd_handle_t s_hd;
static int s_fd[WS_MAX_CLIENTS];
static size_t s_nfd;

static void ws_send_text(int fd, const char *txt)
{
    if (!s_hd || fd < 0) {
        return;
    }
    httpd_ws_frame_t f = {.final = true, .type = HTTPD_WS_TYPE_TEXT,
                         .payload = (uint8_t *)txt, .len = strlen(txt)};
    httpd_ws_send_frame_async(s_hd, fd, &f);
}

/* handler 内必须同步发送（async 只用于广播场景） */
static void ws_send_text_sync(httpd_req_t *req, const char *txt)
{
    httpd_ws_frame_t f = {.final = true, .type = HTTPD_WS_TYPE_TEXT,
                          .payload = (uint8_t *)txt, .len = strlen(txt)};
    httpd_ws_send_frame(req, &f);
}

static void ws_broadcast(const char *txt)
{
    for (size_t i = 0; i < s_nfd; i++) {
        ws_send_text(s_fd[i], txt);
    }
}

/* 任何来源修改配置 -> 推给所有网页客户端 */
static void on_cfg_changed(uint16_t id, uint32_t value, cfg_src_t src)
{
    const cfg_item_t *it = cfg_item_by_id(id);
    if (!it) {
        return;
    }
    char buf[96];
    snprintf(buf, sizeof(buf), "chg %s=%u %s", it->name, (unsigned)value, cfg_src_name(src));
    ws_broadcast(buf);
}

static void do_snapshot(httpd_req_t *req, int fd)
{
    char buf[512];
    size_t off = 0;
    off += snprintf(buf + off, sizeof(buf) - off, "snap");
    for (size_t i = 0; i < cfg_count() && off < sizeof(buf) - 32; i++) {
        const cfg_item_t *it = cfg_item_at(i);
        uint32_t v = 0;
        if (it && cfg_get(it->id, &v)) {
            off += snprintf(buf + off, sizeof(buf) - off, " %s=%u", it->name, (unsigned)v);
        }
    }
    if (req) {
        ws_send_text_sync(req, buf);
    } else {
        ws_send_text(fd, buf);
    }
}

static void handle_line(httpd_req_t *req, int fd, char *line)
{
    char cmd[16] = {0};
    char key[32] = {0};
    unsigned val = 0;
    int n = sscanf(line, "%15s %31s %u", cmd, key, &val);
    char out[96];

    if (n >= 1 && strcmp(cmd, "list") == 0) {
        do_snapshot(req, fd);
        return;
    }
    if (n >= 2 && strcmp(cmd, "get") == 0) {
        uint32_t v = 0;
        if (cfg_get_by_name(key, &v)) {
            snprintf(out, sizeof(out), "val %s=%u", key, (unsigned)v);
        } else {
            snprintf(out, sizeof(out), "err unknown key");
        }
        ws_send_text(fd, out);
        return;
    }
    if (n >= 3 && strcmp(cmd, "set") == 0) {
        if (cfg_set_by_name(key, (uint32_t)val, CFG_SRC_WEB)) {
            snprintf(out, sizeof(out), "ack %s=%u", key, val);
        } else {
            snprintf(out, sizeof(out), "err set failed");
        }
        ws_send_text(fd, out);
        return;
    }
    ws_send_text_sync(req, "err usage: list | get <k> | set <k> <v>");
}

static void snapshot_work(void *arg)
{
    int fd = (int)(intptr_t)arg;
    vTaskDelay(pdMS_TO_TICKS(200)); /* 等握手在 httpd 里真正完成 */
    do_snapshot(NULL, fd);
}

static esp_err_t ws_handler(httpd_req_t *req)
{
    if (req->method == HTTP_GET) {
        int fd = httpd_req_to_sockfd(req);
        if (s_nfd < WS_MAX_CLIENTS) {
            s_fd[s_nfd++] = fd;
        }
        ESP_LOGI(TAG, "ws client connected fd=%d (total %u)", fd, (unsigned)s_nfd);
        /* 握手阶段不能发数据帧：登记 fd，交给工作队列在握手完成后推送快照 */
        httpd_queue_work(s_hd, snapshot_work, (void *)(intptr_t)fd);
        return ESP_OK;
    }

    uint8_t buf[128];
    httpd_ws_frame_t f = {.payload = buf, .len = sizeof(buf) - 1};
    if (httpd_ws_recv_frame(req, &f, sizeof(buf) - 1) != ESP_OK) {
        return ESP_FAIL;
    }
    if (f.type != HTTPD_WS_TYPE_TEXT || f.len == 0) {
        return ESP_OK;
    }
    buf[f.len] = 0;
    handle_line(req, httpd_req_to_sockfd(req), (char *)buf);
    return ESP_OK;
}

esp_err_t cfg_web_attach(httpd_handle_t hd)
{
    if (!hd) {
        return ESP_ERR_INVALID_ARG;
    }
    s_hd = hd;
    s_nfd = 0;
    httpd_uri_t u = {.uri = "/ws", .method = HTTP_GET, .handler = ws_handler, .is_websocket = true};
    esp_err_t err = httpd_register_uri_handler(hd, &u);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "register /ws failed: %s", esp_err_to_name(err));
        return err;
    }
    cfg_subscribe(on_cfg_changed);
    ESP_LOGI(TAG, "websocket ready on /ws");
    return ESP_OK;
}