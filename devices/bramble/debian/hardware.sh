#!/t3/bin/sh
# Shared by the temporary radio test and the installed system. All calibration
# writes stay in RAM. No Android framework, RIL, cellular attach or SIM setup.
set -eu
export PATH=/t3/bin:/usr/sbin:/usr/bin:/sbin:/bin
umask 077
say() { echo "$(cut -d' ' -f1 /proc/uptime) $*"; }
wait_node() {
    i=0
    until [ -e "$1" ]; do
        [ "${T3_MANAGED_BOOT:-0}" = 1 ] || mdev -s
        i=$((i+1))
        [ "$i" -lt 18 ] || { say "missing $1"; return 1; }
        sleep 1
    done
}
part() {
    grep -qx "PARTNAME=$2" "/sys/class/block/$1/uevent" &&
        [ -b "/dev/$1" ] || { say "unexpected partition $1"; exit 1; }
}
native() {
    name=$1
    shift
    LD_LIBRARY_PATH=/t3/native LD_PRELOAD=/t3/native/libt3board.so \
        /t3/native/linker64 /t3/native/"$name" "$@" >"/run/$name.log" 2>&1 &
    echo $! >"/run/$name.pid"
}
mkdir -p /run/t3-pil/modem /run/radio /run/wpa_supplicant /run/t3-firmware \
    /run/radio/efs /run/radio/wifi /mnt/vendor/persist/hvdcp_opti /data/vendor/wifi/cnss_daemon \
    /data/vendor/firmware/wifi /dev/socket /var/lib/tqftpserv
# The hardware RTC starts in 1970. Establish a floor before the network is up.
if [ "$(date +%s)" -lt "$(cat /t3/epoch)" ]; then date -u -s "@$(cat /t3/epoch)"; fi
wait_node /dev/qg
wait_node /dev/qg_battery
native hvdcp_opti
say "gauge started"
wait_node /dev/sda12
wait_node /dev/subsys_modem
wait_node /dev/uio0
part sda12 modem_a
mount -t vfat -o ro,nodev,noexec,nosuid /dev/sda12 /run/t3-firmware
mkdir -p /run/radio/efs
for p in sdf2:modemst1 sdf3:modemst2 sdf4:fsg sdf5:fsc; do
    dev=$(echo "$p" |cut -d: -f1)
    label=$(echo "$p" |cut -d: -f2)
    part "$dev" "$label"
    ln -s "/dev/$dev" "/run/radio/efs/$label"
done
for f in /run/t3-firmware/image/modem.* /lib/firmware/*; do
    ln -s "$f" "/run/radio/$(basename "$f")"
done
printf 'modem.mdt\n' >/run/t3-pil/modem/firmware
printf '/run/radio' >/sys/module/firmware_class/parameters/path
qrtr-ns -f >/run/qrtr.log 2>&1 &
sleep 1
pd-mapper >/run/pd.log 2>&1 &
rmtfs -r -P -o /run/radio/efs >/run/rmtfs.log 2>&1 &
tqftpserv >/run/tftp.log 2>&1 &
sleep 1
say "services started"
wait_node /dev/ipa
echo 1 >/dev/ipa
say "ipa started"
# Opening the subsystem device takes a reference on its firmware. Hold it.
( exec 7</dev/subsys_modem; echo ready >/run/modem; exec sleep 2147483647 ) &
sleep 2
native cnss-daemon -n -l
say "wifi firmware helper started"
sleep 4
[ "${T3_MANAGED_BOOT:-0}" = 1 ] || mdev -s
say "loading wlan"
insmod /t3/wlan.ko
say "wlan loaded"
wait_node /sys/class/net/wlan0
ip link set wlan0 up
say "wlan ready"
if [ "${T3_MANAGED_BOOT:-0}" != 1 ] && [ -s /etc/t3/wifi.conf ]; then
    exec /t3/bin/sh /t3/wifi.sh
fi
