"""Windows host tools for the pinned bramble. Use a verified, temporary boot."""
import argparse
from pathlib import Path
import sys
import time
import subprocess as sp

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import trial
from build import LOCAL, sha, boot_parts

STAGE = LOCAL / "debian"


def match(serial):
    if sha(serial.encode()) != (LOCAL / "device.sha256").read_text().strip():
        sys.exit("Different phone")


def image(profile):
    digest, filename = (STAGE / (profile + ".sha256")).read_text().split()
    if filename != "bramble-" + profile + "-" + digest[:12] + ".img":
        sys.exit("Wrong image name")
    p = STAGE / filename
    raw = p.read_bytes()
    if sha(raw) != digest:
        sys.exit("Wrong image digest")
    boot_parts(raw)
    return p


def boot(profile, enter=False):
    path = image(profile)
    if enter:
        match(trial.run(trial.ADB, "-d", "get-serialno"))
        trial.enter()
    s = trial.fastboot_device()
    match(s)
    trial.inspect(s)
    print("Temporary boot", path.name, flush=True)
    sp.run([trial.FB, "-s", s, "boot", path], check=True, timeout=60)


def ssh(cmd, data=None, timeout=25, quiet=False):
    return sp.run(trial.ssh_args() + [cmd], cwd=LOCAL.parent, input=data,
                  stdout=sp.PIPE, stderr=sp.PIPE if quiet else None, timeout=timeout)


def wait_usb(seconds):
    until = time.monotonic() + seconds
    while time.monotonic() < until:
        try:
            result = ssh("uname -r; cat /proc/uptime; tail -15 /run/hardware.log", quiet=True)
            if b"4.19.278-" in result.stdout:
                print(result.stdout.decode().strip())
                return
        except sp.TimeoutExpired:
            pass
        time.sleep(1)
    sys.exit("USB SSH did not return")


def join():
    profile = sp.check_output(["wsl.exe", "-d", "Ubuntu", "--", "bash", "-c",
                               "cat ~/.local/state/t3-phone/debian/wifi.conf"])
    result = ssh("umask 077; cat >/run/test.conf && /t3/bin/sh /t3/wifi.sh /run/test.conf",
                 data=profile, timeout=40)
    if result.returncode:
        sys.exit("Check the private supplicant log on the phone")
    print("WLAN client launched")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("action", choices=["enter", "boot", "join", "wait"])
    p.add_argument("--profile", default="system", choices=["system", "radio"])
    a = p.parse_args()
    if a.action == "join":
        join()
    elif a.action == "wait":
        wait_usb(40)
    else:
        boot(a.profile, a.action == "enter")
        wait_usb(45)
