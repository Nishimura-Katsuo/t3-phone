#!/t3/bin/sh
set -eu
export PATH=/t3/bin:/usr/sbin:/usr/bin:/sbin:/bin
umask 077
mkdir -p /run/wpa_supplicant
profile=${1:-/etc/t3/wifi.conf}
sed -e '/^[[:space:]]*ctrl_interface=/d' -e '/^[[:space:]]*update_config=/d' \
    "$profile" >/run/wifi.conf
if [ -f /etc/t3/installed ] && [ -x /t3/network.sh ]; then
    exec /bin/bash /t3/network.sh
fi
wpa_supplicant -B -Dnl80211 -iwlan0 -c/run/wifi.conf -C/run/wpa_supplicant \
    -P/run/wpa.pid -f/run/wpa.log
(
    until [ "$(cat /sys/class/net/wlan0/carrier 2>/dev/null)" = 1 ]; do sleep 1; done
    exec udhcpc -i wlan0 -p /run/udhcpc.pid -s /t3/dhcp.sh -f -t 5 -T 2 -A 3
) </dev/null >/run/udhcpc.log 2>&1 &
