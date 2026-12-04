#!/usr/bin/env bash
# =============================================================================
# vm-probe.sh — 体检 idf_vm 构建机（在 VM 侧执行，也可从 Windows 经 ssh 调用）
#
#   ssh <build-host> 'bash <repo-on-vm>/tools/vm-probe.sh'
#
# 检查：ESP-IDF 版本、esp32c5(riscv32) 工具链、共享目录挂载、IDF_TARGET 支持列表。
# 退出码 0 = 可用；非 0 = 缺东西（打印缺什么）。
# =============================================================================
set -uo pipefail

IDF_PATH="${IDF_PATH:-$HOME/esp/esp-idf}"
FAIL=0

say() { printf '[probe] %s\n' "$*"; }
bad() { printf '[probe] MISSING: %s\n' "$*" >&2; FAIL=1; }

# --- ESP-IDF -----------------------------------------------------------------
if [ -f "$IDF_PATH/export.sh" ]; then
  say "IDF_PATH = $IDF_PATH"
else
  bad "找不到 $IDF_PATH/export.sh"
fi

if [ -f "$IDF_PATH/export.sh" ]; then
  # shellcheck disable=SC1091
  . "$IDF_PATH/export.sh" >/dev/null 2>&1 || { bad "export.sh 执行失败"; }
  if command -v idf.py >/dev/null 2>&1; then
    say "idf.py   = $(idf.py --version 2>&1 | tail -1)"
  else
    bad "idf.py 不在 PATH（export.sh 未生效）"
  fi
fi

# --- esp32c5 工具链（riscv32-esp-elf）---------------------------------------
if ls -d "$HOME"/.espressif/tools/riscv32-esp-elf/* >/dev/null 2>&1; then
  say "riscv32  = $(ls -d "$HOME"/.espressif/tools/riscv32-esp-elf/* | head -1 | xargs -r basename)"
else
  bad "未安装 riscv32-esp-elf 工具链（esp32c5 编译需要）"
fi

# --- 共享目录 -----------------------------------------------------------------
if grep -q vboxsf /proc/mounts; then
  grep vboxsf /proc/mounts | awk '{print "[probe] share   = " $2 " (" $3 ")"}'
else
  bad "没有 vboxsf 挂载（Windows 共享盘不可见）"
fi

# --- 网络（VM 只有 host-only，无外网；必须由主机预取源码） -------------------
if ip route 2>/dev/null | grep -q '^default'; then
  say "network  = 有默认路由（可直连外网）"
else
  say "network  = 无默认路由（host-only）→ 外部源码必须由主机经共享目录送入"
fi

# --- 串口（本机烧录为主，这里仅记录） -----------------------------------------
say "groups   = $(id -nG)"

[ "$FAIL" -eq 0 ] && say "OK" || say "FAILED"
exit "$FAIL"