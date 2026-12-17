#!/bin/bash
# Test a source bundle offline in a disposable, unprivileged Linux environment.
set -euo pipefail
[[ $(id -u) != 0 && ${T3_OFFSCREEN_TEST:-} == 1 ]] || {
    echo 'Run in an isolated non-root test environment with T3_OFFSCREEN_TEST=1.' >&2
    exit 1
}
cd "$(dirname "$0")/.."
ui=$PWD/shell/ui
if [[ ! -d "$ui" ]]; then ui=$(realpath ../../shell/ui); fi
test -s "$ui/index.html"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export HOME="$work" XDG_RUNTIME_DIR="$work" PIXEL_CPU_ONLY=1 GIO_USE_VFS=local
export WEBKIT_DISABLE_COMPOSITING_MODE=1 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
compile() {
    gcc -O2 -Wall -Wextra -Werror -Wformat=2 -D_FORTIFY_SOURCE=2 -fstack-protector-strong "$@"
}
for f in "$ui"/*.js shell/t3-input.js; do node --check "$f"; done
compile shell/test_motion.c -o "$work/motion"
"$work/motion"
compile shell/test_power.c -o "$work/power"
"$work/power"
compile shell/seat.c -o "$work/t3-seat" $(pkg-config --cflags --libs libdrm) -lyuv -ljpeg
compile shell/pattern.c -o "$work/t3-pattern"
compile shell/readback.c -o "$work/t3-readback" $(pkg-config --cflags --libs libdrm libpng)
compile -shared -fPIC -Wno-unused-function -I shell gpu/bridge.c -o "$work/bridge.so" -lGLESv2 -lEGL
compile gpu/probe.c -o "$work/probe" -lEGL -lGLESv2
compile "-DDIRECTORY=\"$ui\"" shell/webkit.c -o "$work/t3-webkit" \
    $(pkg-config --cflags --libs wpe-webkit-2.0 wpebackend-fdo-1.0 wayland-server liblz4) -lyuv
cp shell/test_shell.py "$work/"
python3 -B "$work/test_shell.py"
