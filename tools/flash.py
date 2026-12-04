"""Flash the app image and boot it reliably on the Cardputer-ADV (native USB, ESP32-S3).

On some hosts the usual RTS "hard reset" after flashing leaves the S3 in ROM download mode
("waiting for download"): the screen keeps its last frame and the device looks frozen. This
script writes the app with esptool and then boots it with an RTC watchdog reset, which always
starts the firmware.

    python -m platformio run -e cardputer          # build first
    python tools/flash.py [PORT]                   # default COM10 / first Espressif USB port
    python tools/flash.py PORT --boot-only         # just restart a board stuck in download mode
"""
import glob
import os
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ESPTOOL_DIR = os.path.join(os.path.expanduser("~"), ".platformio", "packages", "tool-esptoolpy")
FIRMWARE = os.path.join(ROOT, ".pio", "build", "cardputer", "firmware.bin")


def find_port():
    try:
        import serial.tools.list_ports as lp
        for p in lp.comports():
            if p.vid == 0x303A:   # Espressif native USB
                return p.device
    except ImportError:
        pass
    return "COM10" if os.name == "nt" else (glob.glob("/dev/ttyACM*") or ["/dev/ttyACM0"])[0]


def watchdog_boot(port):
    sys.path.insert(0, ESPTOOL_DIR)
    import esptool
    esp = esptool.detect_chip(port, 115200, "usb_reset")
    esp.write_reg(0x600080B0, 0x50D83AA1)               # RTC_CNTL_WDTWPROTECT: unlock
    esp.write_reg(0x6000809C, 5000)                     # RTC_CNTL_WDTCONFIG1: timeout
    esp.write_reg(0x60008098, (1 << 31) | (5 << 28) | (1 << 8) | 2)  # enable, system reset
    esp.write_reg(0x600080B0, 0)
    try:
        esp._port.close()
    except Exception:
        pass


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    port = args[0] if args else find_port()
    if "--boot-only" not in sys.argv:
        if not os.path.exists(FIRMWARE):
            sys.exit("build first: python -m platformio run -e cardputer")
        subprocess.check_call([sys.executable, os.path.join(ESPTOOL_DIR, "esptool.py"), "--chip", "esp32s3",
                               "--port", port, "--baud", "921600", "--before", "usb_reset", "--after", "no_reset",
                               "write_flash", "0x10000", FIRMWARE])
    watchdog_boot(port)
    print("booting...")
    time.sleep(6)
    try:
        import serial
        s = serial.Serial(port, 115200, timeout=0.3)
        s.write(b"version\n")
        time.sleep(1.5)
        print(s.read(4096).decode("utf-8", "replace").strip() or "(no reply yet)")
    except Exception as e:
        print("could not query the device:", e)


if __name__ == "__main__":
    main()
