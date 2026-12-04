"""ws_cfg_test.py — 用标准库手写 WebSocket 客户端，测试 C5 的 /ws 配置通道。

用法：python tools/ws_cfg_test.py <device-ip>
"""
import base64
import os
import socket
import struct
import sys


def ws_connect(host, port=80, path="/ws"):
    s = socket.create_connection((host, port), timeout=5)
    key = base64.b64encode(os.urandom(16)).decode()
    req = (
        f"GET {path} HTTP/1.1\r\n"
        f"Host: {host}:{port}\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        f"Sec-WebSocket-Key: {key}\r\n"
        "Sec-WebSocket-Version: 13\r\n\r\n"
    )
    s.sendall(req.encode())
    buf = b""
    while b"\r\n\r\n" not in buf:
        chunk = s.recv(1024)
        if not chunk:
            raise RuntimeError("handshake closed")
        buf += chunk
    head, rest = buf.split(b"\r\n\r\n", 1)
    if b"101" not in head.split(b"\r\n")[0]:
        raise RuntimeError("handshake failed: " + head.decode(errors="replace"))
    return s, rest


def ws_send(s, text):
    payload = text.encode()
    mask = os.urandom(4)
    hdr = bytearray([0x81])
    n = len(payload)
    if n < 126:
        hdr.append(0x80 | n)
    elif n < 65536:
        hdr.append(0x80 | 126)
        hdr += struct.pack(">H", n)
    else:
        hdr.append(0x80 | 127)
        hdr += struct.pack(">Q", n)
    hdr += mask
    s.sendall(bytes(hdr) + bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))


_PRE = b""


def _recv_exact(s, n):
    global _PRE
    if _PRE:
        take = _PRE[:n]
        _PRE = _PRE[n:]
        if len(take) == n:
            return take
        rest = _recv_exact(s, n - len(take))
        return take + rest
    buf = b""
    while len(buf) < n:
        chunk = s.recv(n - len(buf))
        if not chunk:
            raise RuntimeError("closed")
        buf += chunk
    return buf


def ws_recv(s, timeout=3):
    s.settimeout(timeout)
    h = _recv_exact(s, 2)
    opcode = h[0] & 0x0F
    masked = h[1] & 0x80
    n = h[1] & 0x7F
    if n == 126:
        n = struct.unpack(">H", _recv_exact(s, 2))[0]
    elif n == 127:
        n = struct.unpack(">Q", _recv_exact(s, 8))[0]
    mask = _recv_exact(s, 4) if masked else None
    data = _recv_exact(s, n)
    if mask:
        data = bytes(b ^ mask[i % 4] for i, b in enumerate(data))
    return opcode, data.decode(errors="replace")


def main():
    host = sys.argv[1] if len(sys.argv) > 1 else sys.exit("usage: ws_cfg_test.py <device-ip>")
    global _PRE
    s, rest = ws_connect(host)
    _PRE = rest
    print("handshake ok (101)")
    for cmd, label in (("list", "snapshot"), ("set hold 9", "set"), ("get hold", "get"), ("set ring_r 110", "set2")):
        ws_send(s, cmd)
        try:
            _, txt = ws_recv(s)
        except socket.timeout:
            txt = "(timeout)"
        print(f"{label:9}: {txt}")
    s.close()


if __name__ == "__main__":
    main()