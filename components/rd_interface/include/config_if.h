/* interface/config_if.h — 配置持久化契约 */
#pragma once

#include "esp_err.h"
#include "cfg_service.h"
#include "rd_kv.h"
#include "rd_types.h"

esp_err_t rd_config_load(void); /* 首次运行写默认值并落盘 */
const rd_config_t *rd_config_get(void);
esp_err_t rd_config_update(const rd_config_t *cfg); /* 校验 + 落盘 + 生效 */
void rd_config_reset_defaults(void);

/* ---- 可扩展自恢复键值池（NVS，掉电恢复；加需求只加 id） ---- */
uint32_t rd_kv_u32(uint16_t id, uint32_t fallback);
esp_err_t rd_kv_store_u32(uint16_t id, uint32_t value);
const rd_kv_table_t *rd_kv_all(void);