/* interface/touch_if.h — presentation → 触摸适配器契约 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

esp_err_t rd_touch_init(void);
bool rd_touch_ready(void);

/* 采样一次：返回是否按下；按下时写 x/y（0..239）。 */
bool rd_touch_poll(int *x, int *y);

/* 距离上次触摸的毫秒数（息屏/降亮策略用）。 */
uint32_t rd_touch_idle_ms(void);