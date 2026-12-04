# ASSETS — 角色素材登记

> 规则：每个资产记录**作者 / 来源 / 授权 / 是否可再分发**。第三方素材未登记不得进仓库。

## 1. 大肥鱼（鲸鱼娘）— 主角色

| 项 | 内容 |
| --- | --- |
| 名称 | 大肥鱼 / 鲸鱼娘（chibi，蓝发女仆 + 鲸尾 + 鲸鳍耳） |
| 原始设定 | `docs/dafeiyu-chibi-character-sheet.png`（三视图 + 细节图，1448×1086） |
| 作者 | 项目方原创（用户提供三视图） |
| 授权 | 项目所有，可随固件与仓库再分发 |
| 生成流程 | `tools/split_sheet.py`（三视图拆分 + 只抠连通白底）→ `tools/make_frames_from_sheet.py`（缩放/呼吸/浮动/气泡）→ `tools/pack_anim.py --quantize 128`（统一调色板 + QOI） |
| 产物 | `assets/whale_girl/anim.bin`（48 帧 @15fps，**1,816,950 B**，anim 分区 35.1%）<br>`assets/whale_girl/preview.gif`、`frame_000.png` |
| 设备实测 | **25.0 fps**（`rd_ui: fps=25.0 anim=1`），≥20fps 要求达标 |
| 说明 | 未引用任何外部图像/字体/描摹素材 |

### 关键实现要点（换角色时复用）

1. **抠图不能用「全局近白变透明」**：会把角色内部的白围裙/白头饰/眼白一起打穿。
   必须从四条边泛洪，只抠连通背景（`tools/split_sheet.py: flood_cutout()`）。
2. 三视图分栏靠列覆盖率谷值自动定位（门限 ≤ 均值 55%）。
3. 眨眼**默认关闭**：自动找眼睛容易误检领结（深色、左右对称、也在 50% 高度），
   要开需人工确认 `--blink` 的覆盖位置。
4. 量化用**整段共用调色板**（`apply_global_palette`），避免逐帧调色板导致闪烁。
5. QOI 编码器必须实现 INDEX/DIFF/LUMA/RUN（只发 RGB 会大 2 倍以上），
   `pack_anim.py` 自带解码器做逐像素自校验。

### 换成你自己画的一条命令

```bash
python tools/pack_anim.py my_girl.gif --fps 15 --quantize 128 -o build/anim.bin
./tools/flash-host.ps1 -Mode anim -File ./build/anim.bin   # 只烧素材分区，不重编固件
```

程序化备用角色（无素材时可用）：`tools/make_whale_girl.py`。

## 2. 中间件与第三方库

| 组件 | 版本 | 许可 |
| --- | --- | --- |
| espressif/esp-zigbee-lib | 2.1.0 | Apache-2.0 |
| espressif/esp_lcd_gc9a01 | 2.0.4 | Apache-2.0 |
| QOI 格式与算法 | 规范 | MIT（本仓库为独立实现，未复制其代码） |