/* config_nvs.c — 配置持久化（NVS blob，带 magic/version 校验） */
#include "config_if.h"

#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "rd_cfg";
#define NVS_NS "rdcfg"
#define NVS_KEY "cfg"

static rd_config_t s_cfg;
static rd_kv_table_t s_kv;
#define NVS_KEY_KV "kv"

const rd_config_t *rd_config_get(void) { return &s_cfg; }

/* ---------------- 可扩展键值池 ---------------- */
static esp_err_t kv_save(void)
{
    uint8_t buf[8 + RD_KV_MAX * RD_KV_BYTES];
    int n = rd_kv_serialize(&s_kv, buf, (int)sizeof(buf));
    if (n <= 0) {
        return ESP_ERR_INVALID_SIZE;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(h, NVS_KEY_KV, buf, (size_t)n);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

static void kv_load(void)
{
    nvs_handle_t h;
    rd_kv_clear(&s_kv);
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        uint8_t buf[8 + RD_KV_MAX * RD_KV_BYTES];
        size_t len = sizeof(buf);
        if (nvs_get_blob(h, NVS_KEY_KV, buf, &len) == ESP_OK) {
            if (!rd_kv_deserialize(&s_kv, buf, (int)len)) {
                ESP_LOGW(TAG, "kv blob invalid, reseeding");
                rd_kv_clear(&s_kv);
            }
        }
        nvs_close(h);
    }
    int before = s_kv.count;
    rd_kv_seed_defaults(&s_kv);
    if (s_kv.count != before) {
        kv_save();
    }
    ESP_LOGI(TAG, "kv loaded: %u entries", s_kv.count);
}

uint32_t rd_kv_u32(uint16_t id, uint32_t fallback)
{
    uint32_t v = fallback;
    return rd_kv_get(&s_kv, id, &v) ? v : fallback;
}

esp_err_t rd_kv_store_u32(uint16_t id, uint32_t value)
{
    if (!rd_kv_set(&s_kv, id, value)) {
        return ESP_ERR_NO_MEM;
    }
    return kv_save();
}

const rd_kv_table_t *rd_kv_all(void) { return &s_kv; }

esp_err_t rd_config_load(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        rd_config_defaults(&s_cfg);
        return err;
    }
    size_t len = sizeof(s_cfg);
    err = nvs_get_blob(h, NVS_KEY, &s_cfg, &len);
    nvs_close(h);
    if (err != ESP_OK || len != sizeof(s_cfg) || !rd_config_valid(&s_cfg)) {
        ESP_LOGI(TAG, "no valid config (%s), writing defaults", esp_err_to_name(err));
        rd_config_defaults(&s_cfg);
        esp_err_t werr = rd_config_update(&s_cfg);
        kv_load(); /* 配置被重置也要把键值池恢复起来 */
        return werr;
    }
    ESP_LOGI(TAG, "config loaded: mode=%u persist=%u fps=%u binds=%u", s_cfg.output_mode,
             s_cfg.persist_policy, s_cfg.anim_fps, s_cfg.gesture_count);
    kv_load();
    return ESP_OK;
}

esp_err_t rd_config_update(const rd_config_t *cfg)
{
    if (!rd_config_valid(cfg)) {
        return ESP_ERR_INVALID_ARG;
    }
    s_cfg = *cfg;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(h, NVS_KEY, &s_cfg, sizeof(s_cfg));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

void rd_config_reset_defaults(void) { rd_config_defaults(&s_cfg); }