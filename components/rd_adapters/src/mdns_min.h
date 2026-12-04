/* mdns_min.h — 极简 mDNS（rdswitch.local → A 记录） */
#pragma once

#include "esp_err.h"

esp_err_t mdns_min_start(void);
void mdns_min_stop(void);
