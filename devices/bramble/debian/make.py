"""WSL builder for bramble's Debian boot, recovery environment and rootfs."""
import os
from pathlib import Path
import re
import shutil
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import build as ram
from volume import volume_id

DEST = ram.LOCAL / "debian"
STAGE = ram.STATE / "debian" / "root"


def copy(src, dst, mode=0o644):
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src, dst)
    dst.chmod(mode)


def arm(src, dst):
    ram.run("aarch64-linux-gnu-gcc", "-Os", "-s", "-Wall", "-Wextra", "-Werror",
            "-static", "-o", dst, HERE / src)


def hardware(root):
    files = DEST / "vendor"
    ram.run("sha256sum", "--quiet", "-c", "SHA256SUMS", cwd=files)
    for f in (files / "firmware").rglob("*"):
        if f.is_file():
            copy(f, root / "lib" / f.relative_to(files))
    copy(files / "wlan.ko", root / "t3/wlan.ko")
    for f in (files / "native").iterdir():
        copy(f, root / "t3/native" / f.name, 0o755)
    copy(DEST / "libt3board.so", root / "t3/native/libt3board.so")
    for f in ("rmtfs", "pd-mapper", "qrtr-ns", "qrtr-lookup", "tqftpserv"):
        copy(ram.STATE / "qcom/bin" / f, root / "t3/bin" / f, 0o755)
    for f in ("hardware.sh", "wifi.sh", "dhcp.sh", "network.sh"):
        copy(HERE / f, root / "t3" / f, 0o755)
    (root / "t3/epoch").write_text(str(int(time.time())) + "\n")
    (root / "vendor").mkdir(exist_ok=True)
    (root / "vendor/firmware").symlink_to("/lib/firmware")
    (root / "vendor/firmware_mnt").symlink_to("/run/t3-firmware")
    arm("restart.c", root / "t3/restart")
    arm("bulk.c", root / "t3/bulk")


def linux_tools(root):
    lib = STAGE / "usr/lib/aarch64-linux-gnu"
    copy(lib / "ld-linux-aarch64.so.1", root / "lib/ld-linux-aarch64.so.1", 0o755)
    seen = set()

    def add(src, dst):
        if dst in seen:
            return
        seen.add(dst)
        copy(src, dst, 0o755)
        dyn = ram.output("readelf", "-d", src).decode()
        for name in re.findall(r"NEEDED.*\[(.+?)\]", dyn):
            if name != "ld-linux-aarch64.so.1":
                add(lib / name, root / "lib/aarch64-linux-gnu" / name)
    for name in ("wpa_supplicant", "wpa_cli", "iw", "ethtool"):
        add(STAGE / "usr/sbin" / name, root / "t3/bin" / name)
    for name in ("mke2fs", "e2fsck", "tune2fs"):
        add(STAGE / "usr/sbin" / name, root / "t3" / name)
    copy(STAGE / "etc/mke2fs.conf", root / "system/etc/mke2fs.conf")
    for name in ("regulatory.db", "regulatory.db.p7s"):
        copy(STAGE / "usr/lib/firmware" / (name + "-debian"), root / "lib/firmware" / name)
    (root / "system/etc/resolv.conf").symlink_to("/run/resolv.conf")


def augment(root):
    pin = root / "t3/volume.uuid"
    pin.write_bytes(volume_id(DEST, create=True).bytes)
    pin.chmod(0o600)
    hardware(root)
    (root / "system/etc/mdev.conf").write_text(
        "null 0:0 666\nzero 0:0 666\nfull 0:0 666\nrandom 0:0 666\nurandom 0:0 666\n"
        "tty 0:0 666\nptmx 0:0 666\nconsole 0:0 600\nkmsg 0:0 600\n")
    (root / "t3/host").chmod(0o600)
    ram.run("bash", HERE / "root.sh", root, STAGE, DEST)
    linux_tools(root)
    for f in root.rglob("*"):
        os.utime(f, (0, 0), follow_symlinks=False)


if __name__ == "__main__":
    os.umask(0o022)
    os.environ.pop("T3_GPU", None)
    os.environ.pop("T3_TELEMETRY", None)
    with tempfile.TemporaryDirectory(dir=ram.STATE) as tmp:
        ram.build(Path(tmp), augment, "system")
