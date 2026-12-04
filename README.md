# Zigbee Round-Display Switch — XIAO ESP32-C5 + Round Display

**English** | [简体中文](README.zh-CN.md)

**A Zigbee wall switch with a 1.28" round display.** The panel plays your own
animation, a double tap toggles the switch, the state is mirrored on screen and
reported over Zigbee to Home Assistant. Everything the panel shows can be
replaced from the Windows host app: drop in any GIF/PNG/JPG/WebP, preview it in
a circular mask, and flash it to the device.

What it does:

- **Zigbee device** — OnOff switch on endpoint 10, joins a coordinator (ZHA /
  Z2M network), reports state changes, accepts on/off/toggle commands
- **Custom animation** — idle loop + pressed frame, packed to a 256-colour ANIM
  v3 container (palette + RLE + inter-frame deltas), stored in its own flash
  partition so it survives power loss
- **Gesture input** — single tap / double tap / triple tap / long press, driven
  by a tested FSM (12 host unit tests)
- **On-device UI** — character animation, state ring, offline badge; screen
  sleep and wake on touch
- **Windows host app** — bilingual (中文/English), dark UI, all settings over
  serial, circular preview with independent scaling per image, one-click pack
  and flash; ships as a single-file `.exe`
- **Config channels** — unified config service: serial CLI today, WebSocket and
  Zigbee transports are scaffolded

<p align="center">
  <img src="docs/media/host-panel-demo.gif" width="720" alt="Host app: circular preview with independent scaling for idle and pressed images">
  <br>
  <sub>Host app — circular preview, independent scale per image, one-click pack &amp; flash</sub>
</p>

<p align="center">
  <img src="docs/media/ha-demo.gif" width="300" alt="Home Assistant controlling the switch">
  <img src="docs/media/custom-image-demo.gif" width="300" alt="Replacing the on-screen image from the host app">
  <br>
  <sub>Left: Home Assistant control · Right: replacing the on-screen image</sub>
</p>

Demo media (GitHub release assets):

Full-quality versions (release assets, MP4):

| Demo | Link |
|---|---|
| Home Assistant control | [ha-demo.mp4](https://github.com/Atul-8/round-display-switch-ha/releases/download/v0.1/ha-demo.mp4) |
| Replacing the on-screen image | [custom-image-demo.mp4](https://github.com/Atul-8/round-display-switch-ha/releases/download/v0.1/custom-image-demo.mp4) |

The GIFs above live in `docs/media/` (regenerate with
`python tools/make_demo_gifs.py`).

> **Documentation structure** is adapted from
> [Atul-8/xiao-c5-deauther](https://github.com/Atul-8/xiao-c5-deauther)
> (English README + `README.zh-CN.md`, Notice → Features → Layout →
> Requirements → Getting started → Acknowledgements → License). Only the
> document structure is borrowed.

---

## Release status: v0.1 (work in progress)

This is an early, honest build. What works and what does not:

| Area | State |
|---|---|
| Display / animation / gestures / config / sleep | ✅ working, verified on hardware |
| Zigbee join + on/off + reports (against a real coordinator) | ✅ working, verified |
| Host app: config, scan, pairing, custom image upload | ✅ working |
| Host app as single-file `.exe` (v0.1) | ✅ builds and runs |
| Home Assistant entity (ZHA) | ⚠️ only device-side verified; repo needs its own coordinator |
| Relay output, low power (ZED/light sleep), settings UI on screen | ❌ not implemented (config fields are placeholders) |
| WebSocket config transport | ❌ handshake works, data frames not |
| Soak / stress / 1000-toggle latency report | ❌ not done |

## Features

### On the device

- GC9A01 240×240 panel over SPI @40 MHz, 2× 40-row DMA bands, ~30 fps render
- ANIM v3 playback: 256-colour palette, RLE full frames, row-span deltas
- CHSC6X touch with debounce (radio noise was causing phantom long presses)
- Gesture FSM: tap / double / triple / long, extensible action table
- Versioned config with an extensible KV pool in NVS
- Screen sleep/wake, backlight on/off
- Zigbee End Device, endpoint 10 (Mains Power Outlet), OnOff server
- Serial CLI: `cfg`, `state`, `pair`, `scan`, `name`, `sim`, `portal`, `sta`,
  `factory`, `anim`

### In the host app (`tools/host_panel.py`)

| Tab | What you can do |
|---|---|
| Common | rename the device, trigger-hold time, auto screen-off, power-loss policy, panel invert / colour order |
| Display | ring radius/thickness, offline badge angle/radius |
| Network | pairing (manual / auto / single-channel), trusted-network whitelist, nearby-network scan, Wi-Fi STA, setup AP, factory reset |
| Images / Animation | pick idle + pressed media, circular preview, **independent scale per image**, frame-step (thin frames), colours, dither, fit mode, build & flash with size estimate |
| Log | live serial log with command box |

Bilingual UI: 中文 / English switch in the top bar (no Chinese left in English mode).

## Hardware

- **MCU**: Seeed XIAO ESP32-C5 (ESP32-C5HR8, 8 MB flash, 8 MB PSRAM, 802.15.4)
- **Display**: Seeed Round Display for XIAO — GC9A01 240×240, SPI2 @40 MHz,
  CS=GPIO0 / DC=GPIO7 / BL=GPIO11 / SCK=GPIO8 / MOSI=GPIO10
- **Touch**: CHSC6X — I2C 0x2E, SDA=GPIO23 / SCL=GPIO24 / INT=GPIO12;
  BOOT button on GPIO28
- **Serial**: USB-Serial/JTAG (`COMx` on the dev machine)

## Flash layout (8 MB)

```
nvs       0x9000    0x6000
phy_init  0xf000    0x1000
factory   0x10000   0x300000     # app, 3 MB
zb_fct    0x310000  0x1000
anim      0x311000  0x4EF000     # animation package, ~4.9 MB
```

Replacing the animation only rewrites the `anim` partition.

## Repository layout

```
round_display_switch_HA/
├── components/
│   ├── rd_shared/          animation, canvas, KV pool, shared types
│   ├── rd_core/            gesture FSM, on/off state machine, config service
│   ├── rd_interface/       contracts: display / touch / zigbee / config / radio
│   ├── rd_presentation/    UI: animation playback, state ring, layout
│   └── rd_adapters/        GC9A01, CHSC6X, NVS config, Zigbee endpoint, radio mux
├── main/                   app wiring, config table, serial CLI
├── tools/                  host app, asset pipeline, build/flash/package scripts
├── testing/host/           host unit tests (gesture, QOI, KV, preview, i18n)
├── docs/                   BASELINE, ASSETS, HOST_PANEL, THIRD_PARTY_NOTICES, plans
├── .ai/                    requirements, errors, META rules, plans (workflow data)
├── README.md               this file (English)
└── README.zh-CN.md         Simplified Chinese
```

Layering rule: `presentation → interface → core → shared`, adapters implement
interfaces; `shared` has no dependencies.

## Requirements

**Firmware**

- ESP-IDF **v6.1.1** (build runs on an Ubuntu VM; this repo does not build on Windows)
- `components/esp-zigbee-lib/` — **not vendored**, see [Dependencies](#dependencies)
- Seeed XIAO ESP32-C5 + Round Display, USB-C cable

**Host app**

- Windows 10/11 x64, or Python 3.10+ with `pip install pyserial pillow numpy`
- `esptool` ≥ 5 for flashing

## Dependencies

### Zigbee stack (`components/esp-zigbee-lib/`, not shipped in this repo)

Building firmware with Zigbee requires Espressif's prebuilt stack (Apache-2.0,
~25 MB). Clone the repo and obtain it one of two ways, then place it at
**`components/esp-zigbee-lib/`**:

```powershell
# A) with internet: nothing to do — idf.py build fetches it automatically
# B) offline build machine (recommended here):
.\tools\fetch-sdk.ps1                      # fetch to third_party\esp-zigbee-sdk
robocopy third_party\esp-zigbee-sdk\components\esp-zigbee-lib `
         .\components\esp-zigbee-lib /E
Remove-Item .\components\esp-zigbee-lib\idf_component.yml -Force -ErrorAction SilentlyContinue
```

Expected layout (the component directory name matters — CMake references it):

```
components/esp-zigbee-lib/
├── CMakeLists.txt / Kconfig / LICENSE
├── include/          # headers
├── src/              # small glue sources
└── lib/esp32c5/      # prebuilt .a (zczr/zed × debug/release)
```

> If you only use the host app, or only flash a prebuilt `.bin`, you do **not**
> need this.

### Python packages (host app / asset pipeline)

```powershell
pip install pyserial pillow numpy
```

## Getting started

### Firmware (build on Ubuntu VM, flash on Windows)

```powershell
.\tools\build-vm.sh                     # incremental build via VM (artifacts appear locally)
.\tools\build-vm.sh --clean --set-target  # full rebuild
.\tools\flash-host.ps1 -Mode probe      # check the board
.\tools\flash-host.ps1 -Mode full       # first time / partition change
.\tools\flash-host.ps1 -Mode app        # normal iteration
.\tools\flash-host.ps1 -Mode anim -File .\build\anim.bin   # animation only
```

### Host app (Windows executable)

```powershell
.\tools\build-exe.ps1              # console build  -> dist\rds-host.exe
.\tools\build-exe.ps1 -Windowed    # windowed build -> dist\rds-host-gui.exe
```

- ~37 MB, bundles Python runtime, tkinter, Pillow, numpy, pyserial, esptool
- the Images/Animation tab keeps working when frozen (in-process packer + esptool)
- smoke test: `dist\rds-host.exe --selftest-anim docs\空闲时间.gif` (pack only, no flashing)
- `dist\rds-host.exe --version` prints the build version

Run from source:

```powershell
python tools\host_panel.py --port COMx      # GUI
python tools\host_panel.py --cli --port COMx --list --state
```

### Replace the on-screen animation

1. Host app → **Images / Animation**
2. Pick the idle image (loop) and the pressed image (shown on trigger)
3. Adjust each scale independently (1.00 fills 240 px; 0.70 keeps the corners
   inside the circle), plus fps / frame-step / colours / dither
4. **Build and flash** — the package is written to the `anim` partition and the
   device restarts with the new media

Command line equivalent:

```powershell
python tools\anim_apply.py --idle 空闲.gif --pressed 按下.gif --port COMx
```

Frame rate: `fps = 0` follows the source GIF speed; manual fps only changes
playback speed, not package size — reduce size with **frame-step** (keep 1 of
N frames), colours or scale.

### Zigbee pairing

1. Device: host app → **Network → Start pairing** (or `pair auto` — scans every
   4 s and joins as soon as a coordinator opens permit-join)
2. Coordinator (ZHA): add device / permit join
3. Recommended: lock the channel first (`pair ch <n>`) and let the device learn
   the trusted network (extended PAN ID); it will leave automatically if it
   joins a different network

## Architecture

```
Host app (Windows .exe) ── serial / CLI ──┐
                                          ▼
Device presentation: ui.c ── animation, state ring, layout
        │
        ▼
Device interface: display_if / touch_if / zb_if / config_if / radio_if
        │
        ▼
Device core: gesture FSM, on/off state machine, config service (single source of truth)
        │
        ▼
Device shared: ANIM decode, canvas, KV pool
        ▲
        └── adapters: GC9A01, CHSC6X, NVS, Zigbee endpoint, radio mux
```

Design rules:

- **One owner per screen** — only the UI task writes the panel.
- **One config source** — every transport (serial / web / Zigbee) goes through
  `cfg_set()`; changes are broadcast back to all channels.
- **Adapters implement interfaces** — no cross-layer calls.
- **Animation is data, not code** — the packer runs on the PC; the MCU only
  decodes and renders.

## Acknowledgements

| Project | License | Relationship |
|---|---|---|
| [espressif/esp-zigbee-sdk](https://github.com/espressif/esp-zigbee-sdk) | Apache-2.0 | Zigbee stack (prebuilt, not vendored) |
| [espressif/esp-idf](https://github.com/espressif/esp-idf) | Apache-2.0 | Build framework, drivers |
| [espressif/esp-bsp — esp_lcd_gc9a01](https://github.com/espressif/esp-bsp) | Apache-2.0 | GC9A01 panel driver |
| [Pillow](https://python-pillow.org/) | MIT-CMU | Host app image decode / preview |
| [pyserial](https://github.com/pyserial/pyserial) | BSD-3-Clause | Host app serial |
| [PyInstaller](https://pyinstaller.org/) | GPL-2.0 with bootloader exception | Packaging the host app into an exe |
| Seeed Studio | hardware | XIAO ESP32-C5, Round Display |
| Character artwork | project-local | not distributed; see `docs/ASSETS.md` |

Full texts and notes: [`NOTICE`](NOTICE) and
[`docs/THIRD_PARTY_NOTICES.md`](docs/THIRD_PARTY_NOTICES.md).

## License

Code in this repository is released under the **MIT License** — see
[`LICENSE`](LICENSE). Third-party components keep their own licenses: the
prebuilt Zigbee stack is Apache-2.0, and the GC9A01 driver is Apache-2.0. When
redistributing a firmware binary, ship `NOTICE` together with it.

Character artwork and demo media are **not** covered by the MIT license and are
not part of the repository.

## Safety and legal

This is a DIY home-automation device, not a certified product.

- Mains switching (once a relay is actually implemented) involves lethal
  voltage — never work on it while energised, and follow local electrical code.
- Zigbee channels overlap Wi-Fi; pick a channel that does not collide with your
  access point.
- The device stores network keys in NVS without encryption — treat a discarded
  board as a discarded key.
- The software is provided as-is, without warranty of any kind. You are
  responsible for how you use it and for complying with local regulations.