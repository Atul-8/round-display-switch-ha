# PLAN-002 s2 仓库骨架：七层结构 + 8MB 分区 + 显示触摸移植 + host 测试

- **阶段**: s2（s2 仓库骨架：七层结构 + 8MB 分区 + 显示触摸移植 + host 测试）
- **日期**: 2026-12-03
- **会话**: session-8f24a25e-9ec4-4c57-ad51-2f8aa7709b39（宿主 session，完整上下文见会话日志）
- **研究**: .ai/research/RESEARCH-001-XIAO-ESP32-C5-+-.md
- **来源**: 计划模式审批后经 eai_plan_save 落盘

## 计划步骤

1. 建立七层目录骨架与 CMake 组件化，切 8MB 分区表并锁定 esp-zigbee-lib 2.1.0，VM 编译绿
   - 验收：idf.py build 在 idf_vm 上绿，partitions.csv 含 anim 分区，idf.py size 记录 app 体积
2. 移植 gfx_canvas/gfx_fonts/gfx_display/gfx_touch 到分层目录，真机显示测试图案与触摸光标
   - 验收：真机：屏幕显示纯色全屏 + 圆环 + 文字，触摸位置有十字光标跟随（截图 + 日志）
3. 建立 host 测试框架（make host-test），先落 gesture_fsm 与 qoi_decode 的失败测试（红）
   - 验收：make host-test 可运行，且 gesture_fsm 与 qoi_decode 两组测试先红（失败信息指向未实现函数）

## 备注 / 风险 / 验收

8MB 分区：nvs 0x9000/0x6000、phy 0xf000/0x1000、factory 0x10000/0x300000、zb_fct 0x310000/0x1000、anim 0x311000/0x4EF000。参考工程 2MB 分包必须废弃。像素缓冲只用 MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL。
