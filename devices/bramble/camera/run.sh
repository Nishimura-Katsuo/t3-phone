#!/bin/bash
# Keep the vendor paths and runtime private to this mount and network namespace.
set -eu
umask 077
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
cd /opt/t3-phone/camera
test "$(id -u)" = 0
test -f /etc/t3/installed
# A stock cam_sensor_vsync_dev worker stalled CPU 0 during the first
# successful frame test. Keep the entire graph unloaded until resolved.
if [ ! -e /etc/t3/camera-enabled ]; then
    echo "Camera parked. See devices/bramble/camera/README.md." >&2
    exit 1
fi
if [ "$1" != child ]; then
    case "$*" in buffers|provider|check-rear|"preview "[012]) ;; *) exit 2 ;; esac
    exec 9>/run/t3-camera.lock
    flock -w 2 9 || exit 1
    if [ ! -d /sys/module/cam_req_mgr_late ]; then bash modules/load.sh >&2; fi
    for entry in /sys/class/video4linux/*; do
        case "$(cat "$entry/name")" in
            cam-*|cam_sync) chgrp camhal "/dev/$(basename "$entry")" ;;
        esac
    done
    chgrp camhal /dev/ion /dev/media[0-9]* /dev/kgsl-3d0 /dev/vd6281
    install -d -o root -g root -m 755 /run/t3-camera /run/t3-camera/data /run/t3-camera/data/vendor
    install -d -o camhal -g camhal -m 700 /run/t3-camera/data/vendor/camera
    exec unshare --mount --propagation private --net -- /bin/bash "$PWD/run.sh" child "$@"
fi
shift
mount --bind "$PWD/lib64" /vendor/lib64
mount --bind "$PWD/lib64" /system/lib64
mount --bind /run/t3-camera/data /data
install -d -m 755 /run/t3-camera/dev /run/t3-camera/ipc
mount --bind /dev /run/t3-camera/dev
mount -t tmpfs -o mode=755,nosuid tmpfs /dev
mount -t binder binder /run/t3-camera/ipc
nodes=()
for entry in /sys/class/video4linux/*; do
    case "$(cat "$entry/name")" in
        cam-*|cam_sync) nodes+=("/run/t3-camera/dev/$(basename "$entry")") ;;
    esac
done
for source in /run/t3-camera/ipc/{binder,vndbinder} /run/t3-camera/dev/{ion,kgsl-3d0,vd6281,ashmem,media*,null,zero,random,urandom} "${nodes[@]}"; do
    [ -c "$source" ] || continue
    dest=/dev/$(basename "$source")
    touch "$dest"
    mount --bind "$source" "$dest"
done
chmod 660 /dev/binder /dev/vndbinder
chgrp camhal /dev/binder /dev/vndbinder
ln -s /proc/self/fd /dev/fd
mount --make-private /run/t3-camera/dev
umount /run/t3-camera/dev
ulimit -c 0
# Keep a broken vendor plugin from filling the RAM filesystem with logs.
trap '' XFSZ
ulimit -f 1024
exec setpriv --reuid=camhal --regid=camhal --clear-groups --no-new-privs \
    env -i PATH=/usr/bin:/bin LANG=C HOME=/data/vendor/camera TMPDIR=/data/vendor/camera \
        LD_LIBRARY_PATH=/vendor/lib64:/vendor/lib64/hw:/vendor/lib64/egl:/vendor/lib64/camera:/vendor/lib64/camera/components \
        LD_PRELOAD="$PWD/libt3camboard.so" /t3/native/linker64 "$PWD/t3-camera" "$@"
