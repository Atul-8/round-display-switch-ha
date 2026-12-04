"""test_anim_preview.py — 离线验证预览合成（圆遮罩 + 缩放）是否生效

不打开 GUI，直接调用 tools/anim_tab.py 的 compose_frame，用像素统计断言：
  1. 输出尺寸等于预览尺寸
  2. 四角被压暗（圆外不可见区域）
  3. 中心区域保留内容（非纯黑）
  4. 缩放变小后，非黑像素占比下降（独立缩放生效）
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))

from PIL import Image  # noqa: E402

from anim_tab import PREVIEW_PX, SCREEN, compose_frame  # noqa: E402


def bright_ratio(img: Image.Image, thresh: int = 40) -> float:
    px = img.convert("RGB").load()
    w, h = img.size
    n = 0
    tot = 0
    for y in range(0, h, 3):
        for x in range(0, w, 3):
            r, g, b = px[x, y]
            tot += 1
            if (r + g + b) / 3 > thresh:
                n += 1
    return n / max(tot, 1)


def main() -> int:
    src = Path(__file__).resolve().parents[2] / "docs" / "触发开关.gif"
    if not src.exists():
        print("SKIP: 缺少测试素材")
        return 0
    frame = Image.open(src).convert("RGBA")

    big = compose_frame(frame, 1.00)
    small = compose_frame(frame, 0.50)

    assert big.size == (PREVIEW_PX, PREVIEW_PX), f"尺寸异常 {big.size}"
    corner = big.convert("RGB").getpixel((3, 3))
    center = big.convert("RGB").getpixel((PREVIEW_PX // 2, PREVIEW_PX // 2))
    assert sum(corner) / 3 < 40, f"四角未被压暗: {corner}"
    assert sum(center) / 3 > 20, f"中心内容缺失: {center}"

    rb, rs = bright_ratio(big), bright_ratio(small)
    assert rb > rs * 1.3, f"缩放未生效: 1.00 -> {rb:.3f}, 0.50 -> {rs:.3f}"

    print(f"PASS: 尺寸 {big.size}, 四角 {corner}, 中心 {center}")
    print(f"PASS: 亮像素占比 1.00→{rb:.3f}  0.50→{rs:.3f}（缩放独立生效）")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())