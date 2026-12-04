/*
 * captive_dns.c — 极简 DNS 服务器，用于 AP 模式下的"强制门户"。
 *
 * 对所有 A 查询一律回答 192.168.4.1，于是手机/电脑连上 AP 后会判定"需要登录"，
 * 自动弹出我们的配网页（Android/iOS/Windows 的连通性探测都会撞到这里）。
 *
 * 只在 AP 模式启动；STA 模式下不能劫持 DNS，否则设备自己的出网也会坏。
 */
#include "captive_dns.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

static const char *TAG = "rd_dns";

#define DNS_PORT 53
#define DNS_BUF 512

static int s_sock = -1;
static TaskHandle_t s_task;
static volatile bool s_run;

static void dns_task(void *arg)
{
    (void)arg;
    uint8_t buf[DNS_BUF];
    uint8_t resp[DNS_BUF];

    while (s_run) {
        struct sockaddr_in from;
        socklen_t fromlen = sizeof(from);
        int n = recvfrom(s_sock, buf, sizeof(buf), 0, (struct sockaddr *)&from, &fromlen);
        if (n < 12) {
            continue; /* 超时或畸形包 */
        }
        if ((buf[2] & 0x80) != 0) {
            continue; /* 已是应答，忽略 */
        }
        if (n + 16 > (int)sizeof(resp)) {
            continue;
        }
        memcpy(resp, buf, (size_t)n);
        resp[2] = 0x81; /* 响应 + RD */
        resp[3] = 0x80; /* RA + NOERROR */
        resp[6] = 0x00;
        resp[7] = 0x01; /* ANCOUNT = 1 */
        resp[8] = resp[9] = resp[10] = resp[11] = 0;

        int p = n;
        resp[p++] = 0xC0;
        resp[p++] = 0x0C; /* 名字指针指向问题段 */
        resp[p++] = 0x00;
        resp[p++] = 0x01; /* A */
        resp[p++] = 0x00;
        resp[p++] = 0x01; /* IN */
        resp[p++] = 0x00;
        resp[p++] = 0x00;
        resp[p++] = 0x00;
        resp[p++] = 0x3C; /* TTL 60s */
        resp[p++] = 0x00;
        resp[p++] = 0x04; /* RDLENGTH */
        resp[p++] = 192;
        resp[p++] = 168;
        resp[p++] = 4;
        resp[p++] = 1;

        sendto(s_sock, resp, (size_t)p, 0, (struct sockaddr *)&from, fromlen);
    }
    vTaskDelete(NULL);
}

esp_err_t captive_dns_start(void)
{
    if (s_run) {
        return ESP_OK;
    }
    s_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_sock < 0) {
        ESP_LOGE(TAG, "socket failed");
        return ESP_FAIL;
    }
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(DNS_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(s_sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind :53 failed (errno=%d)", errno);
        close(s_sock);
        s_sock = -1;
        return ESP_FAIL;
    }
    struct timeval tv = {.tv_sec = 0, .tv_usec = 200000};
    setsockopt(s_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    s_run = true;
    if (xTaskCreate(dns_task, "rd_dns", 3072, NULL, 4, &s_task) != pdPASS) {
        s_run = false;
        close(s_sock);
        s_sock = -1;
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "captive dns up (all A -> 192.168.4.1)");
    return ESP_OK;
}

void captive_dns_stop(void)
{
    if (!s_run) {
        return;
    }
    s_run = false;
    vTaskDelay(pdMS_TO_TICKS(250));
    if (s_sock >= 0) {
        close(s_sock);
        s_sock = -1;
    }
    ESP_LOGI(TAG, "captive dns down");
}