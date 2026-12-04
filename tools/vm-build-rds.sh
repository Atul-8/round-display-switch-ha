#!/usr/bin/env bash
# =============================================================================
# vm-build-rds.sh — 在 idf_vm 上构建本工程（VM 侧执行，工作目录在本地盘）
#
#   ssh <build-host> 'bash <repo-on-vm>/tools/vm-build-rds.sh [--clean] [--set-target]'
#
# 为什么 stage：vboxsf 上首次全量构建会挂死（实测 29 分钟无产物）。
# 本脚本 rsync 共享目录 → /tmp/rds-build（ext4）编译，再把 build/ 回拷共享目录，
# 主机侧立即可见、可直接烧录。
# =============================================================================
set -uo pipefail

IDF_PATH="${IDF_PATH:-$HOME/esp/esp-idf}"
SRC="${SRC:-$(cd "$(dirname "$0")/.." && pwd)}"   # 默认=脚本上一级目录，可通过 SRC 覆盖
WORK="${WORK:-/tmp/rds-build}"
TARGET="${TARGET:-esp32c5}"

DO_CLEAN=0
DO_SET=0
for a in "$@"; do
  case "$a" in
    --clean) DO_CLEAN=1 ;;
    --set-target) DO_SET=1 ;;
  esac
done

say() { printf '[vm] %s\n' "$*"; }
die() { printf '[vm] FAIL: %s\n' "$*" >&2; exit 1; }

[ -d "$SRC" ] || die "共享目录看不到工程: $SRC"
mkdir -p "$WORK"
say "同步源码（跳过 build/.git）"
rsync -a --delete --exclude 'build/' --exclude '.git/' --exclude '.ai/' "$SRC/" "$WORK/" || die "rsync 失败"

# shellcheck disable=SC1091
. "$IDF_PATH/export.sh" >/dev/null 2>&1 || die "export.sh 失败"
say "idf.py: $(idf.py --version 2>&1 | tail -1)"

cd "$WORK" || die "cd 失败"
# set-target 前必须清掉旧的 build（残留的非 CMake 目录会让 fullclean 拒绝执行）
if [ "$DO_SET" -eq 1 ] || [ "$DO_CLEAN" -eq 1 ]; then
  rm -rf build
fi
if [ "$DO_SET" -eq 1 ]; then
  say "set-target $TARGET"
  idf.py set-target "$TARGET" > /tmp/rds-set.log 2>&1 || { tail -25 /tmp/rds-set.log; die "set-target 失败"; }
fi

say "编译中…"
if ! idf.py build > /tmp/rds-build.log 2>&1; then
  grep -E 'error:|错误|FAILED|undefined reference' /tmp/rds-build.log | head -30
  echo "---- tail ----"
  tail -25 /tmp/rds-build.log
  die "编译失败（完整日志 /tmp/rds-build.log）"
fi

say "回拷 build/"
rsync -a "$WORK/build/" "$SRC/build/" || die "回拷失败"
say "产物："
ls -l "$SRC"/build/*.bin 2>/dev/null | grep -v flash_args
say "PASS"
exit 0