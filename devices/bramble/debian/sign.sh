#!/bin/bash
# ABL follows the boot chain descriptor in the stock vbmeta partition even
# when the phone is unlocked. A temporary boot.img alone has no AVB footer.
set -euo pipefail
cd "$(dirname "$0")/../../../local/debian"
state=$HOME/.local/state/t3-phone/avb
umask 077
mkdir -p "$state"
avb=$state/avbtool.py
key=$state/boot-key.pem
if [ ! -s "$avb" ]; then
    curl -fsSL --retry 3 \
      'https://android.googlesource.com/platform/external/avb/+/refs/tags/android-14.0.0_r14/avbtool.py?format=TEXT' |
      base64 -d >"$avb"
fi
echo "1f1fddd2764eba76dc659415406062251edcf2eb6b4e83b0f01d0224cd631281  $avb" |sha256sum -c -
if [ ! -s "$key" ]; then openssl genrsa -out "$key" 4096; fi
sha256sum -c system.sha256
read -r hash name <system.sha256
test "$name" = bramble-system-$(echo "$hash" |cut -c1-12).img
signed=bramble-installed-$(echo "$hash" |cut -c1-12).img
work=$(mktemp -d "$state/verify.XXXXXXXX")
trap 'rm -f "$work/boot.img"; rmdir "$work"' EXIT
cp "$name" "$work/boot.img"
python3 "$avb" add_hash_footer --image "$work/boot.img" --partition_size 100663296 \
    --partition_name boot --algorithm SHA256_RSA4096 --hash_algorithm sha256 --key "$key" \
    --rollback_index 1699142400 --salt "$hash" \
    --prop com.android.build.boot.os_version:14 \
    --prop com.android.build.boot.fingerprint:t3/bramble/bramble:14/UP1A.231105.001.B2/t3:eng/dev-keys \
    --prop com.android.build.boot.security_patch:2023-11-05
python3 "$avb" verify_image --image "$work/boot.img" --key "$key"
cmp -n "$(stat -c%s "$name")" "$name" "$work/boot.img"
cp "$work/boot.img" "$signed"
sha256sum "$signed" |tee installed.sha256
