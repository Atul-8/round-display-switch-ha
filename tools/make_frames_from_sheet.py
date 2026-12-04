"""make_frames_from_sheet.py — 用角色三视图（真实画作）生成圆屏动画帧。

做法：取正面视图 → 去白底 → 缩放到安全区 → 逐帧做「呼吸/上下浮动/轻微摆动」，
再叠加眨眼（检测深色眼睛区域后盖一层肤色）与上浮气泡。

用法：python tools/make_frames_from_sheet.py [--frames 48] [--fps 15]
输出：build/whale_frames/frame_*.png（供 pack_anim.py 打包）+ build/whale_preview.gif
"""
from __future__ import annotations

import argparse
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parents[1]
W = H = 240
SHEET = ROOT / "docs" / "dafeiyu-chibi-character-sheet.png"


def load_front() -> Image.Image:
    p = ROOT / "build" / "sheet_panels" / "front.png"
    img = Image.open(p).convert("RGBA")
    a = np.array(img)
    m = a[:, :, 3] > 8
    ys, xs = np.where(m)
    img = img.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))
    return img


def find_eyes(sprite: Image.Image) -> list[tuple[int, int, int, int]]:
    """找两只眼睛：连通域 + 尺寸/形状/对称性筛选；找不到就返回空（宁可不眨眼）。"""
    a = np.array(sprite.convert("RGB")).astype(int)
    alpha = np.array(sprite)[:, :, 3]
    h, w, _ = a.shape
    lum = a.sum(axis=2) / 3
    dark = (lum < 55) & (alpha > 200)
    dark[int(h * 0.72):, :] = False

    # 4 邻域连通域（迭代洪水填充，避免引入 scipy）
    seen = np.zeros_like(dark, dtype=bool)
    blobs = []
    for y in range(h):
        for x in range(w):
            if not dark[y, x] or seen[y, x]:
                continue
            stack = [(y, x)]
            seen[y, x] = True
            ys = xs = 0
            y0 = y1 = y
            x0 = x1 = x
            cnt = 0
            while stack:
                cy, cx = stack.pop()
                cnt += 1
                y0, y1 = min(y0, cy), max(y1, cy)
                x0, x1 = min(x0, cx), max(x1, cx)
                for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    ny, nx = cy + dy, cx + dx
                    if 0 <= ny < h and 0 <= nx < w and dark[ny, nx] and not seen[ny, nx]:
                        seen[ny, nx] = True
                        stack.append((ny, nx))
            bw, bh = x1 - x0 + 1, y1 - y0 + 1
            if cnt < 25 or bw < 5 or bh < 4 or bw > 44 or bh > 44:
                continue
            if not (0.35 <= bw / bh <= 2.6):
                continue
            blobs.append((x0, y0, x1, y1, cnt))

    if len(blobs) < 2:
        return []
    # 选一对：y 接近、面积接近、分居左右
    best = None
    for i in range(len(blobs)):
        for j in range(i + 1, len(blobs)):
            a1, a2 = blobs[i], blobs[j]
            cy1 = (a1[1] + a1[3]) / 2
            cy2 = (a2[1] + a2[3]) / 2
            if abs(cy1 - cy2) > 14:
                continue
            if abs(a1[4] - a2[4]) > max(a1[4], a2[4]) * 0.6:
                continue
            cx1 = (a1[0] + a1[2]) / 2
            cx2 = (a2[0] + a2[2]) / 2
            if cx1 > cx2:
                a1, a2, cx1, cx2 = a2, a1, cx2, cx1
            if not (10 < cx2 - cx1 < w * 0.75):
                continue
            if abs((cx1 + cx2) / 2 - w / 2) > w * 0.22:
                continue
            score = abs(cy1 - cy2) + abs(a1[4] - a2[4]) * 0.02
            if best is None or score < best[0]:
                best = (score, a1[:4], a2[:4])
    if not best:
        return []
    return [tuple(int(v) for v in best[1]), tuple(int(v) for v in best[2])]


def skin_color(sprite: Image.Image, eye_box) -> tuple[int, int, int]:
    """眼睛下方取一块当肤色（用于画闭合眼皮）。"""
    a = np.array(sprite.convert("RGB"))
    x0, y0, x1, y1 = eye_box
    y = min(sprite.height - 1, y1 + max(4, (y1 - y0) // 3))
    xs = [x for x in range(max(0, x0), min(sprite.width, x1 + 1))]
    if not xs:
        return (246, 222, 210)
    px = a[y, xs].astype(int)
    return tuple(int(v) for v in px.mean(axis=0))


def bg_layer() -> Image.Image:
    img = Image.new("RGB", (W, H), (8, 12, 26))
    d = ImageDraw.Draw(img)
    for y in range(H):
        t = y / (H - 1)
        d.line([(0, y), (W, y)], fill=(int(8 + 6 * t), int(12 + 10 * t), int(26 + 18 * t)))
    glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.ellipse([120 - 104, 132 - 104, 120 + 104, 132 + 104], fill=(36, 82, 170, 46))
    glow = glow.filter(ImageFilter.GaussianBlur(16))
    return Image.alpha_composite(img.convert("RGBA"), glow)


def draw_bubbles(img: Image.Image, t: float) -> None:
    d = ImageDraw.Draw(img)
    for i in range(6):
        ph = (t + i * 0.17) % 1.0
        x = 30 + (i * 37) % 180 + math.sin(ph * 6.28 + i) * 5
        y = 224 - ph * 170
        r = 2 + (i % 3)
        col = (130, 205, 255, int(150 * (1 - ph)))
        d.ellipse([x - r, y - r, x + r, y + r], outline=col, width=1)


def render_frames(n: int, fps: int, blink_enable: bool = False) -> list[Image.Image]:
    sprite = load_front()
    # 缩放到安全尺寸（圆屏内切圆 r=118，留边）
    target_h = 196
    sc = target_h / sprite.height
    sprite = sprite.resize((max(1, int(sprite.width * sc)), target_h), Image.LANCZOS)
    eyes = find_eyes(sprite) if blink_enable else []
    skin = [skin_color(sprite, b) for b in eyes]
    print(f"精灵 {sprite.size}, 检测到眼睛 {len(eyes)} 个: {eyes}")

    frames = []
    for i in range(n):
        t = i / n
        bob = math.sin(t * 6.28318) * 3.0
        breath = 1.0 + 0.012 * math.sin(t * 6.28318 * 2)
        ang = math.sin(t * 6.28318) * 1.6

        fr = bg_layer()

        s = sprite.copy()
        if abs(breath - 1.0) > 1e-3:
            nh = max(1, int(s.height * breath))
            nw = max(1, int(s.width * breath))
            s = s.resize((nw, nh), Image.LANCZOS)
        if abs(ang) > 0.01:
            s = s.rotate(ang, resample=Image.BICUBIC, expand=False)

        px = 120 - s.width // 2
        py = int(130 - s.height // 2 + bob)
        fr.alpha_composite(s, (px, py))

        # 眨眼：每 48 帧闭眼 3 帧（覆盖在合成后的整帧上）
        phase = i % 48
        if eyes and 1 <= phase <= 3:
            d = ImageDraw.Draw(fr)
            for (ex0, ey0, ex1, ey1), col in zip(eyes, skin):
                pad = 2
                box = [px + ex0 - pad, py + ey0 - pad, px + ex1 + pad, py + ey1 + pad]
                d.rounded_rectangle(box, radius=3, fill=col)
                d.line([box[0], (box[1] + box[3]) // 2, box[2], (box[1] + box[3]) // 2],
                       fill=(60, 60, 80), width=1)

        draw_bubbles(fr, t)
        frames.append(fr.convert("RGB"))
    return frames


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--frames", type=int, default=48)
    ap.add_argument("--fps", type=int, default=15)
    ap.add_argument("--blink", action="store_true", help="启用眨眼覆盖（默认关闭：自动眼检不可靠）")
    args = ap.parse_args()

    out = ROOT / "build" / "whale_frames"
    out.mkdir(parents=True, exist_ok=True)
    for f in out.glob("*.png"):
        f.unlink()

    frames = render_frames(args.frames, args.fps, args.blink)
    for i, fr in enumerate(frames):
        fr.save(out / f"frame_{i:03d}.png")
    gif = ROOT / "build" / "whale_preview.gif"
    frames[0].save(gif, save_all=True, append_images=frames[1:],
                   duration=int(1000 / args.fps), loop=0)
    print(f"wrote {len(frames)} frames -> {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())