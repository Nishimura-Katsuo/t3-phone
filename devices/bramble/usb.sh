#!/t3/bin/sh
# One vendor-defined USB data stream to loopback SSH. Optional diagnostic
# reports use a separate read-only endpoint. Neither interface is a keyboard.
export PATH=/t3/bin
G=/sys/kernel/config/usb_gadget/t3
C=$G/configs/c.1
udc=a600000.dwc3
suffix=04

# The RAM image uses group 0 for its PTYs. Debian assigns new terminals
# to the tty group, including those opened after logging in as phone.
if [ -f /etc/t3/installed ]; then
    tty_gid=$(/usr/bin/getent group tty | /usr/bin/cut -d: -f3)
    [ -n "$tty_gid" ] && /usr/bin/mount -i -t devpts \
        -o "remount,mode=0620,gid=$tty_gid,ptmxmode=000" devpts /dev/pts ||
        echo 'Could not set Debian PTY group' >&2
fi

function_hid() {
    dir="$G/functions/hid.$1"
    mkdir -p "$dir" && echo 0 >"$dir/protocol" && echo 0 >"$dir/subclass" &&
    echo 64 >"$dir/report_length" && cat "/t3/$1.hid" >"$dir/report_desc" &&
    ln -s "$dir" "$C/hid.$1"
}

function_bulk() {
    mkdir -p "$G/functions/ffs.t3" /run/ffs &&
    mount -t functionfs t3 /run/ffs || return 1
    /t3/bulk >/run/bulk.log 2>&1 &
    bulk=$!
    for i in $(seq 1 30); do
        [ ! -e /run/ffs/ep2 ] || break
        usleep 100000
    done
    [ -e /run/ffs/ep2 ] && echo 0x0106 >"$G/bcdDevice" &&
    echo 1 >"$G/os_desc/use" && echo 0xcd >"$G/os_desc/b_vendor_code" &&
    echo MSFT100 >"$G/os_desc/qw_sign" &&
    ln -s "$C" "$G/os_desc/c.1" &&
    ln -s "$G/functions/ffs.t3" "$C/ffs.t3" || return 1
    suffix=06
}

setup() {
    mkdir -p "$G" "$C" "$C/strings/0x409" "$G/strings/0x409" || return 1
    echo 0x1d6b >"$G/idVendor" && echo 0x0104 >"$G/idProduct" &&
    echo 0x0200 >"$G/bcdUSB" && echo 0x0100 >"$G/bcdDevice" &&
    echo 'T3 Phone' >"$G/strings/0x409/manufacturer" &&
    echo 'Bramble Linux' >"$G/strings/0x409/product" &&
    echo 'USB SSH' >"$C/strings/0x409/configuration" && echo 500 >"$C/MaxPower" || return 1
    function_hid ssh || return 1
    if [ -f /t3/telemetry.sh ]; then
        function_hid status || return 1
        suffix=05
    elif [ -x /t3/bulk ]; then
        function_bulk || echo 'Bulk setup failed, using HID only'
    fi
    echo "t3-bramble-$suffix" >"$G/strings/0x409/serialnumber" &&
    echo "$udc" >"$G/UDC"
}

# In Debian the display, radio and Wi-Fi have independent systemd units.
# The recovery init has no service manager, so it still starts them here.
desktop=
if [ "${T3_MANAGED_BOOT:-0}" != 1 ] && [ -e /etc/t3/installed ] && [ -x /t3/display.sh ] && [ -x /usr/local/libexec/t3-seat ] &&
    [ -x /usr/local/libexec/t3-webkit ] && [ ! -e /etc/t3/native-panel ]; then
    /t3/display.sh </dev/null >/run/display-supervisor.log 2>&1 &
    desktop=$!
fi
(
    if [ "${T3_MANAGED_BOOT:-0}" = 1 ] && [ ! -e /etc/t3/native-panel ]; then exit 0; fi
    for delay in 3 3 5 10 15 30; do
        sleep "$delay"
        [ "${T3_MANAGED_BOOT:-0}" = 1 ] || mdev -s
        if [ -n "$desktop" ] && kill -0 "$desktop" 2>/dev/null; then continue; fi
        if [ -c /dev/dri/card0 ] && [ ! -e /run/panel-started ]; then
            touch /run/panel-started
            /t3/panel &
            echo $! >/run/panel.pid
        fi
        if [ ! -e /run/input-started ] && grep -qsx fts /sys/class/input/event*/device/name; then
            touch /run/input-started
            /t3/input >/run/input.log 2>&1 &
            echo $! >/run/input.pid
        fi
    done
) &
ip link set lo up
while [ ! -e "/sys/class/udc/$udc" ]; do sleep 1; done
if [ ! -e "$G/UDC" ]; then setup || echo 'USB setup failed'; fi
[ "${T3_MANAGED_BOOT:-0}" = 1 ] || mdev -s
if [ "${T3_MANAGED_BOOT:-0}" != 1 ] && [ -r /t3/hardware.sh ]; then
    sh /t3/hardware.sh >/run/hardware.log 2>&1 &
fi
[ ! -r /t3/telemetry.sh ] || sh /t3/telemetry.sh >/run/telemetry.log 2>&1 &
bridge= ssh=
while :; do
    if [ -z "$ssh" ] || ! kill -0 "$ssh" 2>/dev/null; then
        dropbear -E -F -s -k -r /t3/host -P /run/ssh-local.pid -p 127.0.0.1:2222 &
        ssh=$!
    fi
    if [ -z "$bridge" ] || ! kill -0 "$bridge" 2>/dev/null; then
        /t3/bridge /dev/hidg0 &
        bridge=$!
    fi
    sleep 2
done
