/*
 * mdns_min.c — 极简 mDNS 响应器（只做「主机名.local → A 记录」）。
 *
 * 为什么自研：ESP-IDF 6.x 的 mDNS 是组件注册表里的独立组件（espressif/mdns），
 * 而构建机无外网。这里只需要 http://rdswitch.local/ 能被解析，用 ~150 行实现：
 *   - 加入 224.0.0.251:5353 组播
 *   - 收到 A/ANY 查询且名字匹配 rdswitch.local → 回 A 记录（当前设备 IP）
 *   - 启动时发一次主动宣告
 */
#include "mdns_min.h"

#include <string.h>

#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

static const char *TAG = "rd_mdns";

#define MDNS_PORT 5353
#define MDNS_GROUP "224.0.0.251"
#define HOST_LABEL "rdswitch"
#define HOST_FQDN "rdswitch.local"

static int s_sock = -1;
static TaskHandle_t s_task;
static volatile bool s_run;

static uint32_t local_ip(void)
{
    esp_netif_t *n = esp_netif_get_default_netif();
    esp_netif_ip_info_t ip;
    if (n && esp_netif_get_ip_info(n, &ip) == ESP_OK) {
        return ip.ip.addr;
    }
    return 0;
}

/* 跳过 DNS 名字（处理压缩指针），返回下一字段偏移 */
static int skip_name(const uint8_t *b, int len, int off)
{
    while (off < len) {
        uint8_t l = b[off];
        if (l == 0) {
            return off + 1;
        }
        if ((l & 0xC0) == 0xC0) {
            return off + 2;
        }
        off += 1 + l;
    }
    return len;
}

/* 名字是否等于 rdswitch.local（大小写不敏感，忽略末尾点） */
static bool name_matches(const uint8_t *b, int len, int off)
{
    char out[64];
    int o = 0;
    while (off < len) {
        uint8_t l = b[off++];
        if (l == 0) {
            break;
        }
        if ((l & 0xC0) == 0xC0) {
            return false; /* 查询里一般不用压缩指针 */
        }
        if (o + l + 1 >= (int)sizeof(out)) {
            return false;
        }
        memcpy(out + o, b + off, l);
        o += l;
        out[o++] = '.';
        off += l;
    }
    if (o > 0 && out[o - 1] == '.') {
        o--;
    }
    out[o] = 0;
    return strcasecmp(out, HOST_FQDN) == 0;
}

static void send_answer(const uint8_t *query, int qlen, int qname_off, const struct sockaddr_in *to,
                        uint32_t ip, bool announce)
{
    uint8_t resp[512];
    int p = 0;
    resp[p++] = query[0];
    resp[p++] = query[1];
    resp[p++] = 0x84; /* QR + AA */
    resp[p++] = 0x00;
    resp[p++] = 0x00;
    resp[p++] = announce ? 0x00 : 0x01; /* QDCOUNT */
    resp[p++] = 0x00;
    resp[p++] = 0x01; /* ANCOUNT */
    resp[p++] = 0x00;
    resp[p++] = 0x00;
    resp[p++] = 0x00;
    resp[p++] = 0x00;

    if (!announce) {
        int qend = skip_name(query, qlen, qname_off);
        if (qend + 4 > qlen) {
            return;
        }
        int qn_len = qend + 4 - qname_off;
        if (p + qn_len > (int)sizeof(resp)) {
            return;
        }
        memcpy(resp + p, query + qname_off, (size_t)qn_len);
        p += qn_len;
    }

    /* 答案：名字（标签序列）+ A 记录 */
    resp[p++] = sizeof(HOST_LABEL) - 1;
    memcpy(resp + p, HOST_LABEL, sizeof(HOST_LABEL) - 1);
    p += sizeof(HOST_LABEL) - 1;
    resp[p++] = 5;
    memcpy(resp + p, "local", 5);
    p += 5;
    resp[p++] = 0x00;
    resp[p++] = 0x00;
    resp[p++] = 0x01; /* A */
    resp[p++] = 0x80;
    resp[p++] = 0x01; /* cache-flush + IN */
    resp[p++] = 0x00;
    resp[p++] = 0x00;
    resp[p++] = 0x00;
    resp[p++] = 0x78; /* TTL 120s */
    resp[p++] = 0x00;
    resp[p++] = 0x04;
    resp[p++] = (uint8_t)(ip & 0xFF);
    resp[p++] = (uint8_t)((ip >> 8) & 0xFF);
    resp[p++] = (uint8_t)((ip >> 16) & 0xFF);
    resp[p++] = (uint8_t)((ip >> 24) & 0xFF);

    sendto(s_sock, resp, (size_t)p, 0, (const struct sockaddr *)to, sizeof(*to));
}

static void mdns_task(void *arg)
{
    (void)arg;
    uint8_t buf[512];
    while (s_run) {
        struct sockaddr_in from;
        socklen_t fl = sizeof(from);
        int n = recvfrom(s_sock, buf, sizeof(buf), 0, (struct sockaddr *)&from, &fl);
        if (n < 12) {
            continue;
        }
        uint16_t flags = (uint16_t)((buf[2] << 8) | buf[3]);
        if (flags & 0x8000) {
            continue; /* 响应包，忽略 */
        }
        uint16_t qd = (uint16_t)((buf[4] << 8) | buf[5]);
        if (qd == 0) {
            continue;
        }
        if (!name_matches(buf, n, 12)) {
            continue;
        }
        int qend = skip_name(buf, n, 12);
        if (qend + 4 > n) {
            continue;
        }
        uint16_t qtype = (uint16_t)((buf[qend] << 8) | buf[qend + 1]);
        if (qtype != 1 && qtype != 255) {
            continue;
        }
        uint32_t ip = local_ip();
        if (!ip) {
            continue;
        }
        send_answer(buf, n, 12, &from, ip, false);
    }
    vTaskDelete(NULL);
}

esp_err_t mdns_min_start(void)
{
    if (s_run) {
        return ESP_OK;
    }
    s_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_sock < 0) {
        return ESP_FAIL;
    }
    int yes = 1;
    setsockopt(s_sock, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(MDNS_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(s_sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind 5353 failed");
        close(s_sock);
        s_sock = -1;
        return ESP_FAIL;
    }
    struct ip_mreq mreq;
    memset(&mreq, 0, sizeof(mreq));
    mreq.imr_multiaddr.s_addr = inet_addr(MDNS_GROUP);
    mreq.imr_interface.s_addr = htonl(INADDR_ANY);
    if (setsockopt(s_sock, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
        ESP_LOGW(TAG, "join multicast failed (errno=%d)", errno);
    }
    struct timeval tv = {.tv_sec = 0, .tv_usec = 200000};
    setsockopt(s_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    s_run = true;
    if (xTaskCreate(mdns_task, "rd_mdns", 3072, NULL, 4, &s_task) != pdPASS) {
        s_run = false;
        close(s_sock);
        s_sock = -1;
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "mdns up: http://%s/", HOST_FQDN);
    return ESP_OK;
}

void mdns_min_stop(void)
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
    ESP_LOGI(TAG, "mdns down");
}