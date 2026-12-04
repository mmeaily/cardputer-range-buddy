"""Capture real device screenshots over USB serial (CLI `key` + `shot` commands).

    python tools/screenshots.py [PORT]           # writes docs/screenshots/*.png
    python tools/screenshots.py [PORT] --audit   # also visits every sub-screen (saved to build/audit/)
                                                 # and reports footers that don't fit

Each step injects key presses, waits for the frame to redraw, then dumps the 240x135 RGB565
frame buffer and saves it as a PNG scaled 3x. Needs pyserial and Pillow.
"""
import os
import sys
import time

import serial
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "docs", "screenshots")
SCALE = 3

# (file name, keys to send before the capture). Every sequence starts from the home screen.
STEPS = [
    ("home", ""),
    ("help", "?"),
    ("timer", "1"),
    ("timer_settings", "1 p"),
    ("drills", "2"),
    ("dryfire", "3"),
    ("solver", "4"),
    ("dope", "4 d"),
    ("dope_wind", "4 d w"),
    ("tools", "4 t"),
    ("rangefinder", "4 t 5 down down 2 enter"),
    ("reticle", "4 r"),
    ("rifle_profile", "4 p"),
    ("bullet_library", "4 l"),
    ("level", "6"),
    ("settings", "7"),
    ("info", "8"),
]


# Extra screens for --audit (layout checks only; not used in the README).
# Menus remember their cursor, so never navigate them with relative arrows: pick items with
# 1-9 (which also opens them); past 9, open item 9, go back, then move down from there.
# Settings items 3 (reset units), 7+ (Wi-Fi, backup, restore, factory reset) are actions: skipped.
def _menu_item(i):
    return str(i + 1) if i < 9 else "9 esc " + "down " * (i - 8) + "enter"


AUDIT = [("_tool%02d" % i, "4 t " + _menu_item(i)) for i in range(13)] + [
    ("_settings%d" % i, "7 " + _menu_item(i)) for i in (0, 1, 3, 4, 5)] + [
    ("_timer_review", "1 r"), ("_timer_stats", "1 h"), ("_timer_cal", "1 c"),   # no "2 n": it creates a drill
    ("_dryfire_setup", "3 s"), ("_env", "4 e"), ("_targets", "4 g"), ("_wind", "4 w"), ("_profiles", "4 f"),
    ("_edit_hint", "4 p enter"),
]
WARNINGS = []


def drain(s):
    """Read pending serial output and keep firmware layout warnings."""
    data = s.read(s.in_waiting or 0)
    for ln in data.split(b"\n"):
        if b"UI:" in ln:
            WARNINGS.append(ln.strip().decode("utf-8", "replace"))


def cmd(s, line):
    drain(s)
    s.write((line + "\n").encode())


def home(s):
    cmd(s, "key " + " ".join(["esc"] * 6))
    time.sleep(0.6)


def shot(s, path):
    cmd(s, "shot")
    deadline = time.time() + 5
    line = b""
    while not line.startswith(b"SHOT") and time.time() < deadline:
        line = s.readline().strip()
        if b"UI:" in line:
            WARNINGS.append(line.decode("utf-8", "replace"))
    if not line.startswith(b"SHOT"):
        raise RuntimeError("no SHOT header")
    _, w, h = line.split()
    w, h = int(w), int(h)
    need = w * h * 2
    data = b""
    while len(data) < need and time.time() < deadline + 5:
        data += s.read(need - len(data))
    if len(data) < need:
        raise RuntimeError("short frame (%d/%d)" % (len(data), need))
    img = Image.new("RGB", (w, h))
    px = img.load()
    for i in range(w * h):
        v = (data[2 * i] << 8) | data[2 * i + 1]   # M5GFX sprites store RGB565 big-endian
        r, g, b = (v >> 11) & 0x1F, (v >> 5) & 0x3F, v & 0x1F
        px[i % w, i // w] = (r * 255 // 31, g * 255 // 63, b * 255 // 31)
    img.resize((w * SCALE, h * SCALE), Image.NEAREST).save(path)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    port = args[0] if args else "COM10"
    audit = "--audit" in sys.argv
    audit_dir = os.path.join(ROOT, "build", "audit")
    os.makedirs(OUT, exist_ok=True)
    if audit:
        os.makedirs(audit_dir, exist_ok=True)
    s = serial.Serial(port, 115200, timeout=0.5)
    time.sleep(0.5)
    for name, keys in STEPS + (AUDIT if audit else []):
        home(s)
        for k in keys.split():
            cmd(s, "key " + k)
            time.sleep(0.35)
        time.sleep(0.8)
        path = os.path.join(audit_dir if name.startswith("_") else OUT, name.lstrip("_") + ".png")
        for attempt in range(4):   # USB CDC occasionally drops a chunk: retry
            try:
                shot(s, path)
                break
            except RuntimeError as e:
                print("  retry", name, e)
                time.sleep(0.5)
                s.reset_input_buffer()
        print("saved", os.path.relpath(path, ROOT))
        if name == "dope_wind":   # put the DOPE view back to velocity/TOF columns
            cmd(s, "key w")
            time.sleep(0.4)
    home(s)
    time.sleep(0.5)
    drain(s)
    for w in sorted(set(WARNINGS)):
        print("WARNING", w)
    if not WARNINGS:
        print("no layout warnings")


if __name__ == "__main__":
    main()
