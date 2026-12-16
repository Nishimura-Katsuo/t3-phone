#!/bin/bash
# Run in WSL. This builds a new, private ARM64 staging tree, never a live device.
set -euo pipefail
state=$HOME/.local/state/t3-phone/debian
mkdir -m 700 -p "$state"
cd "$state"
keyring=/usr/share/keyrings/debian-archive-keyring.gpg
keyring=${T3_KEYRING:-$keyring}
root=$state/root
mirror=https://deb.debian.org/debian
test -r "$keyring"
test -e /proc/sys/fs/binfmt_misc/qemu-aarch64
if [ ! -e "$root" ]; then
    sudo -n debootstrap --arch=arm64 --foreign --variant=minbase \
        --include=ca-certificates --keyring="$keyring" trixie "$root" "$mirror"
fi
run() {
    sudo -n chroot "$root" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin \
        HOME=/root LC_ALL=C DEBIAN_FRONTEND=noninteractive "$@"
}
if [ -e "$root/debootstrap/debootstrap" ]; then
    printf '#!/bin/sh\nexit 101\n' | sudo -n tee "$root/usr/sbin/policy-rc.d" >/dev/null
    sudo -n chmod 755 "$root/usr/sbin/policy-rc.d"
    sudo -n chroot "$root" /bin/sh /debootstrap/debootstrap --second-stage
fi
test "$(run dpkg --print-architecture)" = arm64
printf 'deb %s trixie main\ndeb %s trixie-updates main\ndeb https://deb.debian.org/debian-security trixie-security main\n' \
    "$mirror" "$mirror" | sudo -n tee "$root/etc/apt/sources.list" >/dev/null
sudo -n cp -L /etc/resolv.conf "$root/etc/resolv.conf"
run apt-get -o Acquire::Retries=3 -o Acquire::ForceIPv4=true update --error-on=any
run apt-get -o Acquire::Retries=3 -o Acquire::ForceIPv4=true install -y \
    --no-install-recommends ca-certificates wpasupplicant iw wireless-regdb \
    iproute2 procps curl ethtool kmod e2fsprogs iputils-ping busybox-static \
    openssh-client rsync nano less xz-utils logrotate
run dpkg-query -W >manifest.txt
run apt-get clean
run /bin/sh -c 'rm -f /usr/sbin/policy-rc.d; rm -rf /var/lib/apt/lists/*'
run /bin/sh -c 'cat /etc/debian_version; wpa_supplicant -v; dpkg --audit'
