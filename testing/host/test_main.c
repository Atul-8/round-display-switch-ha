/* test_main.c — host 单测（gcc 直接编译，不依赖 IDF） */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "canvas.h"
#include "gesture.h"
#include "onoff.h"
#include "qoi.h"
#include "rd_kv.h"
#include "rd_types.h"

static int g_fail;
#define CHECK(cond, msg)                                     \
    do {                                                     \
        if (!(cond)) {                                       \
            printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, msg); \
            g_fail++;                                        \
        }                                                    \
    } while (0)

/* ---------------- gesture ---------------- */
static void test_gesture_double(void)
{
    gesture_t g;
    gesture_init(&g, NULL);
    rd_gesture_t ev[2];
    int n = 0;
    uint32_t t = 200;
    /* 第一击：按下 90ms */
    n += gesture_feed(&g, t, true, 120, 120, ev + n, 2);
    n += gesture_feed(&g, t + 90, false, 120, 120, ev + n, 2);
    /* 间隔 100ms 内第二击 */
    t += 190;
    n += gesture_feed(&g, t, true, 120, 120, ev + n, 2);
    n += gesture_feed(&g, t + 90, false, 120, 120, ev + n, 2);
    /* 超时冲刷 */
    n += gesture_feed(&g, t + 90 + 400, false, 120, 120, ev + n, 2);
    CHECK(n == 1, "double: exactly one event");
    CHECK(n >= 1 && ev[0] == RD_GESTURE_DOUBLE, "double: event is DOUBLE");
}

static void test_gesture_single(void)
{
    gesture_t g;
    gesture_init(&g, NULL);
    rd_gesture_t ev[2];
    int n = 0;
    n += gesture_feed(&g, 200, true, 120, 120, ev + n, 2);
    n += gesture_feed(&g, 290, false, 120, 120, ev + n, 2);
    n += gesture_feed(&g, 700, false, 120, 120, ev + n, 2);
    CHECK(n == 1 && ev[0] == RD_GESTURE_TAP, "single: TAP");
}

static void test_gesture_triple(void)
{
    gesture_t g;
    gesture_init(&g, NULL);
    rd_gesture_t ev[2];
    int n = 0;
    uint32_t t = 200;
    for (int i = 0; i < 3; i++) {
        n += gesture_feed(&g, t, true, 120, 120, ev + n, 2);
        n += gesture_feed(&g, t + 80, false, 120, 120, ev + n, 2);
        t += 180;
    }
    CHECK(n == 1 && ev[0] == RD_GESTURE_TRIPLE, "triple: TRIPLE");
}

static void test_gesture_long(void)
{
    gesture_t g;
    gesture_init(&g, NULL);
    rd_gesture_t ev[2];
    int n = 0;
    n += gesture_feed(&g, 200, true, 120, 120, ev + n, 2);
    n += gesture_feed(&g, 1000, true, 120, 120, ev + n, 2); /* 800ms 仍按住 */
    CHECK(n == 1 && ev[0] == RD_GESTURE_LONG, "long: LONG on hold");
}

static void test_gesture_drag(void)
{
    gesture_t g;
    gesture_init(&g, NULL);
    rd_gesture_t ev[2];
    int n = 0;
    n += gesture_feed(&g, 200, true, 100, 100, ev + n, 2);
    n += gesture_feed(&g, 250, true, 160, 100, ev + n, 2); /* 拖动 60px */
    n += gesture_feed(&g, 300, false, 160, 100, ev + n, 2);
    n += gesture_feed(&g, 800, false, 160, 100, ev + n, 2);
    CHECK(n == 0, "drag: no gesture");
}

static void test_gesture_boot_guard(void)
{
    gesture_t g;
    gesture_init(&g, NULL);
    rd_gesture_t ev[2];
    int n = 0;
    n += gesture_feed(&g, 10, true, 120, 120, ev + n, 2); /* 上电即按住 */
    n += gesture_feed(&g, 20, false, 120, 120, ev + n, 2);
    n += gesture_feed(&g, 900, false, 120, 120, ev + n, 2);
    CHECK(n == 0, "boot guard: no tap at power-on");
}

/* ---------------- qoi ---------------- */
static void test_qoi_decode(void)
{
    /* 2x2 RGBA: red, green, blue, white（全用 RGBA op，最直白） */
    static const uint8_t blob[] = {
        'q', 'o', 'i', 'f', 0, 0, 0, 2, 0, 0, 0, 2, 4, 0,
        0xFF, 255, 0,   0,   255,
        0xFF, 0,   255, 0,   255,
        0xFF, 0,   0,   255, 255,
        0xFF, 255, 255, 255, 255,
        0, 0, 0, 0, 0, 0, 0, 1,
    };
    qoi_dec_t d;
    CHECK(qoi_dec_init(&d, blob, sizeof(blob)), "qoi: header parses");
    uint16_t px[4] = {0};
    int n = qoi_dec_read(&d, px, 4);
    CHECK(n == 4, "qoi: 4 pixels");
    CHECK(px[0] == 0xF800, "qoi: red == F800");
    CHECK(px[1] == 0x07E0, "qoi: green == 07E0");
    CHECK(px[2] == 0x001F, "qoi: blue == 001F");
    CHECK(px[3] == 0xFFFF, "qoi: white == FFFF");
}

static void test_qoi_run(void)
{
    /* 2x1 全红：RGBA red + RUN(0xC0 → run=0 → 共 2 像素) */
    static const uint8_t blob[] = {
        'q', 'o', 'i', 'f', 0, 0, 0, 2, 0, 0, 0, 1, 3, 0,
        0xFF, 255, 0, 0, 255,
        0xC0,
        0, 0, 0, 0, 0, 0, 0, 1,
    };
    qoi_dec_t d;
    CHECK(qoi_dec_init(&d, blob, sizeof(blob)), "qoi run: header");
    uint16_t px[4] = {0};
    int n = qoi_dec_read(&d, px, 4);
    CHECK(n == 2, "qoi run: 2 pixels");
    CHECK(px[0] == 0xF800 && px[1] == 0xF800, "qoi run: both red");
}

/* 回归：RUN 跨段读取不能丢像素（band 渲染按 9600 像素分段，跨带 RUN 是常态） */
static void test_qoi_chunked(void)
{
    /* 10x4 图：一行红（RUN 26 次，跨段）+ 其余蓝，构造跨段 RUN */
    const int W = 10, H = 4;
    static uint8_t blob[14 + 8 + 512];
    size_t n = 0;
    const char *magic = "qoif";
    memcpy(blob, magic, 4);
    n = 4;
    blob[n++] = 0; blob[n++] = 0; blob[n++] = 0; blob[n++] = W;
    blob[n++] = 0; blob[n++] = 0; blob[n++] = 0; blob[n++] = H;
    blob[n++] = 3;
    blob[n++] = 0;
    /* 全图红色：RGBA 一次 + RUN 62（39 个像素remainder 需要多个 RUN） */
    blob[n++] = 0xFE; blob[n++] = 255; blob[n++] = 0; blob[n++] = 0;
    blob[n++] = 0xC0 | 61; /* 再重复 61 次，共 62 像素 */
    blob[n++] = 0xC0 | 30; /* 再 31 像素，共 93 像素 */
    /* 剩余 40-93 => 已是 4*10=40，实际只解 40 个即停 */
    memset(blob + n, 0, 7);
    blob[n + 7] = 1;
    n += 8;

    qoi_dec_t full;
    CHECK(qoi_dec_init(&full, blob, n), "chunk: init full");
    uint16_t a[40] = {0};
    int na = qoi_dec_read(&full, a, 40);
    CHECK(na == 40, "chunk: full decode 40 px");

    qoi_dec_t part;
    CHECK(qoi_dec_init(&part, blob, n), "chunk: init part");
    uint16_t b[40] = {0};
    int got = 0;
    while (got < 40) {
        int k = qoi_dec_read(&part, b + got, 7); /* 故意用非整除段长 */
        if (k <= 0) {
            break;
        }
        got += k;
    }
    CHECK(got == 40, "chunk: chunked decode 40 px");
    CHECK(memcmp(a, b, sizeof(a)) == 0, "chunk: chunked == full (no lost pixels)");
}
/* ---------------- onoff ---------------- */
static void test_onoff_flow(void)
{
    onoff_t o;
    onoff_init(&o, false);
    CHECK(!onoff_state(&o), "onoff: starts off");
    CHECK(onoff_toggle(&o, 0), "onoff: toggle accepted");
    CHECK(onoff_display_state(&o), "onoff: optimistic display on");
    onoff_remote_update(&o, true);
    CHECK(onoff_state(&o) && !o.pending, "onoff: confirmed on");

    /* 未确认 → 重发 → 超时回滚 */
    CHECK(onoff_toggle(&o, 1000), "onoff: toggle to off accepted");
    bool rolled = false;
    CHECK(!onoff_tick(&o, 1100, &rolled), "onoff: waiting at 100ms");
    CHECK(!onoff_tick(&o, 1400, &rolled), "onoff: retried at 400ms, no rollback");
    CHECK(!onoff_tick(&o, 1900, &rolled), "onoff: still pending at 900ms");
    CHECK(onoff_tick(&o, 3100, &rolled), "onoff: gives up at 2.1s");
    CHECK(rolled == true, "onoff: rolled back to true");
}

/* ---------------- canvas ---------------- */
static void test_canvas_ring(void)
{
    uint16_t buf[20 * 20];
    rd_band_t b = {.px = buf, .stride = 20, .y0 = 10, .rows = 20};
    rd_band_fill(&b, 0);
    rd_band_ring(&b, 10, 20, 9, 6, 0xFFFF);
    int lit = 0;
    for (int i = 0; i < 400; i++) {
        if (buf[i]) {
            lit++;
        }
    }
    /* 环面积 π(9²-6²)≈141，band 只覆盖下半部，粗略校验 */
    CHECK(lit > 50 && lit < 160, "canvas: ring pixel count in range");
    /* 圆心处不应被填充 */
    CHECK(buf[(20 - 10) * 20 + 10] == 0, "canvas: ring hollow center");
}

/* 可扩展键值池：默认值 / 未知 id 前向兼容 / 序列化往返 */
static void test_kv_pool(void)
{
    rd_kv_table_t t;
    rd_kv_clear(&t);
    rd_kv_seed_defaults(&t);
    uint32_t v = 0;
    CHECK(rd_kv_get(&t, RD_KV_TRIGGER_HOLD_SEC, &v) && v == 3, "kv: default hold=3");
    CHECK(rd_kv_set(&t, RD_KV_TRIGGER_HOLD_SEC, 7), "kv: set hold=7");
    CHECK(rd_kv_get(&t, RD_KV_TRIGGER_HOLD_SEC, &v) && v == 7, "kv: read back 7");
    CHECK(rd_kv_set(&t, 0x00FF, 0xDEAD), "kv: add unknown id");
    uint8_t buf[200];
    int n = rd_kv_serialize(&t, buf, sizeof(buf));
    CHECK(n > 0, "kv: serialize");
    rd_kv_table_t r;
    CHECK(rd_kv_deserialize(&r, buf, n), "kv: deserialize");
    CHECK(r.count == t.count, "kv: entry count preserved");
    CHECK(rd_kv_get(&r, 0x00FF, &v) && v == 0xDEAD, "kv: unknown id preserved");
    CHECK(rd_kv_get(&r, RD_KV_TRIGGER_HOLD_SEC, &v) && v == 7, "kv: known id preserved");
}

int main(void)
{
    printf("== host tests ==\n");
    test_gesture_double();
    test_gesture_single();
    test_gesture_triple();
    test_gesture_long();
    test_gesture_drag();
    test_gesture_boot_guard();
    test_qoi_decode();
    test_qoi_run();
    test_qoi_chunked();
    test_onoff_flow();
    test_canvas_ring();
    test_kv_pool();
    if (g_fail) {
        printf("== FAILED: %d ==\n", g_fail);
        return 1;
    }
    printf("== ALL PASS ==\n");
    return 0;
}