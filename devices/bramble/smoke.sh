#!/usr/bin/env bash
# Exercise exactly the packaged ARM64 server and shell under qemu-user.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d "$HOME/.local/state/t3-phone/smoke.XXXXXXXX")
trap 'sudo -n rm -rf -- "$work"' EXIT
mkdir "$work/root"
(cd local && sha256sum -c image.sha256)
python3 - "$work/root" <<'PY'
from pathlib import Path
import subprocess, sys
from devices.bramble.build import boot_parts, LOCAL
image = LOCAL / (LOCAL/'image.sha256').read_text().split()[1]
_, rd = boot_parts(image.read_bytes())
cpio = subprocess.check_output(['lz4','-dc'], input=rd)
subprocess.run(['cpio', '-id', '--quiet', '--no-absolute-filenames'], check=True,
               input=cpio, cwd=sys.argv[1])
PY
cd "$work/root"
ln -s /system/etc etc
ln -s /system/bin bin
cd - >/dev/null
install -m 600 local/id_ed25519 "$work/key"
sudo -n chown -Rh root:root "$work/root"
for pair in null:3 random:8 urandom:9; do
    sudo -n mknod -m 666 "$work/root/dev/$(cut -d: -f1 <<<"$pair")" c 1 "$(cut -d: -f2 <<<"$pair")"
done
sudo -n chroot "$work/root" /t3/bin/sh -n /t3/usb.sh
sudo -n chroot "$work/root" /t3/bin/sh -n /t3/status.sh
sudo -n timeout 20 chroot "$work/root" /t3/bin/dropbear -E -F -s -j -k \
    -r /t3/host -p 127.0.0.1:22053 >"$work/log" 2>&1 &
runner=$!
sleep 1
result=0
timeout 12 ssh -F /dev/null -i "$work/key" -o BatchMode=yes -o IdentitiesOnly=yes \
    -o StrictHostKeyChecking=yes -o HostKeyAlias=t3-bramble \
    -o UserKnownHostsFile="$PWD/local/known_hosts" -o ConnectTimeout=4 \
    -p 22053 root@127.0.0.1 'set -e; id; test -x /init; test -x /t3/panel; test -x /t3/input; wc -l /t3/modules; echo ARM64_SSH_OK' || result=$?
cat "$work/log"
if sudo -n test -f "$work/root/var/run/dropbear.pid"; then
    pid=$(sudo -n cat "$work/root/var/run/dropbear.pid")
    if [[ $(sudo -n readlink "/proc/$pid/root") == "$work/root" ]]; then
        sudo -n kill "$pid" || :
    fi
fi
wait "$runner" || :
exit "$result"
