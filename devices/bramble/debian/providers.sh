#!/bin/bash
# Optional, pinned Linux ARM64 provider tools. Run only as the T3 account.
# No remote install scripts, account setup, profile edits or model requests.
set -euo pipefail
umask 077
test "$(id -un)" = phone
test "$(dpkg --print-architecture)" = arm64
test "$HOME" = /home/phone
base=$HOME/.local/share/t3-phone
bin=$HOME/.local/bin
mkdir -p "$base" "$bin"
cd "$base"
exec 9>"$base/.providers.lock"
flock -n 9 || { echo "Provider installer already running" >&2; exit 1; }
work=$(mktemp -d "$base/.providers.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT

provider() {
    local name=$1 version=$2 url=$3 checksum=$4 entry=$5
    local dir="$base/$name-$version" link="$bin/$name" payload="$work/payload"
    local existing
    if [ -e "$link" ] || [ -L "$link" ]; then
        existing=$(readlink "$link" || true)
        case "$existing" in
            "$base/$name-"*/"$entry") ;;
            *) echo "Leaving existing $link alone" >&2; return 1 ;;
        esac
    fi
    if [ ! -e "$dir" ]; then
        echo "Fetching $name $version for Linux arm64"
        if [ -f "$dir.tgz" ] && [ ! -L "$dir.tgz" ]; then
            cp -- "$dir.tgz" "$payload"
        else
            curl -q -fsSL --proto '=https' --proto-redir '=https' --connect-timeout 15 \
                --max-time 480 --retry 2 "$url" -o "$payload"
        fi
        if [ "${#checksum}" -eq 128 ]; then
            echo "$checksum  $payload" | sha512sum --check --status
        else
            echo "$checksum  $payload" | sha256sum --check --status
        fi
        mkdir "$work/new"
        case "$name" in
            codex)
                # Keep the complete upstream tree, including the helper binaries.
                tar -xzf "$payload" --no-same-owner --strip-components=3 \
                    -C "$work/new" package/vendor/aarch64-unknown-linux-musl
                test -s "$work/new/codex-package.json"
                ;;
            claude) mv "$payload" "$work/new/claude" ;;
            agy) tar -xzf "$payload" --no-same-owner -C "$work/new" antigravity ;;
            *) return 1 ;;
        esac
        chmod 755 "$work/new/$entry"
        printf '%s\n' "$checksum" >"$work/new/.verified"
        mv -T "$work/new" "$dir"
        rm -f -- "$payload"
    fi
    test "$(cat "$dir/.verified")" = "$checksum"
    test -x "$dir/$entry"
    ln -s "$dir/$entry" "$work/current"
    mv -Tf "$work/current" "$link"
    echo "Installed $name $version"
}

provider codex 0.178.0 \
    https://registry.npmjs.org/@openai/codex/-/codex-0.178.0-linux-arm64.tgz \
    8162b46c4e431956e38a14b0a7f802eb48a111d131f92772b61d6647cc688f31642c88c6db8a8ffb9c0a1cf0a6d7cff262fb9d40a89ecb4cfd2b10be66c63991 bin/codex
provider claude 2.1.345 \
    https://downloads.claude.ai/claude-code-releases/2.1.345/linux-arm64/claude \
    15c947b38f057fae24a172a02f236e5d08dab8377f2c7b152c41905f59975ac1 claude
provider agy 1.5.31 \
    https://storage.googleapis.com/antigravity-public/antigravity-cli/1.5.31-6688508300099584/linux-arm/cli_linux_arm64.tar.gz \
    1d9356f01104f43ad851009ad0afd28edf909fe8e3d217469714841a44e38f788617468fa46990b95a53d3e56b7fe3602b76dc8781364215ddd6d498cd1527b9 antigravity
