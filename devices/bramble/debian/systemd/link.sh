#!/bin/bash
# networkd owns addresses, routes and DNS. The panel and sshd only need to
# know when the Wi-Fi address changes. Never start a stopped SSH service.
set -eu
umask 022
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
if [ -e /run/t3-wifi-retry ]; then
    rm -f /run/t3-wifi-retry
    timeout 5 wpa_cli -i wlan0 reassociate || echo 'Wi-Fi reassociation unavailable' >&2
fi
lease=$(ip -4 -o address show dev wlan0 scope global 2>/dev/null |
        awk 'NR==1 { split($4, addr, "/"); print addr[1] }')
conf=/run/t3-sshd-listen.conf
if [ -n "$lease" ]; then
    if [ "$(cat /run/wlan-ip 2>/dev/null)" = "$lease" ] &&
        grep -qxF "ListenAddress $lease" "$conf" 2>/dev/null; then exit 0; fi
    printf 'ListenAddress %s\n' "$lease" >"$conf.new"
    mv -fT "$conf.new" "$conf"
    echo "$lease" >/run/wlan-ip.new
    mv -fT /run/wlan-ip.new /run/wlan-ip
elif [ -e "$conf" ] || [ -e /run/wlan-ip ]; then
    rm -f "$conf" /run/wlan-ip
else
    exit 0
fi
if systemctl is-active --quiet ssh.service; then
    systemctl reload ssh.service
fi
