#!/bin/bash
# On the Pixel as the unprivileged phone user. The upstream self-contained
# archive includes the client assets, runtime and native helper for this CPU.
set -euo pipefail
test "$(id -un)" = phone
test "$(dpkg --print-architecture)" = arm64
umask 077
# Bootstrap a fresh phone. Once installed, use "t3 update" so the CLI and
# the managed user service move together, even on a newer nightly.
if [ -x "$HOME/.local/bin/t3" ]; then
    exec "$HOME/.local/bin/t3" --version
fi
version=0.1.17-nightly.20261216.6303
file=t3-$version-linux-arm64.tar.gz
hash=4b3e20dea60624af3b89cb07b1e02eed001c1e35199dabd85ffc3a0a888c8d4e
base=$HOME/.t3/runtime/versions
mkdir -p "$base" "$HOME/.local/bin" "$HOME/Projects"
cd "$base"
if [ ! -x "$version/t3" ]; then
    temp=$(mktemp -d "$base/.install.XXXXXXXX")
    trap 'rm -rf -- "$temp"' EXIT
    curl -fLsS --retry 3 --connect-timeout 12 --max-time 360 \
        "https://github.com/pingdotgg/t3code/releases/download/v$version/$file" -o "$temp/$file"
    echo "$hash  $temp/$file" |sha256sum -c -
    mkdir "$temp/new"
    tar xzf "$temp/$file" --strip-components=1 -C "$temp/new"
    "$temp/new/t3" --version
    printf '%s\n' "$version" >"$temp/new/.install-complete"
    mv -T "$temp/new" "$base/$version"
fi
ln -sfn "$base/$version/t3" "$HOME/.local/bin/t3"
"$HOME/.local/bin/t3" --version
