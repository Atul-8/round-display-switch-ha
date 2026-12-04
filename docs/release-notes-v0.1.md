# v0.1 — first usable build / 首个可用版本

> Honest label: this is an early build. Everything below was tested on hardware,
> except the items listed under "Known gaps". / 实话：这是早期版本，下面"已完成"的部分都在实机验证过，缺口单独列出。

## What works / 已完成

**Device / 设备端**

- GC9A01 240×240 round panel, ~30 fps render, ANIM v3 playback (palette + RLE + frame deltas)
- Gesture FSM: single / double / triple / long press (12 host unit tests)
- Screen sleep + touch wake, backlight on/off
- Versioned config + extensible KV pool in NVS (survives power loss)
- Zigbee End Device on endpoint 10 (Mains Power Outlet / OnOff server): joins a real coordinator, reports state, accepts on/off/toggle
- Serial CLI: `cfg` `state` `pair` `scan` `name` `sim` `portal` `sta` `factory` `anim`

**Host app / 上位机 (Windows, `rds-host.exe` / `rds-host-gui.exe`, 37 MB each)**

- Bilingual 中文/English, dark UI, auto-refreshing serial list, connect-state button colours
- All settings over serial: trigger hold, sleep, power-loss policy, ring/badge layout, panel invert & colour order
- Pairing: manual / auto (scans every 4 s) / single-channel lock / trusted-network whitelist / nearby-network scan
- **Images / Animation tab**: pick idle + pressed media (GIF/PNG/JPG/WebP/BMP), circular preview,
  independent scale per image, frame-step thinning, colours, dither, fit mode, build & flash with size estimate
- Single-file exe: no Python required on the target machine

## Known gaps / 已知缺口

| Item | State |
|---|---|
| Home Assistant entity (ZHA) | device side verified only; needs your own coordinator |
| Relay output, low power (ZED / light sleep), on-screen settings UI | not implemented (config fields are placeholders) |
| WebSocket config transport | handshake OK, data frames not working |
| Soak / stress / 1000-toggle latency report | not done |
| Serial bulk animation upload | too slow (console VFS); use the host app's pack+flash path instead |

## Install / 安装

1. Download `rds-host.exe` (console) or `rds-host-gui.exe` (no console window).
2. Plug in the board (USB-C), run the exe — it auto-detects the COM port.
3. For firmware build/flash instructions, see [README](https://github.com/Atul-8/round-display-switch-ha#getting-started).

## Demo media / 演示

- `ha-demo.mp4` — controlling the switch from Home Assistant
- `host-panel-demo.gif` — host app: circular preview with independent scaling
- `custom-image-demo.mp4` — replacing the on-screen image

## Notes / 说明

- The Zigbee stack is **not** bundled in this repository (Apache-2.0, ~25 MB);
  see README → Dependencies.
- Character artwork and demo media are not covered by the MIT license.
- This is a DIY device. Mains switching (once a relay exists) is dangerous; the
  software comes with no warranty.