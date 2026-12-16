#!/usr/bin/env bash
# Cross-compile the Linux KGSL variant of Turnip outside the source checkout.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
cd "$HOME/.local/state/t3-phone/gpu"
zlib="${T3_ARM_ZLIB:-$HOME/.local/state/t3-phone/debian/root/usr/lib/aarch64-linux-gnu/libz.so.1}"
export PATH="$PWD/.venv/bin:$PWD/sysroot/usr/bin:$PATH"
export BISON_PKGDATADIR="$PWD/sysroot/usr/share/bison"
export M4="$PWD/sysroot/usr/bin/m4"
cat >cross.ini <<EOF
[binaries]
c = 'aarch64-linux-gnu-gcc'
cpp = ['aarch64-linux-gnu-g++-13', '-B/usr/aarch64-linux-gnu/bin/', '-B/usr/lib/gcc-cross/aarch64-linux-gnu/13/', '-B/usr/aarch64-linux-gnu/lib/', '-isystem', '/usr/aarch64-linux-gnu/include']
ar = 'aarch64-linux-gnu-ar'
strip = 'aarch64-linux-gnu-strip'
pkg-config = 'pkg-config'
[properties]
needs_exe_wrapper = true
pkg_config_libdir = '$PWD/sysroot/usr/lib/aarch64-linux-gnu/pkgconfig'
[host_machine]
system = 'linux'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'
EOF
meson setup --reconfigure --cross-file cross.ini --wrap-mode=nofallback build mesa-26.1.2 \
    --buildtype=release -Dplatforms= -Dgallium-drivers= -Dvulkan-drivers=freedreno \
    -Dfreedreno-kmds=kgsl -Dglx=disabled -Degl=disabled -Dgbm=disabled \
    -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Dllvm=disabled \
    -Dshader-cache=disabled -Dexpat=disabled -Dxmlconfig=disabled \
    -Dzlib=disabled -Dzstd=disabled -Dvideo-codecs= -Dbuild-tests=false \
    -Dcpp_link_args="-Wl,--no-as-needed,$zlib,--as-needed" \
    -Ddisplay-info=disabled -Dtools= >configure.log 2>&1 || { tail -30 configure.log; exit 1; }
ninja -C build -j6 src/freedreno/vulkan/libvulkan_freedreno.so >build.log 2>&1 || {
    grep -E 'FAILED:|error:|^ninja:|undefined reference' build.log | head -35
    exit 1
}
cp build/src/freedreno/vulkan/libvulkan_freedreno.so .
aarch64-linux-gnu-strip --strip-unneeded libvulkan_freedreno.so
readelf -d libvulkan_freedreno.so | grep NEEDED
glslangValidator -V "$here/tile.comp" -o tile.spv
aarch64-linux-gnu-gcc -std=gnu11 -Wall -Wextra -Werror -Os -s -Imesa-26.1.2/include \
    "$here/render.c" -o render -ldl
cp -L "$zlib" libz.so.1
aarch64-linux-gnu-gcc -Wall -Wextra -Werror -Os -s "$here/scanout.c" -o "$here/../../../local/scanout"
