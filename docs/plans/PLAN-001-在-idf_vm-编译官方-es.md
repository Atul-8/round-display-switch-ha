# PLAN-001 s1 基线锚定：VM 编译链路 + 实板探测 + 脚本固化

- **阶段**: s1（s1 基线锚定：VM 编译链路 + 实板探测 + 脚本固化）
- **日期**: 2026-12-03
- **会话**: session-8f24a25e-9ec4-4c57-ad51-2f8aa7709b39（宿主 session，完整上下文见会话日志）
- **研究**: .ai/research/RESEARCH-001-XIAO-ESP32-C5-+-.md
- **来源**: 计划模式审批后经 eai_plan_save 落盘

## 计划步骤

1. 在 idf_vm 编译官方 esp-zigbee-sdk on_off_light 示例（esp32c5），锁定 esp-zigbee-lib 版本并记录到 docs/BASELINE.md
   - 验收：ssh <build-host> 'bash -ic "get_idf >/dev/null; idf.py --version"' 输出 v6.1.1；示例 build 成功产出 bin；BASELINE.md 记录组件版本与 idf.py size 数据
2. 本机 esptool 探测串口（芯片/flash 容量/MAC），并烧录参考工程固件点亮圆屏与触摸自检
   - 验收：tools/flash-host.ps1 -Probe 输出 chip=esp32c5 与 flash 容量（期望 8MB）；烧参考固件后屏幕点亮、串口有触摸坐标日志
3. 固化 tools/build-vm.sh 与 tools/flash-host.ps1，对参考工程跑通一次「VM 编译→本机烧录」闭环
   - 验收：用脚本对参考工程完成一次「VM 编译→本机烧录」闭环，退出码 0 且 build 产物时间戳更新

## 备注 / 风险 / 验收

关键约束：编译在 Linux 构建机（ESP-IDF v6.1.1，共享盘挂载），烧录在本机。IDF 6.1.1 不在 esp-zigbee README 推荐版本内（推荐 5.5.6），但在官方 CI_LTS 覆盖内，故本步就是门禁；失败按 lib 2.0.5 → IDF 5.5.6 回退。若实板非 8MB，立即改分区方案。
