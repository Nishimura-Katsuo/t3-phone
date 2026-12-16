#!/bin/bash
# Optional. Only run against a locally provisioned, matching audio tree.
set -euo pipefail
umask 022
cd /opt/t3-phone/audio
test "$(id -u)" = 0
test -f /etc/t3/installed
grep -aq Bramble /sys/firmware/devicetree/base/model
test "$(uname -r)" = 4.19.278-g7b0944645172-ab10812814
test "$(id -u t3view)" != 0
if [ ! -d drivers ] || [ ! -d firmware ]; then
    echo 'Private device files missing. See /opt/t3-phone/audio/README.md.' >&2
    exit 1
fi
# The firmware discovery step links everything in the directory. Require the
# exact file set, owned by root, without symlinks or writable substitutions.
test -z "$(find drivers firmware \( ! -user root -o -perm /022 -o -type l \) -print -quit)"
LC_ALL=C sort -k2 vendor.sha256 | cut -c67- | LC_ALL=C sort | \
    diff -u - <(find drivers firmware -mindepth 1 -print | LC_ALL=C sort)
sha256sum --strict --quiet -c vendor.sha256
apt-get install --no-install-recommends -y alsa-utils pulseaudio libqrtr-dev kmod \
    gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-alsa
work=$(mktemp -d .build.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
bash mapper/build.sh "$work/pd-mapper" "$@"
mv -Tf "$work/pd-mapper" pd-mapper
install -m 644 t3-audio-map.service pixel-audio.service pixel-pulse.service /etc/systemd/system/
systemctl daemon-reload
echo 'Audio units installed. Opening T3 starts audio on demand.'
