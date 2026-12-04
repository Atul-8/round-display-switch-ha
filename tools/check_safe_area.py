"""check_safe_area.py — 判断动画内容是否落在圆屏安全区内（不看图也能验收）。

指标：
  - 亮度阈值 16 以上的像素的半径分布（>100 / >110 / >115 占比）
  - 四角 24x24 区域的平均亮度（边框遮挡区应为黑）
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

p = Path(sys.argv[1] if len(sys.argv) > 1 else "build/preview_f0.png")
a = np.array(Image.open(p).convert("RGB")).astype(int)
h, w, _ = a.shape
lum = a.max(axis=2)  # 用最大通道，避免暗蓝被低估

idx = np.arange(h * w)
ys, xs = np.divmod(idx, w)
r = np.sqrt((xs - 120.0) ** 2 + (ys - 120.0) ** 2)
content = (lum.reshape(-1) > 16)
tot = content.sum()
print(f"{p.name}: 内容像素 {tot:,} / {h*w:,} ({tot/(h*w)*100:.1f}%)")
for lim in (90, 100, 110, 115, 118):
    n = (content & (r > lim)).sum()
    print(f"  r>{lim:3d}: {n:6d} 像素 ({n/max(tot,1)*100:5.2f}% 的内容)")

corners = {
    "左上": a[0:24, 0:24], "右上": a[0:24, -24:], "左下": a[-24:, 0:24], "右下": a[-24:, -24:]
}
for k, v in corners.items():
    print(f"  {k}角 平均亮度 {v.max(axis=2).mean():.1f}")

rmax = r[content].max() if tot else 0
print(f"内容最远半径 {rmax:.1f}px（屏幕半径 120）")
verdict = "PASS" if rmax <= 118 and (content & (r > 115)).sum() < tot * 0.005 else "TIGHT"
print("SAFE-AREA:", verdict)