# TODO — 任务清单

> 单一任务事实源。规范见 AGENTS.md「任务流水线」。
> 流水线：计划模式审批 → `eai_plan_save` 落盘 `docs/plans/` + 自动登记任务 → `eai_issue sync` 同步 git issues → `/eai-go <stage>` 阶段性调度。
> 行格式：`- [ ] T-001 [stage:s1] 任务描述 (#12) @session:01a05cc8`
> 由 eai_todo 工具维护；请勿手工编辑任务行（阶段定义可手工编辑）。

## 阶段定义

<!-- 每行一个阶段；eai_plan_save 保存计划后自动回写 plan 引用 -->
- s0: 框架与环境
- s1: 基线锚定：VM 编译链路 + 实板探测 + 脚本固化 <!-- plan:docs/plans/PLAN-001-在-idf_vm-编译官方-es.md -->
- s2: 仓库骨架：七层结构 + 8MB 分区 + 显示触摸移植 + host 测试 <!-- plan:docs/plans/PLAN-002-建立七层目录骨架与-CMake-.md -->
- s3: 动画运行时：资产管线 + QOI 流式播放 ≥20fps <!-- plan:docs/plans/PLAN-003-实现-tools-pack_an.md -->
- s4: 交互与状态机：手势 FSM + 可扩展配置 + 主页面 UI <!-- plan:docs/plans/PLAN-004-实现-gesture_fsm（单.md -->
- s5: Zigbee 集成：端点接入 + ZHA 双向同步 + 延迟压测 <!-- plan:docs/plans/PLAN-005-实现-Zigbee-端点-10-.md -->
- s6: 长寿命与交付：换素材/息屏策略/soak/文档合规 <!-- plan:docs/plans/PLAN-009-重写-tools-anim_ta.md -->
- s7: 无线电时分切换：Zigbee ⇄ Wi-Fi 独占切换 + 并发共存 + ESPHome 变体 <!-- plan:docs/plans/PLAN-007-实现-radio_mux-独占切.md -->

## 任务
- [x] T-001 [stage:s1] 在 idf_vm 编译官方 esp-zigbee-sdk on_off_light 示例（esp32c5），锁定 esp-zigbee-lib 版本并记录到 docs/BASELINE.md
- [x] T-002 [stage:s1] 本机 esptool 探测串口（芯片/flash 容量/MAC），并烧录参考工程固件点亮圆屏与触摸自检
- [x] T-003 [stage:s1] 固化 tools/build-vm.sh 与 tools/flash-host.ps1，对参考工程跑通一次「VM 编译→本机烧录」闭环
- [x] T-004 [stage:s2] 建立七层目录骨架与 CMake 组件化，切 8MB 分区表并锁定 esp-zigbee-lib 2.1.0，VM 编译绿
- [x] T-005 [stage:s2] 移植 gfx_canvas/gfx_fonts/gfx_display/gfx_touch 到分层目录，真机显示测试图案与触摸光标
- [x] T-006 [stage:s2] 建立 host 测试框架（make host-test），先落 gesture_fsm 与 qoi_decode 的失败测试（红）
- [x] T-007 [stage:s3] 实现 tools/pack_anim.py 资产管线（GIF/PNG 序列 → ANIM 包，含帧表/CRC/容量校验）
- [x] T-008 [stage:s3] 实现 QOI 流式解码器与 anim_player 双缓冲播放（跨 band 保留解码状态）
- [x] T-009 [stage:s3] 真机验收：全屏循环 ≥20fps、10 分钟无花屏、heap 稳定
- [x] T-010 [stage:s4] 实现 gesture_fsm（单击/双击/三击/长按/拖动取消）并使 host 单测全绿
- [x] T-011 [stage:s4] 实现版本化配置结构 + NVS 持久化（含可扩展数组）与 onoff_state 唯一写者
- [x] T-012 [stage:s4] 实现主页面 UI（角色动画 + 状态环两态 + 未同步角标），真机视觉验收
- [ ] T-013 [stage:s5] 实现 Zigbee 端点 10 / 0x010A / OnOff server + StartUpOnOff，ZHA 出现 switch 实体
- [x] T-014 [stage:s5] 实现手势→Zigbee 事件桥（任务队列）与乐观更新/超时回滚
- [ ] T-015 [stage:s5] 延迟统计与 1000 次切换压测，产出性能报告
- [x] T-016 [stage:s6] 实现换素材流程（重烧 anim 分区）与背光/息屏/内容位移策略
- [ ] T-017 [stage:s6] 24h soak + 冷启动 100 次 + 断网 rejoin 验证
- [ ] T-018 [stage:s6] 产出 README/BASELINE/ASSETS/THIRD_PARTY_NOTICES 与最终验收报告
- [x] T-019 [stage:s7] 实现 radio_mux 独占切换状态机（esp_zigbee_stop/deinit ↔ esp_wifi_start/stop）并实测切换与 rejoin 耗时
- [x] T-020 [stage:s7] 实现 Wi-Fi 配网/维护门户（AP + 极简 Web 页），门户期间强制关 Zigbee
- [ ] T-021 [stage:s7] 实现并发共存模式（COEX + Zigbee ZED + rx_on_when_idle）并做 30 分钟成功率验证
- [ ] T-022 [stage:s7] 评估并产出 ESPHome 编译期变体（或记录其不支持 C5 的边界）
- [ ] T-023 [stage:s5] 实现继电器输出驱动（RELAY/BOTH 模式）：GPIO 配置、极性、状态同步、掉电恢复；无硬件时用 LED 替代验证
- [ ] T-024 [stage:s7] 实现低功耗：ZED 角色切换 + light sleep + rx_on_when_idle，power_profile 从死字段变生效
- [ ] T-025 [stage:s4] 屏幕设置模式：补最小字库（5x7/8x16）+ 菜单状态机（改 hold/sleep/persist/layout）
- [ ] T-026 [stage:s7] Wi-Fi 门户配置页：/config 表单读写 KV（替代只能 toggle/exit）
- [ ] T-027 [stage:s7] Zigbee 配置通道：自定义簇/厂商属性暴露配置项（供网关/HA 设置）
- [ ] T-028 [stage:s6] 验证 persist_policy 四档（恢复/固定ON/固定OFF/不记忆）与冷启动 100 次、24h soak、1000 次切换压测
- [ ] T-029 [stage:s7] Z2M converter 与 ESPHome 变体评估（编译期隔离，出支持矩阵或边界结论）
- [ ] T-030 [stage:s7] 修复 WebSocket /ws 数据帧收发（当前握手 101 但 snapshot/ack 收不到，连接被重置）
- [x] T-031 [stage:s6] 新增 tools/anim_apply.py：调用 pack_anim_v3 生成 ANIM 包，再用 esptool 写入 0x311000，带进度输出
- [x] T-032 [stage:s6] 上位机 host_panel 增加「图案 / 动画」页：两个文件选择 + fps/缩放 + 一键生成并烧录 + 日志
- [x] T-033 [stage:s6] 真机验收：替换素材后设备显示新图案、双击显示按下图案、断电重上电保持一致
- [x] T-034 [stage:s6] 重写 tools/anim_tab.py：圆形预览组件（PIL 预缩放+遮罩+after 播放）与两栏任务式布局
- [x] T-035 [stage:s6] 参数贯通：空闲/按下各自缩放与帧率、适配模式、抖动、颜色数全部传给 anim_apply
- [x] T-036 [stage:s6] 体积预估与超限提示：显示产物大小/分区上限，超限给出可操作建议
- [x] T-037 [stage:s6] 真机验收：两栏预览可用、独立缩放生效、烧录后设备 clips=idle=1 trigger=1