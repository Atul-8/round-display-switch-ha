/*
 * anim.h — 动画播放器：ANIM 包 → QOI 流式解码 → 按 band 顺序直出。
 *
 * 支持两种版本：
 *  v1（单段，向后兼容）：
 *    0 "ANIM" | 4 u16 ver=1 | 6 u16 w | 8 u16 h | 10 u8 fps | 11 u8 rsv | 12 u16 frames
 *    14 frame_table[frames] × { u32 off, u32 len } | data
 *  v2（多段，idle/trigger 等）：
 *    0 "ANIM" | 4 u16 ver=2 | 6 u16 w | 8 u16 h | 10 u8 clip_count | 11 u8 rsv | 12 u16 total
 *    14 clip_table[clip_count] × { u8 id, u8 fps, u16 first, u16 count }
 *    then frame_table[total] × { u32 off, u32 len } | data
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "qoi.h"

/* 约定：0=idle 循环，1=触发（双击/切换时播一次） */
#define ANIM_CLIP_IDLE 0
#define ANIM_CLIP_TRIGGER 1

typedef struct {
    uint8_t id;
    uint8_t fps;
    uint16_t first; /* 在总帧表里的起始索引 */
    uint16_t count;
} anim_clip_t;

typedef struct {
    const uint8_t *blob;
    uint32_t size;
    uint16_t width;
    uint16_t height;
    uint16_t frames; /* 总帧数 */
    uint8_t fps;     /* v1 的全局 fps（v2 用 clip 自己的） */
    uint8_t version;
    const uint8_t *table; /* 帧表起点 */
    const anim_clip_t *clips;
    uint8_t clip_count;
    anim_clip_t single; /* v1 合成出来的唯一 clip */
} anim_blob_t;

typedef struct {
    const anim_blob_t *b;
    qoi_dec_t dec;      /* v1/v2：QOI 流式解码状态 */
    int clip;
    int frame;
    int cursor;
    /* v3：调色板 + 索引帧缓冲 + 差分增量 */
    const uint16_t *pal;   /* 256 x RGB565 */
    const uint8_t *ftable; /* 帧表：{u32 off, u32 len, u8 kind} x frames */
    uint8_t *fb;           /* 240x240 索引帧缓冲（懒分配） */
    int fb_frame;          /* fb 当前对应的帧号，-1=空 */
} anim_player_t;

bool anim_blob_parse(const uint8_t *data, uint32_t size, anim_blob_t *out);

/* 该包是否有某段（如 trigger）。 */
bool anim_has_clip(const anim_blob_t *b, int id);

/* 开始解码 clip 的第 frame 帧（自动取模）。 */
bool anim_player_begin(anim_player_t *p, const anim_blob_t *b, int clip_id, int frame);

/* 依次填满 dst（band_rows*width 像素）。必须按 0..n-1 顺序调用。 */
int anim_player_band(anim_player_t *p, uint16_t *dst, int band_rows);

/* v3：把第 y..y+rows-1 行转成 RGB565（内部维护索引帧缓冲 + 差分应用）。 */
int anim_player_band_at(anim_player_t *p, uint16_t *dst, int y, int rows);

/* 该 clip 时长（毫秒），用于"播放一次"的结束判定；不存在返回 0。 */
uint32_t anim_clip_duration_ms(const anim_blob_t *b, int id);
uint8_t anim_clip_fps(const anim_blob_t *b, int id);