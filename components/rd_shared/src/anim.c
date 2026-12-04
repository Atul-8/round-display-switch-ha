#include "anim.h"

#include <stdlib.h>
#include <string.h>

static uint16_t rd_u16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* 结构体里存的是 6 字节 packed 的 clip 行，用字节访问避免对齐/填充差异 */
static const uint8_t *clip_row(const anim_blob_t *b, int i) { return (const uint8_t *)b->clips + 6 * i; }

bool anim_blob_parse(const uint8_t *data, uint32_t size, anim_blob_t *out)
{
    if (!data || size < 14 + 8 || memcmp(data, "ANIM", 4) != 0) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    uint16_t ver = rd_u16(data + 4);
    out->blob = data;
    out->size = size;
    out->width = rd_u16(data + 6);
    out->height = rd_u16(data + 8);
    out->version = (uint8_t)ver;
    if (out->width == 0 || out->height == 0) {
        return false;
    }

    if (ver == 1) {
        out->frames = rd_u16(data + 12);
        out->fps = data[10];
        out->table = data + 14;
        if (out->frames == 0 || 14u + 8u * out->frames > size) {
            return false;
        }
        out->single.id = ANIM_CLIP_IDLE;
        out->single.fps = out->fps;
        out->single.first = 0;
        out->single.count = out->frames;
        out->clips = &out->single;
        out->clip_count = 1;
        return true;
    }

    if (ver != 2 && ver != 3) {
        return false;
    }
    uint8_t nclips = data[10];
    out->frames = rd_u16(data + 12);
    if (nclips == 0 || out->frames == 0) {
        return false;
    }
    uint32_t table_off = 14u + 6u * nclips;
    if (ver == 3) {
        table_off += 512u; /* 256 x RGB565 调色板 */
    }
    uint32_t ent = (ver == 3) ? 9u : 8u;
    if (table_off + ent * out->frames > size) {
        return false;
    }
    out->clips = (const anim_clip_t *)(data + 14);
    out->clip_count = nclips;
    out->table = data + table_off;
    out->fps = clip_row(out, 0)[1];
    return true;
}

static const uint8_t *find_clip(const anim_blob_t *b, int id)
{
    for (int i = 0; i < b->clip_count; i++) {
        if (clip_row(b, i)[0] == (uint8_t)id) {
            return clip_row(b, i);
        }
    }
    return clip_row(b, 0);
}

bool anim_has_clip(const anim_blob_t *b, int id)
{
    if (!b || !b->clips) {
        return false;
    }
    for (int i = 0; i < b->clip_count; i++) {
        if (clip_row(b, i)[0] == (uint8_t)id) {
            return true;
        }
    }
    return false;
}

uint32_t anim_clip_duration_ms(const anim_blob_t *b, int id)
{
    if (!b || !b->clips) {
        return 0;
    }
    const uint8_t *c = find_clip(b, id);
    if (!c || c[0] != (uint8_t)id) {
        return 0;
    }
    uint8_t fps = c[1];
    uint16_t cnt = rd_u16(c + 4);
    return (fps == 0) ? 0 : (uint32_t)cnt * 1000u / fps;
}

uint8_t anim_clip_fps(const anim_blob_t *b, int id)
{
    if (!b || !b->clips) {
        return 0;
    }
    const uint8_t *c = find_clip(b, id);
    return (c && c[0] == (uint8_t)id) ? c[1] : 0;
}

/* ---------------- v3：索引帧缓冲 ---------------- */
static const uint16_t *v3_palette(const anim_blob_t *b)
{
    return (const uint16_t *)(b->blob + 14 + 6 * b->clip_count);
}

static void v3_frame_loc(const anim_blob_t *b, int idx, const uint8_t **data, uint8_t *kind)
{
    const uint8_t *e = b->table + 9 * idx;
    uint32_t off = rd_u32(e);
    *data = b->blob + off;
    *kind = e[8];
}

static bool v3_apply_full(anim_player_t *p, const uint8_t *data)
{
    const int total = p->b->width * p->b->height;
    int i = 0;
    while (i < total) {
        uint8_t cnt = *data++;
        uint8_t val = *data++;
        if (cnt == 0) {
            break;
        }
        memset(p->fb + i, val, cnt);
        i += cnt;
    }
    return i >= total;
}

static bool v3_apply_delta(anim_player_t *p, const uint8_t *data)
{
    const int w = p->b->width;
    const int h = p->b->height;
    while (true) {
        uint16_t y = rd_u16(data);
        if (y == 0xFFFF) {
            return true;
        }
        uint16_t x0 = rd_u16(data + 2);
        uint16_t len = rd_u16(data + 4);
        uint8_t mode = data[6];
        const uint8_t *src = data + 7;
        if (y >= h || x0 + len > w) {
            return false;
        }
        uint8_t *dst = p->fb + (int)y * w + x0;
        if (mode == 1) {
            int i = 0;
            while (i < len) {
                uint8_t cnt = *src++;
                uint8_t val = *src++;
                if (i + cnt > len) {
                    cnt = (uint8_t)(len - i);
                }
                memset(dst + i, val, cnt);
                i += cnt;
            }
            data = src;
        } else {
            memcpy(dst, src, len);
            data = src + len;
        }
    }
}

bool anim_player_begin(anim_player_t *p, const anim_blob_t *b, int clip_id, int frame)
{
    if (!p || !b || b->clip_count == 0) {
        return false;
    }
    const uint8_t *c = find_clip(b, clip_id);
    uint16_t first = rd_u16(c + 2);
    uint16_t count = rd_u16(c + 4);
    if (count == 0) {
        return false;
    }
    int f = frame % (int)count;
    int abs_idx = (int)first + f;
    if (abs_idx >= b->frames) {
        return false;
    }
    p->b = b;
    p->clip = clip_id;
    p->frame = f;

    if (b->version == 3) {
        if (!p->fb) {
            p->fb = (uint8_t *)malloc((size_t)b->width * b->height);
            if (!p->fb) {
                return false; /* 内存不足：调用方回退到占位绘制 */
            }
            p->fb_frame = -1;
        }
        p->pal = v3_palette(b);
        p->ftable = b->table;
        /* 从最近的一个整帧开始回放到目标帧 */
        int start = abs_idx;
        const uint8_t *d;
        uint8_t kind;
        while (start >= 0) {
            v3_frame_loc(b, start, &d, &kind);
            if (kind == 0) {
                break;
            }
            start--;
        }
        if (start < 0) {
            return false;
        }
        if (p->fb_frame < 0 || p->fb_frame > abs_idx || p->fb_frame < start) {
            v3_frame_loc(b, start, &d, &kind);
            if (!v3_apply_full(p, d)) {
                return false;
            }
            p->fb_frame = start;
        }
        while (p->fb_frame < abs_idx) {
            v3_frame_loc(b, p->fb_frame + 1, &d, &kind);
            if (!(kind == 0 ? v3_apply_full(p, d) : v3_apply_delta(p, d))) {
                return false;
            }
            p->fb_frame++;
        }
        return true;
    }

    uint32_t off = rd_u32(b->table + 8 * abs_idx);
    uint32_t len = rd_u32(b->table + 8 * abs_idx + 4);
    if (off + len > b->size || len < 14) {
        return false;
    }
    p->cursor = 0;
    return qoi_dec_init(&p->dec, b->blob + off, len) && p->dec.width == b->width &&
           p->dec.height == b->height;
}

int anim_player_band(anim_player_t *p, uint16_t *dst, int band_rows)
{
    if (!p || !p->b || !dst || band_rows <= 0 || p->b->version == 3) {
        return 0;
    }
    int n = band_rows * (int)p->b->width;
    int got = qoi_dec_read(&p->dec, dst, n);
    p->cursor += got;
    return got;
}

int anim_player_band_at(anim_player_t *p, uint16_t *dst, int y, int rows)
{
    if (!p || !p->b || !p->pal || !p->fb || !dst || rows <= 0) {
        return 0;
    }
    const int w = p->b->width;
    const uint8_t *src = p->fb + (size_t)y * w;
    int n = rows * w;
    for (int i = 0; i < n; i++) {
        dst[i] = p->pal[src[i]];
    }
    return n;
}