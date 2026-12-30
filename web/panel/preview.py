#!/usr/bin/env python3
"""Serves web/panel/panel.html on localhost with every /api/* route faked.

    python3 web/panel/preview.py          # then open http://localhost:8088
    python3 web/panel/preview.py 9000     # on another port

This exists so the panel can be designed and clicked through without flashing a
device. It reads panel.html from disk on every request, so a reload shows the
edit you just made and the preview cannot drift from what gets flashed -- there
is one page, and build.py reads the same file.

What it fakes, and how faithfully:

  * The PIN is 1234. Any other four digits get the same 401 the device sends,
    and six wrong tries get the same 429 with a Retry-After.
  * /api/state advances fetch_attempts every 12 seconds, so the token card's
    wait-for-a-verdict path runs for real.
  * /api/token accepts the token, then makes the next fetch succeed or fail
    depending on whether the token starts with "sk-ant-". That is the one place
    the fake is a lie: the device asks Anthropic.
  * Reboot and factory reset report success and change nothing.

Written for this project. Nothing here ships to the device.
"""

import calendar
import json
import os
import pathlib
import re
import secrets
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = pathlib.Path(__file__).resolve().parents[2]
PAGE = ROOT / "web" / "panel" / "panel.html"

PIN = "1234"
BOOT = time.time()

state = {
    "sessions": set(),
    "fails": 0,
    "lock_until": 0.0,
    "attempts": 3,
    "next_attempt_at": time.time() + 12,
    "usage_ok": True,
    "usage_error": "",
    "locked": True,
    "settings": {
        "brightness": 2,
        "poll_sec": 300,
        "tz_min": 0,
        "dev_name": "Usage-Chan",
        "flip": 0,
        "ssid": "Fake Home Network",
        "tz_rule": "",
    },
    "tz_set": False,
}


def tz_now():
    """What the stored zone resolves to right now, the way the device reports it."""
    if not state["tz_set"]:
        return {}
    rule = state["settings"]["tz_rule"]
    if not rule:
        return {"tz_offset_min": state["settings"]["tz_min"], "tz_dst": False}
    saved = os.environ.get("TZ")
    try:
        os.environ["TZ"] = rule
        time.tzset()
        now = time.time()
        lt = time.localtime(now)
        # The same subtraction the device does, for the same reason: the offset
        # is the gap between the instant rendered local and rendered UTC.
        offset = (calendar.timegm(lt) - int(now)) // 60
        return {"tz_offset_min": int(offset), "tz_dst": lt.tm_isdst > 0}
    finally:
        if saved is None:
            os.environ.pop("TZ", None)
        else:
            os.environ["TZ"] = saved
        time.tzset()


def tick():
    """Advance the fake fetcher, so waiting on fetch_attempts actually waits."""
    now = time.time()
    if now >= state["next_attempt_at"]:
        state["attempts"] += 1
        state["next_attempt_at"] = now + 12


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        sys.stderr.write("  %s\n" % (fmt % args))

    # ── plumbing ────────────────────────────────────────────────────────
    def _json(self, code, obj, headers=None):
        body = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)

    def _body(self):
        n = int(self.headers.get("Content-Length") or 0)
        try:
            return json.loads(self.rfile.read(n) or b"{}")
        except ValueError:
            return {}

    def _authed(self):
        cookie = self.headers.get("Cookie") or ""
        m = re.search(r"sid=([0-9a-f]{32})", cookie)
        if m and m.group(1) in state["sessions"]:
            return True
        self._json(401, {"error": "auth"})
        return False

    # ── routes ──────────────────────────────────────────────────────────
    def do_GET(self):
        if self.path == "/":
            html = PAGE.read_bytes()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(html)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Frame-Options", "DENY")
            self.end_headers()
            self.wfile.write(html)
            return

        if self.path == "/api/state":
            if not self._authed():
                return
            tick()
            s = state["settings"]
            self._json(200, {**tz_now(), **{
                "fw": "0.1.0-preview",
                "hostname": re.sub(r"[^a-z0-9]+", "-", s["dev_name"].lower()).strip("-") or "usage-chan",
                "ip": "192.168.1.57",
                "rssi": -54,
                "heap_free": 174 * 1024,
                "heap_min": 141 * 1024,
                "uptime_s": int(time.time() - BOOT) + 9300,
                "locked": state["locked"],
                "now": int(time.time()),
                "tz_set": state["tz_set"],
                "fetch_attempts": state["attempts"],
                "fetching": False,
                "usage": {
                    "ok": state["usage_ok"],
                    "error": state["usage_error"],
                    "h5": 41.0,
                    "d7": 68.0,
                    "h5_reset": int(time.time()) + 7400,
                    "d7_reset": int(time.time()) + 244000,
                    "claim": "seven_day",
                    "age_s": 34,
                },
                "settings": dict(s),
            }})
            return

        if self.path == "/api/wifi/scan":
            if not self._authed():
                return
            self._json(200, {"networks": [
                {"ssid": "Fake Home Network", "rssi": -48, "secure": True},
                {"ssid": "Fake Home Network 5G", "rssi": -61, "secure": True},
                {"ssid": "xfinitywifi", "rssi": -80, "secure": False},
            ]})
            return

        self._json(404, {"error": "not_found"})

    def do_POST(self):
        body = self._body()

        if self.path == "/api/login":
            now = time.time()
            if state["fails"] >= 5 and now < state["lock_until"]:
                wait = int(state["lock_until"] - now) + 1
                self._json(429, {"error": "throttled", "retry_s": wait},
                           {"Retry-After": str(wait)})
                return
            if body.get("pin") != PIN:
                state["fails"] += 1
                if state["fails"] >= 5:
                    state["lock_until"] = now + min(60 << (state["fails"] - 5), 300)
                self._json(401, {"error": "auth"})
                return
            state["fails"] = 0
            sid = secrets.token_hex(16)
            state["sessions"].add(sid)
            was_locked = state["locked"]
            state["locked"] = False
            self._json(200, {"ok": True, "unlocked_device": was_locked},
                       {"Set-Cookie": f"sid={sid}; Path=/; HttpOnly; SameSite=Strict; Max-Age=86400"})
            return

        if not self._authed():
            return

        if self.path == "/api/logout":
            state["sessions"].clear()
            self._json(200, {"ok": True}, {"Set-Cookie": "sid=; Path=/; HttpOnly; Max-Age=0"})
            return

        if self.path == "/api/settings":
            s = state["settings"]
            out = {}
            for key, lo, hi in (("brightness", 0, 4), ("poll_sec", 120, 900), ("tz_min", -840, 840)):
                if isinstance(body.get(key), int):
                    s[key] = max(lo, min(hi, body[key]))
                    out[key] = s[key]
            if isinstance(body.get("tz_rule"), str):
                # Same rule the device applies: empty clears it, anything else
                # has to look like a POSIX TZ string or it is a 400.
                rule = body["tz_rule"]
                if rule and not re.fullmatch(r"[A-Za-z0-9+:,./<>-]{3,39}", rule):
                    self._json(400, {"error": "bad_tz_rule"})
                    return
                s["tz_rule"] = rule
                out["tz_rule"] = rule
                state["tz_set"] = True
            renamed = isinstance(body.get("dev_name"), str)
            if renamed:
                s["dev_name"] = body["dev_name"]
                out["dev_name"] = s["dev_name"]
            if "tz_min" in out:
                state["tz_set"] = True
            if "flip" in body:
                s["flip"] = 1 - s["flip"] if body["flip"] == "toggle" else int(bool(body["flip"]))
                out["flip"] = s["flip"]
            self._json(200, {"applied": out, "hostname_pending_reboot": renamed})
            return

        if self.path == "/api/refresh":
            state["next_attempt_at"] = time.time() + 2
            self._json(202, {"queued": True, "fetch_attempts": state["attempts"]})
            return

        if self.path == "/api/token":
            token, pin = body.get("token", ""), body.get("pin", "")
            if pin != PIN:
                self._json(403, {"error": "wrong_pin"})
                return
            if not 10 <= len(token) < 256:
                self._json(400, {"error": "bad_request"})
                return
            # The one dishonest fake here: the device asks Anthropic, and this
            # asks the string. Anything not shaped like a token "fails" so the
            # failure path can be seen.
            state["usage_ok"] = token.startswith("sk-ant-")
            state["usage_error"] = "" if state["usage_ok"] else "auth_failed"
            state["next_attempt_at"] = time.time() + 4
            self._json(202, {"saved": True, "probe": "queued",
                             "fetch_attempts": state["attempts"]})
            return

        if self.path == "/api/wifi":
            self._json(200, {"rebooting": True})
            return

        if self.path == "/api/reset":
            if body.get("confirm") != "ERASE":
                self._json(400, {"error": "confirm_required"})
                return
            self._json(200, {"erasing": True})
            return

        self._json(404, {"error": "not_found"})


def main() -> None:
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8088
    print(f"panel preview on http://localhost:{port}   PIN {PIN}   ctrl-C to stop")
    print(f"serving {PAGE.relative_to(ROOT)} (re-read on every request)")
    ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()


if __name__ == "__main__":
    main()
