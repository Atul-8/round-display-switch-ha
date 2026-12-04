/* cfg_table.h — 配置项表（应用层） */
#pragma once

#include <stddef.h>

#include "cfg_service.h"

const cfg_item_t *cfg_table_items(void);
size_t cfg_table_count(void);