"""host_panel.py — C5 圆屏开关 · 串口上位机（面向使用者的界面）

依赖：pyserial、tkinter（标准库）
用法：
  GUI： python tools/host_panel.py --port COMx
  CLI： python tools/host_panel.py --cli --port COMx --list
        python tools/host_panel.py --cli --port COMx --set hold=5 --get hold --state

设备协议（文本行，\\r\\n 结尾）：
  cfg list | cfg get <k> | cfg set <k> <v>
  state | sim tap|double|triple|long | pair start|stop|status|ch|trust|untrust
  scan | name | name set <text> | portal 1 <sec> | portal 0 | factory | sta <ssid> [pass] [sec]
"""
from __future__ import annotations

import argparse
import queue
import re
import subprocess
import sys
import threading
import time
from dataclasses import dataclass

import serial
from serial.tools import list_ports
from i18n import tr as _tr, trf as _trf, EN as _EN
from version import VERSION, DISPLAY_NAME

CFG_RE = re.compile(r"^\s+(\w+)\s+=\s+(\d+)\s+\((\d+)\.\.(\d+)\)")
STATE_RE = re.compile(
    r"radio=(\d+)\s+wifi=(\d+)\s+zb_started=(\d+)\s+joined=(\d+)\s+on=(\d+)\s+pending=(\d+)\s+heap=(\d+)"
)
CHG_RE = re.compile(r"cfg (\w+) = (\d+) \(src=(\w+)\)")
PAIR_RE = re.compile(
    r"pair joined=(\d) pairing=(\d) tries=(\d+)/(\d+) short=0x([0-9a-fA-F]+) pan=0x([0-9a-fA-F]+) ch=(\d+)"
    r"(?: extpan=([0-9a-fA-F]{16}))?"
)
TRUST_RE = re.compile(r"trusted extpan=([0-9a-fA-F]{16})")
WRONG_RE = re.compile(r"WRONG NETWORK extpan=([0-9a-fA-F]{16}) \(trusted ([0-9a-fA-F]{16})\)")
NAME_RE = re.compile(r"^name=(\S.*)$")
SCAN_RE = re.compile(
    r"scan ch=(\d+) pan=0x([0-9a-fA-F]+) extpan=([0-9a-fA-F]{16}) rssi=(-?\d+) "
    r"permit=(\d) ed=(\d) router=(\d) lqi=(\d+)"
)
NOISE_RE = re.compile(r"(hb: radio=|fps=|esp_image|boot:|^I \(\d+\) (cpu_start|main_task|spi_flash|heap_init|phy_init))")


@dataclass
class Meta:
    label: str
    unit: str
    help: str
    kind: str = "int"
    options: tuple = ()
    effective: bool = True


CFG_META = {
    "hold": Meta("触发动画保持时间", "秒", "双击后动画播完，画面再停留多久回到待机"),
    "sleep": Meta("自动息屏", "秒", "多久没操作就熄屏；0 = 不熄屏（触摸屏幕可唤醒）"),
    "persist": Meta(
        "断电后恢复方式", "", "设备重新上电时，开关状态如何处理", "enum",
        (("恢复断电前的状态", 0), ("固定为开", 1), ("固定为关", 2), ("不记忆（默认关）", 3)),
    ),
    "ring_r": Meta("状态环半径", "像素", "屏幕中间那圈圆环的大小（20~119，屏半径 120）"),
    "ring_w": Meta("状态环线宽", "像素", "圆环粗细（1~12）"),
    "badge_a": Meta("未同步标记角度", "度", "设备没入网时显示的小点位置：0=正上方，顺时针"),
    "badge_r": Meta("未同步标记半径", "像素", "小点离屏幕中心的距离（20~119）"),
    "panel_inv": Meta("面板反显", "0/1", "IPS 圆屏常见需要反显；颜色整体反转时切换它"),
    "panel_bgr": Meta("面板颜色顺序", "0/1", "1=BGR，0=RGB；整体偏红/偏蓝时切换它"),
    "dim": Meta("降亮时间（未实现）", "秒", "预留；GPIO11 不支持 PWM，改了无效", effective=False),
    "afps": Meta("动画目标帧率（未实现）", "fps", "预留；帧率来自素材本身", effective=False),
    "output": Meta(
        "输出模式（未实现）", "", "预留继电器输出；驱动尚未实现", "enum",
        (("仅逻辑（面板）", 0), ("仅继电器", 1), ("逻辑+继电器", 2)), effective=False,
    ),
}


@dataclass
class CfgItem:
    name: str
    value: int
    lo: int
    hi: int


class Device:
    """串口连接 + 行读取线程。"""

    def __init__(self, port: str, baud: int = 115200):
        self.port = port
        self.baud = baud
        self._ser = None
        self._thread = None
        self._stop = threading.Event()
        self.lines: queue.Queue[str] = queue.Queue()

    def open(self) -> None:
        # 关键：先置 DTR/RTS 为低再打开，否则 pyserial 默认拉高会复位芯片，
        # 一开上位机设备就重启，会打断正在进行的 Zigbee 配网。
        ser = serial.Serial()
        ser.port = self.port
        ser.baudrate = self.baud
        ser.timeout = 0.2
        ser.dtr = False
        ser.rts = False
        ser.open()
        self._ser = ser
        self._stop.clear()
        self._thread = threading.Thread(target=self._reader, daemon=True)
        self._thread.start()

    def close(self) -> None:
        self._stop.set()
        if self._thread:
            self._thread.join(timeout=1.0)
        if self._ser:
            try:
                self._ser.close()
            except Exception:
                pass
        self._ser = None

    @property
    def is_open(self) -> bool:
        return bool(self._ser and self._ser.is_open)

    def send(self, cmd: str) -> None:
        if not self.is_open:
            raise RuntimeError("串口未打开")
        self._ser.write((cmd.rstrip("\r\n") + "\r\n").encode())

    def _reader(self) -> None:
        buf = b""
        while not self._stop.is_set():
            try:
                chunk = self._ser.read(256)
            except Exception:
                break
            if not chunk:
                continue
            buf += chunk
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                line = raw.decode("utf-8", errors="replace").replace("\r", "")
                if line.strip():
                    self.lines.put(line)


def cli(port: str, cmds: list[str], timeout: float = 1.2) -> int:
    dev = Device(port)
    try:
        dev.open()
    except Exception as e:
        print(f"打开 {port} 失败: {e}")
        return 1
    time.sleep(0.5)
    while not dev.lines.empty():
        dev.lines.get()
    for c in cmds:
        print(f"\n>>> {c}")
        dev.send(c)
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                print("   " + dev.lines.get(timeout=0.2))
            except queue.Empty:
                pass
    dev.close()
    return 0


BG = "#101318"
FG = "#e8e8e8"
DIM = "#9aa4b2"
OK = "#2ea043"
WARN = "#d29922"
BAD = "#f85149"
ACCENT = "#1f6feb"


def gui(default_port: str | None) -> int:
    import tkinter as tk
    from tkinter import messagebox, ttk

    class Tip:
        def __init__(self, widget, text):
            self.widget = widget
            self.text = text
            self.tip = None
            widget.bind("<Enter>", self.show)
            widget.bind("<Leave>", self.hide)

        def show(self, _e=None):
            if self.tip or not self.text:
                return
            x = self.widget.winfo_rootx() + 12
            y = self.widget.winfo_rooty() + 18
            self.tip = tk.Toplevel(self.widget)
            self.tip.wm_overrideredirect(True)
            self.tip.wm_geometry(f"+{x}+{y}")
            tk.Label(
                self.tip, text=self.text, justify="left", bg="#2b2f36", fg=FG,
                padx=8, pady=5, wraplength=300, relief="solid", borderwidth=0,
            ).pack()

        def hide(self, _e=None):
            if self.tip:
                self.tip.destroy()
                self.tip = None

    class App(tk.Tk):
        def __init__(self):
            super().__init__()
            self.title(f"{DISPLAY_NAME}  v{VERSION}")
            self.geometry("1060x820")
            self.configure(bg=BG)
            self._dark_titlebar()
            self.dev = None
            self.cfg = {}
            self.vars = {}
            self.cur_labels = {}
            self.trusted = ""
            self.pairing = False
            self._scan_was_pairing = False
            self.show_noise = tk.BooleanVar(value=False)
            self.lang = "zh"
            self._cfg_labels: list = []
            self._enum_cbs: list = []
            self._lang_hooks: list = []
            self._build()
            self.after(200, self._drain)
            self.after(3000, self._poll)
            self.after(500, self._refresh_ports)
            self._set_link_state(False)

        # ---------- 外观 ----------
        def _dark_titlebar(self):
            try:
                import ctypes
                hwnd = ctypes.windll.user32.GetParent(self.winfo_id())
                on = ctypes.c_int(1)
                for attr in (20, 19):
                    if ctypes.windll.dwmapi.DwmSetWindowAttribute(
                        hwnd, attr, ctypes.byref(on), ctypes.sizeof(on)
                    ) == 0:
                        break
            except Exception:
                pass

        def _style(self):
            st = ttk.Style(self)
            for theme in ("clam", "alt", "default"):
                try:
                    st.theme_use(theme)
                    if st.theme_use() == theme:
                        break
                except Exception:
                    continue
            PANEL, FIELD, BORDER = "#161b22", "#0d1117", "#30363d"
            st.configure(".", background=BG, foreground=FG, fieldbackground=FIELD,
                         bordercolor=BORDER, focuscolor=BG, troughcolor=FIELD)
            st.configure("TFrame", background=BG, lightcolor=BG, darkcolor=BG, bordercolor=BORDER)
            st.configure("TLabel", background=BG, foreground=FG)
            st.configure("Dim.TLabel", background=BG, foreground=DIM)
            st.configure("Big.TLabel", background=BG, foreground=FG, font=("Segoe UI", 26, "bold"))
            st.configure("TButton", background="#21262d", foreground=FG, bordercolor=BORDER,
                         focusthickness=0, padding=(10, 6), relief="flat")
            st.map("TButton", background=[("active", "#30363d"), ("pressed", "#3b434d")],
                   foreground=[("disabled", "#6e7681")])
            st.configure("Accent.TButton", background=ACCENT, foreground="#ffffff", borderwidth=0)
            st.map("Accent.TButton", background=[("active", "#388bfd"), ("pressed", ACCENT)])
            st.configure("TEntry", fieldbackground=FIELD, foreground=FG, insertcolor=FG, bordercolor=BORDER)
            st.configure("TCombobox", fieldbackground=FIELD, foreground=FG, background="#21262d",
                         arrowcolor=FG, bordercolor=BORDER, padding=(6, 3))
            st.map("TCombobox", fieldbackground=[("readonly", FIELD)], foreground=[("readonly", FG)],
                   background=[("active", "#30363d")])
            st.configure("TSpinbox", fieldbackground=FIELD, foreground=FG, background="#21262d",
                         arrowcolor=FG, insertcolor=FG, bordercolor=BORDER, padding=(6, 3))
            st.configure("TCheckbutton", background=BG, foreground=FG, focusthickness=0)
            st.map("TCheckbutton", background=[("active", BG)])
            st.configure("Treeview", background=FIELD, fieldbackground=FIELD, foreground=FG,
                         bordercolor=BORDER, rowheight=24, borderwidth=0)
            st.map("Treeview", background=[("selected", ACCENT)], foreground=[("selected", "#ffffff")])
            st.configure("Treeview.Heading", background="#21262d", foreground=FG, relief="flat",
                         bordercolor=BORDER, padding=(6, 5))
            st.map("Treeview.Heading", background=[("active", "#30363d")])
            st.configure("TNotebook", background=BG, borderwidth=0, tabmargins=(0, 4, 0, 0),
                         lightcolor=BG, darkcolor=BG, bordercolor=BORDER)
            st.configure("TNotebook.Tab", background=PANEL, foreground=DIM, padding=(16, 8),
                         borderwidth=0, lightcolor=PANEL, darkcolor=PANEL, bordercolor=BORDER)
            st.map("TNotebook.Tab", background=[("selected", "#21262d"), ("active", "#262d36")],
                   foreground=[("selected", FG), ("active", "#ffffff")],
                   lightcolor=[("selected", "#21262d")], darkcolor=[("selected", "#21262d")])
            st.configure("TLabelframe", background=BG, bordercolor=BORDER, relief="solid",
                         borderwidth=1, lightcolor=BG, darkcolor=BG)
            st.configure("TLabelframe.Label", background=BG, foreground="#58a6ff",
                         font=("Segoe UI", 10, "bold"))
            st.configure("TSeparator", background=BORDER)
            st.configure("TScrollbar", background="#21262d", troughcolor=FIELD,
                         bordercolor=BORDER, arrowcolor=FG)
            self.option_add("*TCombobox*Listbox.background", FIELD)
            self.option_add("*TCombobox*Listbox.foreground", FG)
            self.option_add("*TCombobox*Listbox.selectBackground", ACCENT)
            self.option_add("*TCombobox*Listbox.selectForeground", "#ffffff")

        # ---------- 布局 ----------
        def _walk(self, w):
            yield w
            for ch in w.winfo_children():
                yield from self._walk(ch)

        def trf(self, template, **kw):
            return _trf(self.lang, template, **kw)

        def t(self, s):
            return _tr(self.lang, s)

        def _cfg_label_text(self, meta) -> str:
            if self.lang == "en":
                unit = f" ({self.t(meta.unit)})" if meta.unit else ""
                return f"{self.t(meta.label)}{unit}"
            return meta.label + (f"（{meta.unit}）" if meta.unit else "")

        def _scan_i18n(self, root):
            """收集所有静态文案，供切换语言时重设。"""
            self._i18n.clear()
            for w in self._walk(root):
                try:
                    txt = w.cget("text")
                except Exception:
                    continue
                if isinstance(txt, str) and txt in _EN:
                    self._i18n.append((w, txt))
                    try:
                        w.configure(text=self.t(txt))
                    except Exception:
                        pass

        def set_lang(self, lang):
            self.lang = lang
            for w, zh in getattr(self, "_i18n", []):
                try:
                    w.configure(text=self.t(zh))
                except Exception:
                    pass
            for w, meta in getattr(self, "_cfg_labels", []):
                try:
                    w.configure(text=self._cfg_label_text(meta))
                except Exception:
                    pass
            for i, zh in getattr(self, "_tab_titles", []):
                try:
                    self._nb.tab(i, text=self.t(zh))
                except Exception:
                    pass
            for cb, key in getattr(self, "_enum_cbs", []):
                try:
                    cb.configure(values=[self.t(lab) for lab, _ in CFG_META[key].options])
                except Exception:
                    pass
            if hasattr(self, "_ch_cb"):
                vals = [self.t("自动（全部 11~26）")] + [self.trf("信道 {ch}", ch=c) for c in range(11, 27)]
                try:
                    self._ch_cb.configure(values=vals)
                    self._ch_cb.set(vals[0])
                except Exception:
                    pass
            if hasattr(self, "scan_tree"):
                for col, zh in (("ch", "信道"), ("rssi", "信号"),
                                ("permit", "允许加入"), ("note", "备注")):
                    try:
                        self.scan_tree.heading(col, text=self.t(zh))
                    except Exception:
                        pass
            for hook in getattr(self, "_lang_hooks", []):
                try:
                    hook()
                except Exception:
                    pass

        def _build(self):
            self._style()
            top = ttk.Frame(self, padding=(12, 10, 12, 4))
            top.pack(fill="x")
            ttk.Label(top, text="串口").pack(side="left")
            self.port_var = tk.StringVar()
            ports = [p.device for p in list_ports.comports()]
            cb = ttk.Combobox(top, textvariable=self.port_var, values=ports, width=10, state="readonly")
            if default_port and default_port in ports:
                self.port_var.set(default_port)
            elif ports:
                self.port_var.set(ports[0])
            cb.pack(side="left", padx=6)
            self.port_cb = cb
            self.btn_connect = ttk.Button(top, text="连接", command=self.connect,
                                          style="Accent.TButton")
            self.btn_connect.pack(side="left")
            self.btn_disconnect = ttk.Button(top, text="断开", command=self.disconnect,
                                             style="Muted.TButton")
            self.btn_disconnect.pack(side="left", padx=6)
            ttk.Label(top, text="语言").pack(side="left", padx=(12, 2))
            self.lang_var = tk.StringVar(value="中文")
            ttk.Combobox(top, textvariable=self.lang_var, values=["中文", "English"],
                         width=8, state="readonly").pack(side="left")
            self.lang_var.trace_add("write", lambda *_: self.set_lang("en" if self.lang_var.get() == "English" else "zh"))
            self.conn = ttk.Label(top, text=self.t("● 未连接"), foreground=BAD)
            self.conn.pack(side="left", padx=10)

            body = ttk.Frame(self, padding=(12, 4, 12, 10))
            body.pack(fill="both", expand=True)
            left = ttk.Frame(body, width=330)
            left.pack(side="left", fill="y")
            left.pack_propagate(False)
            self._build_status(left)
            self._build_actions(left)

            right = ttk.Frame(body)
            right.pack(side="left", fill="both", expand=True, padx=(14, 0))
            nb = ttk.Notebook(right)
            nb.pack(fill="both", expand=True)
            nb.add(self._tab_common(nb), text="常用设置")
            nb.add(self._tab_layout(nb), text="显示细节")
            nb.add(self._tab_net(nb), text="联网与配网")
            try:
                from anim_tab import build_anim_tab
                nb.add(build_anim_tab(self, nb), text="图案 / 动画")
            except Exception as _e:  # 图案页是可选模块，缺了不影响主功能
                nb.add(ttk.Frame(nb), text="图案 / 动画（不可用）")
                print("anim tab load failed:", _e)
            nb.add(self._tab_log(nb), text="运行日志")
            self._nb = nb
            self._i18n: list = []
            self._scan_i18n(self)
            self._tab_titles = []
            for i in range(nb.index("end")):
                self._tab_titles.append((i, nb.tab(i, "text")))

        def _build_status(self, parent):
            card = ttk.LabelFrame(parent, text="设备状态", padding=12)
            card.pack(fill="x")
            self.lbl_on = ttk.Label(card, text="—", style="Big.TLabel")
            self.lbl_on.pack(anchor="w")
            self.lbl_on_desc = ttk.Label(card, text="开关状态", style="Dim.TLabel")
            self.lbl_on_desc.pack(anchor="w", pady=(0, 10))
            self.lbl_name = ttk.Label(card, text="名称：—", style="Dim.TLabel")
            self.lbl_name.pack(anchor="w")
            self.lbl_zb = ttk.Label(card, text="Zigbee：—", style="Dim.TLabel")
            self.lbl_zb.pack(anchor="w")
            self.lbl_net = ttk.Label(card, text="网络：—", style="Dim.TLabel")
            self.lbl_net.pack(anchor="w")
            self.lbl_mem = ttk.Label(card, text="内存：—", style="Dim.TLabel")
            self.lbl_mem.pack(anchor="w")

        def _build_actions(self, parent):
            box = ttk.LabelFrame(parent, text="操作", padding=12)
            box.pack(fill="x", pady=10)
            ttk.Button(box, text="刷新全部", command=self.refresh_all, style="Accent.TButton").pack(fill="x")
            ttk.Label(box, text="把设备当前配置/状态读回来", style="Dim.TLabel").pack(anchor="w", pady=(0, 8))
            ttk.Separator(box).pack(fill="x", pady=6)
            ttk.Label(box, text="模拟操作（不用手点屏幕）").pack(anchor="w")
            ttk.Button(box, text="双击 → 开 / 关", command=lambda: self.send("sim double")).pack(fill="x", pady=2)
            ttk.Button(box, text="单击 → 切换场景（当前仅换配色）",
                       command=lambda: self.send("sim tap")).pack(fill="x", pady=2)
            ttk.Button(box, text="三击 / 长按 → 设置（开配网热点）",
                       command=lambda: self.send("sim long")).pack(fill="x", pady=2)
            ttk.Separator(box).pack(fill="x", pady=6)
            ttk.Checkbutton(box, text="日志显示心跳等噪声", variable=self.show_noise).pack(anchor="w")

        def _row(self, parent, key, var, widget_factory):
            meta = CFG_META[key]
            fr = ttk.Frame(parent)
            fr.pack(fill="x", pady=6)
            head = ttk.Frame(fr)
            head.pack(fill="x")
            lab = ttk.Label(head, text=self._cfg_label_text(meta))
            lab.pack(side="left")
            self._cfg_labels.append((lab, meta))
            cur = ttk.Label(head, text="当前：—", style="Dim.TLabel")
            cur.pack(side="right")
            self.cur_labels[key] = cur
            if meta.help:
                q = ttk.Label(head, text=" ⓘ", foreground="#2f81f7")
                q.pack(side="left")
                Tip(q, meta.help)
            row = ttk.Frame(fr)
            row.pack(fill="x", pady=2)
            w = widget_factory(row, var)
            w.pack(side="left", fill="x", expand=True)
            ttk.Button(row, text="应用", width=6, command=lambda k=key: self.apply(k)).pack(side="left", padx=6)

        def _tab_common(self, parent):
            f = ttk.Frame(parent, padding=14)
            box = ttk.LabelFrame(f, text="设备名称（HA 里显示的名字）", padding=10)
            box.pack(fill="x", pady=(0, 12))
            row = ttk.Frame(box)
            row.pack(fill="x")
            self.name_var = tk.StringVar()
            ttk.Entry(row, textvariable=self.name_var, width=32).pack(side="left")
            ttk.Button(row, text="应用名称",
                       command=lambda: self.send(f"name set {self.name_var.get().strip()}")).pack(side="left", padx=6)
            ttk.Button(row, text="读回", command=lambda: self.send("name")).pack(side="left")
            ttk.Label(box, text="默认 = dafeiyu-c5-sw-<MAC 后四位>；改完需在 HA 里对该设备重新 interview 才会刷新",
                      style="Dim.TLabel", wraplength=560, justify="left").pack(anchor="w", pady=(6, 0))

            for key in ("hold", "sleep", "persist", "panel_inv", "panel_bgr"):
                if CFG_META[key].kind == "enum":
                    var = tk.StringVar()

                    def mk_combo(row, v, k=key):
                        cb = ttk.Combobox(row, textvariable=v,
                                          values=[self.t(lab) for lab, _ in CFG_META[k].options],
                                          state="readonly")
                        self._enum_cbs.append((cb, k))
                        return cb

                    self.vars[key] = var
                    self._row(f, key, var, mk_combo)
                else:
                    var = tk.IntVar()

                    def mk_spin(row, v):
                        return ttk.Spinbox(row, from_=0, to=3600, textvariable=v, width=10)

                    self.vars[key] = var
                    self._row(f, key, var, mk_spin)
            ttk.Label(f, text="改完点右侧“应用”才下发；设备会回一行 cfg xxx = n (src=serial)。",
                      style="Dim.TLabel", wraplength=560).pack(anchor="w", pady=(12, 0))
            return f

        def _tab_layout(self, parent):
            f = ttk.Frame(parent, padding=14)
            for key in ("ring_r", "ring_w", "badge_a", "badge_r"):
                var = tk.IntVar()

                def mk(row, v):
                    return ttk.Spinbox(row, from_=0, to=359, textvariable=v, width=10)

                self.vars[key] = var
                self._row(f, key, var, mk)
            ttk.Label(f, text="环半径/线宽决定中间圆环；标记角度/半径决定未联网时的小点位置。改完立即生效并掉电保存。",
                      style="Dim.TLabel", wraplength=560, justify="left").pack(anchor="w", pady=(12, 0))
            return f

        def _tab_net(self, parent):
            f = ttk.Frame(parent, padding=14)
            pair = ttk.LabelFrame(f, text="配网（加入 HA / Zigbee 网关）", padding=10)
            pair.pack(fill="x", pady=(0, 12))
            self.pair_btn = ttk.Button(pair, text="开始配网", style="Accent.TButton", command=self.toggle_pair)
            self.pair_btn.pack(anchor="w")
            self.pair_lbl = ttk.Label(pair, text="状态：未知（点“刷新全部”读一次）", style="Dim.TLabel")
            self.pair_lbl.pack(anchor="w", pady=(8, 0))

            ttk.Label(pair, text="只在指定信道寻找网关（附近有多个主机时用）",
                      style="Dim.TLabel").pack(anchor="w", pady=(10, 2))
            row_ch = ttk.Frame(pair)
            row_ch.pack(fill="x")
            self.ch_var = tk.StringVar()
            ch_values = ["自动（全部 11~26）"] + [f"信道 {c}" for c in range(11, 27)]
            self.ch_cb = ttk.Combobox(row_ch, textvariable=self.ch_var, values=ch_values, width=18, state="readonly")
            self._ch_cb = self.ch_cb
            self._ch_values = ch_values
            self.ch_cb.set(ch_values[0])
            self.ch_cb.pack(side="left")
            ttk.Button(row_ch, text="应用信道", command=self.apply_channel).pack(side="left", padx=6)
            self.ch_lbl = ttk.Label(pair, text="当前：未知", style="Dim.TLabel")
            self.ch_lbl.pack(anchor="w")

            ttk.Label(pair, text="受信网络（只接受这个网络，误入其他网关会自动退网重试）",
                      style="Dim.TLabel").pack(anchor="w", pady=(10, 2))
            self.trust_lbl = ttk.Label(pair, text="受信网络：未知", style="Dim.TLabel")
            self.trust_lbl.pack(anchor="w")
            ttk.Button(pair, text="清除受信网络", command=self.clear_trust).pack(anchor="w", pady=4)

            row_scan = ttk.Frame(pair)
            row_scan.pack(fill="x", pady=(10, 0))
            ttk.Button(row_scan, text="扫描周围网关", command=self.do_scan).pack(side="left")
            self.scan_lbl = ttk.Label(row_scan, text="列出附近所有 Zigbee 网络", style="Dim.TLabel")
            self.scan_lbl.pack(side="left")
            cols = ("ch", "pan", "extpan", "rssi", "permit", "note")
            self.scan_tree = ttk.Treeview(pair, columns=cols, show="headings", height=5)
            for col, txt, w in (("ch", "信道", 50), ("pan", "PAN ID", 90), ("extpan", "Extended PAN ID", 190),
                                ("rssi", "信号", 60), ("permit", "允许加入", 80), ("note", "备注", 170)):
                self.scan_tree.heading(col, text=txt)
                self.scan_tree.column(col, width=w, anchor="center")
            self.scan_tree.pack(fill="x", pady=6)
            self.scan_tree.tag_configure("open", foreground="#3fb950")
            self.scan_tree.tag_configure("mine", background="#1f2d3d")

            ttk.Separator(f).pack(fill="x", pady=10)
            ttk.Label(f, text="让设备连接你的 Wi-Fi 热点（连上后可访问设备网页）").pack(anchor="w")
            row2 = ttk.Frame(f)
            row2.pack(fill="x", pady=6)
            self.ssid = tk.StringVar(value="")
            self.pwd = tk.StringVar(value="")
            ttk.Label(row2, text="SSID").pack(side="left")
            ttk.Entry(row2, textvariable=self.ssid, width=16).pack(side="left", padx=4)
            ttk.Label(row2, text="密码").pack(side="left")
            ttk.Entry(row2, textvariable=self.pwd, width=16, show="*").pack(side="left", padx=4)
            ttk.Button(row2, text="连接",
                       command=lambda: self.send(f"sta {self.ssid.get()} {self.pwd.get()} 25")).pack(side="left", padx=6)
            ttk.Label(f, text="注意：Wi-Fi 与 Zigbee 独占，连 Wi-Fi 期间设备会退出 Zigbee 网络。",
                      style="Dim.TLabel", wraplength=560).pack(anchor="w")

            ttk.Separator(f).pack(fill="x", pady=10)
            ttk.Label(f, text="配网页面（手机连设备热点后打开网页）").pack(anchor="w")
            row3 = ttk.Frame(f)
            row3.pack(fill="x", pady=6)
            ttk.Button(row3, text="打开配网热点（120 秒）",
                       command=lambda: self.send("portal 1 120")).pack(side="left")
            ttk.Button(row3, text="关闭并回 Zigbee", command=lambda: self.send("portal 0")).pack(side="left", padx=8)
            ttk.Label(f, text="手机搜索 Wi-Fi 'RDSwitch-Setup'，连上访问 http://192.168.4.1/",
                      style="Dim.TLabel", wraplength=560).pack(anchor="w")

            ttk.Separator(f).pack(fill="x", pady=10)
            ttk.Button(f, text="恢复出厂并重新入网", command=self.confirm_factory).pack(anchor="w", pady=4)
            ttk.Label(f, text="会清除配对信息；之后需在 HA 开允许配网，设备每 15 秒自动重试。",
                      style="Dim.TLabel", wraplength=560).pack(anchor="w")
            return f

        def _tab_adv(self, parent):
            f = ttk.Frame(parent, padding=14)
            ttk.Label(f, text="以下参数可读写并持久化，但固件里没有对应行为——改了不会有任何效果。",
                      style="Dim.TLabel", wraplength=560, justify="left").pack(anchor="w", pady=(0, 12))
            for key in ("dim", "afps", "output"):
                meta = CFG_META[key]
                fr = ttk.Frame(f)
                fr.pack(fill="x", pady=4)
                ttk.Label(fr, text=meta.label).pack(side="left")
                ttk.Label(fr, text="   —— 无效果", foreground=WARN).pack(side="left")
                q = ttk.Label(fr, text=" ⓘ", foreground="#2f81f7")
                q.pack(side="left")
                Tip(q, meta.help)
            return f

        def _tab_log(self, parent):
            f = ttk.Frame(parent, padding=10)
            self.log = tk.Text(f, height=18, font=("Consolas", 9), bg="#0b0d12", fg="#cfd6e0",
                               insertbackground="#cfd6e0", relief="flat")
            self.log.pack(fill="both", expand=True)
            self.log.tag_configure("cmd", foreground="#58a6ff")
            self.log.tag_configure("err", foreground="#f85149")
            self.log.tag_configure("ok", foreground="#3fb950")
            bar = ttk.Frame(f)
            bar.pack(fill="x", pady=(6, 0))
            self.cmd = tk.StringVar()
            e = ttk.Entry(bar, textvariable=self.cmd)
            e.pack(side="left", fill="x", expand=True)
            e.bind("<Return>", lambda _e: self.send(self.cmd.get()))
            ttk.Button(bar, text="发送命令", command=lambda: self.send(self.cmd.get())).pack(side="left", padx=6)
            return f

        # ---------- 逻辑 ----------
        def connect(self):
            if self.dev and self.dev.is_open:
                return
            try:
                self.dev = Device(self.port_var.get())
                self.dev.open()
            except Exception as e:
                messagebox.showerror("连接失败", str(e))
                return
            self.conn.config(text=(self.t("已连接") and self.trf("● 已连接 {port}", port=self.port_var.get())), foreground=OK)
            self.refresh_all()

        def _set_link_state(self, connected: bool):
            """连接状态用按钮配色区分：当前可做的操作高亮，另一个变哑色。"""
            try:
                if connected:
                    self.btn_connect.config(style="Muted.TButton", state="disabled")
                    self.btn_disconnect.config(style="Danger.TButton", state="normal")
                else:
                    self.btn_connect.config(style="Accent.TButton", state="normal")
                    self.btn_disconnect.config(style="Muted.TButton", state="disabled")
            except Exception:
                pass

        def _refresh_ports(self):
            """每 2 秒重新枚举串口，热插拔也能看到。"""
            try:
                ports = [p.device for p in list_ports.comports()]
                cur = self.port_var.get()
                if list(self.port_cb.cget("values")) != ports:
                    self.port_cb.configure(values=ports)
                if cur not in ports and ports and not (self.dev and self.dev.is_open):
                    self.port_var.set(ports[0])
            except Exception:
                pass
            self.after(2000, self._refresh_ports)

        def disconnect(self):
            if self.dev:
                self.dev.close()
                self.dev = None
            self.conn.config(text=self.t("● 未连接"), foreground=BAD)
            self._set_link_state(False)

        def send(self, cmd: str):
            if not cmd or not self.dev or not self.dev.is_open:
                return
            self._log(f">>> {cmd}", "cmd")
            try:
                self.dev.send(cmd)
            except Exception as e:
                self._log(f"[发送失败] {e}", "err")

        def refresh_all(self):
            for c in ("cfg list", "state", "pair status", "pair trust", "name"):
                self.send(c)

        def apply(self, key):
            var = self.vars.get(key)
            if var is None:
                return
            meta = CFG_META[key]
            if meta.kind == "enum":
                labels = [lab for lab, _ in meta.options]
                try:
                    value = meta.options[labels.index(var.get())][1]
                except ValueError:
                    return
            else:
                try:
                    value = int(var.get())
                except Exception:
                    messagebox.showwarning(self.t("数值无效"), self.trf("{label} 需要填整数", label=self.t(meta.label)))
                    return
            self.send(f"cfg set {key} {value}")

        def toggle_pair(self):
            self.send("pair stop" if self.pairing else "pair start")
            self.send("pair status")

        def apply_channel(self):
            txt = self.ch_var.get()
            ch = 0
            if not txt.startswith("自动"):
                try:
                    ch = int(txt.split()[-1])
                except Exception:
                    ch = 0
            self.send(f"pair ch {ch}")

        def clear_trust(self):
            if messagebox.askyesno(self.t("确认"), self.t("清除受信网络？下次入网会重新学习（可能误入其他网关）。")):
                self.send("pair untrust")
                self.send("pair trust")

        def do_scan(self):
            for row in self.scan_tree.get_children():
                self.scan_tree.delete(row)
            self._scan_was_pairing = self.pairing
            self.scan_lbl.config(text=self.t("扫描中（约 4 秒，会临时暂停配网）…"))
            self.send("scan")

        def confirm_factory(self):
            if messagebox.askyesno(self.t("确认"), self.t("确定恢复出厂并重新入网？\n已保存的配对信息会丢失。")):
                self.send("factory")

        def _log(self, line, tag=None):
            self.log.insert("end", line + "\n", tag or ())
            self.log.see("end")

        def _drain(self):
            if self.dev:
                while True:
                    try:
                        line = self.dev.lines.get_nowait()
                    except queue.Empty:
                        break
                    if not self.show_noise.get() and NOISE_RE.search(line):
                        continue
                    self._handle_line(line)
            self.after(150, self._drain)

        def _handle_line(self, line):
            self._log(line)
            s = line.strip()
            m = NAME_RE.match(s)
            if m:
                self.name_var.set(m.group(1))
                self.lbl_name.config(text=self.trf("名称：{name}", name=m.group(1)))
                return
            if s == "scan done":
                if self._scan_was_pairing:
                    self.send("pair start")
                    self._scan_was_pairing = False
                    self.scan_lbl.config(text=self.t("扫描完成，已自动恢复配网窗口"))
                else:
                    self.scan_lbl.config(text=self.t("扫描完成（绿色=开着配网，蓝底=受信网络）"))
                return
            m = SCAN_RE.search(line)
            if m:
                self._add_scan(*m.groups())
                return
            m = TRUST_RE.search(line)
            if m:
                self._update_trust(m.group(1))
                return
            m = WRONG_RE.search(line)
            if m:
                self.pair_lbl.config(text=self.trf("⚠ 误入其他网关（{got}，受信 {want}）→ 已退网重试", got=m.group(1), want=m.group(2)),
                                     foreground=BAD)
                return
            m = PAIR_RE.search(line)
            if m:
                joined, pairing, tries, maxt, short, pan, ch, extpan = m.groups()
                self._update_pair(joined == "1", pairing == "1", int(tries), int(maxt), short, pan, ch)
                if extpan:
                    self._update_trust(extpan)
                return
            m = CFG_RE.match(line)
            if m:
                name, val, lo, hi = m.groups()
                self.cfg[name] = CfgItem(name, int(val), int(lo), int(hi))
                self._sync(name)
                return
            m = CHG_RE.search(line)
            if m:
                name, val, src = m.group(1), int(m.group(2)), m.group(3)
                old = self.cfg.get(name) or CfgItem(name, val, 0, 0)
                self.cfg[name] = CfgItem(name, val, old.lo, old.hi)
                self._sync(name)
                label = CFG_META.get(name).label if name in CFG_META else name
                self._log(f"    ✓ 已生效：{label} = {val}（来自 {src}）", "ok")
                return
            m = STATE_RE.search(line)
            if m:
                radio, wifi, zb, joined, on, pending, heap = m.groups()
                self.lbl_on.config(text=self.t("开") if on == "1" else self.t("关"), foreground=OK if on == "1" else DIM)
                self.lbl_zb.config(text=(self.t("Zigbee：已入网") if joined == "1" else self.t("Zigbee：未入网"))
                                        + (self.t("（协议栈运行）") if zb == "1" else self.t("（已停止）")))
                self.lbl_net.config(text=self.t("网络：Wi-Fi 模式（Zigbee 暂停）") if (radio == "1" or wifi == "1")
                                    else self.t("网络：Zigbee 模式"))
                self.lbl_mem.config(text=self.trf("内存：{kb} KB 可用", kb=int(heap) // 1024)
                                         + (self.t("（有待确认操作）") if pending == "1" else ""))
                return

        def _add_scan(self, ch, pan, extpan, rssi, permit, ed, router, lqi):
            trusted = self.trusted or ""
            notes, tag = [], ()
            if permit == "1":
                notes.append(self.t("★ 正在配网"))
                tag = ("open",)
            if trusted and extpan.lower() == trusted.lower():
                notes.append(self.t("★ 受信网络"))
                tag = ("mine",)
            if ed == "0":
                notes.append(self.t("(不收终端)"))
            self.scan_tree.insert("", "end", values=(
                ch, f"0x{pan}", extpan, rssi, self.t("是") if permit == "1" else self.t("否"), " ".join(notes)), tags=tag)

        def _update_trust(self, extpan):
            self.trusted = extpan
            if extpan.strip("0"):
                self.trust_lbl.config(text=self.trf("受信网络：{extpan}（已锁定）", extpan=extpan), foreground=OK)
            else:
                self.trust_lbl.config(text=self.t("受信网络：未设定（下次入网自动学习）"), foreground=DIM)

        def _update_pair(self, joined, pairing, tries, maxt, short, pan, ch):
            self.pairing = pairing
            self.pair_btn.config(text=self.t("停止配网") if pairing else self.t("开始配网"))
            if joined:
                self.pair_lbl.config(text=self.trf("状态：已入网 ✅  短地址 0x{short}  信道 {ch}  PAN 0x{pan}", short=short, ch=ch, pan=pan), foreground=OK)
                self.ch_lbl.config(text=self.trf("当前：已入网在信道 {ch}", ch=ch))
            elif pairing:
                left = max(0, maxt - tries)
                self.pair_lbl.config(text=self.trf("状态：配网中… 已重试 {tries}/{maxt}（剩余约 {mins} 分钟）", tries=tries, maxt=maxt, mins=left * 15 // 60),
                                     foreground=WARN)
            else:
                self.pair_lbl.config(text=self.t("状态：未入网，且配网窗口已关闭（点“开始配网”重开）"), foreground=DIM)

        def _sync(self, name):
            item = self.cfg.get(name)
            if not item or name not in self.vars:
                return
            meta = CFG_META.get(name)
            var = self.vars[name]
            if meta and meta.kind == "enum":
                for lab, val in meta.options:
                    if val == item.value:
                        var.set(lab)
                        break
            else:
                var.set(item.value)
            lbl = self.cur_labels.get(name)
            if lbl:
                unit = f" {meta.unit}" if meta and meta.unit else ""
                lbl.config(text=self.trf("当前：{value}{unit}", value=item.value, unit=unit))

        def _poll(self):
            if self.dev and self.dev.is_open:
                self.send("state")
                self.send("pair status")
            self.after(3000, self._poll)

    app = App()
    if default_port:
        app.after(300, app.connect)
    app.mainloop()
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", action="store_true")
    ap.add_argument("--port", default=None)
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--get", action="append", default=[])
    ap.add_argument("--set", action="append", default=[])
    ap.add_argument("--cmd", action="append", default=[])
    ap.add_argument("--state", action="store_true")
    ap.add_argument("--version", action="store_true")
    ap.add_argument("--selftest-anim", dest="selftest_anim", default=None,
                    help="自检：用指定空闲图跑一次打包（不烧录），验证冻结环境可用")
    a = ap.parse_args()

    if a.version:
        print(f"rds-host v{VERSION}")
        return 0

    if not a.cli and a.selftest_anim:
        from anim_tab import _run_task

        cmd = ["--idle", a.selftest_anim, "--build-only", "-o", "build/selftest.bin"]
        rc = 0
        for line in _run_task(cmd):
            print(line, end="")
        from anim_tab import _LAST_RC

        rc = _LAST_RC["v"]
        print(f"[selftest] exit={rc}")
        return rc

    if not a.cli:
        return gui(a.port)

    ports = list_ports.comports()
    port = a.port or (ports[0].device if ports else None)
    if not port:
        print("没有可用串口")
        return 1
    cmds = []
    if a.list:
        cmds.append("cfg list")
    for kv in a.set:
        k, _, v = kv.partition("=")
        cmds.append(f"cfg set {k} {v}")
    for k in a.get:
        cmds.append(f"cfg get {k}")
    cmds.extend(a.cmd)
    if a.state:
        cmds.append("state")
    if not cmds:
        cmds = ["cfg list", "state", "name", "pair status"]
    return cli(port, cmds)


if __name__ == "__main__":
    raise SystemExit(main())