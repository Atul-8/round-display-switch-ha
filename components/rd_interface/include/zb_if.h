/* interface/zb_if.h — 业务层 → Zigbee 适配器契约（线程安全由适配器保证） */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

/* from_remote=true 表示来自网关/HA 下发；false 表示本地动作 */
typedef void (*rd_zb_onoff_cb_t)(bool on, bool from_remote);
typedef void (*rd_zb_net_cb_t)(bool joined);

esp_err_t rd_zb_start(rd_zb_onoff_cb_t onoff_cb, rd_zb_net_cb_t net_cb);

/* 停止协议栈并释放 802.15.4 射频（为 Wi-Fi 让路）。返回后 rd_zb_started()==false。 */
esp_err_t rd_zb_stop(void);

bool rd_zb_started(void);
bool rd_zb_joined(void);

/* 本地改变开关状态并上报（可从任意任务调用，内部加锁/排队）。 */
void rd_zb_report_onoff(bool on);

/* 恢复出厂：退网并清除 Zigbee 存储。 */
void rd_zb_factory_reset(void);

/* ---------------- 配网模式（上位机一键开关） ---------------- */
typedef struct {
    bool joined;         /* 已入网 */
    bool pairing;        /* 正在配网（steering 窗口内） */
    int tries;           /* 已重试次数 */
    int max_tries;       /* 窗口上限 */
    uint16_t short_addr; /* 入网后的短地址（未入网为 0） */
    uint16_t panid;
    uint8_t channel;
    uint64_t extpanid;   /* 网络唯一标识（64 位扩展 PAN ID） */
    uint16_t parent;     /* 父节点短地址（入网后） */
} rd_zb_pair_status_t;

/* 开始配网：已入网 → 先退网再找网；未入网 → 立即开始并重置重试计数 */
esp_err_t rd_zb_pair_start(void);

/* 停止配网：关掉重试窗口（已发起的扫描自行结束） */
void rd_zb_pair_stop(void);

/* 查询配网状态（任意任务可调用） */
rd_zb_pair_status_t rd_zb_pair_status(void);

/* 只扫描指定信道（0=全部 11~26）。用于"附近有多个网关"时锁定目标网络 */
void rd_zb_pair_set_channel(uint8_t ch);

/* 受信网络（extpan）：入网成功后自动记住；之后只接受这个网络，进错会自动退网重试 */
/* 主动扫描周围网络（结果通过串口打印 scan ... 行） */
esp_err_t rd_zb_scan(void);

/* 设备名（Basic 簇 ModelIdentifier）：不上电默认 dafeiyu-c5-sw-<MAC 后四位> */
void rd_zb_get_model(char *out, size_t n);
esp_err_t rd_zb_set_model(const char *name);

/* 自动配网：周期扫描，发现 permit join 立即入网 */
void rd_zb_pair_auto_start(void);
void rd_zb_pair_auto_stop(void);

uint64_t rd_zb_pair_trusted(void);
void rd_zb_pair_untrust(void);