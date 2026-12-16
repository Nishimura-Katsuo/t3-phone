#!/bin/bash
# Install the board units and stage one guarded boot into Debian's service manager.
# The T3 user unit is created by the upstream CLI after a successful boot.
set -euo pipefail
umask 022
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
test "$(id -u)" = 0
test -f /etc/t3/installed
test "$(dpkg --print-architecture)" = arm64
grep -aq Bramble /sys/firmware/devicetree/base/model
cd "$(dirname "$0")/../.."
test -x /usr/lib/systemd/systemd
test -e /usr/lib/systemd/user/dbus.socket
test -e /usr/lib/aarch64-linux-gnu/security/pam_systemd.so
test -x /usr/sbin/iptables-legacy-restore
test -x /usr/lib/systemd/systemd-networkd
test -x /usr/lib/systemd/systemd-resolved
test -x /usr/lib/systemd/systemd-timesyncd
test -x /usr/bin/udevadm
uid=$(id -u phone)
test "$uid" -gt 0
sd=debian/systemd
units=/etc/systemd/system
sbin=/usr/local/sbin
dest=$(mktemp -d "$sbin/.t3-init.XXXXXXXX")
trap 'rm -rf -- "$dest"' EXIT
gcc -Os -s -Wall -Wextra -Werror -static -DT3_DEBIAN -o "$dest/t3-init" init.c
for file in usb.sh debian/{hardware,network,dhcp,wifi}.sh "$sd"/*.sh; do bash -n "$file"; done
systemd-analyze verify --man=no "$sd"/*.service "$sd"/*.target "$sd"/*.path
udevadm verify "$sd"/*.rules
install -d -m 755 "$units/user@$uid.service.d" /etc/systemd/{system,logind}.conf.d \
    /etc/systemd/user/t3code.service.d /etc/systemd/network /etc/systemd/journald.conf.d \
    /etc/systemd/resolved.conf.d /etc/udev/rules.d /etc/sysctl.d \
    "$units/wpa_supplicant.service.d"
install -m 644 "$sd"/*.service "$sd"/*.target "$sd"/*.path "$units/"
install -m 644 "$sd"/*.rules /etc/udev/rules.d/
install -m 644 "$sd"/*.link "$sd"/*.network /etc/systemd/network/
install -m 644 "$sd/phone-wpa.conf" "$units/wpa_supplicant.service.d/20-phone.conf"
install -m 644 "$sd/phone-sysctl.conf" /etc/sysctl.d/90-t3-phone.conf
install -m 644 "$sd/phone-journal.conf" /etc/systemd/journald.conf.d/20-phone.conf
install -m 644 "$sd/phone-resolved.conf" /etc/systemd/resolved.conf.d/20-phone.conf
install -d -m 2755 -o root -g systemd-journal /var/log/journal
systemd-tmpfiles --create --prefix /var/log/journal
if [ ! -s /etc/locale.conf ]; then printf 'LANG=C.UTF-8\n' >/etc/locale.conf; fi
# The service account owns this file. Never follow user-controlled links as root.
setpriv --reuid=phone --regid=phone --init-groups --reset-env /bin/sh -ec '
    umask 077
    mkdir -p "$HOME/.config/environment.d"
    file=$HOME/.config/environment.d/50-t3-phone.conf
    if [ ! -e "$file" ]; then
        echo "PATH=$HOME/.local/bin:/usr/local/bin:/usr/bin:/bin" >"$file"
    fi
'
# Import the original recovery profile once. Leave later Debian edits intact.
profile=/etc/wpa_supplicant/wpa_supplicant-wlan0.conf
if [ ! -s "$profile" ]; then
    test -s /etc/t3/wifi.conf
    (umask 077
     printf 'ctrl_interface=/run/wpa_supplicant\nupdate_config=0\n' >"$dest/wpa"
     sed -e '/^[[:space:]]*ctrl_interface=/d' -e '/^[[:space:]]*update_config=/d' \
         /etc/t3/wifi.conf >>"$dest/wpa")
    install -m 600 "$dest/wpa" "$profile"
fi
install -m 644 "$sd/phone-user.conf" "$units/user@$uid.service.d/20-phone.conf"
install -m 644 "$sd/t3code-path.conf" /etc/systemd/user/t3code.service.d/20-phone.conf
install -m 644 "$sd/phone-logind.conf" /etc/systemd/logind.conf.d/20-phone.conf
install -m 644 "$sd/phone-system.conf" /etc/systemd/system.conf.d/20-phone.conf
for file in usb.sh debian/{hardware,network,wifi,dhcp}.sh "$sd"/{link,lan-filter,power-monitor}.sh; do
    target=/t3/$(basename "$file")
    install -m 755 "$file" "$target.new"
    mv -fT "$target.new" "$target"
done
for command in reboot poweroff bootloader; do
    install -m 755 "$sd/power-control.sh" "$dest/$command"
    mv -fT "$dest/$command" "$sbin/$command"
done
if [ ! -e "$sbin/t3-init.before-systemd" ]; then
    cp -p "$sbin/t3-init" "$sbin/t3-init.before-systemd"
fi
mv -fT "$dest/t3-init" "$sbin/t3-init"
# Use the normal Debian boot graph. Do not reset the user's choices on rebuilds.
if [ ! -e /etc/t3/headless-configured ]; then
    systemctl --root=/ enable t3-phone.target t3-display.service t3-link.path t3-link.service \
        wpa_supplicant.service systemd-networkd.service systemd-resolved.service \
        systemd-timesyncd.service ssh.service cron.service
    systemctl --root=/ set-default multi-user.target
fi
systemd-analyze verify --man=no multi-user.target t3-phone.target t3-display.service \
    t3-link.path t3-link.service wpa_supplicant.service "user@$uid.service"
if [ -d /run/systemd/system ]; then
    systemctl daemon-reload
    if systemctl is-active --quiet t3-lan-filter.service; then
        systemctl reload t3-lan-filter.service
    fi
fi
touch /etc/t3/headless-configured
if [ ! -e /etc/t3/systemd-ready ]; then
    touch /etc/t3/systemd-once
    echo "Reboot, then run phone.py confirm-service over SSH within 180 seconds of boot."
fi
sync
