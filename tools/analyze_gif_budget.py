"""analyze_gif_budget.py — 评估 GIF 相对屏幕的上限，测算不同压缩策略的体积。

输出：
  1) 源分辨率 vs 屏幕分辨率 的像素倍数
  2) 全局 256 色量化后，逐帧相对上一帧的变化像素比例
  3) 三种编码的估算体积：整帧 QOI / 调色板+RLE / 帧间差分+RLE
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

W = H = 240
p = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("docs/空闲时间.gif")
im = Image.open(p)
sw, sh = im.size
print(f"源: {p.name} {sw}x{sh} = {sw*sh:,} px, {im.n_frames} 帧")
print(f"屏: {W}x{H} = {W*H:,} px  → 源是屏幕的 {sw*sh/(W*H):.2f} 倍像素")

frames = []
try:
    while True:
        fr = im.convert("RGBA")
        ratio = min(W / fr.width, H / fr.height)
        nw, nh = max(1, round(fr.width * ratio)), max(1, round(fr.height * ratio))
        fr = fr.resize((nw, nh), Image.LANCZOS)
        canvas = Image.new("RGB", (W, H), (0, 0, 0))
        bg = Image.new("RGBA", (W, H), (0, 0, 0, 255))
        bg.paste(fr, ((W - nw) // 2, (H - nh) // 2), fr)
        frames.append(bg.convert("RGB"))
        im.seek(im.tell() + 1)
except EOFError:
    pass

print(f"缩放到 {W}x{H} 后 {len(frames)} 帧")

# 全局调色板 256 色
montage = Image.new("RGB", (W, H * len(frames)))
for i, f in enumerate(frames):
    montage.paste(f, (0, i * H))
pal_img = montage.quantize(colors=256, dither=Image.Dither.NONE)
palette = pal_img.getpalette()[: 256 * 3]
idxs = [np.array(f.quantize(palette=pal_img, dither=Image.Dither.NONE), dtype=np.uint8) for f in frames]
print(f"调色板: 256 色")

# 帧间变化比例
deltas = [1.0]
for i in range(1, len(idxs)):
    ch = (idxs[i] != idxs[i - 1]).mean()
    deltas.append(float(ch))
print(f"帧间变化像素比例: 中位 {np.median(deltas[1:])*100:.1f}%  最大 {max(deltas[1:])*100:.1f}%")


def rle_size_on_rows(a: np.ndarray) -> int:
    """按行做 RLE：每段 (u8 长度, u8 值) 计 2 字节；实作会更省（长短交替）。"""
    total = 0
    for y in range(a.shape[0]):
        row = a[y]
        runs = 1 + int((row[1:] != row[:-1]).sum())
        total += runs * 2
    return total


def delta_size(a_prev: np.ndarray, a: np.ndarray) -> int:
    """帧间差分：按行找出变化段，每段存 (u16 x0, u16 len) + 原始索引字节。"""
    total = 0
    for y in range(a.shape[0]):
        changed = a[y] != a_prev[y]
        if not changed.any():
            continue
        x = 0
        n = len(changed)
        while x < n:
            if not changed[x]:
                x += 1
                continue
            start = x
            while x < n and changed[x]:
                x += 1
            seg = x - start
            total += 4 + seg  # x0,len + 数据
    return total


full_qoi_est = len(frames) * int(W * H * 1.05)  # 现在实测约 1.09 B/px
full_rle = sum(rle_size_on_rows(a) for a in idxs)
delta_rle = rle_size_on_rows(idxs[0]) + sum(delta_size(idxs[i - 1], idxs[i]) for i in range(1, len(idxs)))

print()
print(f"{'策略':<22}{'总体积':>12}{'每帧':>10}")
print(f"{'整帧 QOI(现状)':<22}{full_qoi_est/1024/1024:>10.2f} MB{full_qoi_est/len(frames)/1024:>8.1f} KB")
print(f"{'调色板+行RLE':<22}{full_rle/1024/1024:>10.2f} MB{full_rle/len(frames)/1024:>8.1f} KB")
print(f"{'帧间差分+行RLE':<22}{delta_rle/1024/1024:>10.2f} MB{delta_rle/len(frames)/1024:>8.1f} KB")
print()
print(f"anim 分区 4.85 MB 可容纳：差分方案 {int(4.85*1024*1024/ (delta_rle/len(frames)))} 帧，"
      f"全 143 帧仅需 {delta_rle*143/len(frames)/1024/1024:.2f} MB（当前抽帧到 {len(frames)} 帧）")