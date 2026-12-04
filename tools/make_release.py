"""Build a single flashable image (bootloader + partitions + boot_app0 + app) for M5Burner or
`esptool.py write_flash 0x0 <file>`, plus the plain app binary for the companion OTA page.

Usage (from the repo root):  python tools/make_release.py [--no-build]
Output: dist/rangebuddy-<version>-merged.bin and dist/rangebuddy-<version>-ota.bin
"""
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, ".pio", "build", "cardputer")
PKGS = os.path.join(os.path.expanduser("~"), ".platformio", "packages")


def version():
    with open(os.path.join(ROOT, "src", "ui.h"), encoding="utf-8") as f:
        m = re.search(r'#define RB_VERSION "([^"]+)"', f.read())
    return m.group(1) if m else "dev"


def find(*parts):
    p = os.path.join(*parts)
    if not os.path.exists(p):
        sys.exit("missing: " + p)
    return p


def main():
    if "--no-build" not in sys.argv:
        subprocess.check_call([sys.executable, "-m", "platformio", "run", "-e", "cardputer"], cwd=ROOT)
    esptool = find(PKGS, "tool-esptoolpy", "esptool.py")
    boot_app0 = find(PKGS, "framework-arduinoespressif32", "tools", "partitions", "boot_app0.bin")
    boot = find(BUILD, "bootloader.bin")
    parts = find(BUILD, "partitions.bin")
    app = find(BUILD, "firmware.bin")
    dist = os.path.join(ROOT, "dist")
    os.makedirs(dist, exist_ok=True)
    v = version()
    merged = os.path.join(dist, "rangebuddy-%s-merged.bin" % v)
    subprocess.check_call([sys.executable, esptool, "--chip", "esp32s3", "merge_bin", "-o", merged,
                           "--flash_mode", "dio", "--flash_size", "8MB",
                           "0x0", boot, "0x8000", parts, "0xe000", boot_app0, "0x10000", app])
    ota = os.path.join(dist, "rangebuddy-%s-ota.bin" % v)
    shutil.copyfile(app, ota)
    print("wrote", merged)
    print("wrote", ota)


if __name__ == "__main__":
    main()
