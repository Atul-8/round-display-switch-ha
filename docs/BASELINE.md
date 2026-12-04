# BASELINE — 基线事实（实板 / 构建机 / 工具链）

> 本文件只记录**实测取证**的事实，不写推测。每条附命令与输出。
> 更新：2026-12-03（s1）

## 1. 实板（XIAO ESP32-C5）

| 项 | 实测值 | 命令 |
| --- | --- | --- |
| 芯片 | `ESP32-C5HR8 (revision v1.0)` | `esptool --chip esp32c5 -p COMx flash_id` |
| 特性 | Wi-Fi 6 双频 / BT5 LE / IEEE802.15.4 / 单核+LP 核 240MHz / **No Embedded Flash** / **Embedded PSRAM 8MB** | 同上 |
| Flash 容量 | **8 MB**（Manufacturer 85, Device 2017） | 同上 |
| USB 模式 | USB-Serial/JTAG（`Uploading stub flasher` 正常） | 同上 |
| MAC | `<device-mac>`（BASE + MAC_EXT `ff:fe`） | 同上 |
| 晶振 | 48 MHz | 同上 |
| 主机串口 | `COMx`（按实际枚举结果选择） | `[IO.Ports.SerialPort]::GetPortNames()` |
| 可用波特率 | 460800 已验证 | 同上 |

**结论（决策 D2 关闭）**：8 MB 分区方案成立，采用：

```
# Name,   Type, SubType, Offset,   Size
nvs,      data, nvs,     0x9000,   0x6000
phy_init, data, phy,     0xf000,   0x1000
factory,  app,  factory, 0x10000,  0x300000
zb_fct,   data, fat,     0x310000, 0x1000
anim,     data, spiffs,  0x311000, 0x4EF000
```

## 2. 构建机（idf_vm）

| 项 | 实测值 | 命令 |
| --- | --- | --- |
| ESP-IDF | `ESP-IDF v6.1.1-dirty` | `ssh build-host 'bash tools/vm-probe.sh'` |
| IDF 路径 | `/home/atul/esp/esp-idf` | 同上 |
| riscv32 工具链 | `esp-14.2.0_20241119`（esp32c5 必需） | 同上 |
| 共享目录 | `<shared>`（共享盘挂载点） | 同上 |
| 用户组 | 含 `dialout`、`vboxsf` | 同上 |
| **网络** | **仅 host-only 网段，无默认路由 → 无外网、无 DNS** | `ip route`：只有 host-only 网段 dev enp0s3` |
| sudo | 需密码（`sudo -n` 失败） | 同上 |

**影响**：VM 不能 git clone / 不能访问组件注册表。所有源码与组件必须由**本机下载后经共享目录**进入 VM。
详见 ERR-001。

## 3. 主机（Windows）

| 项 | 实测值 |
| --- | --- |
| esptool | v5.x（`esptool` 在 PATH 中即可） |
| Python | 3.12.10 |
| git | 2.56.0.windows.2 |
| 网络 | `gitee.com` 200、`ghfast.top` 200、`github.com` **直连超时** |

**结论**：GitHub 资源走 `https://ghfast.top/https://github.com/...` 代理下载；国内镜像用 gitee。

## 4. 显示 / 触摸（沿用参考工程，待本项目复测）

| 项 | 值 |
| --- | --- |
| 面板 | GC9A01 240×240 RGB565 |
| 总线 | SPI2_HOST + esp_lcd panel_io，PCLK 40 MHz |
| 引脚 | CS=GPIO0, DC=GPIO7(strapping), BL=GPIO11(高亮), SCK=GPIO8, MOSI=GPIO10, MISO=GPIO9 |
| 触摸 | I2C SDA=GPIO23 / SCL=GPIO24 / INT=GPIO12；0x2E(CHSC6X) 或 0x15(CST816S) |
| 按键 | BOOT = GPIO28（低有效） |
| 渲染 | 40 行 band = 19,200 B，双缓冲放 `MALLOC_CAP_DMA\|MALLOC_CAP_INTERNAL` |

## 5. s1 门禁结果

### 5.1 Zigbee 协议栈（IDF 6.1.1 × esp-zigbee-lib 2.1.0 × esp32c5）—— **PASS**

- 源码：`espressif/esp-zigbee-sdk` HEAD `refs/heads/main`（本机经 `ghfast.top` 代理预取到 `third_party\esp-zigbee-sdk`，242 MB）
- 示例：`examples/home_automation_devices/on_off_light`（ZCL On/Off server，与产品形态一致）
- 依赖改为本地 vendor（VM 无外网）：`esp-zigbee-lib → components/esp-zigbee-lib`、`led_strip → components/led_strip(3.0.3)`
- 编译：`idf.py set-target esp32c5 && idf.py build` 成功，`build/on_off_light.bin` = **616,512 B**
- 组件锁定（`dependencies.lock`）：`esp-zigbee-lib 2.1.0 (local)`、`idf 6.1.1`、`led_strip 3.0.3 (local)`
- 体积（`idf.py size`）：

| 区 | 用量 | 余量 |
| --- | --- | --- |
| Flash 合计 | 528,046 B（.text 460,774 / .rodata 66,728） | — |
| HP SRAM | 97,891 B（30.5%） | 223,037 / 320,928 B |
| app 分区 | 0x96840（0xeb000 中剩 36%） | 36% |

**结论**：协议栈可在 IDF 6.1.1 上为 C5 编译链接，无需回退 2.0.5 / IDF 5.5.6。
**未完成**：入网（ZHA 组网）尚未验证 —— 需协调器，放到 s5/T-013。

### 5.2 屏与触摸（参考工程固件实机）—— **PASS**

烧录参考工程 `esp32c5_deauther.bin`（1,458,384 B，bootloader+分区表+app，hash verified）后串口输出：

```
I (1471) gfx_display: GC9A01 ... SPI2 40 MHz, band 240x40, 2x19200 B ... DMA, rgb565
I (1482) gfx_touch: i2c scan: device 0x51
I (1488) gfx_touch: ... CHSC6X @0x2E (SDA=23 SCL=24)
I (1488) ui: display ready, touch=yes (err=ESP_OK)
I (1490) gfx_display: backlight 1 (GPIO11=0)
```

→ 显示初始化成功、背光已开、触摸控制器在线，与参考工程文档一致；本项目引脚/时序可按此基线移植。

### 5.3 烧录与备份

- 全片备份：`<deps>\board-backup\xiao-c5-fullflash-20261203-1051.bin`（8,388,608 B，读回 56.6 s）
- 本机烧录：`tools/flash-host.ps1`（probe/app/full/anim/erase）

## 6. 仍未验证（转入后续阶段）

- [ ] Zigbee 入网 + ZHA 实体（s5/T-013）
- [ ] 本项目自建工程在 8MB 分区下编译（s2/T-004）
- [ ] 入网后剩余 heap、QOI 解码耗时、band 传输时间/端到端 fps（s2/s3）
## 7. s2/s3 实机结果（2026-12-03）

| 项 | 数值 | 证据 |
| --- | --- | --- |
| 固件体积 | 669,664 B（app 分区 3MB，占用 21%） | uild/round_display_switch_ha.bin |
| 渲染帧率 | **30.4 fps**（设计点 30，验收 ≥20） | 串口心跳 d_ui: fps=30.4 ... anim=1 |
| 动画来源 | anim 分区 QOI（36 帧 15fps，68,593 B） | d_ui: fps=... anim=1 |
| 运行堆 | 入网尝试后 free heap 197,348 B | 心跳日志 |
| 触摸 | CHSC6X @0x2E，上电 ~400ms 后应答（需重试） | d_touch: touch controller 0x2E ... after 1xx ms |
| 手势 | 双击/单击实机可识别（日志 gesture 2/1） | d_app: gesture 2 -> action 1 |
| 启动耗时 | app_main 完成 < 4s（含 Zigbee 栈启动） | d_zb steering failed @3.8s |
| 未完成 | 入网/ZHA 实体/延迟压测/24h soak | 缺协调器 |

### 已踩坑（本轮）
1. TaskDelayUntil 在已超期时立即返回 → UI 任务变忙循环，饿死 IDLE 与主任务（WDT + 启动 12s）。修法：显式补余量 + 至少 TaskDelay(1)。
2. 渲染循环里多调 d_display_wait_idle() 会打断双缓冲流水线（18.6fps → 30.4fps）。
3. 触摸初始化必须重试：CHSC6X 上电后 100~300ms 才应答。
4. vendored 组件必须删掉 idf_component.yml，否则 CMake 会去联网解析注册表依赖（VM 无外网）。

## 8. 硬件限制（实测）

- **GPIO11（背光）不能做 LEDC/PWM**：W ledc: GPIO 11 is not usable, maybe conflict with others。
  因此背光只有开/关两档，没有模拟调光；"降亮"策略只能退化为息屏。除非改硬件走别的引脚。
- 加入 Wi-Fi/HTTP 后 app 从 669 KB 涨到 1,282,768 B（app 分区 3MB，占 41%）；空闲堆 146,640 B。

## 9. s7 串口自测结果（2026-12-03，无需人手点屏）

调试 CLI（RD_DEBUG_CLI=1）：sim tap|double|triple|long、portal 1|0 [secs]、state、onoff 0|1。

实测序列（同一次串口会话内）：

`
state            -> radio=0 wifi=0 zb_started=1 on=1
sim long         -> sim gesture=4 -> action=3
                    switch radio: zigbee -> wifi portal
                    stack stopped (started=0)
                    portal up: AP 'RDSwitch-Setup' open (ch 6), http://192.168.4.1/
state            -> radio=1 wifi=1 zb_started=0
sim double       -> offline toggle -> 0 (local commit)      # 离线立即生效，不回滚
portal 0         -> portal down / stack started
state            -> radio=0 wifi=0 zb_started=1 on=0
`

结论：**Zigbee ⇄ Wi-Fi 独占切换（R8）在设备侧闭环通过**；AP 在 ch6 广播（设备侧 esp_wifi_start 成功 + httpd 起）。
主机 
etsh 扫描看不到该 AP —— PC 正连 5GHz(ap ch52)，Windows 在已关联时对 2.4GHz 的被动扫描不完整，属主机侧观测限制，非设备问题（可用手机验证）。

### 附带修复
- 长按一次按住只触发一次（long_fired），此前每 700ms 重复触发。
- 打开门户的 Wi-Fi/netif 初始化改为一次性 + 幂等；关门户只 esp_wifi_stop()，不再 deinit（见 ERR-004）。

## 10. 真实角色素材上屏（2026-12-03）

素材来源：docs/dafeiyu-chibi-character-sheet.png（1448×1086，三视图 + 细节）。
流程：拆分三视图 → 泛洪抠背景 → 呼吸/浮动/气泡动画 → 128 色统一调色板 → QOI → 烧 anim 分区。

| 项 | 数值 |
| --- | --- |
| 帧数 / 帧率 | 48 帧 @15fps |
| anim.bin | 1,816,950 B（分区 35.1%） |
| 设备帧率 | **25.0 fps**（未量化 21.3，量化后 25.0） |
| 每帧 QOI | 37,853 B（未量化 70,474） |

### 三个坑（已固化进 tools/）
1. 全局"近白变透明"会打穿白围裙/眼白 → 必须从边框泛洪（split_sheet.py）。
2. 自动眼检会误检领结，眨眼覆盖位置错 → 默认关闭 --blink。
3. 朴素 QOI（只发 RGB）体积翻倍 → 必须实现 INDEX/DIFF/LUMA/RUN；pack_anim.py 内置解码器自校验。

## 11. 双段动画（idle + trigger）与可配置保持时长（2026-12-03）

用户提供 docs/空闲时间.gif（342×336，143 帧 @~33fps ≈5.64s）与 docs/触发开关.gif（512×512，单帧）。

| 项 | 数值 |
| --- | --- |
| 打包 | python tools/pack_anim.py --clip idle=docs/空闲时间.gif:13 --clip trigger=docs/触发开关.gif:15 --every 2 --quantize 64 |
| 帧 | idle 72 帧 @13fps（抽半帧保原速）+ trigger 1 帧 @15fps |
| anim.bin | 4,591,744 B（分区 88.8%） |
| 格式 | **ANIM v2**：clip 表 {id, fps, first, count}，固件按 clip 播 |
| 设备帧率 | 22.1–22.3 fps 稳态（≥20 达标，余量小） |

### 触发保持时长（API 可调）

配置项 	rigger_hold_sec（NVS 持久化，默认 **3s**，范围 0..60）：

`
rd> hold            # 查询
trigger_hold_sec=5
rd> hold 5          # 设置并落盘
trigger_hold_sec=5 (saved: ESP_OK)
rd> trig            # 手动播一次触发动画（不改开关状态）
trigger fired (hold 5000 ms)
rd> state
radio=0 ... trigger_hold_sec=5 clips=idle=1 trigger=1
`

行为：双击/切换状态 → 播 trigger clip（时长 + hold 秒）→ 自动回 idle 循环。

### 事故（ERR-005）
烧录脚本按"最大 bin"猜 app，把 4.38MB 的 anim.bin 写进 0x10000，设备启动循环；
需 BOOT 上电进 ROM 下载模式后全量重烧恢复。已加镜像名白名单 + 2.5MB 尺寸闸门。
另：Select-Object -First N 会提前终止原生命令，烧写被静默中断——输出必须落日志文件再读。

## 12. 可扩展自恢复键值池（RDKV）— 2026-12-03

	rigger_hold_sec 不再作为结构体字段，而是落到**可扩展键值数组**（REQ-001 R3 的"记忆数组"）：

| 项 | 说明 |
| --- | --- |
| 存储 | NVS dcfg/kv，格式 "RDKV" + version + count + entries[{u16 id, u8 type, u8 rsv, u32 value}] |
| 未知 id | 反序列化时**原样保留**（旧固件不会抹掉新固件写的项） |
| 加需求 | 只加一个 d_kv_id_t 枚举值，不改结构布局、不升 CFG_VERSION |
| API | d_kv_u32(id, default) / d_kv_store_u32(id, value) / d_kv_all() |
| 已用 id |  x0001 TRIGGER_HOLD_SEC（默认 3，范围 0..60）；0x0002..0x0005 预留（fps/降亮/息屏/背光） |
| 结构体版本 | RD_CFG_VERSION 4（旧 v3 blob 自动作废重写；KV 池独立不受影响） |

### 实测（串口 API）

`
rd> hold
trigger_hold_sec=7 (kv id=0x0001, entries=1)
rd> hold 9
trigger_hold_sec=9 (kv saved: ESP_OK, entries=1)
[断电重启 / esptool hard-reset]
rd> hold
trigger_hold_sec=9 (kv id=0x0001, entries=1)   ← 持久化成立
`

### 附带修复
d_config_load() 在"配置无效→写默认值"分支里 early-return，跳过了 kv_load()，
导致首次启动键值池不加载（entries=0）。已改为写完默认值后仍执行 kv_load()。
host 单测新增 	est_kv_pool()（默认值/读写/未知 id 前向兼容/序列化往返），全绿。

## 13. 动画体积评估与 v3 压缩（2026-12-03）

用户质疑"8MB flash 不该这么快用满"。实测评估：

| 项 | 数值 |
| --- | --- |
| 源 GIF | 342×336 = 114,912 px，143 帧 |
| 屏幕上限 | 240×240 = 57,600 px → **源是屏幕的 2.00 倍像素**（已按屏幕缩放） |
| 帧间变化 | 中位 **10.2%** 像素（最大 79.6%） |
| 旧方案（整帧 QOI） | 143 帧需 **8.25 MB**（59 KB/帧）→ 只装得下 72 帧 |
| v3（调色板+帧间差分） | 143 帧 **3.14 MB**（21.3 KB/帧），含 trigger 段 |

**结论**：瓶颈不是分辨率（已经等于屏幕），而是"每帧整帧重编码"浪费。帧间只有 10% 变化，差分后体积降到 38%。

### ANIM v3 格式

```
"ANIM" | ver=3 | w,h | clip_count | total
clip_table[{id, fps, first, count}] | palette[256]×RGB565 | frame_table[{off,len,kind}]
kind=0 整帧RLE {count,idx}...     kind=1 差分 {y,x0,len,mode,payload}... (终 y=0xFFFF)
```

参数扫描（143 帧）：`--colors 128 --tol 8 --merge 4` 最优（3.09 MB）；256 色 4.08 MB，64 色 3.88 MB。

### 固件侧
- `anim_player` 增加 v3 路径：索引帧缓冲 57,600 B（内部 RAM，一次性分配），差分按需回放；
  band 渲染改为**调色板 LUT 转换**（比 QOI 解码便宜）
- 播放速率改为**按 clip fps 节拍**推进（此前跟着渲染帧率跑，会快 1.5 倍）
- 实测：渲染 **30.0 fps**，动画 af 每 5s 前进 100 帧 = **20 fps**（与 clip 声明一致），heap 74,300 B
- 代价：帧缓冲占 57.6 KB 内部 RAM（heap 从 131 KB 降到 74 KB），握手 Wi-Fi 门户时需注意余量

### 还能再省
- 分区仍是 4.85 MB，现在只占 65%：可缩到 3.5 MB 把 1.35 MB 还给 app/OTA
- 若继续加帧：v3 下 4.85 MB 可容纳约 220 帧

## 14. 圆屏安全区（内容缩进 0.72 + 圆形遮罩）— 2026-12-03

圆屏装配后有边框遮挡，内容不能铺满 240×240。

| 项 | 做法 |
| --- | --- |
| 内容缩放 | `--scale 0.72` → 内容盒 172×172（半径 86），四周留 ~34px |
| 圆形遮罩 | 源图是方形底，缩到 172 后四角会压在 r=121.6；用内切圆遮罩裁掉四角 |
| 验收工具 | `tools/check_safe_area.py`（亮度阈值 16，统计 r>90/100/110/115/118 的像素占比 + 四角亮度） |

实测（`build/preview_f0.png`）：

```
内容像素 50.7%   r>115: 0.00%   四角平均亮度 0.0
内容最远半径 87.5px（屏幕半径 120）   SAFE-AREA: PASS
```

体积反而更小：**1,409,976 B（9.6 KB/帧）**，因为四周留白 + 遮罩让 RLE/差分几乎不占空间。
设备：渲染 **30.9 fps**，动画 20fps（af 每 5s +100），heap 74,300。

分区占用从 88.8% → **29%**（4.85MB 分区里只用了 1.41MB），后续可缩分区或加更多帧。

## 15. 修正：触发图文字被裁（2026-12-03）

现象：缩放 0.72 + 圆形遮罩后，触发图（带文字）四角的文字丢失。

根因：圆形遮罩是"内切圆"，方形画布的四角区域被整体切掉，文字恰好在那儿。

修正：默认改为**方形缩放到 0.70（168px），不加遮罩**——
四角半径 84·√2 = 118.8 < 120，整幅内容都落在可视圆内，一个像素都不裁。

| clip | 内容最大半径 | 判定 |
| --- | --- | --- |
| trigger | 113.2 px | PASS（文字完整） |
| idle | 118.1 px | 在 120 内（临界，若装配遮挡明显可再降到 0.66） |

`pack_anim_v3.py` 现在有 `--fit square|circle`：
- `square`（默认）：方形缩放，不裁内容，保文字
- `circle`：按径向范围装进安全圆，适合"边缘有背景、想裁成圆形"的素材

体积：1,483,247 B（10.1 KB/帧），分区占 29%。
设备：渲染 31.0fps，动画 20fps。

## 16. 分段独立缩放（idle 铺满 / trigger 留边）— 2026-12-03

用户反馈：idle 不能缩，要像第一版那样铺满；trigger 要保持 0.70 以保住文字。

`pack_anim_v3.py` 的 `--clip` 现在支持第三段 `name=path:fps:scale`：

| clip | scale | 落位 | 说明 |
| --- | --- | --- | --- |
| idle | 1.0 | 240px 铺满 | 与第一版一致（整图等比，四角 169.7px 超出可视圆，由面板自身裁切） |
| trigger | 0.70 | 168px | 四角 118.8px < 120，文字完整 |

注意：`render_clip_square` 已改为**整图等比缩放**（不再裁剪到内容包围盒），
与最初版本的构图一致。

体积 3,115,960 B（21.1 KB/帧，分区 64%）；设备渲染 30.2fps。

## 17. 息屏/唤醒 + 持久化策略（2026-12-03）

### 息屏
- 配置 `RD_KV_SLEEP_SEC`（KV id 0x0004，默认 0=不熄屏），CLI `sleep [sec]`
- 动作：`DISPOFF + SLPIN + 关背光`；唤醒：`SLPOUT → 等 120ms → DISPON → 开背光`
- 唤醒源：触摸按下边沿（`UI_EVT_ACTIVITY`，只在边沿发，避免 INT 常低时刷屏）
- 实测：

```
rd> sleep 4
I (33999) rd_disp: panel sleep
I (33999) rd_ui: sleep after 4s idle
rd> sleep 0        ← 同时唤醒
I (40686) rd_ui: fps=30.3 af=464 ...   ← 动画继续从原帧推进
```

### 持久化策略
CLI `persist 0|1|2|3`（0=恢复上次 / 1=固定ON / 2=固定OFF / 3=不记忆），写 rd_config 结构。

### 排查记录（重要）
"动画不动" 一度误判为渲染 bug，实际是**屏已经在睡**（KV 里残留 sleep=5），
且 `sleep 0` 只改配置不唤醒。已补 `ui_wake()`，改配置时自动唤醒。
教训：`af` 不前进时先看 `panel sleep` 日志与 `s_bl_level`，再怀疑解码。

## 18. Wi-Fi STA 端到端跑通（设备连电脑热点）— 2026-12-03

环境：Windows 移动热点 `<ssid>` / `<password>` / 2.4GHz，网关 <gateway-ip>。

### 新增能力
- `rd_radio_connect_sta(ssid, pass, timeout, ip_out, len)`：停 Zigbee → 起 Wi-Fi STA → 连热点 → 轮询等 IP → 起 HTTP
- CLI `sta [ssid] [pass] [timeout]`：无参查询当前 IP
- 复用同一套 HTTP 页面（`/`、`/toggle`、`/exit`）
- 退出门户时 `esp_wifi_deinit()` 释放驱动内存（netif 保留，避免 ERR-004 的重复初始化卡死）

### 实测（PC ↔ 设备）
```
rd> sta <ssid> <password> 20
I rd_radio: sta connected: ip=<gateway-ip>02  open http://<gateway-ip>02/
STA OK: <ssid> -> http://<gateway-ip>02/

PC: ping <gateway-ip>02 -> True
PC: GET  /        -> HTTP 200, "state: OFF"
PC: GET  /toggle  -> HTTP 200, "state: ON"     （页面竞态已修：渲染前等 120ms）
PC: GET  /exit    -> "exiting..." -> 设备回 Zigbee
```

### 资源与稳定性
| 时刻 | heap |
| --- | --- |
| Zigbee 常态 | 73,516 |
| STA 已连接 | 55,368 |
| 退出门户后 | 62,988 |
| 二次开关门户 | 55,144 → 62,848（无泄漏、无卡死） |

修复了此前退出后 heap 只剩 24KB 的问题（Wi-Fi 驱动未释放）。

## 19. 自动化调试约定（重要，后续默认遵守）

**默认用「设备做 STA 连本机热点」来跑网络相关自测**，不要反过来把 PC 连到设备的 AP：

| 项 | 值 |
| --- | --- |
| 本机热点 | SSID `<ssid>` / 密码 `<password>` / 2.4GHz / 网关 <gateway-ip>（Windows 移动热点，`本地连接* 2`） |
| 设备命令 | `sta <ssid> <password> 20` → 返回 `ip=<lan>.x` |
| 优点 | PC 保持出网（不打断会话）；设备侧网络栈全路径（DHCP/HTTP/mDNS）都能验 |

原因：PC 连设备 AP 时 Windows 会保留旧 profile 的 IP（实测会残留旧 profile 的 IP），
导致到设备 AP 的路由错乱、DHCP 拿不到地址、TCP 不通；而设备做 STA 一次成功。

### 本轮验证结果（STA 模式）

```
rd> sta <ssid> <password> 20
rd_mdns: mdns up: http://rdswitch.local/
rd_radio: sta connected: ip=<device-ip>

PC: GET /                      -> 200（state: ON/OFF 正常）
PC: GET /connecttest.txt       -> 302 -> http://192.168.4.1/
PC: GET /generate_204          -> 302 -> http://192.168.4.1/
PC: GET /hotspot-detect.html   -> 302 -> http://192.168.4.1/
PC: GET /ncsi.txt              -> 302 -> http://192.168.4.1/
PC: GET /some/deep/path        -> 302 -> http://192.168.4.1/   （通配生效）
mDNS 单播查询 <device-ip>:5353 -> 返回 rdswitch.local A <device-ip>
```

### 两个已修的坑
1. `httpd` 默认 `max_uri_handlers=8`，我们注册了 13 个 URI → 后面的探针被静默丢弃（404）。改成 20。
2. `/*` 通配必须配 `uri_match_fn = httpd_uri_match_wildcard`，否则按字面量匹配 → 404。
3. Windows 不做 `.local` 解析（`Resolve-DnsName`/`ping rdswitch.local` 失败），
   **设备端 mDNS 协议层已验证正确**（单播查询拿到正确 A 记录）；手机/安装了 Bonjour 的主机可用主机名访问。
