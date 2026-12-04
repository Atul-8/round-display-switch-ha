"""i18n.py — 上位机中英双语词条（覆盖 GUI 全部文案）

tr(lang, text)   静态文案
trf(lang, tmpl, **kw) 带占位符的模板（先翻译再 format）
未收录文案原样返回；EN 模式下若仍残留中文，verify_i18n.py 会报错。
"""
from __future__ import annotations

EN: dict[str, str] = {
    # ---------- 窗口 / 顶部 ----------
    "圆屏开关 · 调试面板": "Round Display Switch · Debug Panel",
    "串口": "Port", "语言": "Language", "中文": "中文",
    "连接": "Connect", "断开": "Disconnect",
    "● 未连接": "● Disconnected", "● 已连接 {port}": "● Connected {port}",
    "串口未打开": "Serial port not open", "打开 {port} 失败: {e}": "Open {port} failed: {e}",
    "连接失败": "Connection failed", "没有可用串口": "No serial port available",
    "串口连接 + 行读取线程。": "Serial connection + line reader thread.",
    # ---------- 左栏状态 ----------
    "设备状态": "Device status", "开关状态": "Switch state", "开": "ON", "关": "OFF",
    "名称：—": "Name: —", "名称：{name}": "Name: {name}",
    "Zigbee：—": "Zigbee: —",
    "Zigbee：已入网": "Zigbee: joined", "Zigbee：未入网": "Zigbee: not joined",
    "（协议栈运行）": " (stack running)", "（已停止）": " (stopped)",
    "网络：—": "Network: —", "网络：Zigbee 模式": "Network: Zigbee mode",
    "网络：Wi-Fi 模式（Zigbee 暂停）": "Network: Wi-Fi mode (Zigbee paused)",
    "内存：—": "Memory: —", "内存：{kb} KB 可用": "Memory: {kb} KB free",
    "（有待确认操作）": " (pending)",
    # ---------- 操作 ----------
    "操作": "Actions", "刷新全部": "Refresh all",
    "把设备当前配置/状态读回来": "Read current config/state from device",
    "模拟操作（不用手点屏幕）": "Simulate (no touch needed)",
    "双击 → 开 / 关": "Double tap → on / off",
    "单击 → 切换场景（当前仅换配色）": "Single tap → next scene (colour only)",
    "三击 / 长按 → 设置（开配网热点）": "Triple tap / long press → settings (setup AP)",
    "日志显示心跳等噪声": "Show heartbeat noise",
    "发送命令": "Send", "[发送失败] {e}": "[send failed] {e}",
    # ---------- 分页 ----------
    "常用设置": "Common", "显示细节": "Display", "联网与配网": "Network",
    "图案 / 动画": "Images / Animation", "图案 / 动画（不可用）": "Images / Animation (unavailable)",
    "运行日志": "Log",
    # ---------- 设备名称 ----------
    "设备名称（HA 里显示的名字）": "Device name (shown in HA)",
    "应用名称": "Apply name", "读回": "Read back",
    "默认 = dafeiyu-c5-sw-<MAC 后四位>；改完需在 HA 里对该设备重新 interview 才会刷新":
        "Default = dafeiyu-c5-sw-<last 4 of MAC>; re-interview the device in HA to refresh",
    # ---------- 常用设置 ----------
    "触发动画保持时间": "Trigger hold time", "自动息屏": "Auto screen off",
    "断电后恢复方式": "State after power loss", "状态环半径": "Ring radius",
    "状态环线宽": "Ring width", "未同步标记角度": "Offline badge angle",
    "未同步标记半径": "Offline badge radius", "面板反显": "Panel invert",
    "面板颜色顺序": "Panel colour order",
    "降亮时间（未实现）": "Dim delay (not implemented)",
    "动画目标帧率（未实现）": "Target animation fps (not implemented)",
    "输出模式（未实现）": "Output mode (not implemented)",
    "以下参数可读写并持久化，但固件里没有对应行为——改了不会有任何效果。":
        "Readable/writable but has no effect in the current firmware.",
    "—— 无效果": "— no effect",
    "恢复断电前的状态": "Restore last state", "固定为开": "Always ON",
    "固定为关": "Always OFF", "不记忆（默认关）": "No memory (default OFF)",
    "仅逻辑（面板）": "Logic only (panel)", "仅继电器": "Relay only",
    "逻辑+继电器": "Logic + relay",
    "秒": "s", "像素": "px", "度": "deg",
    "双击后动画播完，画面再停留多久回到待机": "How long to keep the trigger frame before idle",
    "多久没操作就熄屏；0 = 不熄屏（触摸屏幕可唤醒）": "Idle seconds before screen off; 0 = never",
    "设备重新上电时，开关状态如何处理": "Switch state handling after power loss",
    "屏幕中间那圈圆环的大小（20~119，屏半径 120）": "Ring size (20-119, panel radius 120)",
    "圆环粗细（1~12）": "Ring thickness (1-12)",
    "设备没入网时显示的小点位置：0=正上方，顺时针": "Offline dot angle: 0 = top, clockwise",
    "小点离屏幕中心的距离（20~119）": "Offline dot radius (20-119)",
    "IPS 圆屏常见需要反显；颜色整体反转时切换它": "Invert colours (common for IPS round panels)",
    "1=BGR，0=RGB；整体偏红/偏蓝时切换它": "1=BGR, 0=RGB; switch when colours look shifted",
    "预留；GPIO11 不支持 PWM，改了无效": "Reserved; GPIO11 has no PWM",
    "预留；帧率来自素材本身": "Reserved; fps comes from the asset",
    "环半径/线宽决定中间圆环；标记角度/半径决定未联网时的小点位置。改完立即生效并掉电保存。":
        "Ring radius/thickness control the ring; badge angle/radius control the offline dot.",
    "改完点右侧“应用”才下发；设备会回一行 cfg xxx = n (src=serial)。":
        "Click Apply to send; the device replies cfg xxx = n (src=serial).",
    "当前：—": "Current: —", "当前：{value}{unit}": "Current: {value}{unit}",
    "应用": "Apply", "数值无效": "Invalid value", "{label} 需要填整数": "{label} must be an integer",
    "✓ 已生效：{label} = {val}（来自 {src}）": "✓ applied: {label} = {val} (from {src})",
    # ---------- 配网 ----------
    "配网（加入 HA / Zigbee 网关）": "Pairing (join HA / Zigbee gateway)",
    "开始配网": "Start pairing", "停止配网": "Stop pairing",
    "自动配网（推荐）": "Auto pairing (recommended)", "停止自动配网": "Stop auto pairing",
    "状态：未知（点“刷新全部”读一次）": "Unknown (click Refresh all)",
    "状态：配网中… 已重试 {tries}/{maxt}（剩余约 {mins} 分钟）":
        "Pairing… retried {tries}/{maxt} (~{mins} min left)",
    "状态：已入网 ✅  短地址 0x{short}  信道 {ch}  PAN 0x{pan}":
        "Joined ✅  short 0x{short}  channel {ch}  PAN 0x{pan}",
    "状态：未入网，且配网窗口已关闭（点“开始配网”重开）":
        "Not joined; pairing window closed (click Start pairing)",
    "只在指定信道寻找网关（附近有多个主机时用）": "Scan a single channel (multiple hosts nearby)",
    "自动（全部 11~26）": "Auto (11-26)", "信道 {ch}": "Channel {ch}",
    "应用信道": "Apply channel",
    "当前：未知": "Current: unknown", "当前：已入网在信道 {ch}": "Current: joined on channel {ch}",
    "受信网络（只接受这个网络，误入其他网关会自动退网重试）":
        "Trusted network (only this one; auto-leave on mismatch)",
    "受信网络：未知": "Trusted: unknown",
    "受信网络：{extpan}（已锁定）": "Trusted: {extpan} (locked)",
    "受信网络：未设定（下次入网自动学习）": "Trusted: not set (learned on next join)",
    "清除受信网络": "Clear trusted network",
    "清除受信网络？下次入网会重新学习（可能误入其他网关）。":
        "Clear trusted network? Next join will re-learn it.",
    "扫描周围网关": "Scan nearby gateways",
    "列出附近所有 Zigbee 网络": "List nearby Zigbee networks",
    "扫描中（约 4 秒，会临时暂停配网）…": "Scanning (~4 s, pairing paused)…",
    "扫描完成（绿色=开着配网，蓝底=受信网络）": "Done (green = permit join, blue = trusted)",
    "扫描完成，已自动恢复配网窗口": "Done; pairing window resumed",
    "★ 正在配网": "★ permit join", "★ 受信网络": "★ trusted", "(不收终端)": "(no end devices)",
    "是": "Yes", "否": "No",
    "⚠ 误入其他网关（{got}，受信 {want}）→ 已退网重试":
        "⚠ Wrong network ({got}, trusted {want}) → left and retrying",
    "信道": "Ch", "允许加入": "Permit", "备注": "Note", "信号": "RSSI",
    "让设备连接你的 Wi-Fi 热点（连上后可访问设备网页）": "Let the device join your Wi-Fi AP",
    "密码": "Password",
    "注意：Wi-Fi 与 Zigbee 独占，连 Wi-Fi 期间设备会退出 Zigbee 网络。":
        "Note: Wi-Fi and Zigbee are exclusive; Zigbee pauses while Wi-Fi is on.",
    "配网页面（手机连设备热点后打开网页）": "Setup page (connect phone to device AP)",
    "打开配网热点（120 秒）": "Open setup AP (120 s)", "关闭并回 Zigbee": "Close and back to Zigbee",
    "手机搜索 Wi-Fi 'RDSwitch-Setup'，连上访问 http://192.168.4.1/":
        "Join Wi-Fi 'RDSwitch-Setup' and open http://192.168.4.1/",
    "恢复出厂并重新入网": "Factory reset and re-pair",
    "会清除配对信息；之后需在 HA 开允许配网，设备每 15 秒自动重试。":
        "Clears pairing data; open permit join in HA afterwards (retries every 15 s).",
    "确定恢复出厂并重新入网？\n已保存的配对信息会丢失。":
        "Factory reset and re-pair?\nSaved pairing data will be lost.",
    "确认": "Confirm",
    # ---------- 图案 / 动画 ----------
    "用自己的图片替换屏幕动画。按圆屏 240×240 极限压缩：预览里圆外的部分装配后看不到。":
        "Replace the on-screen animation with your own images (packed for the 240x240 panel).",
    "空闲图案（待机循环）": "Idle image (loop)",
    "按下图案（触发时显示）": "Pressed image (on trigger)",
    "建议铺满：缩放 1.00 时内容占满 240，圆外区域会被装配遮挡。":
        "Fill: scale 1.00 fills 240; the outer area is hidden after assembly.",
    "建议留边：缩放 0.70 时四角落入圆内，文字不会被切。":
        "Margin: scale 0.70 keeps corners inside the circle.",
    "未选择素材": "No image selected", "选择文件…": "Choose file…",
    "选择图片或动图": "Choose image or animation", "图片": "Images", "全部": "All",
    "{size} · {total} 帧": "{size} · {total} frames",
    "{size} · {total} 帧 · 原速 {fps:.1f}fps": "{size} · {total} frames · {fps:.1f} fps",
    "（预览前 {n} 帧）": " (first {n} frames)",
    "缩放": "Scale", "帧率": "FPS", "fps（0 = 跟随原速）": "fps (0 = source speed)",
    "压缩参数": "Compression", "颜色数": "Colours", "适配模式": "Fit mode",
    "等比留边（不裁剪）": "Keep aspect (no crop)", "圆形裁剪（切四角）": "Circle crop (cut corners)",
    "抖动（渐变更平滑，体积更大）": "Dither (smoother, larger)",
    "生成并烧录到设备": "Build and flash", "仅生成（看体积）": "Build only (check size)",
    "输出：": "Output: ", "处理中…": "Working…",
    "处理中…（已临时释放串口）": "Working… (port released)",
    "完成 ✓": "Done ✓", "完成 ✓ 已写入设备": "Done ✓ written to device",
    "完成 ✓ 仅生成": "Done ✓ built only",
    "失败": "Failed", "失败（退出码 {rc}）": "Failed (exit code {rc})",
    "素材超限：请降低帧率 / 颜色数 / 缩放后重试":
        "Package too large: lower fps / colours / scale and retry",
    "素材过大": "Package too large",
    "素材超限：正在自动加抽帧重试": "Too large: retrying with frame thinning",
    "超容量自动抽帧重试": "Auto frame-thinning on overflow",
    "抽帧": "Frame step",
    "每 N 帧取 1（减体积靠这个，不是帧率）": "keep 1 of N frames (this reduces size, not fps)", "缺少素材": "Missing image",
    "请先选择「空闲图案」": "Choose the idle image first",
    "，占分区 {used:.2f}/{cap:.2f} MB（{pct:.0%}）": ", partition {used:.2f}/{cap:.2f} MB ({pct:.0%})",
    "圆形": "Circle", "产物": "artifact",
    # ---------- 其他 ----------
    "回退到占位图形": "fall back to placeholder",
}


def tr(lang: str, text: str) -> str:
    if lang == "en":
        return EN.get(text, text)
    return text


def trf(lang: str, template: str, **kw) -> str:
    """翻译模板再格式化；缺少键时退回原文，避免崩。"""
    tpl = tr(lang, template) if lang == "en" else template
    try:
        return tpl.format(**kw)
    except Exception:
        return tpl