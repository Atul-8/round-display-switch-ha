"""dump_quantized.py — 导出量化后的首帧与预览 GIF，供人眼/模型检查画质。"""
import importlib.util
import sys
from pathlib import Path

from PIL import Image

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("pack_anim", root / "tools" / "pack_anim.py")
mod = importlib.util.module_from_spec(spec)
sys.argv = ["pack_anim"]
spec.loader.exec_module(mod)

frames = mod.load_frames(root / "build" / "whale_frames")
q = mod.apply_global_palette(frames, 128)
q[0].save(root / "build" / "dbg_q128_f0.png")
q[0].save(root / "build" / "whale_preview_q128.gif", save_all=True, append_images=q[1:],
          duration=67, loop=0)
print("wrote build/dbg_q128_f0.png + whale_preview_q128.gif")
