#!/usr/bin/env python3
"""Claude Code hook -> aiio bridge (tools/claude_bridge.py).

Registered by `claude_bridge.py install` for SessionStart, UserPromptSubmit,
PreToolUse, PostToolUse, Notification, Stop, ... It forwards a small summary
of the event to the bridge on 127.0.0.1 and, while the emergency stop is
active, tells Claude Code to stop.

It must stay fast and harmless: standard library only, raw socket, short
timeouts, and it never fails a hook when the bridge is not running.
"""
import json
import os
import socket
import sys

PORT = int(os.environ.get("AIIO_BRIDGE_PORT", "47777"))


def short(s, n=120):
    s = " ".join(str(s or "").split())
    return s if len(s) <= n else s[: n - 1] + "…"


def summary(ev):
    out = {
        "e": ev.get("hook_event_name", ""),
        "sid": ev.get("session_id", ""),
        "cwd": ev.get("cwd", ""),
        "keys": sorted(ev),          # field names only, to follow Claude Code's hook format
    }
    # model / effort / fast mode are read by the bridge from the session transcript
    for k in ("transcript_path", "agent_id", "agent_type", "model", "effort", "permission_mode",
              "from_model", "to_model"):
        v = ev.get(k)
        if isinstance(v, str) and v:
            out[k] = v[:400]
        elif isinstance(v, dict):
            out[k] = {kk: str(vv)[:80] for kk, vv in v.items() if isinstance(vv, (str, int, float, bool))}
    prompt = ev.get("prompt")
    if isinstance(prompt, str) and "ultracode" in prompt.lower():
        out["ultra"] = True
    tool = ev.get("tool_name")
    if tool:
        out["tool"] = tool
        ti = ev.get("tool_input") or {}
        if isinstance(ti, dict):
            # only what the device shows: a file name, a search query, a command
            for k in ("file_path", "notebook_path", "path", "query", "url", "pattern", "command", "description",
                      "prompt", "subagent_type"):
                if ti.get(k):
                    out[k] = short(ti[k])
    for k in ("notification_type", "message", "source", "reason", "trigger"):
        if ev.get(k):
            out[k] = short(ev[k])
    return out


def post(path, body, timeout=0.4):
    data = json.dumps(body).encode()
    req = (f"POST {path} HTTP/1.0\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n"
           f"Content-Length: {len(data)}\r\n\r\n").encode() + data
    with socket.create_connection(("127.0.0.1", PORT), timeout=timeout) as s:
        s.settimeout(timeout)
        s.sendall(req)
        resp = b""
        while True:
            chunk = s.recv(4096)
            if not chunk:
                break
            resp += chunk
    body = resp.split(b"\r\n\r\n", 1)[1] if b"\r\n\r\n" in resp else b"{}"
    return json.loads(body or b"{}")


def main():
    try:
        ev = json.loads(sys.stdin.buffer.read() or b"{}")
    except Exception:
        return 0
    try:
        r = post("/hook", summary(ev))
    except Exception:
        return 0          # bridge not running: do nothing
    if not r.get("halt"):
        return 0
    reason = r.get("reason") or "Arrêt d'urgence déclenché depuis le compagnon aiio."
    name = ev.get("hook_event_name")
    if name == "PreToolUse":
        print(json.dumps({
            "continue": False,
            "stopReason": reason,
            "hookSpecificOutput": {
                "hookEventName": "PreToolUse",
                "permissionDecision": "deny",
                "permissionDecisionReason": reason + " Arrête-toi immédiatement : ne lance plus aucun outil.",
            },
        }))
    elif name == "UserPromptSubmit":
        sys.stderr.buffer.write((reason + "\n").encode("utf-8"))   # not the Windows code page
        sys.stderr.flush()
        return 2          # blocks the prompt
    elif name in ("PostToolUse", "PostToolUseFailure", "PostToolBatch"):
        print(json.dumps({"continue": False, "stopReason": reason}))
    return 0


if __name__ == "__main__":
    sys.exit(main())
