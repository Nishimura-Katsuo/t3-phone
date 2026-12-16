#!/t3/bin/sh
# Only stream status from this diagnostic environment. No commands on HID.
while [ ! -c /dev/hidg1 ]; do
    sleep 1
done
while :; do
    {
        echo ">>> bramble $(cat /proc/uptime)"
        echo "PID 1: $(readlink /proc/1/exe)"
        cat /sys/class/udc/*/state
        ip addr show dev lo
        ls /dev/dri /dev/input /dev/hidg*
        cat /sys/class/power_supply/battery/capacity /sys/class/power_supply/battery/status
        tail -n 12 /run/input.log 2>/dev/null
        tail -n 55 /run/boot.log
        dmesg | grep -iE 'ncm|usb0|t3-linux|firmware.*fail|WARNING:|tether|dwc3|rndis|gadget' | grep -v 'Modules linked' | tail -30
        echo "<<< bramble"
    } > /run/report 2>&1
    dd if=/run/report of=/dev/hidg1 bs=64 conv=sync 2>/dev/null
    sleep 3
done
