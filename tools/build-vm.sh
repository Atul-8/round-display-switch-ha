#!/usr/bin/env bash
# =============================================================================
# build-vm.sh — 在 idf_vm 上编译本工程（Windows 侧调用，git-bash/PowerShell 均可）
#
#   ./tools/build-vm.sh                 # 增量编译（工程留在共享目录，产物主机立即可见）
#   ./tools/build-vm.sh --clean         # 全量：先 rsync 到 VM 本地盘再编（共享目录全量会挂死）
#   ./tools/build-vm.sh --set-target    # 首次：idf.py set-target esp32c5
#   ./tools/build-vm.sh --size          # 编完打印 size / size-components 摘要
#   ./tools/build-vm.sh --check         # 只体检构建机
#
# 说明：
#   * VM 无外网（见 docs/BASELINE.md §2），组件必须已 vendor 进 components/，
#     否则 idf.py 会在 dependency 解析阶段失败。
#   * 默认布尔参数走 SPDX 兼容的 `--flag` / `--no-flag` 形式。
# =============================================================================
set -uo pipefail

PROJ_WIN="$(cd "$(dirname "$0")/.." && pwd)"          # E:/.../round_display_switch_HA
IDF_PATH="${IDF_PATH:-/home/atul/esp/esp-idf}"
VM_HOST="${VM_HOST:-build-host}"   # 你的构建机 SSH 别名
STAGE_DIR="${STAGE_DIR:-/tmp/rds-build}"
TARGET="${TARGET:-esp32c5}"

DO_CLEAN=0; DO_SET_TARGET=0; DO_SIZE=0; MODE=build

say() { printf '[build] %s\n' "$*"; }
die() { printf '[build] FAIL: %s\n' "$*" >&2; exit 1; }

for a in "$@"; do
  case "$a" in
    --clean) DO_CLEAN=1 ;;
    --set-target) DO_SET_TARGET=1 ;;
    --size) DO_SIZE=1 ;;
    --check) MODE=check ;;
    -h|--help) sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) die "未知参数: $a" ;;
  esac
done

rsh() { ssh -o BatchMode=yes -o ConnectTimeout=15 -o ServerAliveInterval=30 "$VM_HOST" "$@"; }

if [ "$MODE" = check ]; then
  rsh "bash '$PROJ_WIN/tools/vm-probe.sh'" 2>/dev/null \
    || die "VM 上找不到 $VMP —— 请用 -Project <共享盘路径> 指定工程位置"
  exit $?
fi

# --- 盘符路径 → vboxsf 挂载点 ------------------------------------------------
vm_path() {
  local p="$1"
  case "$p" in /media/*|/home/*|/tmp/*|/mnt/*) echo "$p"; return ;; esac
  local drive rest
  drive="$(printf '%s' "${p:0:1}" | tr '[:lower:]' '[:upper:]')"
  rest="${p:2}"; rest="${rest#/}"
  echo "/media/sf_${drive}_DRIVE/${rest}"
}

VMP="$(vm_path "$PROJ_WIN")"
rsh "[ -d '$VMP' ]" || die "VM 上找不到工程目录: $VMP"

ENV=". $IDF_PATH/export.sh >/dev/null 2>&1 || { echo 'export.sh 失败'; exit 1; }"

if [ "$DO_CLEAN" -eq 1 ] || [ "$DO_SET_TARGET" -eq 1 ]; then
  # ---- 全量/换 target：搬到 VM 本地盘（vboxsf 全量会挂死） ----
  say "staging → $STAGE_DIR（rsync，跳过 build/ 与 .git/）"
  rsh "mkdir -p '$STAGE_DIR'" || die "创建 stage 目录失败"
  rsync -a --delete --exclude 'build/' --exclude '.git/' --exclude '.ai/' "$PROJ_WIN/" "$VM_HOST:$STAGE_DIR/" \
    || die "rsync 失败"
  CMD="cd '$STAGE_DIR' && $ENV"
  [ "$DO_SET_TARGET" -eq 1 ] && CMD="$CMD && idf.py set-target $TARGET"
  [ "$DO_CLEAN" -eq 1 ] && CMD="$CMD && rm -rf build"
  CMD="$CMD && idf.py build"
  say "在 VM 本地盘编译…"
  rsh "$CMD" 2>&1 | tr '\r' '\n' | grep -vE '^\[[0-9]+/[0-9]+\]|^Building |^-- ' || die "编译失败"
  say "回拷产物 → build/"
  rsync -a "$VM_HOST:$STAGE_DIR/build/" "$PROJ_WIN/build/" || die "回拷失败"
else
  # ---- 增量：共享目录 in-place（产物主机立即可见） ----
  CMD="cd '$VMP' && $ENV && idf.py build"
  say "增量编译（共享目录）…"
  rsh "$CMD" 2>&1 | tr '\r' '\n' | grep -vE '^\[[0-9]+/[0-9]+\]|^Building |^-- ' || die "编译失败"
fi

if [ "$DO_SIZE" -eq 1 ]; then
  say "---- size ----"
  rsh "cd '$VMP' && $ENV && idf.py size 2>/dev/null | grep -E 'Total image size|DRAM|Flash Code|IRAM' | head -10"
fi

say "产物："
ls -l --time-style=+%H:%M:%S "$PROJ_WIN"/build/*.bin 2>/dev/null | grep -v flash_args || say "(未见 bin)"
say "PASS"