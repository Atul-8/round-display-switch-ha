# PLAN-006 s6 长寿命与交付：换素材/息屏策略/soak/文档合规

- **阶段**: s6（s6 长寿命与交付：换素材/息屏策略/soak/文档合规）
- **日期**: 2026-12-03
- **会话**: session-8f24a25e-9ec4-4c57-ad51-2f8aa7709b39（宿主 session，完整上下文见会话日志）
- **研究**: .ai/research/RESEARCH-001-XIAO-ESP32-C5-+-.md
- **来源**: 计划模式审批后经 eai_plan_save 落盘

## 计划步骤

1. 实现换素材流程（重烧 anim 分区）与背光/息屏/内容位移策略
   - 验收：esptool 写 anim 分区后设备播放新动画且未重编 app；30s 降亮/120s 息屏、触摸 <50ms 唤醒；200 次息屏-唤醒无花屏
2. 24h soak + 冷启动 100 次 + 断网 rejoin 验证
   - 验收：soak 日志无 error、帧率不回退 >10%；冷启动 100/100 成功；关协调器 5min 后 ≤60s 自动 rejoin
3. 产出 README/BASELINE/ASSETS/THIRD_PARTY_NOTICES 与最终验收报告
   - 验收：README/BASELINE/ASSETS/THIRD_PARTY_NOTICES 齐备，许可与素材授权逐项登记

## 备注 / 风险 / 验收

背光走 LEDC；息屏必须 DISPOFF+SLPIN 与 SLPOUT+DISPON 对称处理；GC9A01 是 TFT 无烧屏，但要防 image sticking（内容周期位移）。
