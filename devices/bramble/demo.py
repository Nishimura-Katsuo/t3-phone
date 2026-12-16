"""One temporary demo from an authorized installed Android boot. No flashing."""
import argparse
import subprocess as sp
import sys
import time
from pathlib import Path

from trial import FB, LOCAL, enter, image, inspect, ssh_args


def wait_for_usb():
    import hid
    until = time.monotonic() + 65
    while time.monotonic() < until:
        if any(dev["usage_page"] == 0xff01 and (dev["serial_number"] or "").lower() in
               ("t3-bramble-04", "t3-bramble-05") for dev in hid.enumerate(0x1d6b, 0x0104)):
            # Allow the SSH service and display device scan to finish.
            time.sleep(4)
            return
        time.sleep(1)
    sys.exit("USB SSH did not enumerate. Check fastboot or allow the three-minute return.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="test USB reconnect and GPU frame readback")
    args = parser.parse_args()
    sys.path.insert(0, str(LOCAL / "python"))
    import hid
    if any((d["serial_number"] or "").lower().startswith("t3-bramble-")
           for d in hid.enumerate(0x1d6b, 0x0104)):
        sys.exit("A trial is already connected. Use trial.py ssh.")
    path = image()
    if args.check and not (LOCAL / "scanout").is_file():
        sys.exit("Missing local/scanout. Run the GPU build before using --check.")
    serial = enter()
    inspect(serial)
    sp.run([FB, "-s", serial, "boot", path], check=True, timeout=60)
    wait_for_usb()
    if args.check:
        sp.run([sys.executable, Path(__file__).with_name("check.py"), "--gpu", "--rebind"],
               cwd=LOCAL.parent, check=True, timeout=90)
    launch = """set -e
test "$(readlink /proc/1/exe)" = /init
if [ -x /t3/gpu/render ]; then
    LD_LIBRARY_PATH=/t3/gpu nohup /t3/gpu/render 550 >/run/vulkan.log 2>&1 </dev/null &
    sleep 2
    head -3 /run/vulkan.log
    pidof render >/dev/null
fi
echo 'Linux is running. Automatic return at 180 seconds of device uptime.'
"""
    sp.run(ssh_args() + [launch], cwd=LOCAL.parent, check=True, timeout=25)


if __name__ == "__main__":
    main()
