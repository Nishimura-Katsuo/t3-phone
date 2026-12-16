#!/t3/bin/sh
export PATH=/t3/bin
echo "PID 1: $(readlink /proc/1/exe)"
uname -a
cat /proc/uptime
cat /proc/mounts
wc -l /proc/modules
power=/sys/class/power_supply/battery
for f in "$power/capacity" "$power/status" "$power/temp" /sys/class/drm/card*-DSI-*/status /sys/class/drm/card*-DSI-*/modes /sys/class/kgsl/kgsl-3d0/gpu_model /sys/class/udc/*/state /sys/class/input/event*/device/name; do
    if [ -r "$f" ]; then echo "$f: $(cat "$f")"; fi
done
ip addr
tail -50 /run/boot.log
[ ! -e /run/input.log ] || tail -10 /run/input.log
