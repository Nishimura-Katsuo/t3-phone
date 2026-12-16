#!/bin/bash
# Preserve the early init's battery checks after the systemd handoff.
set -u
power=/sys/class/power_supply
get() { cat "$power/$1" 2>/dev/null || echo -1; }
while :; do
    temp=$(get battery/temp)
    level=$(get battery/capacity)
    online=$(get usb/online)
    IFS=. read -r uptime _ </proc/uptime
    if (( temp >= 430 || (level >= 0 && level <= 5 && online == 0 && uptime > 30) )); then
        echo "Battery limit reached. Requesting shutdown."
        /usr/bin/systemctl poweroff
    fi
    sleep 3
done
