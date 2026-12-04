/* interface/display_if.h — presentation → 显示适配器的唯一契约 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define RD_DISPLAY_W 240
#define RD_DISPLAY_H 240

esp_err_t rd_display_init(void);
bool rd_display_ready(void);
int rd_display_band_rows(void);

/* 取一块空闲 band 缓冲（阻塞）。返回缓冲指针，idx 用于提交。 */
uint16_t *rd_display_acquire(int *idx);

/* 异步提交 y0 起始的 rows 行。内部转 DMA，完成回调释放该缓冲。 */
void rd_display_submit(int idx, int y0, int rows);

/* 等所有在途传输完成。 */
void rd_display_wait_idle(void);

void rd_display_backlight(bool on);
bool rd_display_backlight_on(void);

/* 背光亮度 0..100（GPIO11 在 C5 上不能 LEDC，只支持开/关两档）。 */
void rd_display_backlight_level(int pct);
int rd_display_backlight_level_get(void);

/* 颜色校准：反显 / RGB-BGR 顺序（IPS 圆屏常见差异，影响观感"饱和度"） */
esp_err_t rd_display_set_invert(bool on);
esp_err_t rd_display_set_bgr(bool bgr);

/* 面板睡眠：DISPOFF + SLPIN + 关背光；唤醒要重新 SLPOUT/DISPON 再开背光。 */
void rd_display_sleep(bool on);
bool rd_display_is_sleeping(void);