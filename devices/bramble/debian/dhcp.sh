#!/t3/bin/sh
export PATH=/t3/bin:/usr/sbin:/usr/bin:/sbin:/bin
[ "$interface" = wlan0 ] || exit 1
stop_ssh() {
    if [ -e /run/t3-sshd-listen.conf ]; then
        /usr/bin/systemctl stop ssh.service || return 1
        rm -f /run/t3-sshd-listen.conf
    elif [ -s /run/wlan-ssh.pid ]; then
        # Recovery and first boot, before OpenSSH is installed.
        kill "$(cat /run/wlan-ssh.pid)" 2>/dev/null || :
    fi
    rm -f /run/wlan-ssh.pid
}
case "$1" in
    deconfig)
        stop_ssh || exit 1
        ip -4 addr flush dev wlan0
        rm -f /run/wlan-ip /run/resolv.conf
        ;;
    bound|renew)
        prefix=$(ipcalc -p "$ip" "$subnet" |cut -d= -f2)
        [ -n "$prefix" ] || exit 1
        if ! ip -4 -o addr show dev wlan0 |grep -Fq " $ip/$prefix "; then
            ip -4 addr flush dev wlan0
            ip addr add "$ip/$prefix" dev wlan0 || exit 1
        fi
        for gateway in $router; do
            ip -4 route replace default via "$gateway" dev wlan0 && break
        done
        : >/run/resolv.conf
        for server in $dns; do
            case "$server" in *[!0-9.]*|'') continue ;; esac
            printf 'nameserver %s\n' "$server" >>/run/resolv.conf
        done
        chmod 644 /run/resolv.conf
        # The installed recovery path has no systemd-resolved. Keep its DNS
        # working without changing the installed system's resolv.conf.
        if [ ! -d /run/systemd/system ]; then
            case "$(readlink /etc/resolv.conf)" in
                */run/systemd/resolve/stub-resolv.conf)
                    mkdir -p /run/systemd/resolve
                    ln -sf /run/resolv.conf /run/systemd/resolve/stub-resolv.conf ;;
            esac
        fi
        # Bind LAN SSH only to the leased address. The USB listener is separate.
        if [ -f /run/wlan-ip ] && [ "$(cat /run/wlan-ip)" != "$ip" ]; then
            stop_ssh || exit 1
        fi
        echo "$ip" >/run/wlan-ip
        if [ -d /run/systemd/system ] && [ -f /etc/ssh/sshd_config.d/00-t3-phone.conf ]; then
            # The service requires this file. A lease renewal leaves sessions alone.
            printf 'ListenAddress %s\n' "$ip" >/run/t3-sshd-listen.conf.new &&
                mv -f /run/t3-sshd-listen.conf.new /run/t3-sshd-listen.conf &&
                /usr/bin/systemctl start ssh.service
        elif [ ! -s /run/wlan-ssh.pid ] || ! kill -0 "$(cat /run/wlan-ssh.pid)" 2>/dev/null; then
            dropbear -E -F -s -k -z -r /t3/host -P /run/wlan-ssh.pid -p "$ip:22" \
                </dev/null >>/run/wlan-ssh.log 2>&1 &
        fi
        if [ -f /etc/t3/installed ] && [ ! -d /run/systemd/system ] && [ ! -f /run/ntp-started ]; then
            touch /run/ntp-started
            ntpd -n -p 0.debian.pool.ntp.org -p 1.debian.pool.ntp.org -p 2.debian.pool.ntp.org \
                </dev/null >/run/ntp.log 2>&1 &
        fi
        ;;
esac
