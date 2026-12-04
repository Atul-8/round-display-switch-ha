"""verify_i18n.py — 校验上位机：高级页隐藏 + 英文模式无中文残留

App 类定义在 gui() 内部，故拦截 Tk.mainloop 在构建完成后检查。
检查项：
  1. 分页里没有「高级」
  2. 切到 en 后，所有控件 text 里不含中文字符（允许名单除外）
  3. 切回 zh 后恢复中文
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))

import tkinter as tk  # noqa: E402

import host_panel as hp  # noqa: E402

CJK = re.compile(r"[\u4e00-\u9fff]")
# 允许保留中文的对象：设备名、串口描述、日志文本、用户输入
ALLOW = ("中文",)


def collect(w, out):
    try:
        t = w.cget("text")
        if isinstance(t, str) and t.strip():
            out.append((str(w), t))
    except Exception:
        pass
    for ch in w.winfo_children():
        collect(ch, out)


RESULT = {"ok": False, "msg": ""}


def main() -> int:
    real = tk.Tk.mainloop

    def patched(self, *a, **k):
        try:
            self.update()
            titles = [self._nb.tab(i, "text") for i in range(self._nb.index("end"))]
            print("分页:", titles)
            assert not any("高级" in t for t in titles), "高级页仍存在"

            self.set_lang("en")
            self.update()
            items = []
            collect(self, items)
            # 追加检查：下拉选项与表格表头
            def walk(w):
                yield w
                for ch in w.winfo_children():
                    yield from walk(ch)

            for w in walk(self):
                try:
                    vals = w.cget("values")
                    if isinstance(vals, (list, tuple)):
                        for v in vals:
                            if isinstance(v, str) and CJK.search(v):
                                items.append((str(w) + ":values", v))
                except Exception:
                    pass
                if w.winfo_class() == "Treeview":
                    for col in w.cget("columns"):
                        t = w.heading(col, "text")
                        if isinstance(t, str) and CJK.search(t):
                            items.append((str(w) + ":heading", t))
            bad = [(w, t) for w, t in items if CJK.search(t) and t not in ALLOW]
            if not bad:
                # 模拟设备上报，检查运行时更新的文字
                for line in (
                    "radio=0 wifi=0 zb_started=1 joined=1 on=1 pending=0 heap=74000 fps_anim=1",
                    "pair joined=1 pairing=0 tries=0/60 short=0x241e pan=0x2809 ch=25 "
                    "extpan=26ec32ebf1202445",
                    "pair joined=0 pairing=1 tries=3/60 short=0x0000 pan=0x0000 ch=0 "
                    "extpan=0000000000000000",
                    "trusted extpan=26ec32ebf1202445",
                    "name=dafeiyu-c5-sw-fea5",
                    "scan ch=20 pan=0xfe13 extpan=d0cf13fffee22268 rssi=-50 permit=1 ed=1 router=1 lqi=89",
                ):
                    try:
                        self._handle_line(line)
                    except Exception:
                        pass
                self.update()
                rt = []
                collect(self, rt)
                # 扫描表行内容也要检查
                if hasattr(self, "scan_tree"):
                    for item in self.scan_tree.get_children():
                        for v in self.scan_tree.item(item, "values"):
                            if isinstance(v, str) and CJK.search(v):
                                rt.append((str(self.scan_tree) + ":row", v))
                bad = [(w, t) for w, t in rt if CJK.search(t) and t not in ALLOW]
                if bad:
                    print(f"运行时残留中文 {len(bad)} 处：")
                    for w, t in bad[:15]:
                        print(f"   {w.split('.')[-1]:12s} {t}")
            if bad:
                print(f"英文模式残留中文 {len(bad)} 处：")
                for w, t in bad[:25]:
                    print(f"   {w.split('.')[-1]:12s} {t}")
                RESULT["msg"] = f"FAIL: {len(bad)} 处中文残留"
            else:
                self.set_lang("zh")
                self.update()
                back = []
                collect(self, back)
                assert any("连接" == t for _, t in back), "切回中文失败"
                RESULT["ok"] = True
                RESULT["msg"] = "PASS: 高级页已隐藏；英文模式无中文；切回中文正常"
        except AssertionError as e:
            RESULT["msg"] = f"FAIL: {e}"
        except Exception as e:  # noqa: BLE001
            RESULT["msg"] = f"ERROR: {e}"
        finally:
            self.destroy()

    tk.Tk.mainloop = patched
    hp.gui(None)
    tk.Tk.mainloop = real
    print(RESULT["msg"])
    return 0 if RESULT["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())