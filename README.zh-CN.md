# Zigbee 圆屏开关 — XIAO ESP32-C5 + 圆屏

[English](README.md) | **简体中文**

**一块带 1.28" 圆屏的 Zigbee 墙壁开关。** 屏上播放你自己做的动画，双击切换开关状态，
屏幕同步显示并通过 Zigbee 上报给 Home Assistant。屏上显示的一切都可以在 Windows 上位机里替换：
丢进任意 GIF/PNG/JPG/WebP，在圆形遮罩里预览，一键打包烧进设备。

它能做什么：

- **Zigbee 设备** —— 端点 10 上的 OnOff 开关，加入协调器（ZHA / Z2M 网络），状态变化主动上报，
  接受 on/off/toggle 命令
- **自定义动画** —— 空闲循环 + 按下画面，压成 256 色 ANIM v3 容器（调色板 + RLE + 帧间差分），
  存在独立 flash 分区，掉电保持
- **手势输入** —— 单击 / 双击 / 三击 / 长按，由带 12 个 host 单测的状态机驱动
- **屏上 UI** —— 角色动画、状态环、未联网角标；支持息屏与触摸唤醒
- **Windows 上位机** —— 中英双语、暗色界面、串口下发全部配置、圆形预览 + 两段素材独立缩放、
  一键打包烧录；可打包成单文件 `.exe`
- **配置通道** —— 统一配置服务：串口 CLI 已通，WebSocket 与 Zigbee 通道已搭骨架

<p align="center">
  <img src="docs/media/host-panel-demo.gif" width="720" alt="上位机：圆形预览、两段素材独立缩放、一键打包烧录">
  <br>
  <sub>上位机 —— 圆形预览、两段素材独立缩放、一键打包烧录</sub>
</p>

<p align="center">
  <img src="docs/media/ha-demo.gif" width="300" alt="Home Assistant 控制开关">
  <img src="docs/media/custom-image-demo.gif" width="300" alt="在上位机里更换屏上图片">
  <br>
  <sub>左：Home Assistant 控制 · 右：更换屏上图片</sub>
</p>

演示素材（GitHub 发布页附件）：

完整画质版本（发布页 MP4 附件）：

| 演示 | 链接 |
|---|---|
| Home Assistant 控制 | [ha-demo.mp4](https://github.com/Atul-8/round-display-switch-ha/releases/download/v0.1/ha-demo.mp4) |
| 更换屏上图片 | [custom-image-demo.mp4](https://github.com/Atul-8/round-display-switch-ha/releases/download/v0.1/custom-image-demo.mp4) |

上面的 GIF 就在 `docs/media/`，可用 `python tools/make_demo_gifs.py` 重新生成。

> **文档结构**参考 [Atul-8/xiao-c5-deauther](https://github.com/Atul-8/xiao-c5-deauther)
> （英文 README + `README.zh-CN.md`；Notice → Features → Layout → Requirements →
> Getting started → Acknowledgements → License），仅借用结构。

---

## 版本状态：v0.1（早期版本，实话实说）

| 部分 | 状态 |
|---|---|
| 屏显 / 动画 / 手势 / 配置 / 息屏 | ✅ 已完成，实机验证 |
| Zigbee 入网 + 开关 + 上报（对接真实协调器） | ✅ 已完成，实机验证 |
| 上位机：配置、扫描、配网、自定义图案上传 | ✅ 已完成 |
| 上位机打包成单文件 `.exe`（v0.1） | ✅ 可构建可运行 |
| Home Assistant 实体（ZHA） | ⚠️ 目前只验证了设备侧，需要自有协调器 |
| 继电器输出、低功耗（ZED/light sleep）、屏上设置页 | ❌ 未实现（配置项是占位） |
| WebSocket 配置通道 | ❌ 握手通过，数据帧未通 |
| soak / 压测 / 1000 次切换延迟报告 | ❌ 未做 |

## 功能

### 设备端

- GC9A01 240×240，SPI @40 MHz，2 条 40 行 DMA 带，渲染约 30fps
- ANIM v3 播放：256 色调色板、整帧 RLE、行段差分
- CHSC6X 触摸，带去抖（射频噪声曾导致假长按）
- 手势状态机：单击 / 双击 / 三击 / 长按，动作表可扩展
- 版本化配置 + 可扩展 KV 池（NVS）
- 息屏/唤醒、背光开关
- Zigbee End Device，端点 10（Mains Power Outlet），OnOff server
- 串口 CLI：`cfg`、`state`、`pair`、`scan`、`name`、`sim`、`portal`、`sta`、
  `factory`、`anim`

### 上位机（`tools/host_panel.py`）

| 分页 | 能做什么 |
|---|---|
| 常用设置 | 改设备名、触发保持时间、自动息屏、断电恢复策略、面板反显/颜色顺序 |
| 显示细节 | 状态环半径/线宽、未联网角标角度/半径 |
| 联网与配网 | 配网（手动/自动/单信道）、受信网络白名单、扫描周围网络、Wi-Fi STA、配网热点、恢复出厂 |
| 图案 / 动画 | 选空闲+按下素材、圆形预览、**两段独立缩放**、抽帧、颜色数、抖动、适配模式、打包烧录并显示体积 |
| 运行日志 | 实时串口日志 + 命令框 |

中英双语：顶部切换 中文 / English（英文模式下界面无中文残留）。

## 硬件

- **MCU**：Seeed XIAO ESP32-C5（ESP32-C5HR8，8MB flash，8MB PSRAM，802.15.4）
- **屏**：Seeed Round Display for XIAO — GC9A01 240×240，SPI2 @40 MHz，
  CS=GPIO0 / DC=GPIO7 / BL=GPIO11 / SCK=GPIO8 / MOSI=GPIO10
- **触摸**：CHSC6X — I2C 0x2E，SDA=GPIO23 / SCL=GPIO24 / INT=GPIO12；
  BOOT 键 GPIO28
- **串口**：USB-Serial/JTAG（开发机上是 `COMx`）

## 分区（8MB）

```
nvs       0x9000    0x6000
phy_init  0xf000    0x1000
factory   0x10000   0x300000     # app，3MB
zb_fct    0x310000  0x1000
anim      0x311000  0x4EF000     # 动画包，约 4.9MB
```

换动画只重写 `anim` 分区。

## 仓库结构

```
round_display_switch_HA/
├── components/
│   ├── rd_shared/          动画解码、画布、KV 池、公共类型
│   ├── rd_core/            手势 FSM、开关状态机、配置服务
│   ├── rd_interface/       契约：display / touch / zigbee / config / radio
│   ├── rd_presentation/    UI：动画播放、状态环、布局
│   └── rd_adapters/        GC9A01、CHSC6X、NVS 配置、Zigbee 端点、无线电切换
├── main/                   应用装配、配置表、串口 CLI
├── tools/                  上位机、素材管线、构建/烧录/打包脚本
├── testing/host/           host 单测（手势、QOI、KV、预览、i18n）
├── docs/                   BASELINE、ASSETS、HOST_PANEL、THIRD_PARTY_NOTICES、plans
├── .ai/                    需求、错误、META 规则、计划（工作流数据）
├── README.md               英文
└── README.zh-CN.md         本文件
```

分层规则：`presentation → interface → core → shared`，适配器实现接口，
`shared` 零依赖。

## 依赖

### Zigbee 协议栈（`components/esp-zigbee-lib/`，**不随仓库分发**）

编译带 Zigbee 的固件必须链接 Espressif 的预编译协议栈（Apache-2.0，约 25MB）。
仓库里没有它，克隆后任选一种方式取得，放到 **`components/esp-zigbee-lib/`**：

```powershell
# 方式 A（有外网）：什么都不用做，idf.py build 会自动拉取
# 方式 B（构建机无外网，推荐）：
.\tools\fetch-sdk.ps1                      # 拉到 third_party\esp-zigbee-sdk
robocopy third_party\esp-zigbee-sdk\components\esp-zigbee-lib `
         .\components\esp-zigbee-lib /E
Remove-Item .\components\esp-zigbee-lib\idf_component.yml -Force -ErrorAction SilentlyContinue
```

放置后结构（目录名必须是 `esp-zigbee-lib`，CMake 按名字引用）：

```
components/esp-zigbee-lib/
├── CMakeLists.txt / Kconfig / LICENSE
├── include/          # 头文件
├── src/              # 少量胶水源码
└── lib/esp32c5/      # 预编译 .a（zczr/zed × debug/release）
```

> 只用上位机、或只用现成 `.bin` 刷机的人**不需要**这一步。

### 编译环境（固件）

- ESP-IDF **v6.1.1**（在 Ubuntu 构建机上编译；本机 Windows 不编译）
- esptool ≥ 5（本机烧录）

### Python 包（上位机 / 素材工具）

```powershell
pip install pyserial pillow numpy
```

## 快速开始

### 固件（VM 编译，本机烧录）

```powershell
.\tools\build-vm.sh                     # 增量编译（产物出现在本地）
.\tools\build-vm.sh --clean --set-target  # 全量重建
.\tools\flash-host.ps1 -Mode probe      # 探测板子
.\tools\flash-host.ps1 -Mode full       # 首次 / 换分区表
.\tools\flash-host.ps1 -Mode app        # 日常迭代
.\tools\flash-host.ps1 -Mode anim -File .\build\anim.bin   # 只换动画
```

### 上位机（Windows 可执行文件）

```powershell
.\tools\build-exe.ps1              # 控制台版 -> dist\rds-host.exe
.\tools\build-exe.ps1 -Windowed    # 无控制台版 -> dist\rds-host-gui.exe
```

- 约 37MB，内置 Python 运行时、tkinter、Pillow、numpy、pyserial、esptool
- 打包后图案页仍可用（冻结环境改为进程内调用打包器与 esptool）
- 冒烟自检：`dist\rds-host.exe --selftest-anim docs\空闲时间.gif`（只打包不烧录）
- `dist\rds-host.exe --version` 打印版本号

直接用源码跑：

```powershell
python tools\host_panel.py --port COMx      # GUI
python tools\host_panel.py --cli --port COMx --list --state
```

### 更换屏上动画

1. 上位机 → **图案 / 动画**
2. 选空闲图（循环）与按下图（触发时显示）
3. 两段**各自**调缩放（1.00 铺满 240，0.70 四角落入圆内）、帧率、抽帧、颜色、抖动
4. 点 **生成并烧录** —— 写入 `anim` 分区，设备重启后生效

命令行等价写法：

```powershell
python tools\anim_apply.py --idle 空闲.gif --pressed 按下.gif --port COMx
```

帧率说明：`fps = 0` 跟随素材原速；手动改帧率只影响播放速度、**不减体积**——
减体积要用**抽帧**（每 N 帧取 1）、降颜色数或缩小缩放。

### Zigbee 配网

1. 设备：上位机 → **联网与配网 → 开始配网**（或 `pair auto`：每 4 秒扫描，
   发现有人开配网就立刻入网）
2. 协调器（ZHA）：添加设备 / 允许配网
3. 建议先锁信道（`pair ch <n>`），让设备记住受信网络（扩展 PAN ID）；
   误入其他网络会自动退网重试

## 架构

```
上位机（Windows .exe） ── 串口 / CLI ──┐
                                        ▼
设备 presentation：ui.c ── 动画、状态环、布局
        │
        ▼
设备 interface：display_if / touch_if / zb_if / config_if / radio_if
        │
        ▼
设备 core：手势 FSM、开关状态机、配置服务（唯一状态源）
        │
        ▼
设备 shared：ANIM 解码、画布、KV 池
        ▲
        └── adapters：GC9A01、CHSC6X、NVS、Zigbee 端点、无线电切换
```

设计约束：

- **屏只有一个写者** —— 只有 UI 任务能写面板
- **配置只有一个来源** —— 所有通道（串口 / 网页 / Zigbee）都走 `cfg_set()`，
  变更再广播回各通道
- **适配器实现接口** —— 不跨层调用
- **动画是数据不是代码** —— 打包在 PC 上完成，MCU 只负责解码渲染

## 致谢

| 项目 | 许可 | 关系 |
|---|---|---|
| [espressif/esp-zigbee-sdk](https://github.com/espressif/esp-zigbee-sdk) | Apache-2.0 | Zigbee 协议栈（预编译，不随仓库分发） |
| [espressif/esp-idf](https://github.com/espressif/esp-idf) | Apache-2.0 | 构建框架与驱动 |
| [espressif/esp-bsp — esp_lcd_gc9a01](https://github.com/espressif/esp-bsp) | Apache-2.0 | GC9A01 屏驱动 |
| [Pillow](https://python-pillow.org/) | MIT-CMU | 上位机图像解码与预览 |
| [pyserial](https://github.com/pyserial/pyserial) | BSD-3-Clause | 上位机串口 |
| [PyInstaller](https://pyinstaller.org/) | GPL-2.0（含 bootloader 例外） | 把上位机打成 exe |
| Seeed Studio | 硬件 | XIAO ESP32-C5、Round Display |
| 角色素材 | 项目本地 | 不分发，见 `docs/ASSETS.md` |

完整许可文本与说明： [`NOTICE`](NOTICE)、
[`docs/THIRD_PARTY_NOTICES.md`](docs/THIRD_PARTY_NOTICES.md)。

## 许可

本仓库代码使用 **MIT License** —— 见 [`LICENSE`](LICENSE)。第三方组件保留各自许可：
预编译 Zigbee 栈为 Apache-2.0，GC9A01 驱动为 Apache-2.0。分发固件二进制时请一并提供 `NOTICE`。

角色素材与演示媒体**不在** MIT 许可范围内，也不属于本仓库内容。

## 安全与合规

这是 DIY 家用自动化设备，不是认证产品。

- 一旦真正实现继电器，就意味着接入市电——**带电时绝不动手**，并按当地电气规范施工。
- Zigbee 信道与 Wi-Fi 重叠，请选择不与你的 AP 冲突的信道。
- 设备把网络密钥明文存在 NVS 里——丢弃板子等于丢弃密钥。
- 软件按"现状"提供，不附带任何担保。使用方式与当地法规合规由你自行负责。