#!/usr/bin/env python3
"""pack_anim.py — 把 GIF / PNG 序列 / 程序化图案打成设备的 ANIM 包。

ANIM 包（小端）：
   0  "ANIM" | 4 u16 ver | 6 u16 w | 8 u16 h | 10 u8 fps | 11 u8 rsv
   12 u16 frames | 14 u32 off[] | u32 len[] | 帧数据（每帧一份 QOI，RGB）

用法：
  python tools/pack_anim.py frames/ --fps 15 -o build/anim.bin
  python tools/pack_anim.py idle.gif  --fps 12 -o build/anim.bin
  python tools/pack_anim.py --procedural -o build/anim.bin      # 无素材也能端到端自测

依赖：Pillow（pip install pillow）
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

try:
    from PIL import Image, ImageDraw
except ImportError:  # pragma: no cover
    sys.exit("需要 Pillow：python -m pip install pillow")

PART_CAP = 0x4EF000  # anim 分区大小
W = H = 240

# ---------------------------------------------------------------- QOI 编码
def qoi_encode(rgb: bytes, width: int, height: int) -> bytes:
    """RGB 像素 → QOI（按规范实现 INDEX/DIFF/LUMA/RUN，渐变图能小 3~5 倍）。"""
    index = [(0, 0, 0, 0)] * 64
    out = bytearray(b"qoif")
    out += struct.pack(">II", width, height)
    out += bytes((3, 0))  # channels=3, colorspace=0

    pr, pg, pb, pa = 0, 0, 0, 255
    run = 0
    n = width * height
    for i in range(n):
        r, g, b = rgb[3 * i], rgb[3 * i + 1], rgb[3 * i + 2]
        if r == pr and g == pg and b == pb:
            run += 1
            if run == 62 or i == n - 1:
                out.append(0xC0 | (run - 1))
                run = 0
            continue

        if run > 0:
            out.append(0xC0 | (run - 1))
            run = 0

        idx = (r * 3 + g * 5 + b * 7 + 255 * 11) % 64
        if index[idx] == (r, g, b, 255):
            out.append(idx)
        else:
            index[idx] = (r, g, b, 255)
            dr, dg, db = r - pr, g - pg, b - pb
            dr_dg, db_dg = dr - dg, db - dg
            if -2 <= dr <= 1 and -2 <= dg <= 1 and -2 <= db <= 1:
                out.append(0x40 | ((dr + 2) << 4) | ((dg + 2) << 2) | (db + 2))
            elif -32 <= dg <= 31 and -8 <= dr_dg <= 7 and -8 <= db_dg <= 7:
                out.append(0x80 | (dg + 32))
                out.append(((dr_dg + 8) << 4) | (db_dg + 8))
            else:
                out += bytes((0xFE, r, g, b))
        pr, pg, pb = r, g, b

    out += b"\x00" * 7 + b"\x01"
    return bytes(out)


# ---------------------------------------------------------------- 取帧
def fit_frame(img: Image.Image) -> Image.Image:
    img = img.convert("RGBA")
    if img.size != (W, H):
        ratio = min(W / img.width, H / img.height)
        new = (max(1, round(img.width * ratio)), max(1, round(img.height * ratio)))
        img = img.resize(new, Image.LANCZOS)
        canvas = Image.new("RGBA", (W, H), (0, 0, 0, 255))
        canvas.paste(img, ((W - new[0]) // 2, (H - new[1]) // 2), img)
        img = canvas
    bg = Image.new("RGB", (W, H), (0, 0, 0))
    bg.paste(img, mask=img.split()[3])
    return bg


def load_frames(path: Path) -> list[Image.Image]:
    if path.is_dir():
        files = sorted([p for p in path.iterdir() if p.suffix.lower() in (".png", ".jpg", ".jpeg")])
        if not files:
            sys.exit(f"{path} 里没有 png/jpg")
        return [fit_frame(Image.open(f)) for f in files]
    im = Image.open(path)
    frames = []
    try:
        while True:
            frames.append(fit_frame(im.copy()))
            im.seek(im.tell() + 1)
    except EOFError:
        pass
    return frames


def procedural_frames(n: int = 36) -> list[Image.Image]:
    """占位动画：脉动圆环 + 上下浮动小球（验证整条链路用）。"""
    frames = []
    for i in range(n):
        t = i / n
        img = Image.new("RGB", (W, H), (6, 8, 16))
        d = ImageDraw.Draw(img)
        r = 70 + int(10 * __import__("math").sin(t * 6.28318))
        d.ellipse([120 - r, 120 - r, 120 + r, 120 + r], outline=(255, 170, 60), width=6)
        cy = 120 + int(26 * __import__("math").sin(t * 6.28318))
        d.ellipse([112, cy - 8, 128, cy + 8], fill=(120, 220, 255))
        frames.append(img)
    return frames


# ---------------------------------------------------------------- 打包
def qoi_decode(data: bytes) -> tuple[bytes, int, int]:
    """最小 QOI 解码器，仅用于自校验编码结果。"""
    if data[:4] != b"qoif":
        raise ValueError("bad magic")
    w, h = struct.unpack(">II", data[4:12])
    p = 14
    idx = [(0, 0, 0, 0)] * 64
    r = g = b = 0
    a = 255
    run = 0
    out = bytearray()
    for _ in range(w * h):
        if run > 0:
            run -= 1
        else:
            b1 = data[p]
            if b1 == 0xFE:
                r, g, b = data[p + 1], data[p + 2], data[p + 3]
                p += 4
            elif b1 == 0xFF:
                r, g, b, a = data[p + 1], data[p + 2], data[p + 3], data[p + 4]
                p += 5
            elif (b1 & 0xC0) == 0x00:
                r, g, b, a = idx[b1]
                p += 1
            elif (b1 & 0xC0) == 0x40:
                r = (r + ((b1 >> 4) & 3) - 2) & 255
                g = (g + ((b1 >> 2) & 3) - 2) & 255
                b = (b + (b1 & 3) - 2) & 255
                p += 1
            elif (b1 & 0xC0) == 0x80:
                b2 = data[p + 1]
                dg = (b1 & 0x3F) - 32
                r = (r + dg - 8 + ((b2 >> 4) & 0x0F)) & 255
                g = (g + dg) & 255
                b = (b + dg - 8 + (b2 & 0x0F)) & 255
                p += 2
            else:
                run = b1 & 0x3F
                p += 1
        idx[(r * 3 + g * 5 + b * 7 + a * 11) % 64] = (r, g, b, a)
        out += bytes((r, g, b))
    return bytes(out), w, h


def pack_clips(clips, verify=True):
    """ANIM v2：多段动画。

    0 "ANIM" | 4 u16 ver=2 | 6 u16 w | 8 u16 h | 10 u8 clip_count | 11 u8 rsv | 12 u16 total
    14 clip_table[clip_count] x { u8 id, u8 fps, u16 first, u16 count }   (6 B)
       frame_table[total] x { u32 off, u32 len }                          (8 B)
       frame data
    """
    all_b = []
    rows = []
    for c in clips:
        frames = c["frames"]
        if not frames:
            continue
        first = len(all_b)
        for f in frames:
            all_b.append(qoi_encode(f.tobytes(), W, H))
        rows.append((c["id"], c["fps"], first, len(frames)))
    if not rows:
        raise SystemExit("没有可用帧")

    total = len(all_b)
    head = bytearray(b"ANIM") + struct.pack("<HHHBBH", 2, W, H, len(rows), 0, total)
    for cid, fps, first, cnt in rows:
        head += struct.pack("<BBHH", cid, fps, first, cnt)

    data_start = 14 + 6 * len(rows) + 8 * total
    off = data_start
    table = bytearray()
    for b in all_b:
        table += struct.pack("<II", off, len(b))
        off += len(b)
    blob = bytes(head) + bytes(table) + b"".join(all_b)

    if verify:
        f0_off = 14 + 6 * len(rows)
        o, ln = struct.unpack("<II", table[0:8])
        dec, dw, dh = qoi_decode(blob[o:o + ln])
        src = clips[0]["frames"][0].tobytes()
        if (dw, dh) != (W, H) or dec[:len(src)] != src:
            raise SystemExit("QOI 自校验失败：首帧不一致")
        print("QOI 自校验通过（首帧逐像素一致）")
    print("clips: " + ", ".join(f"id={r[0]} fps={r[1]} frames={r[3]}" for r in rows))
    return blob


def apply_global_palette(frames, colors):
    """整段动画共用一份调色板（避免逐帧量化闪烁），再转回 RGB 供 QOI 编码。"""
    if colors <= 0 or not frames:
        return frames
    n = len(frames)
    montage = Image.new("RGB", (W, H * n))
    for i, f in enumerate(frames):
        montage.paste(f, (0, i * H))
    pal = montage.quantize(colors=colors, method=Image.MEDIANCUT, dither=Image.Dither.NONE)
    out = []
    for f in frames:
        out.append(f.quantize(palette=pal, dither=Image.Dither.NONE).convert("RGB"))
    return out


def load_clip(path, fps, every=1, quant=0):
    frames = load_frames(Path(path))
    if every > 1:
        frames = frames[::every]
    frames = apply_global_palette(frames, quant)
    return {"frames": frames, "fps": fps}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("input", nargs="?", help="单段 GIF/PNG 目录（旧用法）")
    ap.add_argument("--clip", action="append", default=[],
                    help="多段：id=路径[:fps]，可重复，例如 --clip idle=docs/a.gif:15")
    ap.add_argument("--procedural", action="store_true")
    ap.add_argument("--fps", type=int, default=15)
    ap.add_argument("--every", type=int, default=1, help="抽帧：每 N 帧取 1")
    ap.add_argument("--quantize", type=int, default=0)
    ap.add_argument("-o", "--out", default="build/anim.bin")
    ap.add_argument("--cap", type=lambda s: int(s, 0), default=PART_CAP)
    args = ap.parse_args()

    if args.clip:
        clips = []
        for spec in args.clip:
            name, path = spec.split("=", 1)
            fps = args.fps
            if ":" in path and not Path(path).exists():
                p, f = path.rsplit(":", 1)
                path, fps = p, int(f)
            ids = {"idle": 0, "trigger": 1, "on": 2, "off": 3}
            clips.append({"id": ids.get(name, len(clips)),
                          **load_clip(path, fps, args.every, args.quantize)})
    elif args.procedural:
        fr = procedural_frames()
        clips = [{"id": 0, "frames": apply_global_palette(fr, args.quantize), "fps": args.fps}]
    elif args.input:
        clips = [{"id": 0, "frames": load_clip(args.input, args.fps, args.every, args.quantize)["frames"],
                  "fps": args.fps}]
    else:
        ap.error("需要 input、--clip 或 --procedural")

    data = pack_clips(clips)
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(data)
    nf = sum(len(c["frames"]) for c in clips)
    print(f"total {nf} frames, {len(data):,} B ({len(data)/args.cap*100:.1f}% of {args.cap:,}) -> {out}")
    if len(data) > args.cap:
        print("ERROR: 超过分区容量", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())