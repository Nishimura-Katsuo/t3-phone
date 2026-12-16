#!/bin/bash
# Export a fresh copy of the staged Debian tree with board support and SSH.
# The private Wi-Fi profile is provisioned after extraction, never packed.
set -euo pipefail
ram=$1
stage=$2
out=$3
state=$HOME/.local/state/t3-phone
[ "$stage" = "$state/debian/root" ]
[ -f "$stage/etc/debian_version" ]
[ -f "$ram/init" ]
work=$(mktemp -d "$state/debian/pack.XXXXXXXX")
trap 'sudo -n rm -rf -- "$work"' EXIT
root=$work/root
mkdir "$root"
sudo -n rsync -aH --exclude='/dev/*' --exclude='/run/*' --exclude='/tmp/*' \
    --exclude='/var/log/*' "$stage/" "$root/"
sudo -n rsync -a --chown=root:root "$ram/t3" "$ram/root" "$ram/vendor" "$root/"
sudo -n rsync -a --chown=root:root "$ram/lib/firmware/" "$root/usr/lib/firmware/"
sudo -n install -m755 "$ram/init" "$root/usr/local/sbin/t3-init"
sudo -n install -m644 "$ram/system/etc/mdev.conf" "$root/etc/mdev.conf"
sudo -n install -d -m755 "$root/etc/t3" "$root/t3/gpu" "$root/var/lib/tqftpserv"
sudo -n install -m755 "$state/gpu/render" "$state/gpu/libvulkan_freedreno.so" "$root/t3/gpu/"
sudo -n install -m644 "$state/gpu/tile.spv" "$root/t3/gpu/"
sudo -n ln -sfn /run/resolv.conf "$root/etc/resolv.conf"
sudo -n ln -sfn /usr/local/sbin/t3-init "$root/usr/sbin/init"
sudo -n chroot "$root" /bin/sh -e <<'ROOT'
echo t3-bramble >/etc/hostname
printf '127.0.0.1 localhost\n127.0.1.1 t3-bramble\n::1 localhost ip6-localhost\n' >/etc/hosts
printf 'LABEL=T3_DEBIAN / ext4 defaults,noatime,errors=remount-ro 0 1\n' >/etc/fstab
echo 'bramble / Debian arm64' >/etc/t3/installed
chmod 700 /root /root/.ssh
chmod 600 /root/.ssh/authorized_keys /t3/host
for name in reboot poweroff bootloader; do
    case "$name" in
        reboot) sig=TERM ;;
        poweroff) sig=USR1 ;;
        bootloader) sig=USR2 ;;
    esac
    printf '#!/bin/sh\nkill -%s 1\n' "$sig" >"/usr/local/sbin/$name"
    chmod 755 "/usr/local/sbin/$name"
done
test ! -e /etc/t3/wifi.conf
test -x /sbin/init
test -x /t3/bin/sh
dpkg --audit
dpkg --print-architecture
ROOT
sudo -n tar --numeric-owner --format=gnu -cf - -C "$root" . | pigz -3 >"$out/rootfs.tar.gz.tmp"
mv "$out/rootfs.tar.gz.tmp" "$out/rootfs.tar.gz"
cd "$out"
sha256sum rootfs.tar.gz |tee rootfs.sha256
du -h rootfs.tar.gz
