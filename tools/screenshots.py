"""Capture real device screenshots over USB serial (CLI `key` + `shot` commands).

    python tools/screenshots.py [PORT]     # writes docs/screenshots/*.png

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
    ("rangefinder", "4 t down down down down enter down down 2 enter"),
    ("reticle", "4 r"),
    ("rifle_profile", "4 p"),
    ("bullet_library", "4 l"),
    ("level", "6"),
    ("settings", "7"),
    ("info", "8"),
]


def cmd(s, line):
    s.reset_input_buffer()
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
    port = sys.argv[1] if len(sys.argv) > 1 else "COM10"
    os.makedirs(OUT, exist_ok=True)
    s = serial.Serial(port, 115200, timeout=0.5)
    time.sleep(0.5)
    for name, keys in STEPS:
        home(s)
        for k in keys.split():
            cmd(s, "key " + k)
            time.sleep(0.35)
        time.sleep(0.8)
        path = os.path.join(OUT, name + ".png")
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


if __name__ == "__main__":
    main()
