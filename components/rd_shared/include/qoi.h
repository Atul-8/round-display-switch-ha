/*
 * qoi.h — QOI 流式解码（逐像素输出 RGB565），跨 band 保留解码状态。
 *
 * 与官方 qoi.h 的区别：不 malloc 整帧、不返回 RGB888 缓冲，而是把像素按栅格顺序
 * 逐个吐出，供 240 行分 6 个 band 直写屏。规范见 https://qoi.org（MIT）。
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint8_t *data;
    size_t size;
    size_t pos;
    uint16_t width;
    uint16_t height;
    uint8_t channels;
    uint8_t index[64][4];
    uint8_t r, g, b, a;
    int run;
    int pixel; /* 已解出像素数 */
    int total;
    bool header_ok;
} qoi_dec_t;

/* 解析 14 字节头。返回 false 表示不是合法 QOI。 */
bool qoi_dec_init(qoi_dec_t *d, const uint8_t *data, size_t size);

/* 解出最多 n 个像素写入 out（RGB565，主机字节序）。返回实际写入数。 */
int qoi_dec_read(qoi_dec_t *d, uint16_t *out, int n);

static inline uint16_t qoi_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}