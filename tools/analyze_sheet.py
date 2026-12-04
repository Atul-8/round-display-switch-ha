"""analyze_sheet.py — 无视觉模型时对角色三视图做结构分析。

输出：尺寸/模式、主色板、面板分割（按空白行列切）、每个面板的内容包围盒与主色。
"""
import sys
from collections import Counter
from pathlib import Path

import numpy as np
from PIL import Image

p = Path(sys.argv[1]) if len(sys.argv) > 1 else None
if not p or not p.exists():
    sys.exit("用法: python tools/analyze_sheet.py <字符图.png>")

im = Image.open(p)
print(f"文件: {p.name}  size={im.size} mode={im.mode}")

rgba = im.convert("RGBA")
a = np.array(rgba)
rgb = a[:, :, :3].astype(int)
alpha = a[:, :, 3]

# 背景判定：透明 或 接近白/浅灰
bg = (alpha < 16) | ((rgb > 235).all(axis=2))
content = ~bg
print(f"非背景像素占比: {content.mean()*100:.1f}%")

# 主色（排除背景，量化到 16 级以便统计）
flat = rgb[content]
q = (flat // 16) * 16
cnt = Counter(map(tuple, q))
print("主色 top10 (量化):")
for c, n in cnt.most_common(10):
    print(f"  rgb{c}  {n*100.0/len(q):5.1f}%")

H, W = content.shape
rows = content.mean(axis=1)
cols = content.mean(axis=0)
empty_rows = np.where(rows < 0.005)[0]
empty_cols = np.where(cols < 0.005)[0]


def spans(idx, total):
    """把索引集合切成连续区间。"""
    if len(idx) == 0:
        return []
    out, start, prev = [], idx[0], idx[0]
    for v in idx[1:]:
        if v != prev + 1:
            out.append((start, prev))
            start = v
        prev = v
    out.append((start, prev))
    return out


print(f"画布 {W}x{H}")
print("空白行段:", spans(empty_rows, H)[:12])
print("空白列段:", spans(empty_cols, W)[:12])

# 简单网格切分：用空白列段的中点作为竖切
xs = [0] + [ (s+e)//2 for s, e in spans(empty_cols, W) if e - s >= 8 and s > 0 and e < W-1 ] + [W]
parts = [(xs[i], xs[i+1]) for i in range(len(xs)-1) if xs[i+1]-xs[i] > 40]
print(f"检测到 {len(parts)} 个竖向面板")
for i, (x0, x1) in enumerate(parts):
    sub = content[:, x0:x1]
    if sub.sum() < 500:
        continue
    ys, xs_ = np.where(sub)
    by0, by1 = ys.min(), ys.max()
    bx0, bx1 = x0 + xs_.min(), x0 + xs_.max()
    w, h = bx1 - bx0 + 1, by1 - by0 + 1
    patch = rgb[by0:by1+1, bx0:bx1+1][content[by0:by1+1, bx0:bx1+1]]
    qq = (patch // 16) * 16
    cc = Counter(map(tuple, qq)).most_common(3)
    print(f"  面板{i}: bbox=({bx0},{by0})-({bx1},{by1})  {w}x{h}  主色={cc}")