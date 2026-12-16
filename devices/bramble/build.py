"""Build in WSL. Only reads the bramble capture, never opens a device."""
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
LOCAL = HERE.parents[1] / "local"
CAP = LOCAL / "capture"
STATE = Path.home() / ".local/state/t3-phone"
TOOLS = Path(os.getenv("T3_ARM_TOOLS", STATE / "tools/bin"))
KERNEL = "836b105a96ff698dee31e21d351ee5b41c73bc83dd550fa709ae3cf9679ca317"
VENDOR = "8af68ba6199cb6947fdb1e1f49cb2052537d284ef38e1ea1beb3c4a2ca7bc135"
DTBO = "b15bd3ab1447c477ab2037f48e78cb818cd97f018da0a2a1eea94e619b3353c2"
PAGE = 4096
CMDLINE = b"rdinit=/init"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def checked(condition, reason):
    if not condition:
        raise ValueError(reason)


def boot_parts(image):
    ksize, rsize, version, header = struct.unpack_from("<4I", image, 8)
    checked(image[:8] == b"ANDROID!" and header == 1580 and image[40:44] == b"\x03\0\0\0",
            "expected Android v3 boot image")
    checked(version == 0x1c00017b and image[44:header].rstrip(b"\0") in (b"", CMDLINE),
            "unexpected OS version or cmdline")
    start = PAGE + (ksize + PAGE - 1) // PAGE * PAGE
    checked(sha(image[PAGE:PAGE + ksize]) == KERNEL, "wrong kernel for bramble")
    checked(start + rsize <= len(image), "short ramdisk")
    return start, image[start:start + rsize]


def order_modules(folder):
    """Honor the vendor load list and recursively apply hard and soft prerequisites."""
    def key(path):
        return Path(path).name.removesuffix(".ko").replace("-", "_")

    files = {key(p): p.name for p in folder.glob("*.ko")}
    deps, soft, done, order, visiting = {}, {}, set(), [], set()
    for line in (folder / "modules.dep").read_text().splitlines():
        module, more = line.split(":")
        deps[key(module)] = [key(p) for p in reversed(more.split())]
    for line in (folder / "modules.softdep").read_text().splitlines():
        if not line.startswith("softdep "):
            continue
        _, name, direction, *others = line.split()
        checked(direction == "pre:" and "post:" not in others, "unexpected softdep")
        soft.setdefault(key(name), []).extend(key(p) for p in others)

    def add(name):
        if name in done:
            return
        checked(name not in visiting, "dependency cycle at " + name)
        visiting.add(name)
        for dep in deps[name] + soft.get(name, []):
            add(dep)
        visiting.remove(name)
        done.add(name)
        order.append("/lib/modules/" + files[name])

    for line in (folder / "modules.load").read_text().split():
        add(key(line))
    for name in ("watchdog_v2", "msm_poweroff", "usb_dwc3_msm", "msm_drm", "google_charger"):
        checked(name in done, "missing " + name)
    return order


def run(*args, **kwargs):
    return sp.run(args, check=True, **kwargs)


def output(*args, **kwargs):
    return sp.check_output(args, **kwargs)


def stage(root, modules, system=False):
    for folder in ["t3/bin", "system/bin", "system/etc", "root/.ssh", "lib/firmware",
                   "run", "var/run", "dev", "proc", "sys", "tmp"]:
        (root / folder).mkdir(exist_ok=True, parents=True)
    # vendor_boot already provides /bin -> /system/bin and /etc -> /system/etc.
    for name in ["busybox", "dropbear"]:
        src = TOOLS / name
        checked(b"INTERP" not in output("readelf", "-l", src), name + " must be static")
        shutil.copy(src, root / "t3/bin" / name)
        print(name, sha(src.read_bytes()))
    applets = output("qemu-aarch64-static", TOOLS / "busybox", "--list").decode().split()
    for applet in applets:
        if applet not in ("init", "linuxrc"):
            (root / "t3/bin" / applet).symlink_to("busybox")
    (root / "usr").mkdir()
    (root / "usr/bin").symlink_to("/t3/bin")
    (root / "sbin").symlink_to("/t3/bin")
    (root / "system/bin/sh").symlink_to("/t3/bin/busybox")
    (root / "system/etc/passwd").write_text("root:x:0:0:root:/root:/t3/bin/sh\n")
    (root / "system/etc/group").write_text("root:x:0:\n")
    (root / "system/etc/shells").write_text("/t3/bin/sh\n")
    (root / "system/etc/shadow").write_text("root:*:19000:0:99999:7:::\n")
    (root / "system/etc/shadow").chmod(0o600)
    (root / "root").chmod(0o700)
    (root / "root/.ssh").chmod(0o700)
    public = (LOCAL / "id_ed25519.pub").read_text().strip()
    checked(public.startswith("ssh-ed25519 ") and "\n" not in public, "bad client key")
    run("ssh-keygen", "-lf", LOCAL / "id_ed25519.pub")
    auth = root / "root/.ssh/authorized_keys"
    auth.write_text(" ".join(public.split()[:2]) + "\n")
    auth.chmod(0o600)
    host = STATE / "host.ed25519"
    keygen = ["qemu-aarch64-static", TOOLS / "dropbearkey"]
    if not host.exists():
        run(*keygen, "-t", "ed25519", "-f", host, stdout=sp.DEVNULL)
    host.chmod(0o600)
    host_pub = output(*keygen, "-y", "-f", host).decode().splitlines()
    host_key = next(line for line in host_pub if line.startswith("ssh-ed25519 "))
    (LOCAL / "known_hosts").write_text("t3-bramble " + " ".join(host_key.split()[:2]) + "\n")
    shutil.copy(host, root / "t3/host")
    order = order_modules(modules)
    print(len(order), "vendor boot modules")
    (root / "t3/modules").write_text("\n".join(order) + "\n")
    for extra in ["touch_offload.ko", "heatmap.ko", "ftm5.ko"]:
        shutil.copyfile(CAP / extra, root / "t3" / extra)
    for name in ("a620_zap.elf", "a620_zap.mdt", "a620_zap.b00", "a620_zap.b01",
                 "a620_zap.b02", "ftm5_fw.ftb", "a650_gmu.bin", "a650_sqe.fw"):
        shutil.copyfile(CAP / name, root / "lib/firmware" / name)
    if os.getenv("T3_GPU") == "1":
        gpu = root / "t3/gpu"
        gpu.mkdir()
        for name in ("render", "tile.spv", "libvulkan_freedreno.so", "libz.so.1"):
            shutil.copy(STATE / "gpu" / name, gpu / name)
        libc = Path("/usr/aarch64-linux-gnu/lib")
        for name in ("libc.so.6", "libstdc++.so.6", "libm.so.6", "libgcc_s.so.1"):
            shutil.copy(libc / name, gpu / name)
        shutil.copy(libc / "ld-linux-aarch64.so.1", root / "lib/ld-linux-aarch64.so.1")
    # Vendor-defined input-only HID report, unrelated to keyboard or mouse.
    (root / "t3/status.hid").write_bytes(bytes.fromhex(
        "06 00 ff 09 01 a1 01 15 00 26 ff 00 75 08 95 40 09 02 81 02 c0"))
    (root / "t3/ssh.hid").write_bytes(bytes.fromhex(
        "06 01 ff 09 01 a1 01 15 00 26 ff 00 75 08 95 40 09 02 81 02 09 03 91 02 c0"))
    if os.getenv("T3_TELEMETRY") == "1":
        shutil.copyfile(HERE / "telemetry.sh", root / "t3/telemetry.sh")
    for file in ["usb.sh", "status.sh"]:
        shutil.copyfile(HERE / file, root / "t3" / file)
    for program in ("init", "panel", "input", "bridge"):
        dst = root / ("init" if program == "init" else "t3/" + program)
        defines = ["-DT3_DEBIAN"] if system and program == "init" else []
        run("aarch64-linux-gnu-gcc", "-Os", "-static", "-s", "-Wall", "-Wextra",
            "-Werror", *defines, "-o", dst, HERE / (program + ".c"))
    for f in root.rglob("*"):
        os.utime(f, (0, 0), follow_symlinks=False)


def build(work, augment=None, profile="ram"):
    run("sha256sum", "--quiet", "-c", "SHA256SUMS", cwd=CAP)
    # Capturing verifies transport integrity. Independently pin the files that
    # were compared against the matching Google vendor partition.
    run("sha256sum", "--quiet", "-c", HERE / "vendor.sha256", cwd=CAP)
    boot = (CAP / "boot_a.img").read_bytes()
    start, _ = boot_parts(boot)
    vendor = (CAP / "vendor_boot_a.img").read_bytes()
    checked(sha(vendor) == VENDOR and sha((CAP / "dtbo_a.img").read_bytes()) == DTBO,
            "vendor_boot or dtbo mismatch")
    size = struct.unpack_from("<I", vendor, 24)[0]
    archive = output("lz4", "-dc", input=vendor[PAGE:PAGE + size])
    run("cpio", "-id", "--quiet", "--no-absolute-filenames", "lib/modules/*",
        input=archive, cwd=work)
    root = work / "root"
    root.mkdir()
    stage(root, work / "lib/modules", system=profile == "system")
    if augment is not None:
        augment(root)
    paths = sorted(str(f.relative_to(root)) for f in root.rglob("*"))
    cpio = output("cpio", "--quiet", "-o", "-H", "newc", "--owner=0:0", "--reproducible",
                  input=("\n".join(paths) + "\n").encode(), cwd=root)
    rd = output("lz4", "-l", "-c", input=cpio)
    new = bytearray(boot[:start])
    # Explicitly request the ramdisk init. ABL may still print its generic v3 warning.
    new[44:44 + len(CMDLINE)] = CMDLINE
    struct.pack_into("<I", new, 12, len(rd))
    new += rd + bytes(-len(rd) % PAGE)
    checked(len(new) < len(boot), "oversize")
    _, actual = boot_parts(new)
    checked(output("lz4", "-dc", input=actual) == cpio, "ramdisk mismatch")
    checked(output("cpio", "-i", "--quiet", "--to-stdout", "init", input=cpio)
            == (root / "init").read_bytes(), "missing PID 1")
    name = "bramble-" + profile + "-" + sha(new)[:12] + ".img"
    out = LOCAL if profile == "ram" else LOCAL / "debian"
    out.mkdir(exist_ok=True)
    (out / name).write_bytes(new)
    manifest = "image.sha256" if profile == "ram" else profile + ".sha256"
    (out / manifest).write_text(sha(new) + "  " + name + "\n")
    print(name, len(new), sha(new))


if __name__ == "__main__":
    os.umask(0o022)
    STATE.mkdir(mode=0o700, parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=STATE) as tmp:
        build(Path(tmp))
