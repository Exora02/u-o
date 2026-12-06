#!/usr/bin/env python3
"""Claude Code status line -> aiio bridge.

Claude Code gives the status line command its session JSON, which includes
`rate_limits` (5-hour and weekly usage) for claude.ai subscribers. This sends
them to the bridge on 127.0.0.1 (the device gauges) and prints a status line.
If you had your own status line before `claude_bridge.py install`, it is run
instead of the default one (saved in ~/.claude/aiio_statusline_prev.json).
"""
import json
import os
import socket
import subprocess
import sys

PORT = int(os.environ.get("AIIO_BRIDGE_PORT", "47777"))
CLAUDE_DIR = os.environ.get("CLAUDE_CONFIG_DIR") or os.path.join(os.path.expanduser("~"), ".claude")


def post(body, timeout=0.3):
    data = json.dumps(body).encode()
    req = (f"POST /status HTTP/1.0\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n"
           f"Content-Length: {len(data)}\r\n\r\n").encode() + data
    with socket.create_connection(("127.0.0.1", PORT), timeout=timeout) as s:
        s.sendall(req)
        s.recv(256)


def main():
    raw = sys.stdin.buffer.read()
    try:
        d = json.loads(raw or b"{}")
    except Exception:
        d = {}
    rl = d.get("rate_limits")
    body = {"sid": d.get("session_id", ""), "rl": rl or {}}
    model = d.get("model") or {}
    if model.get("id"):
        body["model"] = model["id"]
    effort = d.get("effort")
    if isinstance(effort, dict) and effort.get("level"):
        body["effort"] = effort["level"]
    if isinstance(d.get("fast_mode"), bool):
        body["fast"] = d["fast_mode"]
    try:
        post(body)
    except Exception:
        pass

    prev = os.path.join(CLAUDE_DIR, "aiio_statusline_prev.json")
    if os.path.exists(prev):
        try:
            cmd = json.load(open(prev, encoding="utf-8")).get("command")
            if cmd:
                r = subprocess.run(cmd, shell=True, input=raw, capture_output=True, timeout=5)
                sys.stdout.buffer.write(r.stdout)
                return
        except Exception:
            pass

    model = (d.get("model") or {}).get("display_name") or ""
    parts = [p for p in [model] if p]
    if rl:
        for key, label in (("five_hour", "5h"), ("seven_day", "sem")):
            w = rl.get(key) or {}
            if w.get("used_percentage") is not None:
                parts.append(f"{label} {round(w['used_percentage'])}%")
    print(" · ".join(parts) if parts else "Claude Code")


if __name__ == "__main__":
    main()
