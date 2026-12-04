/* captive_dns.h — 极简 DNS（强制门户用），仅 AP 模式启动 */
#pragma once

#include "esp_err.h"

esp_err_t captive_dns_start(void);
void captive_dns_stop(void);