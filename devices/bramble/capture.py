"""Read-only Android baseline capture. Use Windows Python with one authorized USB device."""
import hashlib
import os
from pathlib import Path
import subprocess
import sys

ADB = Path(os.environ["LOCALAPPDATA"]) / "Android/Sdk/platform-tools/adb.exe"
OUT = Path(__file__).resolve().parents[2] / "local/capture"


def read(command):
    return subprocess.check_output([ADB, "-d", "shell", "-T", command], timeout=60).strip().decode()


def copy(source, name):
    target = OUT / name
    digest = read(f"su -c 'sha256sum {source}'").split()[0]
    if not target.exists():
        temp = target.with_suffix(".part")
        with temp.open("wb") as output:
            subprocess.run([ADB, "-d", "exec-out", f"su -c 'cat {source}'"],
                           stdout=output, check=True, timeout=120)
        if hashlib.sha256(temp.read_bytes()).hexdigest() != digest:
            sys.exit(f"Bad transfer: {name}")
        temp.replace(target)
    if hashlib.sha256(target.read_bytes()).hexdigest() != digest:
        sys.exit(f"Existing capture differs for {name}. Move local/capture aside first.")
    print(digest, name, flush=True)
    return f"{digest}  {name}\n"


def main():
    if (read("getprop ro.product.device") != "bramble"
            or read("getprop ro.boot.slot_suffix") != "_a"
            or read("getprop ro.vendor.build.id") != "UP1A.231105.001.B2"
            or read("su -c 'id -u'") != "0"):
        sys.exit("Expected the rooted bramble baseline, slot a, UP1A.231105.001.B2")
    OUT.mkdir(parents=True, exist_ok=True)
    manifest = ""
    for part in ["boot", "vendor_boot", "dtbo", "vbmeta", "vbmeta_system"]:
        manifest += copy("/dev/block/by-name/" + part + "_a", part + "_a.img")
    for mod in ["ftm5", "touch_offload", "heatmap"]:
        manifest += copy(f"/vendor/lib/modules/{mod}.ko", mod + ".ko")
    for fw in ["ftm5_fw.ftb", "a650_gmu.bin", "a650_sqe.fw", "a620_zap.elf",
               "a620_zap.mdt", "a620_zap.b00", "a620_zap.b01", "a620_zap.b02"]:
        manifest += copy("/vendor/firmware/" + fw, fw)
    # The original boot image may contain an installation-specific ramdisk.
    # Pin it once outside the capture tree so a replacement is never trusted silently.
    pin = OUT.parent / "original-boot.sha256"
    original = manifest.splitlines()[0].split()
    if original[1] != "boot_a.img":
        sys.exit("Missing boot backup")
    if not pin.exists():
        with pin.open("x", encoding="ascii", newline="\n") as stream:
            stream.write(original[0] + "\n")
    if pin.is_symlink() or pin.read_text(encoding="ascii").strip() != original[0]:
        sys.exit("Different original boot image. Restore the matching private inputs.")
    (OUT / "SHA256SUMS").write_text(manifest, newline="\n")


if __name__ == "__main__":
    main()
