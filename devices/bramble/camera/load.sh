#!/bin/bash
# Load the camera graph only. Never write sensor registers or partitions here.
set -eu
cd "$(dirname "$0")"
test "$(uname -r)" = 4.19.278-g7b0944645172-ab10812814
test -f /etc/t3/installed
test -e /etc/t3/camera-enabled
grep -aq 'Bramble' /sys/firmware/devicetree/base/model
while read -r driver; do
    name=$(basename "$driver" .ko |tr - _)
    [ ! -d "/sys/module/$name" ] || continue
    /t3/bin/insmod "./$driver"
done <load
/t3/bin/mdev -s
for media in /sys/class/media/media*; do
    [ -e "$media" ] || continue
    echo "$media $(cat "$media/model" 2>/dev/null || :)"
done
for video in /sys/class/video4linux/*; do
    printf '%s  %s\n' "$(basename "$video")" "$(cat "$video/name")"
done
