# THIRD_PARTY_NOTICES

本项目包含以下第三方组件（均为 Apache-2.0，随仓库 vendor，未修改其实现逻辑）：

## 1. espressif/esp-zigbee-lib 2.1.0

- 路径：`components/esp-zigbee-lib/`
- 许可：Apache License 2.0
- 来源：https://github.com/espressif/esp-zigbee-sdk
- 说明：仅保留 esp32c5 预编译库（`lib/esp32c5/*.a`），删除了 `idf_component.yml` 以适配离线构建机

## 2. espressif/esp_lcd_gc9a01 2.0.4

- 路径：`components/esp_lcd_gc9a01/`
- 许可：Apache License 2.0
- 来源：https://components.espressif.com/components/espressif/esp_lcd_gc9a01
- 修改：`CMakeLists.txt` 改为直接注册组件（去掉 `cmake_utilities` 依赖），并显式定义版本宏

## 3. ESP-IDF v6.1.1

- 未随仓库分发，由构建机 `/home/atul/esp/esp-idf` 提供
- 许可：Apache License 2.0

## 4. QOI 图像格式

- 本项目为**独立实现**（`components/rd_shared/src/qoi.c`、`tools/pack_anim.py`），未复制参考实现代码
- 规范：https://qoi.org （参考实现 MIT）

## 5. 角色素材

见 `docs/ASSETS.md`：DSH 鲸鱼娘 / 大肥鱼为项目原创，可随固件与仓库再分发。

---

Apache-2.0 全文见各组件目录内 `LICENSE` / `license.txt`。