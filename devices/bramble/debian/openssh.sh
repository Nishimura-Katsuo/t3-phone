#!/bin/bash
# Use Debian's ssh.service with the existing USB recovery host identity.
# Always bind loopback explicitly, even before Wi-Fi has an address.
set -euo pipefail
umask 022
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
test "$(id -u)" = 0
test -e /etc/t3/installed
grep -aq Bramble /sys/firmware/devicetree/base/model
test -s /t3/host
units=/etc/systemd/system
install -d -m 755 "$units/ssh.service.d" "$units/ssh.socket.d"
# Block package post-installation startup until key-only access is configured.
printf '[Unit]\nConditionFileNotEmpty=/etc/ssh/sshd_config.d/00-t3-phone.conf\n' >"$units/ssh.service.d/10-t3-wifi.conf"
printf '[Unit]\nConditionPathExists=/etc/t3/enable-ssh-socket\n' >"$units/ssh.socket.d/10-t3-wifi.conf"
chmod 644 "$units"/ssh.{service,socket}.d/10-t3-wifi.conf
if [ -d /run/systemd/system ]; then systemctl daemon-reload; fi
if [ ! -x /usr/sbin/sshd ] || [ ! -x /usr/bin/dropbearconvert ]; then
    apt-get -o Acquire::ForceIPv4=true -o Acquire::Retries=2 --no-remove \
        --no-install-recommends -y install openssh-server dropbear-bin
fi
key=/etc/ssh/t3_host_ed25519_key
if [ ! -e "$key" ]; then
    (umask 077; dropbearconvert dropbear openssh /t3/host "$key.new")
    chmod 600 "$key.new"
    mv -fT "$key.new" "$key"
fi
original=$(dropbearkey -y -f /t3/host | awk '$1=="ssh-ed25519" {print $2}')
current=$(ssh-keygen -y -P '' -f "$key" | awk '{print $2}')
test -n "$original" && test "$original" = "$current" || { echo "Check SSH host identity" >&2; exit 1; }
conf=/etc/ssh/sshd_config.d/00-t3-phone.conf
cat >"$conf.new" <<'SSHCONFIG'
# The Pixel exposes SSH only on localhost and its current Wi-Fi lease.
ListenAddress 127.0.0.1
Include /run/t3-sshd-listen.conf
Port 22
AddressFamily inet
HostKey /etc/ssh/t3_host_ed25519_key
AllowUsers phone root
PubkeyAuthentication yes
AuthenticationMethods publickey
PasswordAuthentication no
KbdInteractiveAuthentication no
PermitRootLogin prohibit-password
UsePAM yes
AllowTcpForwarding yes
GatewayPorts no
X11Forwarding no
IPQoS none
# Bash skips .profile for a single remote command. Keep the development
# account's tools available to SSH clients without modifying root's PATH.
Match User phone
    SetEnv PATH=/home/phone/.local/bin:/usr/local/bin:/usr/bin:/bin:/usr/games
Match all
SSHCONFIG
mv -fT "$conf.new" "$conf"
install -d -m 755 /run/sshd
/usr/sbin/sshd -t
cat >/etc/profile.d/t3-phone.sh <<'PROFILE'
# A nested "su - phone" from an administrator's PAM session may lack
# the runtime directory of the already running phone user manager.
if [ "$HOME" = /home/phone ] && [ -z "${XDG_RUNTIME_DIR:-}" ] && [ "$(id -un)" = phone ]; then
    if [ -O "/run/user/$(id -u)" ] && [ -S "/run/user/$(id -u)/bus" ]; then
        export XDG_RUNTIME_DIR="/run/user/$(id -u)"
    fi
fi
PROFILE
if [ -d /run/systemd/system ]; then systemctl daemon-reload; fi
