"""结构自检：确认生成帧的角色几何/配色/运动符合预期（无可视化模型时的替代验收）。"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

root = Path(__file__).resolve().parents[1]
frames = sorted((root / "build" / "whale_frames").glob("frame_*.png"))
if not frames:
    sys.exit("没有帧，先跑 tools/make_whale_girl.py")

f0 = np.array(Image.open(frames[0]).convert("RGB")).astype(int)
f1 = np.array(Image.open(frames[len(frames) // 4]).convert("RGB")).astype(int)
f2 = np.array(Image.open(frames[len(frames) // 2]).convert("RGB")).astype(int)


def px(x, y):
    return tuple(int(v) for v in f0[y, x])


print("尺寸:", f0.shape)
print("脸中心(120,118)   :", px(120, 118))
print("头套额头(120,60)  :", px(120, 60))
print("左眼(100,106)     :", px(100, 106))
print("左腮红(88,122)    :", px(88, 122))
print("身体(120,190)     :", px(120, 190))
print("尾鳍(196,176)     :", px(196, 176))
print("背景角落(4,4)     :", px(4, 4))

mask = Image.new("L", (240, 240), 0)
ImageDraw.Draw(mask).ellipse([0, 0, 239, 239], fill=255)
m = np.array(mask) > 0
print("圆内均值:", f0[m].mean(axis=0).round(1), " 圆外均值:", f0[~m].mean(axis=0).round(1))

d1 = np.abs(f1 - f0).mean()
d2 = np.abs(f2 - f0).mean()
print(f"帧间差分 0-vs-{len(frames)//4}: {d1:.2f}   0-vs-{len(frames)//2}: {d2:.2f}")

skin = np.all(np.abs(f0 - np.array([255, 228, 214])) < 25, axis=2).sum()
dark = np.all(f0 < 60, axis=2).sum()
whale = np.all(np.abs(f0 - np.array([46, 104, 214])) < 30, axis=2).sum()
print(f"肤色像素 {skin} / 深色(眼) {dark} / 鲸鱼蓝 {whale}")

ok = True
if skin < 3000:
    print("!! 脸太小或没画上"); ok = False
if dark < 150:
    print("!! 眼睛缺失"); ok = False
if whale < 8000:
    print("!! 鲸鱼头套缺失"); ok = False
if d1 < 1.0:
    print("!! 动画几乎没动"); ok = False
if f0[~m].mean() > 60:
    print("!! 圆外不是暗背景（会被圆屏裁掉但看着脏）")
print("SELF-CHECK:", "PASS" if ok else "FAIL")