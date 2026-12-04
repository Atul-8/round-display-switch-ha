# 上位机（串口配置面板）

`tools/host_panel.py` — 基于 pyserial + tkinter，**无需安装额外库**（pyserial 已装）。

## 启动

```powershell
# GUI（指定串口则自动连接）
python tools/host_panel.py --port COMx

# 无界面（脚本/自动化用）
python tools/host_panel.py --cli --port COMx --list
python tools/host_panel.py --cli --port COMx --set hold=5 --get hold --state
python tools/host_panel.py --cli --port COMx --cmd "sim double"
```

## 界面分区

| 区域 | 功能 |
|---|---|
| 顶部 | 串口选择（自动枚举）、连接/断开、**每 2s 刷新状态**开关 |
| 设备状态 | `radio / wifi / zb / joined / on / pending / heap` 实时显示 |
| 配置项 | 由设备 `cfg list` 自动生成；选中一行 → 输入新值 → **应用**（发 `cfg set`） |
| 快捷操作 | 读状态、模拟双击/长按、开/关配网门户、恢复出厂 |
| STA | 填 SSID/密码 → 设备连外部热点（`sta <ssid> <pass> 25`） |
| 日志 | 原始串口输出（含设备 `cfg xx = n (src=serial)` 回显）+ 任意命令输入框 |

## 设备侧协议（文本行，`\r\n`）

```
cfg list                 列出所有配置项及范围
cfg get <k>              读一项
cfg set <k> <v>          写一项（自动落 KV 池，掉电保持）
state                    打印 radio/wifi/zb/joined/on/heap
sim double|long|tap      模拟手势
portal 1 <sec> | portal 0   开/关 Wi-Fi 配网门户（门户期间 Zigbee 停）
factory                  清 NVS 并重启（重新入网）
sta <ssid> [pass] [sec]  设备作为 STA 连外部热点
```

## 可配置项（device 侧 `cfg_table.c`）

| 名称 | 范围 | 含义 |
|---|---|---|
| `hold` | 0..60 | 触发动画播完后保持秒数 |
| `sleep` | 0..3600 | 无操作息屏秒数（0=不熄屏） |
| `dim` | 0..3600 | 预留（GPIO11 不支持 PWM，当前无效） |
| `afps` | 1..60 | 预留：动画目标帧率 |
| `ring_r` / `ring_w` | 20..119 / 1..12 | 状态环半径/线宽 |
| `badge_a` / `badge_r` | 0..359 / 20..119 | 未入网状态点角度/半径 |
| `persist` | 0..3 | 断电记忆策略（0 恢复/1 固定ON/2 固定OFF/3 不记忆） |
| `output` | 0..2 | 输出模式（0 逻辑/1 继电器/2 两者）**继电器驱动尚未实现** |

## 已知限制

- `dim` / `afps` / `output` 目前是**占位项**：能读写并持久化，但没有对应行为
- 设备串口是 USB-Serial/JTAG，**打开串口会复位设备**（首次连接会有 ~3s 启动日志），这是硬件特性
- WebSocket 配置通道**未完成**（握手成功但数据帧不通，见 `todo.md` T-030）