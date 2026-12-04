"""anim_tab.py — 上位机「图案 / 动画」页

交互设计（任务导向）：
  左栏「空闲图案」/ 右栏「按下图案」各自独立：选文件 → 圆形预览播放 → 独立缩放 → 帧率
  中间：压缩参数（颜色数 / 抖动 / 适配模式）
  底部：预估体积、生成并烧录、日志

预览实现（见 .ai/research/RESEARCH-002）：PIL 逐帧读取 → 预缩放到 240 圆屏尺寸 →
合成圆形遮罩（圆外压暗）→ ImageTk.PhotoImage；用 GIF 自身 duration 驱动 after 播放。
"""
from __future__ import annotations

import subprocess
import sys
import threading
from pathlib import Path

import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from PIL import Image, ImageDraw, ImageTk

sys.path.insert(0, str(Path(__file__).resolve().parent))
from pack_anim_v3 import source_fps  # noqa: E402
from i18n import EN as _EN  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
PREVIEW_PX = 220          # 预览画布边长
SCREEN = 240              # 设备屏幕边长
PART_CAP = 0x4EF000       # anim 分区容量
PREVIEW_MAX_FRAMES = 48   # 预览最多渲染帧数（避免占内存）
ACCENT, WARN, OK, BAD, DIM = "#1f6feb", "#d29922", "#2ea043", "#f85149", "#9aa4b2"


def compose_frame(frame: Image.Image, scale: float, px: int = PREVIEW_PX) -> Image.Image:
    """把一帧按 scale 放进 240 圆屏，圆外压暗，再缩到 px 供预览（可离线测试）。"""
    k = scale * SCREEN / max(frame.width, frame.height)
    nw, nh = max(1, round(frame.width * k)), max(1, round(frame.height * k))
    img = frame.convert("RGBA").resize((nw, nh), Image.LANCZOS)
    canvas = Image.new("RGB", (SCREEN, SCREEN), (0, 0, 0))
    canvas.paste(img, ((SCREEN - nw) // 2, (SCREEN - nh) // 2), img)
    mask = Image.new("L", (SCREEN, SCREEN), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, SCREEN - 1, SCREEN - 1), fill=255)
    dark = Image.new("RGB", (SCREEN, SCREEN), (10, 12, 16))
    canvas = Image.composite(canvas, dark, mask)
    ImageDraw.Draw(canvas).ellipse((1, 1, SCREEN - 2, SCREEN - 2), outline=(70, 110, 170))
    return canvas.resize((px, px), Image.LANCZOS)


class CirclePreview:
    """圆形预览：预渲染帧 + after 循环播放 + 缩放即时刷新。"""

    def __init__(self, parent, tk_mod):
        self.tk = tk_mod
        self.canvas = tk_mod.Canvas(parent, width=PREVIEW_PX, height=PREVIEW_PX,
                                    bg="#0b0d12", highlightthickness=0)
        self.canvas.pack()
        self.frames: list = []
        self.delay = 100
        self.idx = 0
        self._job = None
        self._img_id = None
        self._path: Path | None = None
        self._scale = 1.0
        self._draw_placeholder()

    # ---------- 绘制 ----------
    def _draw_placeholder(self):
        self.canvas.delete("all")
        r = PREVIEW_PX // 2 - 2
        self.canvas.create_oval(2, 2, 2 + 2 * r, 2 + 2 * r, outline="#30363d")
        self.canvas.create_text(PREVIEW_PX // 2, PREVIEW_PX // 2, text="未选择素材",
                                fill=DIM, font=("Segoe UI", 10))

    def _compose(self, frame: Image.Image, scale: float) -> Image.Image:
        """把一帧按缩放放进 240 画布，圆外压暗，再缩到预览尺寸。"""
        k = scale * SCREEN / max(frame.width, frame.height)
        nw, nh = max(1, round(frame.width * k)), max(1, round(frame.height * k))
        img = frame.convert("RGBA").resize((nw, nh), Image.LANCZOS)

        canvas = Image.new("RGB", (SCREEN, SCREEN), (0, 0, 0))
        canvas.paste(img, ((SCREEN - nw) // 2, (SCREEN - nh) // 2), img)

        # 圆外压暗：模拟圆屏装配后看不到的区域
        mask = Image.new("L", (SCREEN, SCREEN), 0)
        ImageDraw.Draw(mask).ellipse((0, 0, SCREEN - 1, SCREEN - 1), fill=255)
        dark = Image.new("RGB", (SCREEN, SCREEN), (10, 12, 16))
        canvas = Image.composite(canvas, dark, mask)
        ring = ImageDraw.Draw(canvas)
        ring.ellipse((1, 1, SCREEN - 2, SCREEN - 2), outline=(70, 110, 170))
        return canvas.resize((PREVIEW_PX, PREVIEW_PX), Image.LANCZOS)

    # ---------- 载入 ----------
    def load(self, path: Path, scale: float) -> tuple[int, str]:
        self._path = path
        self._scale = scale
        im = Image.open(path)
        frames, durations = [], []
        try:
            while len(frames) < PREVIEW_MAX_FRAMES:
                frames.append(im.convert("RGBA").copy())
                durations.append(im.info.get("duration", 100))
                im.seek(im.tell() + 1)
        except EOFError:
            pass
        total = getattr(im, "n_frames", len(frames))
        self.delay = int(sum(durations) / max(1, len(durations))) or 100
        self._raw = frames
        self._render_frames()
        self.play()
        return total, f"{Image.open(path).width}x{Image.open(path).height}"

    def _render_frames(self):
        self.frames = [ImageTk.PhotoImage(self._compose(f, self._scale)) for f in self._raw]
        self.idx = 0
        self._show(0)

    def set_scale(self, scale: float):
        self._scale = scale
        if getattr(self, "_raw", None):
            self._render_frames()
            self.play()

    # ---------- 播放 ----------
    def _show(self, i: int):
        if not self.frames:
            return
        img = self.frames[i % len(self.frames)]
        if self._img_id is None:
            self._img_id = self.canvas.create_image(0, 0, anchor="nw", image=img)
        else:
            self.canvas.itemconfigure(self._img_id, image=img)

    def play(self):
        self.stop()
        if len(self.frames) <= 1:
            self._show(0)
            return

        def tick():
            self.idx = (self.idx + 1) % len(self.frames)
            self._show(self.idx)
            self._job = self.canvas.after(self.delay, tick)

        self._job = self.canvas.after(self.delay, tick)

    def stop(self):
        if self._job:
            try:
                self.canvas.after_cancel(self._job)
            except Exception:
                pass
            self._job = None


class ClipPanel:
    """一栏素材：选文件 + 预览 + 独立缩放 + 帧率。"""

    def __init__(self, app, parent, title: str, default_scale: float, default_fps: int, hint: str):
        self.app = app
        self.var = tk.StringVar()
        self.scale = tk.DoubleVar(value=default_scale)
        self.fps = tk.IntVar(value=default_fps)
        self.every = tk.IntVar(value=1)
        self.frame = ttk.LabelFrame(parent, text=title, padding=10)

        ttk.Label(self.frame, text=hint, style="Dim.TLabel", wraplength=300,
                  justify="left").pack(anchor="w", pady=(0, 6))
        self.preview = CirclePreview(self.frame, tk)
        row = ttk.Frame(self.frame)
        row.pack(fill="x", pady=(8, 2))
        ttk.Button(row, text="选择文件…", command=self._pick).pack(side="left")
        self.info = ttk.Label(row, text="", style="Dim.TLabel")
        self.info.pack(side="left", padx=8)

        row2 = ttk.Frame(self.frame)
        row2.pack(fill="x", pady=2)
        ttk.Label(row2, text="缩放").pack(side="left")
        self.scale_lbl = ttk.Label(row2, text=f"{default_scale:.2f}", width=5)
        tk.Scale(row2, from_=0.30, to=1.00, resolution=0.01, orient="horizontal",
                 variable=self.scale, showvalue=False, bg="#101318", fg="#e8e8e8",
                 troughcolor="#21262d", highlightthickness=0, length=170,
                 command=self._on_scale).pack(side="left", padx=4)
        self.scale_lbl.pack(side="left")

        row3 = ttk.Frame(self.frame)
        row3.pack(fill="x", pady=2)
        ttk.Label(row3, text="帧率").pack(side="left")
        ttk.Spinbox(row3, from_=1, to=60, textvariable=self.fps, width=5).pack(side="left", padx=4)
        ttk.Label(row3, text="fps（0 = 跟随原速）", style="Dim.TLabel").pack(side="left")
        row4 = ttk.Frame(self.frame)
        row4.pack(fill="x", pady=2)
        ttk.Label(row4, text="抽帧").pack(side="left")
        ttk.Spinbox(row4, from_=1, to=8, textvariable=self.every, width=5).pack(side="left", padx=4)
        ttk.Label(row4, text="每 N 帧取 1（减体积靠这个，不是帧率）", style="Dim.TLabel").pack(side="left")

    def _pick(self):
        path = filedialog.askopenfilename(
            title="选择图片或动图",
            filetypes=[("图片", "*.gif *.png *.jpg *.jpeg *.webp *.bmp"), ("全部", "*.*")],
        )
        if not path:
            return
        self.var.set(path)
        p = Path(path)
        total, size = self.preview.load(p, self.scale.get())
        shown = min(total, PREVIEW_MAX_FRAMES)
        self.info.config(text=f"{size} · {total} 帧" + ("（预览前 %d 帧）" % shown if total > shown else ""))

    def _on_scale(self, _v=None):
        s = self.scale.get()
        self.scale_lbl.config(text=f"{s:.2f}")
        self.preview.set_scale(s)


_LAST_RC = {"v": 0}


def _run_task(args: list[str]):
    """执行 anim_apply：冻结环境走进程内，未冻结走子进程。逐行 yield 输出。"""
    import contextlib
    import io

    if not getattr(sys, "frozen", False):
        cmd = [sys.executable, str(Path(__file__).resolve().parent / "anim_apply.py")] + args
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, encoding="utf-8", errors="replace")
        for line in proc.stdout:
            yield line
        _LAST_RC["v"] = proc.wait()
        return

    # 冻结模式：解析参数并在本进程内调用 anim_apply
    import anim_apply

    argv = list(args)
    buf = io.StringIO()
    rc = 0
    try:
        argv[argv.index("--idle")] = "--idle"
    except ValueError:
        pass

    # 直接复用 anim_apply.main 的参数解析
    real_argv = sys.argv
    try:
        sys.argv = ["anim_apply"] + argv
        with contextlib.redirect_stdout(buf):
            try:
                anim_apply.main()
            except SystemExit as e:
                rc = int(e.code or 0) if isinstance(e.code, int) else 1
    finally:
        sys.argv = real_argv
    for line in buf.getvalue().splitlines():
        yield line + "\n"
    _LAST_RC["v"] = rc


def build_anim_tab(app, parent):
    f = ttk.Frame(parent, padding=12)
    ttk.Label(
        f,
        text="用自己的图片替换屏幕动画。按圆屏 240×240 极限压缩：预览里圆外的部分装配后看不到。",
        style="Dim.TLabel", wraplength=760, justify="left",
    ).pack(anchor="w", pady=(0, 8))

    cols = ttk.Frame(f)
    cols.pack(fill="x")
    left = ClipPanel(app, cols, "空闲图案（待机循环）", 1.00, 0,
                     "建议铺满：缩放 1.00 时内容占满 240，圆外区域会被装配遮挡。")
    right = ClipPanel(app, cols, "按下图案（触发时显示）", 0.70, 0,
                      "建议留边：缩放 0.70 时四角落入圆内，文字不会被切。")
    left.frame.pack(side="left", fill="both", expand=True, padx=(0, 6))
    right.frame.pack(side="left", fill="both", expand=True, padx=(6, 0))

    opt = ttk.LabelFrame(f, text="压缩参数", padding=10)
    opt.pack(fill="x", pady=10)
    row = ttk.Frame(opt)
    row.pack(fill="x")
    colors = tk.IntVar(value=256)
    auto_fit = tk.BooleanVar(value=True)
    dither = tk.BooleanVar(value=False)
    fit_mode = tk.StringVar(value="等比留边（不裁剪）")
    ttk.Label(row, text="颜色数").pack(side="left")
    ttk.Spinbox(row, from_=16, to=256, increment=16, textvariable=colors, width=6).pack(side="left", padx=(2, 14))
    ttk.Label(row, text="适配模式").pack(side="left")
    fit_cb = ttk.Combobox(row, textvariable=fit_mode, width=18, state="readonly",
                          values=["等比留边（不裁剪）", "圆形裁剪（切四角）"])
    fit_cb.pack(side="left", padx=(2, 14))
    ttk.Checkbutton(row, text="抖动（渐变更平滑，体积更大）", variable=dither).pack(side="left", padx=(0, 12))
    auto_fit_box = ttk.Checkbutton(row, text="超容量自动抽帧重试", variable=auto_fit)
    auto_fit_box.pack(side="left")

    bar = ttk.Frame(f)
    bar.pack(fill="x", pady=4)
    status = ttk.Label(bar, text="", style="Dim.TLabel")

    out = tk.Text(f, height=10, font=("Consolas", 9), bg="#0b0d12", fg="#cfd6e0",
                  insertbackground="#cfd6e0", relief="flat")

    def args(do_flash: bool):
        idle = left.var.get().strip()
        if not idle:
            messagebox.showwarning("缺少素材", "请先选择「空闲图案」")
            return None
        cmd = ["--idle", idle,
               "--fps-idle", str(left.fps.get()),
               "--scale-idle", f"{left.scale.get():.2f}",
               "--fps-pressed", str(right.fps.get()),
               "--every-idle", str(max(1, left.every.get())),
               "--every-pressed", str(max(1, right.every.get())),
               "--scale-pressed", f"{right.scale.get():.2f}",
               "--colors", str(colors.get()),
               "--fit-idle", "circle" if fit_mode.get().startswith("圆形") else "square",
               "--fit-pressed", "circle" if fit_mode.get().startswith("圆形") else "square",
               "-o", str(ROOT / "build" / "anim.bin")]
        if right.var.get().strip():
            cmd += ["--pressed", right.var.get().strip()]
        if dither.get():
            cmd.append("--dither")
        cmd += ["--port", app.port_var.get()] if do_flash else ["--build-only"]
        return cmd

    attempts = {"n": 0}

    def start(do_flash: bool, bump: int = 0):
        cmd = args(do_flash)
        if not cmd:
            return
        # 烧录要用 esptool 独占串口：先断开上位机自己的连接，完成后再连回
        held = {"reconnect": False}
        if do_flash and getattr(app, "dev", None) and app.dev.is_open:
            try:
                app.disconnect()
                held["reconnect"] = True
            except Exception:
                pass
        status.config(text=app.t("处理中…（已临时释放串口）") if held["reconnect"] else app.t("处理中…"), foreground=WARN)
        out.delete("1.0", "end")

        def worker():
            for line in _run_task(cmd):
                app.after(0, lambda l=line: (out.insert("end", l), out.see("end")))
            rc = _LAST_RC["v"]
            app.after(0, lambda: done(rc, do_flash, held["reconnect"]))

        threading.Thread(target=worker, daemon=True).start()

    def done(rc: int, do_flash: bool, reconnect: bool = False):
        if reconnect:
            try:
                app.connect()
            except Exception:
                pass
        text = out.get("1.0", "end")
        size_mb = None
        for line in text.splitlines():
            if "MB)" in line and "产物" in line:
                try:
                    size_mb = float(line.split("(")[-1].split("MB")[0])
                except Exception:
                    pass
        if rc != 0:
            if "素材过大" in text and auto_fit.get() and attempts["n"] < 3:
                attempts["n"] += 1
                left.every.set(min(8, max(2, left.every.get() * 2)))
                right.every.set(min(8, max(2, right.every.get() * 2)))
                status.config(
                    text=app.t("素材超限：正在自动加抽帧重试")
                         + f"（空闲每 {left.every.get()} 帧取 1 / 按下每 {right.every.get()} 帧取 1）",
                    foreground=WARN)
                start(do_flash)
                return
            attempts["n"] = 0
            if "素材过大" in text:
                status.config(text="素材超限：请降低帧率 / 颜色数 / 缩放后重试", foreground=BAD)
            else:
                status.config(text=f"失败（退出码 {rc}）", foreground=BAD)
            return
        attempts["n"] = 0
        cap_mb = PART_CAP / 1024 / 1024
        extra = f"，占分区 {size_mb:.2f}/{cap_mb:.2f} MB（{size_mb / cap_mb:.0%}）" if size_mb else ""
        status.config(text=("完成 ✓ 已写入设备" if do_flash else "完成 ✓ 仅生成") + extra, foreground=OK)
        if do_flash:
            app.after(3000, lambda: app.send("state"))

    ttk.Button(bar, text="生成并烧录到设备", style="Accent.TButton",
               command=lambda: start(True)).pack(side="left")
    ttk.Button(bar, text="仅生成（看体积）", command=lambda: start(False)).pack(side="left", padx=8)
    status.pack(side="left", padx=8)

    ttk.Label(f, text="输出：", style="Dim.TLabel").pack(anchor="w", pady=(6, 2))
    out.pack(fill="both", expand=True)

    # 收集本页静态文案（在 i18n.EN 中存在的），供语言切换刷新
    app._anim_i18n = []

    def _collect(w):
        try:
            txt = w.cget("text")
            if isinstance(txt, str) and txt and txt in _EN:
                app._anim_i18n.append((w, txt))
                w.configure(text=app.t(txt))
        except Exception:
            pass
        for ch in w.winfo_children():
            _collect(ch)

    _collect(f)

    # 语言切换时刷新本页静态文案
    def _refresh():
        try:
            fit_cb.configure(values=[app.t("等比留边（不裁剪）"), app.t("圆形裁剪（切四角）")])
        except Exception:
            pass
        if hasattr(app, "_lang_hooks"):
            for w, zh in getattr(app, "_anim_i18n", []):
                try:
                    w.configure(text=app.t(zh))
                except Exception:
                    pass

    if hasattr(app, "_anim_i18n"):
        if hasattr(app, "_lang_hooks"):
            app._lang_hooks.append(_refresh)
    return f