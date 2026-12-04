/* interface/radio_if.h — 无线电时分切换契约（s7）
 *
 * C5 单射频：Zigbee(Router) 与 Wi-Fi 并发只在「Zigbee=End Device」时稳定，
 * 所以默认走独占切换：同一时刻只开一路。
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

typedef enum {
    RD_RADIO_ZIGBEE = 0,   /* 常态：Zigbee 在跑 */
    RD_RADIO_WIFI_PORTAL,  /* 配网/维护：Zigbee 停，Wi-Fi AP + HTTP 起 */
} rd_radio_mode_t;

/* 设备做 STA 连接外部热点（电脑/路由器），成功返回 ESP_OK 并写回 IP。 */
esp_err_t rd_radio_connect_sta(const char *ssid, const char *pass, int timeout_s, char *ip_out,
                               int ip_len);

/* 当前 STA IP（未连接返回 false）。 */
bool rd_radio_sta_ip(char *buf, int len);

/* 打开配网门户 timeout_s 秒（0=直到手动关闭），期间停在 Wi-Fi 模式。 */
esp_err_t rd_radio_open_portal(int timeout_s);
void rd_radio_close_portal(void);
rd_radio_mode_t rd_radio_mode(void);
bool rd_radio_wifi_active(void);

/* 门户页面的开关回调（由装配层注入，读写系统状态）。 */
typedef struct {
    bool (*get_on)(void);
    void (*set_on)(bool on);
    const char *device_name;
} rd_portal_hooks_t;

void rd_radio_set_hooks(const rd_portal_hooks_t *hooks);