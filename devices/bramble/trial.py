"""Windows host helper for a single temporary boot. Never flash or change slots."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import time

from build import LOCAL, boot_parts, sha

SDK = Path(os.environ["LOCALAPPDATA"]) / "Android/Sdk/platform-tools"
ADB = SDK / "adb.exe"
FB = SDK / "fastboot.exe"


def run(*args, timeout=10):
    return subprocess.check_output(args, text=True, stderr=subprocess.STDOUT, timeout=timeout).strip()


def ssh_args():
    args = ["ssh", "-F", "NUL", "-i", LOCAL / "id_ed25519",
            "-o", "BatchMode=yes", "-o", "IdentitiesOnly=yes",
            "-o", "StrictHostKeyChecking=yes", "-o", "HostKeyAlias=t3-bramble",
            "-o", "UserKnownHostsFile=" + (LOCAL / "known_hosts").as_posix(),
            "-o", "ConnectTimeout=10", "-o", "ConnectionAttempts=1",
            "-o", "ProxyCommand=python devices/bramble/proxy.py", "root@t3-bramble"]
    return args


def usb_login(command, timeout=120):
    args = ssh_args()
    if not command:
        return subprocess.call(args, cwd=LOCAL.parent)
    return subprocess.call(args + [command], timeout=timeout, cwd=LOCAL.parent)


def image():
    digest, name = (LOCAL / "image.sha256").read_text().split()
    if name != f"bramble-ram-{digest[:12]}.img":
        sys.exit("Unexpected image path")
    path = LOCAL / name
    data = path.read_bytes()
    boot_parts(data)
    if sha(data) != digest:
        sys.exit("Image hash mismatch")
    if not all((LOCAL / f).is_file() for f in ("known_hosts", "id_ed25519")):
        sys.exit("Missing trial keys")
    if not (LOCAL / "python").is_dir():
        sys.exit("Missing local HID support. See devices/bramble/README.md.")
    print("Trial", name, flush=True)
    return path


def enter():
    serial = run(ADB, "-d", "get-serialno")
    def shell(cmd):
        return run(ADB, "-s", serial, "shell", "-T", cmd, timeout=30)
    expected = {"ro.product.device": "bramble", "ro.boot.slot_suffix": "_a",
                "ro.boot.flash.locked": "0", "ro.vendor.build.id": "UP1A.231105.001.B2"}
    for prop, value in expected.items():
        if shell("getprop " + prop) != value:
            sys.exit("Unexpected " + prop)
    if shell("getprop ro.boot.slot_successful") != "yes":
        sys.exit("The installed boot is not marked successful. Inspect slot A before rebooting.")
    for part in ("boot_a", "vendor_boot_a", "dtbo_a"):
        actual = shell(f"su -c 'sha256sum /dev/block/by-name/{part}'").split()[0]
        with (LOCAL / "capture" / (part + ".img")).open("rb") as f:
            if actual != hashlib.file_digest(f, "sha256").hexdigest():
                sys.exit("Changed partition " + part)
    capacity = int(shell("cat /sys/class/power_supply/battery/capacity"))
    print("Battery", capacity, flush=True)
    if capacity < 22:
        sys.exit("Charge before booting")
    run(ADB, "-s", serial, "reboot", "bootloader")
    for _ in range(45):
        if any(line.split()[:1] == [serial] for line in run(FB, "devices").splitlines()):
            return serial
        time.sleep(1)
    sys.exit("Bootloader did not enumerate")


def fastboot_device():
    lines = run(FB, "devices").splitlines()
    if len(lines) != 1:
        sys.exit("Expected one fastboot device")
    return lines[0].split()[0]


def inspect(serial):
    values = {}
    for var, want in (("product", "bramble"), ("unlocked", "yes"),
                      ("current-slot", "a"), ("slot-unbootable:a", "no"),
                      ("slot-successful:a", None), ("slot-retry-count:a", None),
                      ("version-bootloader", "b5-0.6-10489838")):
        value = run(FB, "-s", serial, "getvar", var).splitlines()[0]
        print(value, flush=True)
        values[var] = value.removeprefix(var + ": ")
        if want is not None and value != var + ": " + want:
            sys.exit("Unexpected bootloader state. No image sent.")
    if values["slot-successful:a"] != "yes":
        sys.exit("Slot A is not confirmed successful. Verify the installed OS first. No image sent.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["enter", "boot", "inspect", "ssh"])
    parser.add_argument("command", nargs="?")
    a = parser.parse_args()
    if a.action == "ssh":
        sys.exit(usb_login(a.command))
    path = image()
    serial = enter() if a.action == "enter" else fastboot_device()
    inspect(serial)
    if a.action == "boot":
        subprocess.run([FB, "-s", serial, "boot", path], check=True, timeout=60)


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as e:
        sys.exit(e.output or f"Host tool failed ({e.returncode})")
