#!/bin/sh
# Also usable if a first-boot systemd trial fell back to the board init.
set -eu
action=$(basename "$0")
if [ -d /run/systemd/system ]; then
    case "$action" in
        bootloader) exec /usr/bin/systemctl reboot --reboot-argument=bootloader ;;
        reboot|poweroff) exec "/usr/sbin/$action" "$@" ;;
    esac
fi
if [ "$#" -ne 0 ]; then
    echo "$action: arguments require a normal Debian boot" >&2
    exit 2
fi
case "$action" in
    reboot) kill -TERM 1 ;;
    poweroff) kill -USR1 1 ;;
    bootloader) kill -USR2 1 ;;
    *) exit 2 ;;
esac
