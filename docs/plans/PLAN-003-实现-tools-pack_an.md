# PLAN-003 s3 动画运行时：资产管线 + QOI 流式播放 ≥20fps

- **阶段**: s3（s3 动画运行时：资产管线 + QOI 流式播放 ≥20fps）
- **日期**: 2026-12-03
- **会话**: session-8f24a25e-9ec4-4c57-ad51-2f8aa7709b39（宿主 session，完整上下文见会话日志）
- **研究**: .ai/research/RESEARCH-001-XIAO-ESP32-C5-+-.md
- **来源**: 计划模式审批后经 eai_plan_save 落盘

## 计划步骤

1. 实现 tools/pack_anim.py 资产管线（GIF/PNG 序列 → ANIM 包，含帧表/CRC/容量校验）
   - 验收：打包脚本对样例帧序列产 anim.bin，超出分区容量时非零退出并报错；ANIM 头字段可被 host 单测解析
2. 实现 QOI 流式解码器与 anim_player 双缓冲播放（跨 band 保留解码状态）
   - 验收：host 单测：流式解码逐像素与参考解码一致；真机全屏循环播放无花屏
3. 真机验收：全屏循环 ≥20fps、10 分钟无花屏、heap 稳定
   - 验收：串口打点 ≥20fps（目标 30fps），连续播放 10 分钟 heap_caps_get_largest_free_block 不下降

## 备注 / 风险 / 验收

帧预算：40MHz SPI 全屏 115200B = 23.04ms（上限 43fps），40 行 band = 19.2KB = 3.84ms；双 band ping-pong。QOI 解码 >12ms/帧 时切 RGB565+行 RLE 备选（接口不变）。
