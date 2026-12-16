#!/bin/bash
# Change direct Wi-Fi access through the official T3 service. Keep the
# account's Connect configuration and the separate USB/SSH path intact.
set -euo pipefail
umask 077
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
test -e /etc/t3/installed
grep -aq Bramble /sys/firmware/devicetree/base/model
systemctl is-active --quiet t3-lan-filter.service
su - phone -c 'systemctl --user is-enabled --quiet t3code.service'
file=/etc/t3/desktop-lan
exec 8>/run/t3-lan.lock
flock -w 5 8
policy() {
    curl -fsS --max-time 2 http://127.0.0.1:3773/api/auth/session 2>/dev/null |
        grep -Fq "\"policy\":\"$1\""
}
case "$1" in
    on)
        read -r client _ device port <<<"$SSH_CONNECTION"
        test "$port" = 22
        test "$device" = "$(cat /run/wlan-ip)"
        ip -4 route get "$client" | grep -Fq " dev wlan0 "
        printf '%s %s\n' "$client" "$device" >"$file.new"
        mv -fT "$file.new" "$file"
        desired=remote-reachable
        flag=--lan
        ;;
    off)
        rm -f -- "$file"
        desired=loopback-browser
        flag=--no-lan
        ;;
    *) exit 2 ;;
esac
systemctl reload t3-lan-filter.service
if ! policy "$desired"; then
    # T3 can print private pairing details during setup.
    su - phone -c "t3 up $flag --yes" >/run/t3-lan-setup.log 2>&1 ||
        { echo "T3 setup failed. Inspect /run/t3-lan-setup.log privately." >&2; exit 1; }
fi
for unused in {1..60}; do
    if policy "$desired"; then
        echo "T3 service ready ($desired)"
        exit 0
    fi
    sleep .5
done
echo "Check t3 service status in the phone account." >&2
exit 1
