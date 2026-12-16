#!/bin/bash
# The UI has its own lifetime. Neither USB SSH nor the local server waits for it.
set -eu
umask 077
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
run=/run/t3-display
install -d -m 700 -o root -g root "$run"
exec 8>"$run/lock"
flock -n 8 || exit 0
install -d -m 700 -o shellui -g shellui /run/shellui
echo $$ >"$run/supervisor.pid"
child=
stop() {
    [ -z "$child" ] || kill -TERM "$child" 2>/dev/null || :
    exit 0
}
trap stop TERM INT
failures=0
while :; do
    if [ -f "$run/paused" ]; then sleep 1; continue; fi
    # A full rescan resets modes and groups on unrelated devices. Debian's
    # udev handles hotplug. Only recovery still needs a manual scan.
    [ -S /run/udev/control ] || /t3/bin/mdev -s
    if [ ! -c /dev/dri/card0 ] || ! grep -qsx fts /sys/class/input/event*/device/name; then
        sleep 1
        continue
    fi
    if [ -e "$run/display.log" ]; then mv -f "$run/display.log" "$run/previous.log"; fi
    rm -f /run/t3-gpu-ready
    if (( failures == 0 )) && [ ! -e /run/t3-gpu-off ] &&
       [ -c /dev/kgsl-3d0 ] && [ -r /opt/t3-phone/gpu/bridge.so ] &&
       setfacl -m u:shellui:rw,u:t3view:rw /dev/kgsl-3d0 &&
       timeout -k 1 5 runuser -u shellui -- env HOME=/var/lib/shellui XDG_RUNTIME_DIR=/run/shellui \
           EGL_PLATFORM=surfaceless VK_DRIVER_FILES=/opt/t3-phone/gpu/turnip.json \
           MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink /opt/t3-phone/gpu/probe; then
        touch /run/t3-gpu-ready
    else
        echo "Using software rendering"
    fi
    started=$SECONDS
    /usr/local/libexec/t3-seat 8>&- </dev/null >"$run/display.log" 2>&1 &
    child=$!
    echo "$child" >"$run/seat.pid"
    wait "$child" || :
    child=
    rm -f "$run/seat.pid" "$run/control"
    # A broken local edit should not leave the LED lit or cause a tight crash loop.
    for led in switch_0 torch_0; do
        path=/sys/class/leds/led:$led/brightness
        if [ -w "$path" ]; then echo 0 >"$path" || :; fi
    done
    if (( SECONDS - started > 20 )); then failures=0; fi
    if (( failures < 5 )); then failures=$((failures+1)); fi
    sleep "$failures"
done
