#!/usr/bin/env python3
"""Flash the device, then ask it over USB whether it came up properly.

    python3 scripts/flash_check.py               build, ask, flash, check
    python3 scripts/flash_check.py --check-only  leave the firmware, just check
    python3 scripts/flash_check.py --selftest    try the verdicts on made-up logs

Options: --env stackchan-test flashes the canned readings instead. --yes skips
the question, for a run with no terminal; get the owner's yes first.

Passing means: this build is the one running, it hasn't crashed or restarted
while watched, something is drawn on the screen, and the backlight stays on at
every brightness level. It can't see the panel, so look at it too.

The firmware's half is halAnswerUsb() in src/hal.cpp.
"""
import glob
import json
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PIO = os.environ.get("PIO", os.path.expanduser("~/.local/bin/pio"))
LOG = os.path.join(ROOT, "build", "flash-check.log")
WATCH_SECONDS = 12
LEVELS = 5
MIN_MV = 2600          # what the lowest level asks for; less risks a dark screen
BAD_RESETS = ("CRASH", "WATCHDOG", "BROWNOUT")
BAD_LOG = ("Guru Meditation", "Backtrace:", "abort()", "assert failed",
           "Brownout detector", "the port went away", "sprite alloc failed", "invalid header")


def fields(line):
    return dict(re.findall(r"(\w+)=(\S+)", line))


def judge(lines, build=None):
    """Returns a list of problems, empty if the log is clean."""
    out = []
    for line in lines:
        for bad in BAD_LOG:
            if bad in line:
                out.append(f"the log says: {line}")
    health = [fields(l) for l in lines if l.startswith("[HEALTH]")]
    if len(health) < 3:
        return out + [f"the device answered {len(health)} times, expected at least 3"]
    ups = [int(h["up"]) for h in health]
    if any(b <= a for a, b in zip(ups, ups[1:])):
        out.append("it restarted while being watched")
    for key, ok, text in (
        ("reset", lambda v: v not in BAD_RESETS, "the last restart was a {}"),
        ("board", lambda v: v == health[0]["board"] and v != "0", "the board reads as {}"),
        ("sprite", lambda v: v == "1", "the off-screen buffer is missing"),
        ("psram", lambda v: int(v) > 0, "the PSRAM isn't working (psram={})"),
        ("lit", lambda v: int(v) > 0, "nothing is lit on the screen (lit={})"),
        ("on", lambda v: v == "1", "the backlight is off"),
        ("mv", lambda v: int(v) >= MIN_MV, "the backlight is only getting {}mV"),
    ):
        bad = {h[key] for h in health if not ok(h[key])}
        out += [text.format(v) for v in sorted(bad)]
    if health[-1]["screen"] in ("none", "blank"):
        out.append("it never got as far as drawing a screen")
    if build and health[-1]["build"] != build:
        out.append(f"it is running build {health[-1]['build']}, not {build}")

    bright = [fields(l) for l in lines if l.startswith("[BRIGHT] asked=")]
    if len(bright) != LEVELS + 1:
        out.append(f"{len(bright)} brightness steps answered, expected {LEVELS + 1}")
    for b in bright:
        if b["on"] != "1" or int(b["mv"]) < MIN_MV:
            out.append(f"brightness level {b['asked']} goes dark (on={b['on']}, {b['mv']}mV)")
    mvs = [int(b["mv"]) for b in bright]
    if mvs != sorted(mvs):
        out.append(f"brightness doesn't rise with the level: {mvs}")
    done = [fields(l) for l in lines if l.startswith("[BRIGHT] done")]
    if not done or done[-1]["level"] != health[0]["level"]:
        out.append("the brightness didn't go back to where it was")
    return out


def selftest():
    def log(up=(1000, 2000, 3000), levels=((1, 2600), (1, 2700), (1, 2800), (1, 3000), (1, 3300), (1, 3300)), back=2, **over):
        h = dict(reset="other", board="10", build="abc", screen="keypad", lit="12", sprite="1", level="2", on="1", mv="2800", psram="8388608")
        h.update(over)
        rest = " ".join(f"{k}={v}" for k, v in h.items())
        return ([f"[HEALTH] up={u} {rest}" for u in up]
                + [f"[BRIGHT] asked={i} on={on} mv={mv}" for i, (on, mv) in enumerate(levels)]
                + [f"[BRIGHT] done level={back}"])
    good = log()
    dark = ((0, 2600),) + ((1, 2700), (1, 2800), (1, 3000), (1, 3300), (1, 3300))
    cases = [
        ("clean", good, 0), ("silent", [], 1), ("restarted", log(up=(3000, 4000, 900)), 1),
        ("crashed before", log(reset="CRASH"), 1), ("panic text", ["Guru Meditation Error: Core 1"] + good, 1),
        ("nothing drawn", log(lit="0"), 1), ("no buffer", log(sprite="0"), 1), ("no extra memory", log(psram="0"), 1), ("stuck at start", log(screen="blank"), 1),
        ("backlight off", log(on="0"), 1), ("too dim", log(mv="2000"), 1), ("a level goes dark", log(levels=dark), 1),
        ("level not restored", log(back=4), 1), ("old build", log(build="old"), 1),
    ]
    failed = 0
    for name, lines, want in cases:
        got = judge(lines, "abc")
        ok = len(got) == want
        failed += not ok
        print(("ok  " if ok else "BAD ") + name + (": " + "; ".join(got) if got else ""))
    return 1 if failed else 0


def find_port():
    ports = glob.glob("/dev/cu.usbmodem*")
    return ports[0] if len(ports) == 1 else None


def listen():
    import serial
    for _ in range(40):                    # the port vanishes for a moment after a flash
        if find_port():
            break
        time.sleep(0.25)
    port = find_port()
    if not port:
        sys.exit("Expected one device on USB and didn't find it.")
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, 115200, 0.2
    s.dtr = s.rts = False                  # these two lines are wired to reset
    s.open()
    lines, buf = [], b""
    start = time.time()
    asked, swept = 0.0, False
    try:
        while time.time() - start < WATCH_SECONDS:
            now = time.time()
            if not swept and now - start > WATCH_SECONDS / 2:
                s.write(b"b")
                swept, asked = True, now + 1.0    # the sweep takes over a second
            elif now - asked > 1.5:
                s.write(b"?")
                asked = now
            buf += s.read(512)
            *whole, buf = buf.split(b"\n")
            lines += [l.decode("utf-8", "replace").strip() for l in whole]
    except OSError as e:                   # pyserial's errors are OSErrors
        lines.append(f"[flash_check] the port went away: {e}")
    finally:
        s.close()
    return lines


def main():
    args = sys.argv[1:]
    if "--selftest" in args:
        return selftest()
    env = args[args.index("--env") + 1] if "--env" in args else "stackchan"
    build = None
    if "--check-only" not in args:
        # Build first: a compile error shouldn't cost a flash, and the output
        # shows whether the upload would leave the stub out.
        made = subprocess.run([PIO, "run", "-e", env], cwd=ROOT, capture_output=True, text=True)
        if made.returncode:
            print(made.stdout + made.stderr)
            return 1
        if "upload: --no-stub" not in made.stdout:
            print("The upload wouldn't use --no-stub, so nothing was flashed. See scripts/no_stub.py.")
            return 1
        # The program's fingerprint, where the image format keeps it.
        with open(os.path.join(ROOT, ".pio", "build", env, "firmware.bin"), "rb") as f:
            f.seek(0xB0)
            build = f.read(4).hex()
        if "--yes" not in args:
            if not sys.stdin.isatty():
                print(f"Built {build}. Nothing was flashed: it needs a yes first, then --yes.")
                return 1
            if input(f"Flash {env} (build {build}) to {find_port()}? Type yes: ").strip() != "yes":
                print("Nothing was flashed.")
                return 1
        if subprocess.run([PIO, "run", "-e", env, "-t", "upload"], cwd=ROOT).returncode:
            print("The flash failed. Not retrying; see docs/flashing.md.")
            return 1
    lines = listen()
    os.makedirs(os.path.dirname(LOG), exist_ok=True)
    with open(LOG, "w") as f:
        f.write("\n".join(lines) + "\n")
    for l in lines:
        if l.startswith(("[HEALTH]", "[BRIGHT]")):
            print("  " + l)
    problems = judge(lines, build)
    for p in problems:
        print("FAIL " + p)
    print(f"Full log: {LOG}")
    if not problems:
        print("Passed. Now look at the screen: this can't see the panel itself.")
    return 1 if problems else 0


if __name__ == "__main__":
    # pio's own Python has the serial library; the system one doesn't.
    if "--selftest" not in sys.argv and "FLASH_CHECK_PYTHON" not in os.environ:
        info = subprocess.run([PIO, "system", "info", "--json-output"], capture_output=True, text=True, check=True)
        python = json.loads(info.stdout)["python_exe"]["value"]
        os.execve(python, [python, os.path.abspath(__file__)] + sys.argv[1:], dict(os.environ, FLASH_CHECK_PYTHON="1"))
    sys.exit(main())
