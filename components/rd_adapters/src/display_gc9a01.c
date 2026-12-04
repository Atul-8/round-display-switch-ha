/*
 * display_gc9a01.c ?SPI2 + esp_lcd + GC9A01 官方组件，条带双缓冲直出? *
 * 引脚（XIAO ESP32-C5 + Round Display，与参考工程一致）? *   CS=0  DC=7  BL=11  SCK=8  MOSI=10   PCLK=40MHz
 * 缓冲? × (240×40×2B)=19,200B，必须内?DMA RAM（PSRAM ?SPI-DMA 有已知风险）? */
#include "display_if.h"

#include <string.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_check.h"
#include "driver/spi_master.h"
#include "esp_lcd_gc9a01.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "rd_disp";

#define PIN_CS 0
#define PIN_DC 7
#define PIN_BL 11
#define PIN_SCK 8
#define PIN_MOSI 10
#define PCLK_HZ (40 * 1000 * 1000)

#define BAND_ROWS 40
#define BAND_PX (RD_DISPLAY_W * BAND_ROWS)
#define BAND_BYTES (BAND_PX * 2)
#define NBUF 2

static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_panel_handle_t s_panel;
static uint16_t *s_buf[NBUF];
static QueueHandle_t s_free_idx;
static QueueHandle_t s_inflight_idx;
static volatile bool s_ready;
static int s_bl_level = 100;

static bool IRAM_ATTR on_color_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *edata,
                                    void *user_ctx)
{
    int idx = -1;
    BaseType_t hp = pdFALSE;
    if (xQueueReceiveFromISR(s_inflight_idx, &idx, &hp) == pdTRUE) {
        xQueueSendFromISR(s_free_idx, &idx, &hp);
    }
    return hp == pdTRUE;
}

esp_err_t rd_display_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    for (int i = 0; i < NBUF; i++) {
        s_buf[i] = heap_caps_malloc(BAND_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        if (!s_buf[i]) {
            ESP_LOGE(TAG, "band buffer alloc failed");
            return ESP_ERR_NO_MEM;
        }
    }
    s_free_idx = xQueueCreate(NBUF, sizeof(int));
    s_inflight_idx = xQueueCreate(NBUF + 2, sizeof(int));
    for (int i = 0; i < NBUF; i++) {
        xQueueSend(s_free_idx, &i, 0);
    }

    spi_bus_config_t bus_cfg = {
        .mosi_io_num = PIN_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = PIN_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = BAND_BYTES,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus_cfg, SPI_DMA_CH_AUTO), TAG, "spi bus");

    esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = PIN_CS,
        .dc_gpio_num = PIN_DC,
        .spi_mode = 0,
        .pclk_hz = PCLK_HZ,
        .trans_queue_depth = 4,
        .on_color_trans_done = on_color_done,
        .user_ctx = NULL,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &s_io),
                        TAG, "panel io");

    gc9a01_vendor_config_t vendor = {.init_cmds = NULL, .init_cmds_size = 0};
    esp_lcd_panel_dev_config_t dev_cfg = {
        .reset_gpio_num = -1,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR,
        .bits_per_pixel = 16,
        .flags = {.reset_active_high = 0},
        .vendor_config = &vendor,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_gc9a01(s_io, &dev_cfg, &s_panel), TAG, "gc9a01");

    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(s_panel), TAG, "reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(s_panel), TAG, "init");
    esp_lcd_panel_invert_color(s_panel, true);
    esp_lcd_panel_disp_on_off(s_panel, true);

    gpio_config_t bl = {
        .pin_bit_mask = 1ULL << PIN_BL,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&bl);
    gpio_set_level(PIN_BL, 0);



    s_ready = true;
    ESP_LOGI(TAG, "GC9A01 ready: SPI2 %d MHz, band %dx%d, %d x %d B DMA", PCLK_HZ / 1000000,
             RD_DISPLAY_W, BAND_ROWS, NBUF, BAND_BYTES);
    return ESP_OK;
}

bool rd_display_ready(void) { return s_ready; }
int rd_display_band_rows(void) { return BAND_ROWS; }

uint16_t *rd_display_acquire(int *idx)
{
    int i = 0;
    if (xQueueReceive(s_free_idx, &i, pdMS_TO_TICKS(200)) != pdTRUE) {
        return NULL;
    }
    if (idx) {
        *idx = i;
    }
    return s_buf[i];
}

void rd_display_submit(int idx, int y0, int rows)
{
    if (!s_ready || idx < 0 || idx >= NBUF) {
        return;
    }
    /* GC9A01 要大端像素：主机小端存储，提交前做一次字节交?*/
    uint16_t *px = s_buf[idx];
    int n = RD_DISPLAY_W * rows;
    for (int i = 0; i < n; i++) {
        px[i] = (uint16_t)((px[i] >> 8) | (px[i] << 8));
    }
    xQueueSend(s_inflight_idx, &idx, portMAX_DELAY);
    esp_err_t err = esp_lcd_panel_draw_bitmap(s_panel, 0, y0, RD_DISPLAY_W, y0 + rows, px);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "draw_bitmap(%d,%d) failed: %s", y0, rows, esp_err_to_name(err));
        int dropped;
        xQueueReceive(s_inflight_idx, &dropped, 0);
        xQueueSend(s_free_idx, &idx, 0);
    }
}

void rd_display_wait_idle(void)
{
    /* 所有缓冲都回到 free 队列即视为空?*/
    int idx;
    for (int i = 0; i < NBUF; i++) {
        if (xQueueReceive(s_free_idx, &idx, pdMS_TO_TICKS(500)) == pdTRUE) {
            xQueueSend(s_free_idx, &idx, 0);
        }
    }
}

bool rd_display_backlight_on(void) { return s_bl_level > 0; }

/* 注意：GPIO11 在 ESP32-C5 上不能做 LEDC（`ledc: GPIO 11 is not usable`），
   所以背光只有开/关两档，没有模拟调光。降亮策略退化为"息屏"。 */
void rd_display_backlight_level(int pct)
{
    s_bl_level = (pct > 0) ? 100 : 0;
    gpio_set_level(PIN_BL, s_bl_level > 0 ? 1 : 0);
}

void rd_display_backlight(bool on) { rd_display_backlight_level(on ? 100 : 0); }

int rd_display_backlight_level_get(void) { return s_bl_level; }

static bool s_sleeping;

void rd_display_sleep(bool on)
{
    if (!s_ready || on == s_sleeping) {
        return;
    }
    if (on) {
        rd_display_backlight_level(0);
        esp_lcd_panel_disp_on_off(s_panel, false);
        esp_lcd_panel_io_tx_param(s_io, 0x10, NULL, 0); /* SLPIN */
        vTaskDelay(pdMS_TO_TICKS(120));
    } else {
        esp_lcd_panel_io_tx_param(s_io, 0x11, NULL, 0); /* SLPOUT */
        vTaskDelay(pdMS_TO_TICKS(120));
        esp_lcd_panel_disp_on_off(s_panel, true);
        rd_display_backlight_level(100);
    }
    s_sleeping = on;
    ESP_LOGI(TAG, "panel %s", on ? "sleep" : "wake");
}

bool rd_display_is_sleeping(void) { return s_sleeping; }
esp_err_t rd_display_set_invert(bool on)
{
    if (!s_panel) {
        return ESP_ERR_INVALID_STATE;
    }
    return esp_lcd_panel_invert_color(s_panel, on);
}

esp_err_t rd_display_set_bgr(bool bgr)
{
    if (!s_io) {
        return ESP_ERR_INVALID_STATE;
    }
    /* MADCTL(0x36)：bit3 = BGR 顺序；圆屏不需要 mirror/swap */
    uint8_t madctl = bgr ? 0x08 : 0x00;
    return esp_lcd_panel_io_tx_param(s_io, 0x36, &madctl, 1);
}