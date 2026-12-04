# PLAN-007 s7 无线电时分切换：Zigbee ⇄ Wi-Fi 独占切换 + 并发共存 + ESPHome 变体

- **阶段**: s7（s7 无线电时分切换：Zigbee ⇄ Wi-Fi 独占切换 + 并发共存 + ESPHome 变体）
- **日期**: 2026-12-03
- **会话**: session-8f24a25e-9ec4-4c57-ad51-2f8aa7709b39（宿主 session，完整上下文见会话日志）
- **研究**: .ai/research/RESEARCH-001-XIAO-ESP32-C5-+-.md
- **来源**: 计划模式审批后经 eai_plan_save 落盘

## 计划步骤

1. 实现 radio_mux 独占切换状态机（esp_zigbee_stop/deinit ↔ esp_wifi_start/stop）并实测切换与 rejoin 耗时
   - 验收：真机串口打印 Zigbee stop→Wi-Fi up→Wi-Fi down→Zigbee start 全链路，切换 ≤3s；回到 Zigbee 后 ≤10s rejoin 且 ZHA 实体恢复可用
2. 实现 Wi-Fi 配网/维护门户（AP + 极简 Web 页），门户期间强制关 Zigbee
   - 验收：配网门户期手机可连 AP 并打开页面；门户期间无 Zigbee 丢包日志；退出门户自动回 Zigbee
3. 实现并发共存模式（COEX + Zigbee ZED + rx_on_when_idle）并做 30 分钟成功率验证
   - 验收：并发模式下 Wi-Fi 常连 30 分钟，Zigbee 上报/下发成功率 ≥99%（ZED），日志无 coex 断言；Router+Wi-Fi 并发的不稳定已被实测记录并写进 ERR/META
4. 评估并产出 ESPHome 编译期变体（或记录其不支持 C5 的边界）
   - 验收：ESPHome 变体：能编译并烧录出可连 WiFi/MQTT 的固件则通过；若 esp32 组件不支持 C5 的 802.15.4，则产出书面边界结论（支持矩阵 + 替代方案）并登记 REQ

## 备注 / 风险 / 验收

API 依据（已核实 include/esp_zigbee.h：esp_zigbee_init/deinit/start(autostart)/stop/is_started）。约束（官方 coex 表）：Wi-Fi STA + Zigbee ED = Y；Wi-Fi STA + Router = C1；SoftAP beacon + Router = X。因此独占切换用 ZR 无风险；并发共存必须 ED + rx_on_when_idle。切换成本要实测（deinit→init 的堆与时间），若过慢则退化为「只 stop Wi-Fi，Zigbee 保持 start」。ESPHome 优先级最低。
