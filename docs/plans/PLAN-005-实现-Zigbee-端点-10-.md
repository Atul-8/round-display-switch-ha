# PLAN-005 s5 Zigbee 集成：端点接入 + ZHA 双向同步 + 延迟压测

- **阶段**: s5（s5 Zigbee 集成：端点接入 + ZHA 双向同步 + 延迟压测）
- **日期**: 2026-12-03
- **会话**: session-8f24a25e-9ec4-4c57-ad51-2f8aa7709b39（宿主 session，完整上下文见会话日志）
- **研究**: .ai/research/RESEARCH-001-XIAO-ESP32-C5-+-.md
- **来源**: 计划模式审批后经 eai_plan_save 落盘

## 计划步骤

1. 实现 Zigbee 端点 10 / 0x010A / OnOff server + StartUpOnOff，ZHA 出现 switch 实体
   - 验收：ZHA 中出现 switch.* 实体，端点 10 / device id 0x010A / modelId 与实现一致，可读写开关状态
2. 实现手势→Zigbee 事件桥（任务队列）与乐观更新/超时回滚
   - 验收：双击后 HA 实体状态变化；HA 下发 On/Off 后屏状态 ≤150ms 跟随；断网时屏显示未同步但本地仍可切
3. 延迟统计与 1000 次切换压测，产出性能报告
   - 验收：统计报告：设备侧上报入空口 ≤50ms、HA 中位 ≤200ms/P90 ≤300ms、1000 次连续切换无 assert 与重启

## 备注 / 风险 / 验收

端点 10 + 0x010A + OnOff(0x0006) server + StartUpOnOff(0x4003) → ZHA 免 converter。跨任务调 Zigbee API 必须 esp_zigbee_task_queue_post()（SDK 明确非线程安全）。角色 ZCZR 以 Router 入网，不初始化 Wi-Fi/BLE。
