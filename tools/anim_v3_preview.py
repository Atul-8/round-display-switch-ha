"""anim_v3_preview.py — 解码 ANIM v3 的指定帧为 PNG，用于目视检查。

用法：python tools/anim_v3_preview.py build/anim.bin 0 out.png
"""
import struct
import sys
from pathlib import Path

from PIL import Image

p = Path(sys.argv[1] if len(sys.argv) > 1 else "build/anim.bin")
frame = int(sys.argv[2]) if len(sys.argv) > 2 else 0
out = Path(sys.argv[3] if len(sys.argv) > 3 else "build/preview_frame.png")

d = p.read_bytes()
assert d[:4] == b"ANIM", "not ANIM"
ver = struct.unpack("<H", d[4:6])[0]
w, h = struct.unpack("<HH", d[6:10])
nclips = d[10]
total = struct.unpack("<H", d[12:14])[0]
assert ver == 3, f"only v3 supported, got {ver}"

pos = 14
clips = []
for i in range(nclips):
    cid, fps, first, cnt = struct.unpack("<BBHH", d[pos:pos + 6])
    clips.append((cid, fps, first, cnt))
    pos += 6

pal = []
for i in range(256):
    v = struct.unpack("<H", d[pos:pos + 2])[0]
    pal.append(((v >> 11) & 0x1F, (v >> 5) & 0x3F, v & 0x1F))
    pos += 2
pal_rgb = [((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)) for r, g, b in pal]

ftab = []
for i in range(total):
    off, ln, kind = struct.unpack("<IIB", d[pos:pos + 9])
    ftab.append((off, ln, kind))
    pos += 9

fb = bytearray(w * h)
for idx in range(frame + 1):
    off, ln, kind = ftab[idx]
    blob = d[off:off + ln]
    if kind == 0:
        i = 0
        q = 0
        while q < len(blob) and i < len(fb):
            cnt, val = blob[q], blob[q + 1]
            q += 2
            if cnt == 0:
                break
            fb[i:i + cnt] = bytes((val,)) * cnt
            i += cnt
    else:
        q = 0
        while q + 7 <= len(blob):
            y, x0, ln2, mode = struct.unpack("<HHHB", blob[q:q + 7])
            if y == 0xFFFF:
                break
            payload = blob[q + 7:]
            dst = y * w + x0
            if mode == 1:
                i = 0
                k = 0
                while i < ln2 and k + 1 < len(payload):
                    cnt, val = payload[k], payload[k + 1]
                    k += 2
                    fb[dst + i:dst + i + cnt] = bytes((val,)) * cnt
                    i += cnt
                q += 7 + k
            else:
                fb[dst:dst + ln2] = payload[:ln2]
                q += 7 + ln2

img = Image.new("RGB", (w, h))
px = img.load()
for y in range(h):
    for x in range(w):
        px[x, y] = pal_rgb[fb[y * w + x]]
out.parent.mkdir(parents=True, exist_ok=True)
img.save(out)
print(f"clips={clips} frame={frame} kind={ftab[frame][2]} -> {out}")

# 视口检查：内容包围盒（非黑像素）应落在半径 120*scale 内
w2, h2 = img.size
xs, ys = [], []
for y in range(0, h2, 2):
    for x in range(0, w2, 2):
        if px[x, y] != (0, 0, 0):
            xs.append(x)
            ys.append(y)
if xs:
    r = max(((x - 120) ** 2 + (y - 120) ** 2) ** 0.5 for x, y in zip(xs, ys))
    print(f"内容包围盒 x=[{min(xs)},{max(xs)}] y=[{min(ys)},{max(ys)}] 最大半径={r:.0f}px（安全区 120*scale）")