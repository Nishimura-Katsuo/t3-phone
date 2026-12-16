"""Windows provisioning for one pinned, unlocked bramble. The write actions
replace boot_a or userdata. They never select slots or write radio firmware.
"""
import argparse
import hashlib
import ipaddress
import struct
import subprocess as sp
import tarfile
import time

import device
from device import LOCAL, STAGE, trial
from volume import volume_id

PARTS = {
    "boot_a": ("sda6", 196608),
    "vendor_boot_a": ("sda8", 196608),
    "dtbo_a": ("sda10", 32768),
    "userdata": ("sda19", 228818904),
}
SIZE = PARTS["boot_a"][1] * 512


def check(ok, message):
    if not ok:
        raise SystemExit(message)


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def command(cmd, data=None, wlan=None, timeout=40):
    args = trial.ssh_args()
    args[-2] = "ProxyCommand=python devices/bramble/debian/winusb.py"
    if wlan:
        ipaddress.IPv4Address(wlan)
        args = args[:-3] + ["-p", "22", "root@" + wlan]
    return sp.check_output(args + [cmd], input=data, timeout=timeout, cwd=LOCAL.parent).decode().strip()


def original_boot():
    pin = LOCAL / "original-boot.sha256"
    backup = LOCAL / "capture" / "boot_a.img"
    check(pin.is_file() and not pin.is_symlink(), "Restore the private original boot pin")
    expected = pin.read_text(encoding="ascii").strip()
    check(backup.is_file() and not backup.is_symlink() and backup.stat().st_size == SIZE
          and digest(backup) == expected, "Missing or changed original boot backup")
    return expected


def context():
    serial_hash = (LOCAL / "device.sha256").read_text().strip()
    check(len(serial_hash) == 64, "No device pin")
    identity = command("""set -e
test "$(readlink /proc/1/exe)" = /init
grep -q 'RAM recovery running' /run/boot.log
test -z "$(grep ' / ' /proc/mounts |grep -v '^rootfs ')"
for item in androidboot.slot_suffix=_a androidboot.slot_successful=yes androidboot.hardware=bramble androidboot.vbmeta.device_state=unlocked; do
    tr ' ' '\\n' </proc/cmdline |grep -Fxq "$item"
done
test "$(cat /sys/class/power_supply/battery/capacity)" -ge 30
test "$(cat /sys/class/power_supply/battery/temp)" -lt 400
test "$(cat /sys/class/power_supply/usb/online)" = 1
tr ' ' '\\n' </proc/cmdline |sed -n 's/^androidboot.serialno=//p' |tr -d '\\n' |sha256sum""")
    check(identity.split()[0] == serial_hash, "Device mismatch")
    for label, (dev, size) in PARTS.items():
        command(f"""set -e
test -b /dev/{dev}
test "$(cat /sys/class/block/{dev}/size)" = {size}
grep -Fxq PARTNAME={label} /sys/class/block/{dev}/uevent
test -z "$(ls /sys/class/block/{dev}/holders)"
test -z "$(grep '^/dev/{dev} ' /proc/mounts)"
""")
    for label in ("vendor_boot_a", "dtbo_a"):
        original = digest(LOCAL / "capture" / (label + ".img"))
        check(command("sha256sum /dev/" + PARTS[label][0]).split()[0] == original,
              "Unexpected " + label)
    return command("sha256sum /dev/sda6").split()[0]


def payloads():
    image = device.image("system").read_bytes()
    check(len(image) < SIZE and len(image) % 4096 == 0, "Invalid boot image size")
    expected, name = (STAGE / "installed.sha256").read_text().split()
    check(name == "bramble-installed-" + hashlib.sha256(image).hexdigest()[:12] + ".img",
          "Re-run sign.sh for the selected boot image")
    boot = (STAGE / name).read_bytes()
    check(len(boot) == SIZE and boot.startswith(image) and hashlib.sha256(boot).hexdigest() == expected,
          "Mismatched installed boot image")
    magic, major, minor, original, offset, size = struct.unpack_from(">4sII3Q", boot, SIZE - 64)
    check((magic, major, minor, original) == (b"AVBf", 1, 0, len(image)) and
          offset >= original and offset + size <= SIZE - 64 and boot[offset:offset+4] == b"AVB0",
          "Installed boot must include the AVB footer and vbmeta")
    root = STAGE / "rootfs.tar.gz"
    checksum = digest(root)
    check((STAGE / "rootfs.sha256").read_text().split() == [checksum, root.name], "Bad rootfs hash")
    pin = volume_id(STAGE)
    with tarfile.open(root, "r:gz") as archive:
        entry = archive.getmember("./t3/volume.uuid")
        check(entry.isfile() and entry.size == 16 and archive.extractfile(entry).read() == pin.bytes,
              "Root filesystem volume pin mismatch")
    check(command("sha256sum /t3/volume.uuid").split()[0] == hashlib.sha256(pin.bytes).hexdigest(),
          "Recovery ramdisk volume pin mismatch")
    return boot, hashlib.sha256(boot).hexdigest(), root, checksum


def send(name, raw, expected, wlan):
    dest = "/run/" + name
    if command(f"if [ -f {dest} ]; then sha256sum {dest}; else echo absent; fi").split()[0] != expected:
        print("Uploading", name, flush=True)
        result = command("umask 077; cat >" + dest + " && sha256sum " + dest,
                         data=raw, wlan=wlan, timeout=600)
        check(result.split()[0] == expected, "Transfer mismatch")
    print("Verified", name, expected, flush=True)


def launch(script, ok):
    # A host disconnect must not interrupt the single local write.
    command("umask 077; rm -f /run/provision.done; cat >/run/provision.sh; "
            "setsid /t3/bin/sh /run/provision.sh </dev/null >/run/provision.log 2>&1 &",
            data=("set -eu\ntrap 'touch /run/provision.done' EXIT\n" + script +
                  "\necho " + ok + "\n").encode())
    for _ in range(90):
        time.sleep(1)
        if not command("test ! -e /run/provision.done || echo finished"):
            continue
        result = command("tail -12 /run/provision.log")
        if result.endswith(ok):
            print(result)
            return
        break
    raise SystemExit("Check /run/provision.log. Do not restart until verified.")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("action", choices=["verify", "write-boot-a", "erase-userdata"])
    p.add_argument("--wlan", help="optional private LAN address for uploads, with the same pinned keys")
    args = p.parse_args()
    baseline = original_boot()
    current = context()
    boot, checksum, root, root_hash = payloads()
    check(current in (baseline, checksum), "Unknown installed boot image")
    print("Pinned bramble, original vendor boot and DTBO, idle target partitions verified", flush=True)
    if args.wlan:
        check(command("cat /run/wlan-ip") == args.wlan, "Unexpected LAN address")
        check(command("cat /proc/sys/kernel/random/boot_id") ==
              command("cat /proc/sys/kernel/random/boot_id", wlan=args.wlan), "LAN device mismatch")
    if args.action == "verify":
        print("Boot", "original" if current == baseline else "T3", "rootfs", root_hash)
        return
    if args.action == "write-boot-a":
        check(current == baseline, "Boot is already installed")
        send("boot-signed.img", boot, checksum, args.wlan)
        check(original_boot() == baseline and context() == baseline, "Boot changed")
        launch(f"""test "$(sha256sum /run/boot-signed.img |cut -d' ' -f1)" = {checksum}
test "$(wc -c </run/boot-signed.img)" -eq {SIZE}
dd if=/run/boot-signed.img of=/dev/sda6 bs=1048576 conv=fsync
sync
test "$(sha256sum /dev/sda6 |cut -d' ' -f1)" = {checksum}""", "BOOT_READBACK_OK")
        check(command("sha256sum /dev/sda6").split()[0] == checksum, "Boot readback mismatch")
        return
    check(current == checksum, "Install and verify the recovery boot first")
    command("tr ' ' '\\n' </proc/cmdline |grep -Fxq androidboot.force_normal_boot=1")
    check(not command("blkid /dev/sda19 || :"), "Refusing to overwrite a recognized filesystem")
    check(command("wpa_cli -p /run/wpa_supplicant -i wlan0 status |grep '^wpa_state='")
          == "wpa_state=COMPLETED", "Verify the migrated Wi-Fi profile first")
    profile = sp.check_output(["wsl.exe", "-d", "Ubuntu", "--", "bash", "-c",
                               "cat ~/.local/state/t3-phone/debian/wifi.conf"])
    check(hashlib.sha256(profile).hexdigest() == command("sha256sum /run/test.conf").split()[0],
          "Changed Wi-Fi profile")
    send("rootfs.tar.gz", root.read_bytes(), root_hash, args.wlan)
    command("gzip -t /run/rootfs.tar.gz", timeout=120)
    check(original_boot() == baseline and context() == checksum, "Boot changed")
    pin = volume_id(STAGE)
    check(command("sha256sum /t3/volume.uuid").split()[0] == hashlib.sha256(pin.bytes).hexdigest(),
          "Volume pin changed")
    launch(f"""test "$(sha256sum /run/rootfs.tar.gz |cut -d' ' -f1)" = {root_hash}
/t3/mke2fs -F -t ext4 -L T3_DEBIAN -U {pin} -b 4096 -i 32768 -m 1 \\
    -E nodiscard,lazy_itable_init=1,lazy_journal_init=1 -O ^orphan_file,^metadata_csum_seed /dev/sda19
mkdir -p /mnt/debian
mount -t ext4 -o noatime,errors=remount-ro /dev/sda19 /mnt/debian
tar -xzf /run/rootfs.tar.gz -C /mnt/debian
test -x /mnt/debian/usr/local/sbin/t3-init
test -x /mnt/debian/t3/bin/dropbear
test -f /mnt/debian/etc/t3/installed
cmp /t3/host /mnt/debian/t3/host
cmp /root/.ssh/authorized_keys /mnt/debian/root/.ssh/authorized_keys
umask 077
cp /run/test.conf /mnt/debian/etc/t3/wifi.conf
chmod 600 /mnt/debian/etc/t3/wifi.conf
cmp /run/test.conf /mnt/debian/etc/t3/wifi.conf
chroot /mnt/debian /bin/bash -ec 'test -x /sbin/init; dpkg --print-architecture; cat /etc/debian_version'
sync
umount /mnt/debian
/t3/e2fsck -fn /dev/sda19
sync""", "DEBIAN_READBACK_OK")


if __name__ == "__main__":
    main()
