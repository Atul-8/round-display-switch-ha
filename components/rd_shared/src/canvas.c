#include "canvas.h"

#include <math.h>
#include <stdbool.h>

uint16_t rd_color(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

uint16_t rd_lerp565(uint16_t a, uint16_t b, int num, int den)
{
    if (den <= 0) {
        return a;
    }
    int ar = (a >> 11) & 0x1F, ag = (a >> 5) & 0x3F, ab = a & 0x1F;
    int br = (b >> 11) & 0x1F, bg = (b >> 5) & 0x3F, bb = b & 0x1F;
    int r = ar + (br - ar) * num / den;
    int g = ag + (bg - ag) * num / den;
    int bl = ab + (bb - ab) * num / den;
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

void rd_band_pixel(rd_band_t *b, int x, int y, uint16_t color)
{
    if (!b || x < 0 || x >= b->stride) {
        return;
    }
    if (y < b->y0 || y >= b->y0 + b->rows) {
        return;
    }
    b->px[(y - b->y0) * b->stride + x] = color;
}

void rd_band_fill(rd_band_t *b, uint16_t color)
{
    if (!b) {
        return;
    }
    for (int i = 0; i < b->stride * b->rows; i++) {
        b->px[i] = color;
    }
}

void rd_band_rect(rd_band_t *b, int x, int y, int w, int h, uint16_t color)
{
    if (!b) {
        return;
    }
    for (int yy = y; yy < y + h; yy++) {
        if (yy < b->y0 || yy >= b->y0 + b->rows) {
            continue;
        }
        for (int xx = x; xx < x + w; xx++) {
            if (xx < 0 || xx >= b->stride) {
                continue;
            }
            b->px[(yy - b->y0) * b->stride + xx] = color;
        }
    }
}

void rd_band_disc(rd_band_t *b, int cx, int cy, int r, uint16_t color)
{
    if (!b || r <= 0) {
        return;
    }
    int y_lo = cy - r, y_hi = cy + r;
    if (y_lo < b->y0) {
        y_lo = b->y0;
    }
    if (y_hi >= b->y0 + b->rows) {
        y_hi = b->y0 + b->rows - 1;
    }
    int r2 = r * r;
    for (int y = y_lo; y <= y_hi; y++) {
        int dy = y - cy;
        int dx2 = r2 - dy * dy;
        if (dx2 < 0) {
            continue;
        }
        int dx = (int)sqrtf((float)dx2);
        for (int x = cx - dx; x <= cx + dx; x++) {
            if (x >= 0 && x < b->stride) {
                b->px[(y - b->y0) * b->stride + x] = color;
            }
        }
    }
}

void rd_band_ring(rd_band_t *b, int cx, int cy, int r_out, int r_in, uint16_t color)
{
    if (!b || r_out <= 0) {
        return;
    }
    int y_lo = cy - r_out, y_hi = cy + r_out;
    if (y_lo < b->y0) {
        y_lo = b->y0;
    }
    if (y_hi >= b->y0 + b->rows) {
        y_hi = b->y0 + b->rows - 1;
    }
    int ro2 = r_out * r_out, ri2 = r_in * r_in;
    for (int y = y_lo; y <= y_hi; y++) {
        int dy = y - cy;
        int dxo2 = ro2 - dy * dy;
        if (dxo2 < 0) {
            continue;
        }
        int dxo = (int)sqrtf((float)dxo2);
        int dxi = -1;
        if (ri2 - dy * dy > 0) {
            dxi = (int)sqrtf((float)(ri2 - dy * dy));
        }
        for (int x = cx - dxo; x <= cx + dxo; x++) {
            if (x < 0 || x >= b->stride) {
                continue;
            }
            if (dxi >= 0 && x >= cx - dxi && x <= cx + dxi) {
                continue;
            }
            b->px[(y - b->y0) * b->stride + x] = color;
        }
    }
}

void rd_band_arc(rd_band_t *b, int cx, int cy, int r_out, int r_in, int a0, int a1, uint16_t color)
{
    if (!b || r_out <= 0) {
        return;
    }
    int y_lo = cy - r_out, y_hi = cy + r_out;
    if (y_lo < b->y0) {
        y_lo = b->y0;
    }
    if (y_hi >= b->y0 + b->rows) {
        y_hi = b->y0 + b->rows - 1;
    }
    int ro2 = r_out * r_out, ri2 = r_in * r_in;
    for (int y = y_lo; y <= y_hi; y++) {
        int dy = y - cy;
        for (int x = cx - r_out; x <= cx + r_out; x++) {
            if (x < 0 || x >= b->stride) {
                continue;
            }
            int dx = x - cx;
            int d2 = dx * dx + dy * dy;
            if (d2 > ro2 || d2 < ri2) {
                continue;
            }
            float ang = atan2f((float)dx, (float)(-dy)) * 57.2958f; /* 0=上，顺时针 */
            if (ang < 0) {
                ang += 360.0f;
            }
            int a = (int)ang;
            bool in = (a0 <= a1) ? (a >= a0 && a <= a1) : (a >= a0 || a <= a1);
            if (in) {
                b->px[(y - b->y0) * b->stride + x] = color;
            }
        }
    }
}