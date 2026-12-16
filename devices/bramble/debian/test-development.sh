#!/bin/bash
# Run over a normal SSH session as phone. No service restarts or package changes.
set -euo pipefail
test "$(id -un)" = phone
test "$(ps -p 1 -o comm=)" = systemd
test "$(systemctl get-default)" = multi-user.target
test "$(locale charmap)" = UTF-8
test "$XDG_RUNTIME_DIR" = "/run/user/$(id -u)"
test -S "$XDG_RUNTIME_DIR/bus"
for unit in multi-user.target network.target ssh cron systemd-udevd systemd-resolved \
            systemd-timesyncd systemd-networkd wpa_supplicant dev-sda19.device \
            sys-subsystem-net-devices-wlan0.device dev-zram0.swap; do
    systemctl is-active --quiet "$unit" || { echo "$unit inactive" >&2; exit 1; }
done
systemctl --user is-enabled --quiet t3code.service
systemctl --user is-active --quiet t3code.service
test "$(loginctl show-user phone -p Linger --value)" = yes
for tool in t3 git python3 node npm cc c++ cmake ninja tmux; do
    command -v "$tool"
done
systemd-run --user --quiet --wait --pipe --collect /bin/sh -ec \
    'test "$(id -un)" = phone && command -v t3 && test "$(locale charmap)" = UTF-8'
getent hosts "$(hostname)" >/dev/null
getent ahostsv4 deb.debian.org >/dev/null
ping -q -c 1 -W 2 127.0.0.1
curl -fsS -o /dev/null --max-time 10 https://deb.debian.org/debian/
curl -fsS -o /dev/null --max-time 5 http://127.0.0.1:3773/

work=$(mktemp -d "$HOME/.dev-test.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
cd "$work"
git init -q
cat >CMakeLists.txt <<'CMAKE'
cmake_minimum_required(VERSION 3.18)
project(smoke C CXX)
add_executable(smoke main.cpp)
CMAKE
echo 'int main() { return 0; }' >main.cpp
git add CMakeLists.txt main.cpp
git -c user.name=Smoke -c user.email=smoke@example.invalid -c commit.gpgsign=false \
    commit -qm 'Disposable build check'
cmake -S . -B build -G Ninja >/dev/null
cmake --build build
./build/smoke
python3 -m venv .venv
.venv/bin/python -m pip --version
.venv/bin/python - <<'PY'
import os, pathlib, pty, sqlite3, ssl, subprocess
assert sqlite3.connect(":memory:").execute("SELECT 42").fetchone() == (42,)
assert ssl.create_default_context().get_ca_certs()
path = pathlib.Path("test-π")
path.write_text("✓")
assert path.read_text() == "✓"
master, slave = pty.openpty()
assert os.stat(os.ttyname(slave)).st_uid == os.getuid()
assert subprocess.call(["test", "-t", "0"], stdin=slave) == 0
os.close(slave)
os.close(master)
PY
echo '{"private":true,"scripts":{"test":"node --check task.js"}}' >package.json
echo "console.log('ok')" >task.js
npm --offline --silent test
test "$(node task.js)" = ok
tmux -S "$work/socket" new-session -d -s smoke 'sleep 10'
tmux -S "$work/socket" has-session -t smoke
tmux -S "$work/socket" kill-server
echo "Development smoke test passed."
