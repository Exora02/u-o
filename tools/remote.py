#!/usr/bin/env python3
"""Drive the device over USB serial: taps, swipes, buttons, screenshots.

  python tools/remote.py COM6 shot out.png [scale]
  python tools/remote.py COM6 tap 240 300
  python tools/remote.py COM6 swipe 240 470 240 150 250
  python tools/remote.py COM6 btn 2            (1 BOOT, 2 PWR, 3 KEY)
  python tools/remote.py COM6 combo 1 3 3200
  python tools/remote.py COM6 mem | home | wake
  python tools/remote.py COM6 log [seconds]    (print the device log)
"""
import base64
import struct
import sys
import time
import zlib

import serial


def open_port(port):
    s = serial.Serial()
    s.port = port
    s.baudrate = 115200
    s.timeout = 0.2
    s.dtr = False  # do not reset the chip
    s.rts = False
    s.open()
    return s


def send(s, cmd):
    s.reset_input_buffer()
    s.write((cmd + "\n").encode())
    s.flush()


def wait_ok(s, timeout=10):
    end = time.time() + timeout
    buf = b""
    while time.time() < end:
        buf += s.read(4096)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            line = line.strip().decode(errors="replace")
            if line.startswith("@OK"):
                return True
            if line.startswith("@M") or line.startswith("@?"):
                print(line)
                if line.startswith("@?"):
                    return False
    return False


def write_png(path, w, h, rgb):
    raw = b"".join(b"\x00" + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))

    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b"")
    open(path, "wb").write(png)


def shot(s, path, scale=1):
    send(s, f"shot {scale}")
    end = time.time() + 30
    buf = b""
    w = h = 0
    img = None
    rows = bad = 0
    while time.time() < end:
        buf += s.read(65536)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            line = line.strip()
            if line.startswith(b"@S"):
                _, w, h = line.split()
                w, h = int(w), int(h)
                img = bytearray(w * h * 3)
            elif line.startswith(b"@R") and img is not None:
                try:
                    _, y, x, data = line.split(b" ", 3)
                    y, x = int(y), int(x)
                    px = base64.b64decode(data)
                except Exception:
                    bad += 1
                    continue
                for i in range(len(px) // 2):
                    c = px[2 * i] | px[2 * i + 1] << 8
                    o = (y * w + x + i) * 3
                    if o + 2 >= len(img):
                        break
                    img[o] = ((c >> 11) & 31) * 255 // 31
                    img[o + 1] = ((c >> 5) & 63) * 255 // 63
                    img[o + 2] = (c & 31) * 255 // 31
                rows += 1
            elif line.startswith(b"@E"):
                if img is None:
                    print("no image")
                    return False
                write_png(path, w, h, img)
                print(f"saved {path} ({w}x{h}, {rows} rows, {bad} bad)")
                return True
    print("timeout")
    return False


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 1
    port, cmd, args = sys.argv[1], sys.argv[2], sys.argv[3:]
    s = open_port(port)
    try:
        if cmd == "shot":
            path = args[0] if args else "shot.png"
            scale = int(args[1]) if len(args) > 1 else 1
            return 0 if shot(s, path, scale) else 1
        if cmd == "log":
            end = time.time() + (float(args[0]) if args else 5)
            while time.time() < end:
                d = s.read(4096)
                if d:
                    sys.stdout.write(d.decode(errors="replace"))
                    sys.stdout.flush()
            return 0
        send(s, " ".join([cmd] + args))
        ok = wait_ok(s, 15)
        if not ok:
            print("no ack")
        return 0 if ok else 1
    finally:
        s.close()


if __name__ == "__main__":
    sys.exit(main())
