#!/bin/bash
# Run over SSH once after the trial boot. No part of this runs at startup.
set -euo pipefail
test "$(id -u)" = 0
test -e /etc/t3/installed
grep -aq Bramble /sys/firmware/devicetree/base/model
test "$(readlink /proc/1/exe)" = /usr/lib/systemd/systemd
test ! -e /etc/t3/systemd-once
test -e /etc/t3/systemd-attempt || test -e /etc/t3/systemd-ready
for unit in multi-user.target t3-phone.target t3-board t3-hardware t3-power t3-lan-filter dbus systemd-logind; do
    systemctl is-active --quiet "$unit" || { echo "$unit is not active" >&2; exit 1; }
done
uid=$(id -u phone)
test "$uid" -gt 0
loginctl enable-linger phone
systemctl start "user@$uid.service"
su - phone -c '
    set -eu
    systemctl --user is-active --quiet default.target
    if ! systemctl --user is-enabled --quiet t3code.service 2>/dev/null; then
        t3 service install
    fi
    systemctl --user is-enabled --quiet t3code.service
    systemctl --user is-active --quiet t3code.service
' </dev/null
if [ ! -e /etc/t3/systemd-ready ]; then
    touch /etc/t3/systemd-ready
    sync
fi
echo "Boot confirmed. The phone account's t3code.service is enabled and active."
