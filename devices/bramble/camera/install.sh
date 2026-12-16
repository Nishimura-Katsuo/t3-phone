#!/bin/bash
# Runs over pinned SSH. The receiver verifies the complete bundle before
# using anything from it. No sensor is opened during installation.
set -euo pipefail
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
umask 022
test "$(id -u)" = 0
test -f /etc/t3/installed
test "$(uname -r)" = 4.19.278-g7b0944645172-ab10812814
grep -aq 'Bramble' /sys/firmware/devicetree/base/model
test -x /t3/native/linker64
test -x /usr/local/libexec/t3-seat
test ! -e /etc/t3/camera-enabled
test "$1" != ""
cd /opt/t3-phone
stage=$(mktemp -d .camera.XXXXXXXX)
cleanup() {
    if [ -d "$stage/old" ] && [ ! -e camera ]; then mv -T "$stage/old" camera; fi
    rm -rf -- "$stage"
}
trap cleanup EXIT
cat >"$stage/bundle"
echo "$1  $stage/bundle" | sha256sum -c -
mkdir "$stage/new" "$stage/new/modules"
tar -xf "$stage/bundle" -C "$stage" --no-same-owner
tar -xzf "$stage/runtime.tar.gz" -C "$stage/new" --no-same-owner
tar -xzf "$stage/modules.tar.gz" -C "$stage/new/modules" --no-same-owner
test -s "$stage/new/lib64/libgooglecamerahwl_impl.so"
test -s "$stage/new/lib64/hw/camera.lito.so"
test -s "$stage/new/modules/load"
test -s "$stage/new/CAMERA_ICP.elf"
chmod 755 "$stage/new/"{run.sh,t3-camera,rlsservice}
if ! id camhal >/dev/null 2>&1; then
    useradd -r -U -d /nonexistent -s /usr/sbin/nologin camhal
fi
test "$(id -u camhal)" != 0
test "$(id -g camhal)" = "$(getent group camhal | cut -d: -f3)"
install -d -m 755 /vendor/lib64 /system/lib64 /lib/firmware
test -d /data || mkdir -m 700 /data
exec 9>/run/t3-camera.lock
flock -n 9 || { echo "Close Camera before updating its runtime" >&2; exit 1; }
test ! -f /run/t3-display/camera-active
install -m 644 "$stage/new/CAMERA_ICP.elf" /lib/firmware/.CAMERA_ICP.new
mv -fT /lib/firmware/.CAMERA_ICP.new /lib/firmware/CAMERA_ICP.elf
if [ -d camera ]; then mv -T camera "$stage/old"; fi
mv -T "$stage/new" camera
echo "Installed the bramble camera files. Camera remains disabled."
