"""Check a running RAM trial from Windows. Never reboot implicitly."""
from argparse import ArgumentParser
import hashlib
import re
import subprocess as sp
import sys
import time

from trial import LOCAL, ssh_args

BASE = r"""
set -e
test "$(readlink /proc/1/exe)" = /init
test "$(uname -m)" = aarch64
test "$(uname -r)" = 4.19.278-g7b0944645172-ab10812814
test "$(awk '$2 == "/" {print $3}' /proc/mounts)" = rootfs
if grep -qE '^/dev/| /data | /vendor | /system ' /proc/mounts; then exit 1; fi
grep -q '^loaded 218 vendor boot modules$' /run/boot.log
for m in msm_drm msm_adreno ftm5 touch_offload heatmap usb_dwc3_msm; do
    test -d "/sys/module/$m"
done
test -c /dev/kgsl-3d0
test -c /dev/dri/card0
grep -qx connected /sys/class/drm/card0-DSI-1/status
grep -Fxq 'axis 53: 0..1079' /run/input.log
grep -Fxq 'axis 54: 0..2339' /run/input.log
pidof panel >/dev/null
pidof input >/dev/null
test -r /sys/class/power_supply/battery/temp
echo boot=$(cat /proc/sys/kernel/random/boot_id)
echo kernel=$(uname -r)
echo modules=$(wc -l </proc/modules)
echo display=$(cat /sys/class/drm/card0-DSI-1/modes)
echo gpu=$(cat /sys/class/kgsl/kgsl-3d0/gpu_model)
echo battery_status=$(cat /sys/class/power_supply/battery/status)
echo bms_status=$(cat /sys/class/power_supply/bms/status)
echo current_ua=$(cat /sys/class/power_supply/battery/current_now)
echo temp=$(cat /sys/class/power_supply/battery/temp)
echo available_kib=$(awk '/MemAvailable/ {print $2}' /proc/meminfo)
echo touches=$(grep -c '^touch ' /run/input.log)
echo volume=$(grep -c '^volume ' /run/input.log)
echo warnings=$(dmesg | grep -c 'WARNING:')
echo frames=$(grep '^panel:' /run/boot.log | tail -1 | sed 's/.*flips=//')
echo CHECK_OK
"""


def ssh(cmd, timeout=25):
    return sp.check_output(ssh_args() + [cmd], cwd=LOCAL.parent, timeout=timeout, text=True)


def require(condition, message):
    if not condition:
        sys.exit(message)


def verify_gpu():
    binary = LOCAL / "scanout"
    if not binary.exists():
        sys.exit("Build local/scanout first. See devices/bramble/README.md.")
    data = binary.read_bytes()
    uploaded = sp.check_output(ssh_args() + ["cat >/run/scanout && sha256sum /run/scanout"],
                               input=data, cwd=LOCAL.parent, timeout=20)
    require(uploaded.split()[0].decode() == hashlib.sha256(data).hexdigest(),
            "Scanout test transfer failed")
    result = ssh("""set -e
if pidof render >/dev/null; then echo 'GPU test in progress'; exit 1; fi
export LD_LIBRARY_PATH=/t3/gpu
chmod 700 /run/scanout
/t3/gpu/render 8
sleep 1
/run/scanout
""")
    require("PASS 8 Vulkan dispatches" in result and "PASS exact KMS scanout match" in result,
            "Vulkan or scanout test failed")
    print(result, end="", flush=True)


def check(rebind, gpu):
    text = ssh(BASE)
    require("CHECK_OK" in text, "Missing system check marker")
    boot = re.search(r"^boot=(.+)$", text, re.MULTILINE).group(1)
    print("Linux boot", hashlib.sha256(boot.encode()).hexdigest()[:12], flush=True)
    print(text.split("\n", 1)[1], end="", flush=True)
    if gpu:
        verify_gpu()
    if rebind:
        ssh("""rm -f /run/rebound; nohup sh -c 'sleep 2; cd /sys/kernel/config/usb_gadget/t3 || exit 1;
            echo "" >UDC || exit 1; sleep 3; echo a600000.dwc3 >UDC && echo ready >/run/rebound' \
            </dev/null >/run/reconnect.log 2>&1 & echo pending""")
        import hid
        def connected():
            return any(d["usage_page"] == 0xff01 and (d["serial_number"] or "").lower().startswith("t3-bramble-")
                       for d in hid.enumerate(0x1d6b, 0x0104))
        for expected in [False, True]:
            deadline = time.monotonic() + 20
            while connected() != expected:
                require(time.monotonic() < deadline, f"USB state did not reach {expected}")
                time.sleep(.25)
        result = ssh("cat /run/rebound /proc/sys/kernel/random/boot_id")
        require(result.splitlines() == ["ready", boot], "USB reconnect changed the running system")
        print("USB_REBIND_OK")
    require(ssh("cat /proc/sys/kernel/random/boot_id").strip() == boot, "Second login failed")
    print("SSH_RECONNECT_OK")


if __name__ == "__main__":
    sys.path.insert(0, str(LOCAL / "python"))
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("--gpu", action="store_true", help="run a short Vulkan test")
    parser.add_argument("--rebind", action="store_true", help="temporarily disconnect USB and reconnect")
    args = parser.parse_args()
    check(args.rebind, args.gpu)
