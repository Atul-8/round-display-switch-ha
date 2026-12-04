#!/usr/bin/env python3
"""make_whale_girl.py — 程序化生成「DSH 鲸鱼娘」240x240 圆屏动画帧。

角色为本项目原创（无外部素材引用）：鲸鱼少女，蓝绿配色，水手领，尾鳍摆动 + 眨眼 + 气泡。
输出：
  build/whale_frames/frame_000.png ...   （给 tools/pack_anim.py 打包）
  build/whale_preview.gif                （人眼预览）

用法：
  python tools/make_whale_girl.py [--frames 48] [--fps 15]
"""
from __future__ import annotations

import argparse
import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

W = H = 240
SS = 3  # 超采样倍数（先画 720x720 再缩小，得到抗锯齿）

# ---- 配色 ---------------------------------------------------------------
BG_TOP = (8, 12, 26)
BG_BOT = (14, 22, 44)
SKIN = (255, 228, 214)
SKIN_SHADE = (240, 198, 186)
WHALE = (46, 104, 214)      # 鲸鱼蓝
WHALE_DARK = (30, 68, 156)
WHALE_LIGHT = (86, 196, 255)  # 高光青
BELLY = (232, 244, 255)
EYE = (18, 22, 38)
EYE_HI = (255, 255, 255)
BLUSH = (255, 138, 160)
MOUTH = (150, 60, 70)
COLLAR = (250, 252, 255)
COLLAR_LINE = (70, 130, 220)


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def bg(draw: ImageDraw.ImageDraw, t: float):
    """竖向渐变背景 + 中心柔光。"""
    for y in range(H * SS):
        c = lerp(BG_TOP, BG_BOT, y / (H * SS))
        draw.line([(0, y), (W * SS, y)], fill=c)
    cx, cy, r = 120 * SS, 130 * SS, 105 * SS
    glow = Image.new("RGBA", (W * SS, H * SS), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(40, 90, 180, 40))
    glow = glow.filter(ImageFilter.GaussianBlur(18 * SS // 3))
    return glow


def ellipse(d, box, fill, outline=None, width=0):
    d.ellipse([v * SS for v in box], fill=fill, outline=outline, width=width * SS)


def polygon(d, pts, fill):
    d.polygon([(x * SS, y * SS) for x, y in pts], fill=fill)


def arc(d, box, start, end, fill, width):
    d.arc([v * SS for v in box], start, end, fill=fill, width=width * SS)


def line(d, pts, fill, width):
    d.line([(x * SS, y * SS) for x, y in pts], fill=fill, width=width * SS, joint="curve")


def draw_tail(d, sway: float):
    """右下尾鳍：随 sway（-1..1）摆动。"""
    base_x, base_y = 178, 176
    a = sway * 18  # 度
    rad = math.radians(a)
    def rot(px, py):
        dx, dy = px - base_x, py - base_y
        return (base_x + dx * math.cos(rad) - dy * math.sin(rad),
                base_y + dx * math.sin(rad) + dy * math.cos(rad))
    # 尾柄
    line(d, [(150, 168), (172, 178)], WHALE_DARK, 9)
    # 双叶尾鳍
    fluke = [(168, 176), (196, 158), (204, 176), (196, 196)]
    polygon(d, [rot(*p) for p in fluke], WHALE)
    polygon(d, [rot(*p) for p in [(172, 178), (186, 186), (192, 200), (176, 194)]], WHALE_DARK)


def draw_body(d, bob: float, breath: float):
    cy = 168 + bob
    # 身体（水手服）
    ellipse(d, (86, cy - 8, 154, cy + 46), COLLAR)
    ellipse(d, (92, cy + 6, 148, cy + 44), (236, 244, 252))
    # 领巾
    polygon(d, [(120, cy + 2), (104, cy + 15), (120, cy + 12), (136, cy + 15)], COLLAR_LINE)
    # 领口条纹
    line(d, [(100, cy + 6), (140, cy + 6)], COLLAR_LINE, 2)


def draw_head(d, bob: float, blink: float, happy: float):
    cx, cy = 120, 118 + bob
    r = 52 + breath_delta(blink)
    # 鲸鱼头套（覆盖头顶，露出脸）
    ellipse(d, (cx - r - 6, cy - r - 24, cx + r + 6, cy + r - 6), WHALE)
    ellipse(d, (cx - r - 2, cy - r - 20, cx + r + 2, cy + r - 12), WHALE_LIGHT)
    # 脸
    ellipse(d, (cx - 40, cy - 34, cx + 40, cy + 40), SKIN)
    # 腮红
    ellipse(d, (cx - 42, cy + 4, cx - 24, cy + 16), BLUSH)
    ellipse(d, (cx + 24, cy + 4, cx + 42, cy + 16), BLUSH)
    # 眼睛（blink: 1=睁 0=闭）
    eh = max(1.0, 12 * blink)
    for sx in (-1, 1):
        ex = cx + sx * 20
        ellipse(d, (ex - 9, cy - 12 - eh / 2, ex + 9, cy - 12 + eh / 2), EYE)
        if blink > 0.6:
            ellipse(d, (ex - 4, cy - 16, ex + 1, cy - 11), EYE_HI)
    # 嘴
    if happy > 0.5:
        arc(d, (cx - 10, cy + 6, cx + 10, cy + 22), 0, 180, MOUTH, 2)
    else:
        arc(d, (cx - 8, cy + 10, cx + 8, cy + 20), 20, 160, MOUTH, 2)
    # 头顶喷水
    sp = 6 + 6 * (0.5 + 0.5 * math.sin(happy * 6.28))
    for i, (dx, dy) in enumerate([(-6, -r - 22), (0, -r - 30), (6, -r - 22)]):
        ellipse(d, (cx + dx - 3, cy + dy - 3 - sp * 0.4, cx + dx + 3, cy + dy + 3 - sp * 0.4), WHALE_LIGHT)


def breath_delta(blink: float) -> float:
    return 0.0


def draw_bubbles(d, t: float):
    for i in range(5):
        phase = (t + i * 0.2) % 1.0
        x = 38 + (i % 2) * 150 + math.sin(phase * 6.28 + i) * 6
        y = 210 - phase * 150
        r = 3 + (i % 3)
        a = int(160 * (1 - phase))
        col = (120, 200, 255, max(0, a))
        d.ellipse([(x - r) * SS, (y - r) * SS, (x + r) * SS, (y + r) * SS], outline=col, width=1 * SS)


def render_frame(i: int, n: int, fps: int) -> Image.Image:
    img = Image.new("RGB", (W * SS, H * SS), BG_TOP)
    d = ImageDraw.Draw(img)
    t = i / n

    glow = bg(d, t)
    img = Image.alpha_composite(img.convert("RGBA"), glow)
    d = ImageDraw.Draw(img)

    bob = math.sin(t * 6.28318) * 2.5
    sway = math.sin(t * 6.28318)
    # 眨眼：每 48 帧眨一次，持续 3 帧
    blink_phase = (i % 48)
    blink = 0.0 if 2 <= blink_phase <= 4 else 1.0
    if blink_phase == 1 or blink_phase == 5:
        blink = 0.5
    # 开心（跟随呼吸）
    happy = 1.0 if math.sin(t * 6.28318) > -0.2 else 0.0

    draw_bubbles(d, t)
    draw_tail(d, sway)
    draw_body(d, bob, 0)
    draw_head(d, bob, blink, happy)

    out = img.convert("RGB").resize((W, H), Image.LANCZOS)
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--frames", type=int, default=48)
    ap.add_argument("--fps", type=int, default=15)
    ap.add_argument("--out", default="build/whale_frames")
    ap.add_argument("--gif", default="build/whale_preview.gif")
    args = ap.parse_args()

    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)
    for f in out_dir.glob("*.png"):
        f.unlink()

    frames = []
    for i in range(args.frames):
        im = render_frame(i, args.frames, args.fps)
        im.save(out_dir / f"frame_{i:03d}.png")
        frames.append(im)

    gif = Path(args.gif)
    gif.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(gif, save_all=True, append_images=frames[1:],
                   duration=int(1000 / args.fps), loop=0)
    print(f"wrote {len(frames)} frames -> {out_dir}, preview -> {gif}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())