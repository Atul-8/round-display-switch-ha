/*
 * canvas.h — 条带（band）绘制原语：所有坐标是全局屏幕坐标，内部按 y0..y0+rows 裁剪。
 * 纯 C，可 host 编译（testing 用它验证圆屏几何）。
 */
#pragma once

#include <stdint.h>

typedef struct {
    uint16_t *px; /* 行优先，stride 像素/行 */
    int stride;
    int y0;   /* 本 band 顶部全局 y */
    int rows; /* 本 band 行数 */
} rd_band_t;

uint16_t rd_color(uint8_t r, uint8_t g, uint8_t b);
uint16_t rd_lerp565(uint16_t a, uint16_t b, int num, int den);

void rd_band_fill(rd_band_t *b, uint16_t color);
void rd_band_rect(rd_band_t *b, int x, int y, int w, int h, uint16_t color);
void rd_band_disc(rd_band_t *b, int cx, int cy, int r, uint16_t color);
void rd_band_ring(rd_band_t *b, int cx, int cy, int r_out, int r_in, uint16_t color);
void rd_band_arc(rd_band_t *b, int cx, int cy, int r_out, int r_in, int a0, int a1, uint16_t color);
void rd_band_pixel(rd_band_t *b, int x, int y, uint16_t color);