/* cfg_web.h — 配置通道：WebSocket 适配器 */
#pragma once

#include "esp_err.h"
#include "esp_http_server.h"

/* 在已启动的 httpd 上挂 /ws，并订阅配置变更做推送 */
esp_err_t cfg_web_attach(httpd_handle_t hd);