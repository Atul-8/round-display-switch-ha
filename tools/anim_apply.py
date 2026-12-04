"""anim_apply.py — 上位机一侧完成"素材 → ANIM 包 → 写入设备 anim 分区"

复用已验证链路，不新增设备端代码：
  1) tools/pack_anim_v3.py   把 GIF/PNG/JPG/WebP 压成 ANIM v3（调色板+RLE+帧间差分）
  2) esptool 把产物写到 0x311000（anim 分区，掉电保持）
  3) esptool 复位，设备开机即加载新素材

用法：
  python tools/anim_apply.py --idle 空闲.gif --pressed 按下.gif
  python tools/anim_apply.py --idle a.gif --build-only -o build/anim.bin
  python tools/anim_apply.py --idle a.gif --pressed b.gif --port COMx --fps-idle 20 --scale-pressed 0.7
"""
from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PACKER = ROOT / "tools" / "pack_anim_v3.py"
ANIM_OFFSET = 0x311000
ANIM_CAP = 0x4EF000  # 分区大小


def build(idle: Path, pressed: Path | None, fps_idle: int, fps_pressed: int,
          scale_idle: float, scale_pressed: float, fit_idle: str, fit_pressed: str,
          colors: int, out: Path, dither: bool = False,
          every_idle: int = 1, every_pressed: int = 1) -> Path:
    out.parent.mkdir(parents=True, exist_ok=True)
    cmd = [sys.executable, str(PACKER),
           "--clip", f"idle={idle}:{fps_idle}:{scale_idle}:{max(1, every_idle)}",
           "--colors", str(colors), "--fit", fit_idle, "-o", str(out)]
    if dither:
        cmd.append("--dither")
    if pressed:
        cmd += ["--clip", f"trigger={pressed}:{fps_pressed}:{scale_pressed}:{max(1, every_pressed)}"]
    print(f"[build] 打包中…（空闲={idle.name}"
          + (f"，按下={pressed.name}" if pressed else "，无按下素材") + "）")
    if getattr(sys, "frozen", False):
        import contextlib
        import io

        import pack_anim_v3

        buf = io.StringIO()
        real_argv = sys.argv
        rc = 0
        try:
            sys.argv = ["pack_anim_v3"] + cmd[2:]
            with contextlib.redirect_stdout(buf), contextlib.redirect_stderr(buf):
                try:
                    pack_anim_v3.main()
                except SystemExit as e:
                    rc = int(e.code or 0) if isinstance(e.code, int) else 1
        finally:
            sys.argv = real_argv
        text = buf.getvalue()
        for line in text.strip().splitlines()[-6:]:
            print("   " + line)
        if rc != 0:
            raise SystemExit("打包失败")
    else:
        r = subprocess.run(cmd, capture_output=True, text=True)
        for line in r.stdout.strip().splitlines()[-6:]:
            print("   " + line)
        if r.returncode != 0:
            sys.stderr.write(r.stderr[-1500:])
            raise SystemExit("打包失败")

    size = out.stat().st_size
    print(f"[build] 产物 {out} ({size/1024/1024:.2f} MB)")
    if size > ANIM_CAP:
        raise SystemExit(f"素材过大：{size} 字节 > 分区容量 {ANIM_CAP} 字节，请减帧/降色/缩小")
    return out


def flash(port: str, pak: Path, baud: int) -> None:
    cmd = ["esptool", "--chip", "esp32c5", "-p", port, "-b", str(baud),
           "--before", "default-reset", "--after", "hard-reset",
           "write-flash", "-z", hex(ANIM_OFFSET), str(pak)]
    print(f"[flash] 写入 anim 分区 {hex(ANIM_OFFSET)} …")
    if getattr(sys, "frozen", False):
        import contextlib
        import io

        import esptool

        buf = io.StringIO()
        rc = 0
        try:
            with contextlib.redirect_stdout(buf), contextlib.redirect_stderr(buf):
                try:
                    esptool.main(cmd[1:])
                except SystemExit as e:
                    rc = int(e.code or 0) if isinstance(e.code, int) else 1
        finally:
            pass
        tail = buf.getvalue()
    else:
        r = subprocess.run(cmd, capture_output=True, text=True)
        tail = (r.stdout or "") + (r.stderr or "")
        rc = r.returncode
    for line in tail.strip().splitlines()[-6:]:
        print("   " + line)
    if rc != 0 or "Hash of data verified" not in tail:
        raise SystemExit(f"烧录失败（退出码 {rc}）")
    print("[flash] 完成，设备已复位并加载新素材")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--idle", required=True, help="空闲图案：gif/png/jpg/webp")
    ap.add_argument("--pressed", default=None, help="按下/触发图案（可选）")
    ap.add_argument("--port", default=None, help="serial port, e.g. COM5 / /dev/ttyUSB0")
    ap.add_argument("--baud", type=int, default=460800)
    ap.add_argument("--fps-idle", type=int, default=0, help="0=跟随素材原速")
    ap.add_argument("--fps-pressed", type=int, default=0, help="0=跟随素材原速")
    ap.add_argument("--scale-idle", type=float, default=1.0)
    ap.add_argument("--scale-pressed", type=float, default=0.70)
    ap.add_argument("--fit-idle", default="square", choices=["square", "circle"])
    ap.add_argument("--fit-pressed", default="square", choices=["square", "circle"])
    ap.add_argument("--every-idle", type=int, default=1, help="空闲图抽帧：每 N 帧取 1")
    ap.add_argument("--every-pressed", type=int, default=1, help="按下图抽帧：每 N 帧取 1")
    ap.add_argument("--colors", type=int, default=256)
    ap.add_argument("--dither", action="store_true", help="开启抖动（渐变更平滑）")
    ap.add_argument("-o", "--out", default=str(ROOT / "build" / "anim.bin"))
    ap.add_argument("--build-only", action="store_true")
    a = ap.parse_args()

    idle = Path(a.idle)
    if not idle.exists():
        raise SystemExit(f"找不到空闲图案: {idle}")
    pressed = Path(a.pressed) if a.pressed else None
    if pressed and not pressed.exists():
        raise SystemExit(f"找不到按下图案: {pressed}")

    out = build(idle, pressed, a.fps_idle, a.fps_pressed, a.scale_idle, a.scale_pressed,
                a.fit_idle, a.fit_pressed, a.colors, Path(a.out), a.dither,
                a.every_idle, a.every_pressed)
    if a.build_only:
        return 0
    flash(a.port, out, a.baud)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())