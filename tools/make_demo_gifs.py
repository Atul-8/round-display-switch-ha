"""make_demo_gifs.py — 把演示视频裁切/缩放/抽帧转成适合 README 的 GIF

用法：python tools/make_demo_gifs.py
输入：docs/素材/*.mp4|*.gif
输出：docs/media/*.gif（README 直接引用，随仓库分发）

体积控制：限制时长 + 宽度 + 帧率 + 调色板位数（两遍 palettegen/paletteuse）。
目标是每个 GIF ≤ 3MB，链接进 README 能直接播放。
"""
from __future__ import annotations

import subprocess
from pathlib import Path

import imageio_ffmpeg

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "docs" / "素材"
OUT = ROOT / "docs" / "media"
FFMPEG = imageio_ffmpeg.get_ffmpeg_exe()

# (源文件, 输出名, 宽度, 帧率, 颜色数, 截取秒数)
JOBS = [
    ("HA使用演示视频.mp4", "ha-demo.gif", 320, 8, 64, 9.0),
    ("更换图片演示视频.mp4", "custom-image-demo.gif", 320, 8, 64, 9.0),
    ("上位机预览配置动图.gif", "host-panel-demo.gif", 720, 12, 96, 6.0),
]


def to_gif(src: Path, dst: Path, width: int, fps: int, colors: int, seconds: float) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    vf = (
        f"fps={fps},scale={width}:-1:flags=lanczos,"
        f"split[a][b];[a]palettegen=max_colors={colors}[p];"
        f"[b][p]paletteuse=dither=bayer:bayer_scale=4"
    )
    cmd = [FFMPEG, "-y", "-t", f"{seconds}", "-i", str(src), "-vf", vf, "-loop", "0", str(dst)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        tail = (r.stderr or "").strip().splitlines()[-4:]
        raise SystemExit(f"{src.name} 转 GIF 失败:\n" + "\n".join(tail))


def main() -> int:
    total = 0
    for name, out, width, fps, colors, seconds in JOBS:
        src = SRC / name
        if not src.exists():
            print(f"SKIP {name}（不存在）")
            continue
        dst = OUT / out
        to_gif(src, dst, width, fps, colors, seconds)
        mb = dst.stat().st_size / 1024 / 1024
        total += mb
        print(f"OK {name} -> docs/media/{out} ({mb:.2f} MB)")
    print(f"合计 {total:.2f} MB")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())