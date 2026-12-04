# PLAN-008 最简动画自定义上传：上位机打包 + 烧 anim 分区

- **阶段**: s6（最简动画自定义上传：上位机打包 + 烧 anim 分区）
- **日期**: 2026-12-04
- **会话**: session-8f24a25e-9ec4-4c57-ad51-2f8aa7709b39（宿主 session，完整上下文见会话日志）
- **来源**: 计划模式审批后经 eai_plan_save 落盘

## 计划步骤

1. 新增 tools/anim_apply.py：调用 pack_anim_v3 生成 ANIM 包，再用 esptool 写入 0x311000，带进度输出
   - 验收：运行 `python tools/anim_apply.py --idle docs/空闲时间.gif --pressed docs/触发开关.gif` 返回 0，日志显示打包产物大小与 esptool `Hash of data verified`
2. 上位机 host_panel 增加「图案 / 动画」页：两个文件选择 + fps/缩放 + 一键生成并烧录 + 日志
   - 验收：上位机「图案 / 动画」页选两个文件点「生成并烧录」后，日志出现 `Hash of data verified`，且设备 state 输出 `clips=idle=1 trigger=1`
3. 真机验收：替换素材后设备显示新图案、双击显示按下图案、断电重上电保持一致
   - 验收：断电重上电后设备仍显示新素材（不依赖任何 RAM 态）

## 备注 / 风险 / 验收

约束：不动设备固件、不改 ANIM 格式、不引入串口在线传输（已验证 25KB/s 不达标，且曾导致控制台卡死）。素材大小上限 0x4EF000（约 4.93MB），脚本需在超限时明确报错。
