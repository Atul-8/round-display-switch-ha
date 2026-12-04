"""split_sheet.py — 把三视图角色图拆成独立面板（只抠与边框连通的白色背景）。

为什么不用"全局近白变透明"：角色内部的白色（白围裙、白头饰、眼白、高光）会被一起打穿。
改为从四条边泛洪，只吃连通背景；再用 min 滤波 + 轻微模糊收边，去掉白描边。
"""
import sys
from collections import deque
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

root = Path(__file__).resolve().parents[1]
src = Path(sys.argv[1]) if len(sys.argv) > 1 else root / "docs" / "dafeiyu-chibi-character-sheet.png"
outdir = root / "build" / "sheet_panels"
outdir.mkdir(parents=True, exist_ok=True)

im = Image.open(src).convert("RGB")
a = np.array(im).astype(int)
H, W, _ = a.shape
white = (a > 236).all(axis=2)
content = ~white

rows = content.mean(axis=1)
band_top = np.where(rows > 0.02)[0]
cuts = np.where(np.diff(band_top) > 6)[0]
y0 = band_top[0]
y1 = band_top[cuts[0]] if len(cuts) else band_top[-1]
print(f"上带 y={y0}..{y1} (高 {y1-y0+1})")

band = content[y0:y1 + 1, :]
colcov = band.mean(axis=0)
thr = max(colcov.mean() * 0.55, 0.03)
lows = np.where(colcov < thr)[0]
groups = []
if len(lows):
    s = p = lows[0]
    for v in lows[1:]:
        if v != p + 1:
            groups.append((s, p))
            s = v
        p = v
    groups.append((s, p))
groups = [g for g in groups if g[0] > 20 and g[1] < W - 20]

picks = []
for g in groups:
    mid = (g[0] + g[1]) // 2
    if not picks or mid - picks[-1] > W * 0.15:
        picks.append(mid)
xs = [0] + picks[:2] + [W]
print("切分 x:", xs)


def flood_cutout(img: Image.Image) -> Image.Image:
    rgb = np.array(img.convert("RGB")).astype(int)
    h, w, _ = rgb.shape
    mx = rgb.max(axis=2); mn = rgb.min(axis=2)
    wm = (mn > 214) & ((mx - mn) < 14)
    bg = np.zeros((h, w), dtype=bool)
    q = deque()
    for x in range(w):
        for y in (0, h - 1):
            if wm[y, x] and not bg[y, x]:
                bg[y, x] = True
                q.append((y, x))
    for y in range(h):
        for x in (0, w - 1):
            if wm[y, x] and not bg[y, x]:
                bg[y, x] = True
                q.append((y, x))
    while q:
        cy, cx = q.popleft()
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            ny, nx = cy + dy, cx + dx
            if 0 <= ny < h and 0 <= nx < w and wm[ny, nx] and not bg[ny, nx]:
                bg[ny, nx] = True
                q.append((ny, nx))
    alpha = np.where(bg, 0, 255).astype(np.uint8)
    am = Image.fromarray(alpha, "L").filter(ImageFilter.MinFilter(3)).filter(ImageFilter.GaussianBlur(0.6))
    return Image.fromarray(np.dstack([np.array(img.convert("RGB")), np.array(am)]), "RGBA")


panels = []
for i in range(len(xs) - 1):
    x0, x1 = xs[i], xs[i + 1]
    sub = band[:, x0:x1]
    if sub.sum() < 2000:
        continue
    ys, xsr = np.where(sub)
    bx0, bx1 = x0 + xsr.min(), x0 + xsr.max()
    by0, by1 = y0 + ys.min(), y0 + ys.max()
    out = flood_cutout(im.crop((bx0, by0, bx1 + 1, by1 + 1)))
    opaque = int((np.array(out)[:, :, 3] > 8).sum())
    p = outdir / f"panel_{i}.png"
    out.save(p)
    panels.append((i, p, out.size, opaque))
    print(f"面板{i}: {p.name} {out.size} 不透明像素={opaque}")

if panels:
    best = max(panels, key=lambda t: t[3])
    best[1].replace(outdir / "front.png")
    print("正面 =", best[1].name, best[2], "-> front.png")