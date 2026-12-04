#include "qoi.h"

#include <string.h>

bool qoi_dec_init(qoi_dec_t *d, const uint8_t *data, size_t size)
{
    if (!d || !data || size < 14 + 8) {
        return false;
    }
    if (memcmp(data, "qoif", 4) != 0) {
        return false;
    }
    memset(d, 0, sizeof(*d));
    d->data = data;
    d->size = size;
    d->pos = 14;
    /* 头里的宽高是 32 位大端 */
    d->width = (uint16_t)(((uint32_t)data[4] << 24 | (uint32_t)data[5] << 16 | (uint32_t)data[6] << 8 |
                           data[7]) &
                          0xFFFF);
    d->height = (uint16_t)(((uint32_t)data[8] << 24 | (uint32_t)data[9] << 16 | (uint32_t)data[10] << 8 |
                            data[11]) &
                           0xFFFF);
    d->channels = data[12];
    if (d->width == 0 || d->height == 0 || d->width > 1024 || d->height > 1024) {
        return false;
    }
    d->total = (int)d->width * (int)d->height;
    d->a = 255;
    d->header_ok = true;
    return true;
}

static inline void qoi_hash(uint8_t r, uint8_t g, uint8_t b, uint8_t a, int *idx)
{
    *idx = (r * 3 + g * 5 + b * 7 + a * 11) % 64;
}

int qoi_dec_read(qoi_dec_t *d, uint16_t *out, int n)
{
    if (!d || !d->header_ok || !out || n <= 0) {
        return 0;
    }
    int written = 0;
    while (written < n && d->pixel < d->total) {
        /* 先续上次跨段未跑完的 RUN（关键：RUN 可能跨 band 边界，不能丢弃） */
        if (d->run > 0) {
            out[written++] = qoi_rgb565(d->r, d->g, d->b);
            d->pixel++;
            d->run--;
            continue;
        }
        if (d->pos >= d->size) {
            break;
        }

        uint8_t b1 = d->data[d->pos];
        if (b1 == 0xFE) { /* RGB */
            if (d->pos + 3 >= d->size) {
                break;
            }
            d->r = d->data[d->pos + 1];
            d->g = d->data[d->pos + 2];
            d->b = d->data[d->pos + 3];
            d->pos += 4;
        } else if (b1 == 0xFF) { /* RGBA */
            if (d->pos + 4 >= d->size) {
                break;
            }
            d->r = d->data[d->pos + 1];
            d->g = d->data[d->pos + 2];
            d->b = d->data[d->pos + 3];
            d->a = d->data[d->pos + 4];
            d->pos += 5;
        } else if ((b1 & 0xC0) == 0x00) { /* INDEX */
            const uint8_t *px = d->index[b1 & 0x3F];
            d->r = px[0];
            d->g = px[1];
            d->b = px[2];
            d->a = px[3];
            d->pos += 1;
        } else if ((b1 & 0xC0) == 0x40) { /* DIFF */
            d->r = (uint8_t)(d->r + ((b1 >> 4) & 0x03) - 2);
            d->g = (uint8_t)(d->g + ((b1 >> 2) & 0x03) - 2);
            d->b = (uint8_t)(d->b + (b1 & 0x03) - 2);
            d->pos += 1;
        } else if ((b1 & 0xC0) == 0x80) { /* LUMA */
            if (d->pos + 1 >= d->size) {
                break;
            }
            uint8_t b2 = d->data[d->pos + 1];
            int vg = (b1 & 0x3F) - 32;
            d->r = (uint8_t)(d->r + vg - 8 + ((b2 >> 4) & 0x0F));
            d->g = (uint8_t)(d->g + vg);
            d->b = (uint8_t)(d->b + vg - 8 + (b2 & 0x0F));
            d->pos += 2;
        } else { /* RUN：本次像素之后再重复 run 次 */
            d->run = (b1 & 0x3F);
            d->pos += 1;
        }

        int idx;
        qoi_hash(d->r, d->g, d->b, d->a, &idx);
        d->index[idx][0] = d->r;
        d->index[idx][1] = d->g;
        d->index[idx][2] = d->b;
        d->index[idx][3] = d->a;

        out[written++] = qoi_rgb565(d->r, d->g, d->b);
        d->pixel++;
    }
    return written;
}