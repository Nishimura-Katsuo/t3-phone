#!/bin/bash
# Installed Debian only. Keep key-only SSH reachable across roaming, lost
# leases and a dead supplicant, independently of the display and T3 server.
set -u
export PATH=/t3/bin:/usr/sbin:/usr/bin:/sbin:/bin
umask 077
test -f /etc/t3/installed && test -s /run/wifi.conf || exit 1
exec 7>/run/t3-network.lock
flock -n 7 || exit 0
echo $$ >/run/t3-network.pid
ctrl=/run/wpa_supplicant
wpa= dhcp= connected=0 misses=0 last_probe=0 last_retry=-30 gateway_ok=
say() { echo "$now $*" >>/run/network.log; }
alive() { [ -n "$1" ] && kill -0 "$1" 2>/dev/null; }
stop() {
    if alive "$1"; then
        kill "$1" 2>/dev/null || :
        wait "$1" 2>/dev/null || :
    fi
}
finish() {
    stop "$dhcp"
    stop "$wpa"
    rm -f /run/t3-network.pid
    exit 0
}
trap finish INT TERM
client() { timeout 4 wpa_cli -p "$ctrl" -i wlan0 "$@" >/dev/null 2>&1; }
recover() {
    say 'Requesting Wi-Fi reassociation'
    last_retry=$now
    connected=0
    misses=0
    if ! client reassociate; then
        stop "$wpa"
        wpa=
    fi
}
while :; do
    # The wall clock can jump substantially when NTP first synchronizes.
    IFS=. read -r now _ </proc/uptime
    if ! alive "$wpa"; then
        say 'Starting supplicant'
        ip link set wlan0 up || :
        wpa_supplicant -Dnl80211 -iwlan0 -c/run/wifi.conf -C"$ctrl" -P/run/wpa.pid \
            -f/run/wpa.log 7>&- </dev/null >/dev/null 2>&1 &
        wpa=$!
        last_retry=$now
        connected=0
        misses=0
    fi
    if [ -f /run/t3-wifi-retry ]; then
        rm -f /run/t3-wifi-retry
        if (( now - last_retry >= 5 )); then recover; fi
    fi
    if [ "$(cat /sys/class/net/wlan0/carrier 2>/dev/null)" != 1 ]; then
        connected=0
        if (( now - last_retry >= 45 )); then recover; fi
        sleep 2
        continue
    fi
    if ! alive "$dhcp"; then
        say 'Starting DHCP client'
        udhcpc -i wlan0 -p /run/udhcpc.pid -s /t3/dhcp.sh -f -t 5 -T 2 -A 3 \
            7>&- </dev/null >/run/udhcpc.log 2>&1 &
        dhcp=$!
        connected=1
        last_probe=$now
    elif [ "$connected" = 0 ]; then
        say 'Renewing lease after link change'
        kill -USR1 "$dhcp" 2>/dev/null || :
        connected=1
        last_probe=$now
    fi
    if (( now - last_probe >= 25 )); then
        last_probe=$now
        router=$(/usr/sbin/ip -4 route show default dev wlan0 | awk 'NR==1 && $2=="via" {print $3}')
        if [ -n "$router" ] && /usr/bin/busybox arping -q -f -c 2 -w 3 -I wlan0 "$router"; then
            misses=0
            gateway_ok=$router
            if ! alive "$(cat /run/wlan-ssh.pid 2>/dev/null)"; then
                say 'Refreshing missing SSH listener'
                kill -USR1 "$dhcp" 2>/dev/null || :
            fi
        elif [ -z "$router" ] || [ "$gateway_ok" = "$router" ]; then
            # Never cycle a healthy link solely because ARP probes are unsupported.
            ((++misses))
            if (( misses >= 3 )); then recover; fi
        fi
    fi
    sleep 2
done
