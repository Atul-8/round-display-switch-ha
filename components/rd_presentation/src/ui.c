/*
 * ui.c — 主页面：角色（程序化占位动画）+ 状态环 + 未同步角标。
 *
 * 素材到位后只需替换 draw_character()（改为 anim_player 解码 QOI 到 band），
 * 状态环/角标/息屏策略不变。
 */
#include "ui.h"

#include <math.h>
#include <string.h>

#include "canvas.h"
#include "display_if.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "qoi.h"
#include "touch_if.h"

static const char *TAG = "rd_ui";

static QueueHandle_t s_evt_q;
static volatile bool s_on = false;
static volatile bool s_pending = false;
static volatile bool s_joined = false;
static volatile int s_scene = 0;
static int s_bl_level = 1; /* 1=正常 0=暗 */

static const anim_blob_t *s_anim;      /* 非空则播放 QOI 素材，否则程序化角色 */
static anim_player_t s_player;
static int s_anim_frame;
static bool s_trigger_active;    /* 正在播触发动画 */
static uint32_t s_trigger_end;   /* 触发动画结束时刻(ms) */
static volatile uint32_t s_trigger_hold_ms = 3000; /* 播完保持时长 */
static uint32_t s_next_frame_ms;          /* 下一动画帧的触发时刻（按 clip fps 节拍） */
static volatile uint32_t s_sleep_sec = 0; /* 无操作息屏秒数，0=不熄屏 */
static bool s_screen_off;                 /* 面板已睡眠 */
static uint32_t s_last_activity_ms;       /* 最近一次交互时刻（由 UI 自己维护） */
static uint32_t s_acquire_fail;            /* 诊断：取缓冲失败次数 */
static ui_layout_t s_layout = {.ring_r = 113, .ring_w = 3, .badge_angle = 0, .badge_r = 100};

void ui_set_layout(const ui_layout_t *lay)
{
    if (lay) {
        s_layout = *lay;
        ESP_LOGI(TAG, "layout: ring r=%u w=%u, badge a=%u r=%u", s_layout.ring_r, s_layout.ring_w,
                 s_layout.badge_angle, s_layout.badge_r);
    }
}
static uint32_t s_begin_fail;              /* 诊断：动画帧解析失败次数 */

void ui_set_sleep_sec(uint32_t sec)
{
    s_sleep_sec = sec;
    ESP_LOGI(TAG, "sleep_sec set to %u", (unsigned)sec);
}

bool ui_is_asleep(void) { return s_screen_off; }

void ui_wake(void)
{
    if (s_screen_off) {
        rd_display_sleep(false);
        s_screen_off = false;
        s_next_frame_ms = 0;
        ESP_LOGI(TAG, "wake (api)");
    }
    s_bl_level = 1;
    s_last_activity_ms = (uint32_t)(esp_timer_get_time() / 1000);
}

void ui_set_trigger_hold_ms(uint32_t ms) { s_trigger_hold_ms = ms; }

void ui_fire_trigger(void)
{
    if (!s_anim || !anim_has_clip(s_anim, ANIM_CLIP_TRIGGER)) {
        return;
    }
    uint32_t play_ms = anim_clip_duration_ms(s_anim, ANIM_CLIP_TRIGGER);
    s_trigger_active = true;
    s_anim_frame = 0;
    s_trigger_end = (uint32_t)(esp_timer_get_time() / 1000) + play_ms + s_trigger_hold_ms;
}

void ui_set_anim(const anim_blob_t *blob) { s_anim = blob; }

/* 场景色板：开=暖色，关=冷色 */
typedef struct {
    uint16_t bg;
    uint16_t body;
    uint16_t ring;
    uint16_t accent;
} palette_t;

static palette_t palette_for(bool on, int scene)
{
    static const palette_t on_p = {.bg = 0x0841, .body = 0xFC60, .ring = 0xFE40, .accent = 0xFFE0};
    static const palette_t off_p = {.bg = 0x0000, .body = 0x2C7F, .ring = 0x3B7F, .accent = 0x7C1F};
    palette_t p = on ? on_p : off_p;
    if (scene == 1) {
        p.body = on ? 0xE71C : 0x18E3;
    }
    return p;
}

static void draw_character(rd_band_t *b, uint32_t t_ms, const palette_t *p)
{
    int bob = (int)(sinf(t_ms / 700.0f) * 3.0f);
    int cx = 120, cy = 132 + bob;

    /* 尾鳍 */
    rd_band_disc(b, cx - 62, cy + 26, 8, p->accent);
    rd_band_disc(b, cx + 62, cy + 26, 8, p->accent);
    /* 头身 */
    rd_band_disc(b, cx, cy, 52, p->body);
    /* 头顶小鳍 */
    rd_band_disc(b, cx - 18, cy - 54, 11, p->accent);
    rd_band_disc(b, cx + 18, cy - 54, 11, p->accent);
    /* 眼睛：每 2.6s 眨一次 */
    bool blink = ((t_ms % 2600) < 110);
    int er = blink ? 1 : 6;
    rd_band_disc(b, cx - 20, cy - 6, er, 0x0000);
    rd_band_disc(b, cx + 20, cy - 6, er, 0x0000);
    /* 腮红 */
    rd_band_disc(b, cx - 38, cy + 10, 5, 0xF81F);
    rd_band_disc(b, cx + 38, cy + 10, 5, 0xF81F);
    /* 嘴（一条弧） */
    rd_band_arc(b, cx, cy + 4, 16, 13, 200, 340, 0x0000);
}

static void draw_ring(rd_band_t *b, uint32_t t_ms, const palette_t *p)
{
    /* 状态环：半径/线宽可配（KV），默认贴边细弧，尽量不压角色 */
    int lum = 100;
    if (s_pending) {
        lum = 60 + (int)(fabsf(sinf(t_ms / 500.0f)) * 40.0f);
    }
    uint16_t c = rd_lerp565(0x0000, p->ring, lum, 100);
    int r_out = s_layout.ring_r;
    int r_in = r_out - (s_layout.ring_w ? s_layout.ring_w : 1);
    if (r_in < 0) {
        r_in = 0;
    }
    rd_band_ring(b, 120, 120, r_out, r_in, c);

    /* 未入网状态点：角度/半径可配（0 度=12 点方向，顺时针） */
    if (!s_joined) {
        float a = s_layout.badge_angle * 0.0174533f;
        int bx = 120 + (int)(sinf(a) * s_layout.badge_r);
        int by = 120 - (int)(cosf(a) * s_layout.badge_r);
        rd_band_disc(b, bx, by, 4, (t_ms / 500) % 2 ? 0xF800 : 0x8000);
    }
}

static void render_frame(uint32_t t_ms)
{
    int band_rows = rd_display_band_rows();
    palette_t p = palette_for(s_on, s_scene);
    uint16_t bg = (s_bl_level == 0) ? 0x0000 : p.bg;

    /* 素材模式：每帧重置 QOI 解码状态，按 band 顺序流式解码（不占整帧内存） */
    bool use_anim = (s_anim != NULL) && (s_bl_level != 0);
    int clip = (s_trigger_active && anim_has_clip(s_anim, ANIM_CLIP_TRIGGER)) ? ANIM_CLIP_TRIGGER
                                                                             : ANIM_CLIP_IDLE;
    if (use_anim) {
        if (!anim_player_begin(&s_player, s_anim, clip, s_anim_frame)) {
            s_begin_fail++;
            use_anim = false;
        }
    }

    for (int y = 0; y < RD_DISPLAY_H; y += band_rows) {
        int idx = -1;
        uint16_t *buf = rd_display_acquire(&idx);
        if (!buf) {
            s_acquire_fail++;
            return;
        }

        if (use_anim) {
            int got = (s_anim->version == 3) ? anim_player_band_at(&s_player, buf, y, band_rows)
                                             : anim_player_band(&s_player, buf, band_rows);
            if (got != RD_DISPLAY_W * band_rows) {
                /* 帧数据不足：用底色补齐，避免花屏 */
                for (int i = got; i < RD_DISPLAY_W * band_rows; i++) {
                    buf[i] = bg;
                }
            }
        }

        rd_band_t band = {.px = buf, .stride = RD_DISPLAY_W, .y0 = y, .rows = band_rows};
        if (!use_anim) {
            rd_band_fill(&band, bg);
            if (s_bl_level != 0) {
                draw_character(&band, t_ms, &p);
            }
        }
        if (s_bl_level != 0) {
            draw_ring(&band, t_ms, &p);
        }
        rd_display_submit(idx, y, band_rows);
    }
    if (use_anim) {
        /* 按 clip 声明的 fps 推进，不要跟着渲染帧率跑（否则快放/慢放） */
        uint8_t cfps = anim_clip_fps(s_anim, clip);
        uint32_t nowm = (uint32_t)(esp_timer_get_time() / 1000);
        if (cfps == 0) {
            cfps = 15;
        }
        uint32_t step = 1000u / cfps;
        if (s_next_frame_ms == 0) {
            s_next_frame_ms = nowm + step;
        } else if ((int32_t)(nowm - s_next_frame_ms) >= 0) {
            s_anim_frame++;
            s_next_frame_ms += step;
            if ((int32_t)(nowm - s_next_frame_ms) > (int32_t)(step * 4)) {
                s_next_frame_ms = nowm + step; /* 落后太多就重新对齐 */
            }
        }
    }
}

static void ui_task(void *arg)
{
    (void)arg;
    uint32_t frame = 0;
    const uint32_t period_ms = 33; /* 30fps 设计点 */
    TickType_t last = xTaskGetTickCount();
    uint32_t fps_t0 = (uint32_t)(esp_timer_get_time() / 1000);
    uint32_t fps_frames = 0;

    while (true) {
        ui_evt_t evt;
        while (xQueueReceive(s_evt_q, &evt, 0) == pdTRUE) {
            switch (evt.type) {
            case UI_EVT_ONOFF:
                if (s_on != (evt.value != 0)) {
                    ui_fire_trigger();
                }
                s_on = evt.value;
                s_pending = evt.aux != 0;
                break;
            case UI_EVT_NET:
                s_joined = evt.value != 0;
                break;
            case UI_EVT_SCENE:
                s_scene = evt.value;
                break;
            case UI_EVT_ACTIVITY:
                if (s_screen_off) {
                    ui_wake();
                    ESP_LOGI(TAG, "wake on touch");
                } else {
                    s_last_activity_ms = (uint32_t)(esp_timer_get_time() / 1000);
                }
                break;
            default:
                break;
            }
        }

        /* 息屏：无操作超过 sleep_sec 且当前亮着 */
        uint32_t now_idle = (uint32_t)(esp_timer_get_time() / 1000);
        if (s_last_activity_ms == 0) {
            s_last_activity_ms = now_idle;
        }
        if (s_sleep_sec > 0 && !s_screen_off && (now_idle - s_last_activity_ms) > s_sleep_sec * 1000u) {
            rd_display_sleep(true);
            s_screen_off = true;
            s_bl_level = 0;
            ESP_LOGI(TAG, "sleep after %us idle", (unsigned)s_sleep_sec);
        }

        uint32_t t_render = (uint32_t)(esp_timer_get_time() / 1000);
        uint32_t now_t = (uint32_t)(esp_timer_get_time() / 1000);
        if (s_trigger_active && (int32_t)(now_t - s_trigger_end) >= 0) {
            s_trigger_active = false;
            s_anim_frame = 0;
            s_next_frame_ms = 0;
        }
        render_frame(now_t + frame);
        frame++;
        fps_frames++;

        /* 心跳：每 5s 打一次实际帧率（s3 验收用） */
        uint32_t now_ms2 = (uint32_t)(esp_timer_get_time() / 1000);
        if (now_ms2 - fps_t0 >= 5000) {
            ESP_LOGI(TAG, "fps=%.1f frames=%u anim=%u af=%d clip=%d acqfail=%u beginfail=%u state=%d pending=%d heap=%u",
                     (float)fps_frames * 1000.0f / (float)(now_ms2 - fps_t0), (unsigned)frame,
                     (unsigned)(s_anim ? 1 : 0), s_anim_frame, s_trigger_active ? ANIM_CLIP_TRIGGER : ANIM_CLIP_IDLE,
                     (unsigned)s_acquire_fail, (unsigned)s_begin_fail, (int)s_on, (int)s_pending,
                     (unsigned)esp_get_free_heap_size());
            fps_t0 = now_ms2;
            fps_frames = 0;
        }

        /* 关键：vTaskDelayUntil 在已经超期时会立即返回，连续超期 = 忙循环（饿死 IDLE → TWDT）。
           这里显式补足余量，且至少让出 1 tick，保证低优先级任务与 IDLE 能跑。 */
        uint32_t spent = (uint32_t)(esp_timer_get_time() / 1000) - t_render;
        if (spent < period_ms) {
            vTaskDelay(pdMS_TO_TICKS(period_ms - spent));
        } else {
            vTaskDelay(1);
        }
    }
}

bool ui_start(void)
{
    s_evt_q = xQueueCreate(8, sizeof(ui_evt_t));
    if (!s_evt_q) {
        return false;
    }
    if (xTaskCreate(ui_task, "ui", 4096, NULL, 3, NULL) != pdPASS) {
        return false;
    }
    ESP_LOGI(TAG, "ui task started (30fps)");
    return true;
}

bool ui_post(const ui_evt_t *evt)
{
    if (!s_evt_q || !evt) {
        return false;
    }
    return xQueueSend(s_evt_q, evt, pdMS_TO_TICKS(20)) == pdTRUE;
}