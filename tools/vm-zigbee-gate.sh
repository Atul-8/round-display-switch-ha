#!/usr/bin/env bash
# =============================================================================
# vm-zigbee-gate.sh — s1/T-001 门禁：官方 esp-zigbee-sdk on_off_light 示例在
#                     IDF v6.1.1 上能否为 esp32c5 编译通过。
#
#   ssh <build-host> 'bash <repo-on-vm>/tools/vm-zigbee-gate.sh'
#
# VM 无外网（docs/BASELINE.md §2），所以源码由 Windows 主机经 ghfast 代理预取到
# third_party/esp-zigbee-sdk，再从共享目录拷到 VM 本地盘编译（vboxsf 全量构建会挂死）。
# 组件依赖已改成 path: 本地路径（无注册表访问）。
# =============================================================================
set -uo pipefail

IDF_PATH="${IDF_PATH:-$HOME/esp/esp-idf}"
SRC_SHARE="${SRC_SHARE:-$(cd "$(dirname "$0")/.." && pwd)/third_party/esp-zigbee-sdk}"   # 可用 SRC_SHARE 覆盖
WORK="${WORK:-/tmp/ezb}"
EX_NAME="${EX_NAME:-on_off_light}"

say() { printf '[gate] %s\n' "$*"; }
die() { printf '[gate] FAIL: %s\n' "$*" >&2; exit 1; }

[ -d "$SRC_SHARE" ] || die "共享目录里没有 SDK：$SRC_SHARE（在 Windows 侧运行 tools/fetch-sdk.ps1）"

# --- 1. 搬到 VM 本地盘 -------------------------------------------------------
say "同步 $SRC_SHARE → $WORK（本地 ext4，避免 vboxsf 全量构建挂死）"
mkdir -p "$WORK"
rsync -a --delete "$SRC_SHARE/" "$WORK/" || die "rsync 失败"
say "源码 $(du -sh "$WORK" | cut -f1)，HEAD $(cat "$WORK/.git/HEAD" 2>/dev/null | cut -c1-40)"

EX_DIR="$WORK/examples/home_automation_devices/$EX_NAME"
[ -d "$EX_DIR" ] || die "示例不存在: $EX_DIR"

# --- 2. 环境 ----------------------------------------------------------------
# shellcheck disable=SC1091
. "$IDF_PATH/export.sh" >/dev/null 2>&1 || die "export.sh 失败"
say "idf.py: $(idf.py --version 2>&1 | tail -1)"
grep -n 'path:' "$EX_DIR/main/idf_component.yml" | sed 's/^/  /'

# --- 3. 编译 ----------------------------------------------------------------
cd "$EX_DIR" || die "cd 失败"
say "set-target esp32c5"
idf.py set-target esp32c5 > /tmp/ezb-st.log 2>&1 || { tail -20 /tmp/ezb-st.log; die "set-target 失败"; }

say "build（首次约 1-3 分钟）"
if ! idf.py build > /tmp/ezb-build.log 2>&1; then
  tail -40 /tmp/ezb-build.log
  die "编译失败（完整日志 /tmp/ezb-build.log）"
fi

# --- 4. 取证 ----------------------------------------------------------------
say "---- 产物 ----"
ls -l build/*.bin 2>/dev/null | grep -v flash_args
say "---- 依赖锁定 ----"
[ -f dependencies.lock ] && cat dependencies.lock
say "---- 体积 ----"
idf.py size 2>/dev/null | grep -E 'Total image size|DRAM|Flash Code|Used stat|IRAM' | head -10

say "PASS"
exit 0