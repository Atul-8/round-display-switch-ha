/*
 * touch_chsc6x.c ?CHSC6X(0x2E) / CST816S(0x15) 轮询式触摸? *
 * 报点格式? 字节）：buf[0]==0x01 表示按下，x=buf[2]，y=buf[4]? * INT(GPIO12) 低有效：高电平直接跳?I2C，省总线时间? */
#include "touch_if.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "rd_touch";

#define PIN_SDA 23
#define PIN_SCL 24
#define PIN_INT 12
#define I2C_HZ 100000
#define I2C_TIMEOUT_MS 30
#define ADDR_CHSC6X 0x2E
#define ADDR_CST816S 0x15

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_dev;
static bool s_ready;
static uint8_t s_addr;
static int64_t s_last_touch_us;
static int64_t s_last_packet_us;
static bool s_pressed;
static int s_press_cnt;   /* 连续按下采样次数（去抖） */
static int s_release_cnt; /* 连续抬起采样次数（去抖） */
static int s_x, s_y;

esp_err_t rd_touch_init(void)
{
    if (s_ready || s_dev) {
        return ESP_OK;
    }

    gpio_config_t int_cfg = {
        .pin_bit_mask = 1ULL << PIN_INT,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&int_cfg);

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_SDA,
        .scl_io_num = PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&bus_cfg, &s_bus);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "i2c bus init failed: %s", esp_err_to_name(err));
        return err;
    }

    /* CHSC6X 上电后可能晚 100~300ms 才应答：重试若干次；仍失败则返回错误（触摸任务会再试?*/
    const uint8_t candidates[] = {ADDR_CHSC6X, ADDR_CST816S};
    for (int attempt = 0; attempt < 5; attempt++) {
        for (size_t i = 0; i < sizeof(candidates); i++) {
            i2c_device_config_t dev_cfg = {
                .dev_addr_length = I2C_ADDR_BIT_LEN_7,
                .device_address = candidates[i],
                .scl_speed_hz = I2C_HZ,
            };
            i2c_master_dev_handle_t dev = NULL;
            if (i2c_master_bus_add_device(s_bus, &dev_cfg, &dev) != ESP_OK) {
                continue;
            }
            uint8_t buf[5] = {0};
            if (i2c_master_receive(dev, buf, sizeof(buf), I2C_TIMEOUT_MS) == ESP_OK) {
                s_dev = dev;
                s_addr = candidates[i];
                s_ready = true;
                s_last_touch_us = esp_timer_get_time();
                ESP_LOGI(TAG, "touch controller 0x%02X on SDA=%d SCL=%d after %d ms (first read %02x %02x %02x %02x %02x)",
                         s_addr, PIN_SDA, PIN_SCL, attempt * 100, buf[0], buf[1], buf[2], buf[3], buf[4]);
                return ESP_OK;
            }
            i2c_master_bus_rm_device(dev);
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    ESP_LOGW(TAG, "no touch controller found (0x2E/0x15)");
    return ESP_ERR_NOT_FOUND;
}

bool rd_touch_ready(void) { return s_ready; }

bool rd_touch_poll(int *x, int *y)
{
    if (!s_ready) {
        return false;
    }
    /* INT 高 = 没有触摸（快路径，省 I2C） */
    if (gpio_get_level(PIN_INT) != 0) {
        s_pressed = false;
        return false;
    }

    uint8_t buf[5] = {0};
    if (i2c_master_receive(s_dev, buf, sizeof(buf), I2C_TIMEOUT_MS) != ESP_OK) {
        return s_pressed; /* 总线抖动：保持上次稳定态，不造出假释放 */
    }
    if (buf[0] == 0x01) {
        s_x = (buf[2] > 239) ? 239 : buf[2];
        s_y = (buf[4] > 239) ? 239 : buf[4];
        s_pressed = true;
        s_last_packet_us = esp_timer_get_time();
    } else if (s_pressed) {
        /* CHSC6X 只在"有变化"时报点：按住期间不再回按下包，但 INT 仍低。
           超过 3s 没有合法报点则判手指离开（防 INT 卡死）。 */
        if ((esp_timer_get_time() - s_last_packet_us) > 3000000LL) {
            s_pressed = false;
            return false;
        }
    }

    if (s_pressed) {
        s_last_touch_us = esp_timer_get_time();
        if (x) {
            *x = s_x;
        }
        if (y) {
            *y = s_y;
        }
    }
    return s_pressed;
}

uint32_t rd_touch_idle_ms(void)
{
    int64_t now = esp_timer_get_time();
    if (now <= s_last_touch_us) {
        return 0;
    }
    return (uint32_t)((now - s_last_touch_us) / 1000);
}