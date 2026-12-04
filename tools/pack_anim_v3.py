"""pack_anim_v3.py — ANIM v3 打包：256 色调色板 + 整帧 RLE / 帧间差分行段。

圆屏只有 240x240=57,600 px，而动画帧间通常只有 ~10% 像素变化；
整帧 QOI 约 1.09 B/px（≈59 KB/帧），差分后约 20~25 KB/帧，同分区可放 2 倍帧数。

用法：
  python tools/pack_anim_v3.py docs/空闲时间.gif build/anim.bin --fps 20 --colors 256 --tol 8
  多段：--clip idle=docs/a.gif:20 --clip trigger=docs/b.gif:15

v3 布局（小端）：
  0  "ANIM" | 4 u16 ver=3 | 6 u16 w | 8 u16 h | 10 u8 clip_count | 11 u8 rsv | 12 u16 total
  14 clip_table[clip_count] × { u8 id, u8 fps, u16 first, u16 count }      (6 B)
     palette[256] × u16 RGB565                                          (512 B)
     frame_table[total] × { u32 off, u32 len, u8 kind }                 (9 B)
     data
  kind=0 整帧 RLE: { u8 count, u8 idx } ...
  kind=1 差分:     { u16 y, u16 x0, u16 len, u8 mode, payload } ...  终 y=0xFFFF
                   mode=0 原始索引字节, mode=1 段内 RLE
"""
from __future__ import annotations

import argparse
import struct
from pathlib import Path

import numpy as np
from PIL import Image

W = H = 240


def fit(img: Image.Image, scale: float = 1.0) -> Image.Image:
    """缩放到「圆屏安全区」：圆屏装配后有边框遮挡，scale<1 留出边沿。

    240x240 圆屏内切圆半径 120；scale=0.72 → 内容占 172px（半径 86），
    给装配公差和状态环留出约 34px 的边缘空间。
    """
    img = img.convert("RGBA")
    box = max(8, int(round(min(W, H) * scale)))
    ratio = min(box / img.width, box / img.height)
    nw, nh = max(1, round(img.width * ratio)), max(1, round(img.height * ratio))
    img = img.resize((nw, nh), Image.LANCZOS)
    # 圆形遮罩：源图多为方形底，直接贴上去四角会压在圆屏边上
    mask = Image.new("L", (nw, nh), 0)
    from PIL import ImageDraw
    ImageDraw.Draw(mask).ellipse([0, 0, nw - 1, nh - 1], fill=255)
    mask = mask.point(lambda v: v)
    canvas = Image.new("RGBA", (W, H), (0, 0, 0, 255))
    canvas.paste(img, ((W - nw) // 2, (H - nh) // 2), Image.composite(
        img.split()[3], Image.new("L", (nw, nh), 0), mask))
    img = canvas
    bg = Image.new("RGB", (W, H), (0, 0, 0))
    bg.paste(img, mask=img.split()[3])
    return bg


def load_raw(path: Path, every: int = 1) -> list[Image.Image]:
    """返回原始 RGBA 帧（不缩放），交给 render_clip 按内容包围盒统一缩放。"""
    im = Image.open(path)
    out = []
    try:
        while True:
            out.append(im.convert("RGBA").copy())
            im.seek(im.tell() + 1)
    except EOFError:
        pass
    return out[::every] if every > 1 else out


def source_fps(path: Path) -> float:
    """从 GIF 的每帧 duration 推算原始帧率；无信息时返回 0。"""
    try:
        im = Image.open(path)
        durs = []
        while True:
            d = im.info.get("duration", 0)
            if d:
                durs.append(d)
            im.seek(im.tell() + 1)
    except EOFError:
        pass
    except Exception:
        return 0.0
    if not durs:
        return 0.0
    durs.sort()
    med = durs[len(durs) // 2]
    return 1000.0 / med if med else 0.0


def render_clip_square(raw: list[Image.Image], box: float) -> list[Image.Image]:
    """方形缩放到 box×box 居中（不裁内容、不遮罩）。

    box=168（=240*0.70）时四角半径 = 84*sqrt(2) = 118.8 < 120，整幅内容都落在圆屏可视区内，
    靠边的文字不会被裁；同时留出约 36px 边距给装配公差。
    """
    out = []
    for fr in raw:
        # 整图等比缩放（与最初版本一致）：不裁剪内容，保留原构图与留白
        k = box / max(fr.width, fr.height)
        nw, nh = max(1, round(fr.width * k)), max(1, round(fr.height * k))
        img = fr.resize((nw, nh), Image.LANCZOS)
        rgba = Image.new("RGBA", (W, H), (0, 0, 0, 255))
        rgba.paste(img, ((W - nw) // 2, (H - nh) // 2), img)
        out.append(rgba.convert("RGB"))
    corner = box / 2 * 2 ** 0.5
    print(f"  整图落位 {box:.0f}px（四角 {corner:.1f}px vs 圆半径 120）")
    return out


def render_clip(raw: list[Image.Image], radius: float) -> list[Image.Image]:
    """把内容按「整个包围盒装进半径 radius 的圆」缩放并居中到 240x240 黑底。

    相比"方形缩到 N px + 圆形遮罩"，这种做法不会裁掉靠边的文字/装饰：
    内容半对角线 = radius，四角恰好落在圆上。
    """
    boxes = []
    for fr in raw:
        b = fr.split()[3].getbbox()
        if b:
            boxes.append(b)
    if not boxes:
        return [Image.new("RGB", (W, H), (0, 0, 0)) for _ in raw]
    x0 = min(b[0] for b in boxes)
    y0 = min(b[1] for b in boxes)
    x1 = max(b[2] for b in boxes)
    y1 = max(b[3] for b in boxes)
    bw, bh = max(1, x1 - x0), max(1, y1 - y0)
    # 用真实径向范围（99.9 分位，忽略零星噪点）而不是包围盒对角线：
    # 圆脸/椭圆轮廓用对角线会白缩一圈，径向范围才反映"会不会被圆边裁到"。
    cxs, cys = (x0 + x1) / 2.0, (y0 + y1) / 2.0
    rmax = 0.0
    for fr in raw:
        al = np.array(fr.split()[3]) > 8
        ys, xs = np.nonzero(al)
        if len(xs) == 0:
            continue
        d = np.sqrt((xs - cxs) ** 2 + (ys - cys) ** 2)
        rmax = max(rmax, float(np.percentile(d, 99.9)))
    rmax = max(rmax, 1.0)
    k = radius / rmax
    out = []
    for fr in raw:
        crop = fr.crop((x0, y0, x1, y1))
        nw, nh = max(1, round(crop.width * k)), max(1, round(crop.height * k))
        crop = crop.resize((nw, nh), Image.LANCZOS)
        canvas = Image.new("RGB", (W, H), (0, 0, 0))
        rgba = Image.new("RGBA", (W, H), (0, 0, 0, 255))
        rgba.paste(crop, ((W - nw) // 2, (H - nh) // 2), crop)
        out.append(rgba.convert("RGB"))
    print(f"  内容 {bw}x{bh} 径向范围 {rmax:.0f}px → 缩放 {k:.3f}，"
          f"落位 {round(bw*k)}x{round(bh*k)} px（半径上限 {radius:.0f}px）")
    return out


def load(path: Path, every: int = 1, scale: float = 1.0) -> list[Image.Image]:
    im = Image.open(path)
    out = []
    try:
        while True:
            out.append(fit(im.copy(), scale))
            im.seek(im.tell() + 1)
    except EOFError:
        pass
    return out[::every] if every > 1 else out


def build_palette(frames, colors: int, dither: bool = False):
    montage = Image.new("RGB", (W, H * len(frames)))
    for i, f in enumerate(frames):
        montage.paste(f, (0, i * H))
    mode = Image.Dither.FLOYDSTEINBERG if dither else Image.Dither.NONE
    pal = montage.quantize(colors=colors, method=Image.MEDIANCUT, dither=mode)
    idxs = [np.array(f.quantize(palette=pal, dither=mode), dtype=np.uint8) for f in frames]
    lut = np.array(pal.getpalette()[: colors * 3], dtype=np.uint8).reshape(-1, 3)
    return pal, idxs, lut


def rle_payload(seg: np.ndarray) -> bytes:
    out = bytearray()
    i, n = 0, len(seg)
    while i < n:
        v = seg[i]
        run = 1
        while i + run < n and seg[i + run] == v and run < 255:
            run += 1
        out.append(run)
        out.append(int(v))
        i += run
    return bytes(out)


def encode_full(a: np.ndarray) -> bytes:
    flat = a.reshape(-1)
    out = bytearray()
    i, n = 0, len(flat)
    while i < n:
        v = flat[i]
        run = 1
        while i + run < n and flat[i + run] == v and run < 255:
            run += 1
        out.append(run)
        out.append(int(v))
        i += run
    return bytes(out)


def encode_delta(prev_idx, cur_idx, prev_rgb, cur_rgb, lut, tol: int, merge_gap: int) -> bytes:
    out = bytearray()
    for y in range(H):
        if tol > 0:
            d = np.abs(cur_rgb[y].astype(np.int16) - prev_rgb[y].astype(np.int16)).max(axis=1)
            ch = d > tol
        else:
            ch = cur_idx[y] != prev_idx[y]
        if not ch.any():
            continue
        xs = np.where(ch)[0]
        s, e = int(xs[0]), int(xs[-1])
        if merge_gap > 0:
            gaps = np.where(np.diff(xs) > merge_gap)[0]
            bounds = [0] + [int(g) + 1 for g in gaps] + [len(xs)]
            spans = [(int(xs[bounds[i]]), int(xs[bounds[i + 1] - 1])) for i in range(len(bounds) - 1)]
        else:
            spans = [(s, e)]
            # 不合并：按连续变化段切
            spans = []
            x = s
            while x <= e:
                if not ch[x]:
                    x += 1
                    continue
                st = x
                while x <= e and ch[x]:
                    x += 1
                spans.append((st, x - 1))
        for (a0, a1) in spans:
            seg = cur_idx[y, a0:a1 + 1]
            raw = seg.tobytes()
            rle = rle_payload(seg)
            if len(rle) + 1 < len(raw):
                out += struct.pack("<HHHB", y, a0, len(seg), 1) + rle
            else:
                out += struct.pack("<HHHB", y, a0, len(seg), 0) + raw
    out += struct.pack("<H", 0xFFFF)
    return bytes(out)


def pack(clips, colors: int, tol: int, merge_gap: int, dither: bool = False):
    allf = [f for c in clips for f in c["frames"]]
    pal, idxs, lut = build_palette(allf, colors, dither)
    pal_rgb = pal.getpalette()[: colors * 3]
    pal565 = bytearray()
    for i in range(256):
        if 3 * i + 2 < len(pal_rgb):
            r, g, b = pal_rgb[3 * i], pal_rgb[3 * i + 1], pal_rgb[3 * i + 2]
        else:
            r = g = b = 0
        pal565 += struct.pack("<H", ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3))

    rgbs = [np.array(f, dtype=np.uint8) for f in allf]
    blobs, kinds, rows, k = [], [], [], 0
    for c in clips:
        first = k
        prev_i = prev_rgb = None
        for _ in range(len(c["frames"])):
            a, rgb = idxs[k], rgbs[k]
            full = encode_full(a)
            if prev_i is None:
                blob, kind = full, 0
            else:
                d = encode_delta(prev_i, a, prev_rgb, rgb, lut, tol, merge_gap)
                blob, kind = (d, 1) if len(d) < len(full) else (full, 0)
            blobs.append(blob)
            kinds.append(kind)
            prev_i, prev_rgb = a, rgb
            k += 1
        rows.append((c["id"], c["fps"], first, k - first))

    total = len(blobs)
    head = bytearray(b"ANIM") + struct.pack("<HHHBBH", 3, W, H, len(rows), 0, total)
    for cid, fps, first, cnt in rows:
        head += struct.pack("<BBHH", cid, fps, first, cnt)
    head += pal565
    off = len(head) + 9 * total
    table = bytearray()
    for blob in blobs:
        table += struct.pack("<IIB", off, len(blob), 0 if blob is None else 0)
        off += len(blob)
    # 重新生成带 kind 的表
    table = bytearray()
    off = len(head) + 9 * total
    for blob, kind in zip(blobs, kinds):
        table += struct.pack("<IIB", off, len(blob), kind)
        off += len(blob)
    return bytes(head) + bytes(table) + b"".join(blobs), rows, kinds


def _is_float(s: str) -> bool:
    try:
        float(s)
        return True
    except ValueError:
        return False


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("input", nargs="?")
    ap.add_argument("--clip", action="append", default=[])
    ap.add_argument("--fps", type=int, default=20)
    ap.add_argument("--colors", type=int, default=256)
    ap.add_argument("--dither", action="store_true", help="开启抖动（渐变更平滑，体积略大）")
    ap.add_argument("--tol", type=int, default=8)
    ap.add_argument("--merge", type=int, default=0)
    ap.add_argument("--every", type=int, default=1)
    ap.add_argument("--fit", choices=["square", "circle"], default="square",
                    help="square=方形缩放不裁内容（默认）；circle=按径向范围装进安全圆")
    ap.add_argument("--scale", type=float, default=0.70,
                    help="内容缩放（圆屏安全区；1.0=铺满，0.72=留边）")
    ap.add_argument("-o", "--out", default="build/anim_v3.bin")
    a = ap.parse_args()

    ids = {"idle": 0, "trigger": 1, "on": 2, "off": 3}
    clips = []
    if a.clip:
        for spec in a.clip:
            # 支持 name=path[:fps[:scale]]，每段可用不同缩放（idle 铺满、trigger 留边保文字）
            name, path = spec.split("=", 1)
            fps, scale = a.fps, a.scale
            every = a.every
            parts = path.rsplit(":", 3)
            # 支持 path:fps:scale:every（后两段可省略）
            if len(parts) == 4 and parts[1].lstrip("-").isdigit() and _is_float(parts[2]) \
                    and parts[3].isdigit():
                path, fps, scale, every = parts[0], int(parts[1]), float(parts[2]), int(parts[3])
            elif len(parts) >= 3 and parts[-1].isdigit() and _is_float(parts[-2]) \
                    and parts[-3].lstrip("-").isdigit():
                path, fps, scale = parts[0], int(parts[-3]), float(parts[-2])
            elif len(parts) >= 2 and parts[-1].isdigit() and Path(parts[0]).exists():
                path, fps = parts[0], int(parts[-1])
            if every < 1:
                every = 1
            raw = load_raw(Path(path), every)
            src = source_fps(Path(path))
            if fps <= 0:  # 0 = 跟随素材原速
                fps = max(1, round(src)) if src else 20
                print(f"clip {name}: {len(raw)} 帧(每{every}帧取1) scale={scale} fps=自动({src:.1f}) → {fps}")
            else:
                print(f"clip {name}: {len(raw)} 帧(每{every}帧取1) scale={scale} fps={fps}"
                      + (f"（素材原速 {src:.1f}fps）" if src else ""))
            clips.append({"id": ids.get(name, len(clips)), "fps": fps,
                          "frames": render_clip_square(raw, 240.0 * scale) if a.fit == "square"
                          else render_clip(raw, 120.0 * scale)})
    elif a.input:
        raw = load_raw(Path(a.input), a.every)
        print(f"input: {len(raw)} 帧")
        clips.append({"id": 0, "fps": a.fps,
                      "frames": render_clip_square(raw, 240.0 * a.scale) if a.fit == "square"
                      else render_clip(raw, 120.0 * a.scale)})
    else:
        ap.error("需要 input 或 --clip")

    blob, rows, kinds = pack(clips, a.colors, a.tol, a.merge, a.dither)
    out = Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(blob)
    nf = len(kinds)
    full = sum(1 for k in kinds if k == 0)
    print(f"clips={rows} frames={nf} (整帧 {full}/差分 {nf-full}) "
          f"size={len(blob):,} B ({len(blob)/nf/1024:.1f} KB/帧) colors={a.colors} tol={a.tol} -> {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())