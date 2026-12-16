#!/usr/bin/env bash
# Prepare a private Ubuntu 24.04 tool directory. No host apt install or sudo.
set -euo pipefail
base="$HOME/.local/state/t3-phone/gpu"
archive=$(realpath "$1")
echo "bac2bca9121897a2b8162e79636b50ac998fca799c8e6cf914edd85962babdf0  $archive" | sha256sum -c -
mkdir -p "$base/packages" "$base/sysroot"
cd "$base"
if [[ ! -d mesa-26.1.2 ]]; then tar -xf "$archive"; fi
if [[ ! -e .venv/bin/python ]]; then uv venv --python /usr/bin/python3 .venv; fi
uv pip install --python .venv/bin/python meson==1.12.1 mako==1.4.3 pyyaml==6.0.5 packaging==26.4 ply==3.11
for pkg in g++-13-aarch64-linux-gnu libstdc++-13-dev-arm64-cross glslang-tools bison flex m4; do
    if ! compgen -G "packages/$pkg"'_*.deb' >/dev/null; then
        (cd packages && apt-get download "$pkg")
    fi
    files=(packages/"$pkg"_*.deb)
    [[ ${#files[@]} == 1 ]] || { echo "Ambiguous package $pkg"; exit 1; }
    dpkg-deb -x "${files[0]}" sysroot
done
if [[ ! -e sysroot/usr/aarch64-linux-gnu/lib ]]; then
    ln -s /usr/aarch64-linux-gnu/lib sysroot/usr/aarch64-linux-gnu/lib
fi
