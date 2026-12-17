"""Operate the already-installed phone over pinned USB SSH, or its Wi-Fi IP."""
import argparse
import hashlib
import http.client
import io
import ipaddress
import json
import os
from pathlib import Path
import re
import shlex
import subprocess as sp
import tarfile
import tempfile
from urllib.parse import quote

import device

BASE = Path(__file__).resolve().parents[1]
ROOT = BASE.parents[1]
UI = ROOT / "shell" / "ui"
SERVICES = (
    "kms.h", "usb.sh", "init.c", "debian/boot.h", "debian/provision.sh", "debian/wifi.sh",
    "debian/dhcp.sh", "debian/network.sh", "debian/openssh.sh", "debian/t3-install.sh",
    "debian/hardware.sh", "debian/systemd/05-bramble-devices.rules",
    "debian/systemd/10-bramble.link", "debian/systemd/20-bramble.network",
    "debian/systemd/t3-display.service", "debian/systemd/t3-hardware.service",
    "debian/systemd/link.sh", "debian/systemd/t3-link.path", "debian/systemd/t3-link.service",
    "debian/systemd/phone-journal.conf", "debian/systemd/phone-sysctl.conf",
    "debian/systemd/phone-wpa.conf", "debian/systemd/phone-resolved.conf",
    "debian/systemd/t3-board.service", "debian/systemd/t3-lan-filter.service",
    "debian/systemd/t3-power.service", "debian/systemd/t3-phone.target",
    "debian/systemd/phone-logind.conf", "debian/systemd/phone-user.conf",
    "debian/systemd/phone-system.conf", "debian/systemd/t3code-path.conf", "debian/systemd/install.sh",
    "debian/systemd/power-control.sh", "debian/systemd/lan-filter.sh",
    "debian/systemd/power-monitor.sh", "shell/seat.c", "shell/webkit.c",
    "shell/wire.h", "shell/motion.h", "shell/power.h", "shell/display.sh", "shell/readback.c",
    "shell/app.h", "shell/appview.h", "shell/t3-view.py", "shell/t3-input.js",
    "shell/mic-seat.h", "shell/mic-web.h",
    "gpu/bridge.c", "gpu/probe.c", "gpu/turnip.json",
    "audio/prepare", "audio/order", "audio/mic-switch", "audio/start", "audio/pixel.pa",
    "audio/t3-audio-map.service", "audio/pixel-audio.service", "audio/pixel-pulse.service",
    "audio/mapper/LICENSE", "audio/mapper/bramble.patch", "audio/mapper/build.sh",
    "audio/vendor.sha256", "audio/install.sh", "audio/README.md",
    "debian/test-development.sh", "shell/test_motion.c", "shell/test_power.c", "shell/test_shell.py", "shell/PHONE-GUIDE.md",
    "shell/check.sh",
    "camera/size.h", "shell/viewfinder.h", "shell/pattern.c",
)
SUFFIXES = {".css", ".js", ".svg", ".html", ".webp", ".png", ".woff2"}


def bundle(ui_only):
    paths = [] if ui_only else [BASE / name for name in SERVICES]
    for file in sorted(UI.iterdir()):
        if file.suffix not in SUFFIXES:
            continue
        if file.is_symlink() or not file.is_file() or not re.fullmatch(r"[a-zA-Z0-9_-]+\.[a-z0-9]+", file.name):
            raise ValueError(f"Unsupported UI path: {file.name}")
        paths.append(file)
    if UI / "index.html" not in paths:
        raise ValueError("Missing index.html")
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w:gz") as archive:
        for path in paths:
            if path.is_symlink() or not path.is_file():
                raise ValueError(f"Expected a regular source file: {path.name}")
            data = path.read_bytes()
            if path.suffix not in {".png", ".webp", ".woff2"}:
                data = data.replace(b"\r\n", b"\n")
            if path.parent == UI:
                name = path.name if ui_only else "shell/ui/" + path.name
            else:
                name = path.relative_to(BASE).as_posix()
            info = tarfile.TarInfo(name)
            info.mode, info.size = 0o644, len(data)
            archive.addfile(info, io.BytesIO(data))
    return buf.getvalue()


def connection(wlan=None, hid=False):
    args = device.trial.ssh_args()
    if wlan:
        address = str(ipaddress.IPv4Address(wlan))
        return args[:-3] + ["-p", "22", "root@" + address]
    if not hid:
        args[-2] = "ProxyCommand=python devices/bramble/debian/winusb.py"
    return args


def login(args, command=None, *, as_phone=False):
    if not as_phone:
        return args + ([command] if command else [])
    if command:
        return args + ["exec su - phone -c " + shlex.quote(command)]
    return args[:-1] + ["-t", args[-1], "exec su - phone"]


def deploy(action):
    if action not in {"ui", "build", "install"}:
        raise ValueError("Unexpected action")
    ui_only = action == "ui"
    data = bundle(ui_only)
    digest = hashlib.sha256(data).hexdigest()
    # The editable tree belongs to the development user. Never extract to it as root.
    upload = f"""set -eu
umask 022
dir=$(mktemp -d .stage.XXXXXXXX)
trap 'rm -rf -- "$dir"' EXIT
cat >"$dir/code.tar.gz"
echo "{digest}  $dir/code.tar.gz" |sha256sum -c -
tar -xzf "$dir/code.tar.gz" --no-same-owner -C "$dir"
rm "$dir/code.tar.gz"
"""
    guard = "set -e; test -e /etc/t3/installed; grep -aq Bramble /sys/firmware/devicetree/base/model; "
    if ui_only:
        script = guard + """cd /srv/t3-shell
exec setpriv --reuid=phone --regid=phone --init-groups --reset-env /bin/bash -c "$(cat <<'UPDATE'
""" + upload + """for file in "$dir"/*; do mv -fT "$file" "./$(basename "$file")"; done
echo "UI updated"
UPDATE
)"
"""
    else:
        script = guard + """umask 022; mkdir -p /opt/t3-phone; cd /opt/t3-phone
""" + upload + """cp -R "$dir"/. .
/bin/bash debian/provision.sh """ + action
    return script, data


def providers():
    """Run the complete, verified installer under the service account."""
    data = (BASE / "debian/providers.sh").read_bytes().replace(b"\r\n", b"\n")
    digest = hashlib.sha256(data).hexdigest()
    install = f"""set -eu
umask 077
file=$(mktemp .providers.XXXXXXXX)
trap 'rm -f -- "$file"' EXIT
cat >"$file"
echo "{digest}  $file" | sha256sum -c -
/bin/bash "$file"
"""
    cmd = ("set -e; test -f /etc/t3/installed; "
           "grep -aq Bramble /sys/firmware/devicetree/base/model; cd /home/phone; "
           "exec setpriv --reuid=phone --regid=phone --init-groups --reset-env "
           "/bin/bash -c " + shlex.quote(install))
    return cmd, data


def camera_bundle(dest):
    """Bundle generated artifacts without importing camera software on the host."""
    local = ROOT / "local"
    files = {
        "runtime.tar.gz": local / "camera/runtime.tar.gz",
        "modules.tar.gz": local / "camera-mod.tar.gz",
        "new/run.sh": BASE / "camera/run.sh",
        "new/size.h": BASE / "camera/size.h",
        **{"new/" + name: local / "camera" / name
           for name in ("t3-camera", "libt3camboard.so", "libt3pixel.so")},
    }
    with tarfile.open(fileobj=dest, mode="w") as tar:
        for name, source in files.items():
            if not source.is_file() or source.is_symlink() or not source.stat().st_size:
                raise ValueError(f"Missing camera input {source}. See devices/bramble/camera/README.md")
            with source.open("rb") as f:
                info = tarfile.TarInfo(name)
                info.size, info.mode = source.stat().st_size, 0o644
                if name.endswith((".sh", ".h")):
                    raw = f.read().replace(b"\r\n", b"\n")
                    info.size = len(raw)
                    tar.addfile(info, io.BytesIO(raw))
                else:
                    tar.addfile(info, f)
    dest.seek(0)
    checksum = hashlib.file_digest(dest, "sha256").hexdigest()
    dest.seek(0)
    script = (BASE / "camera/install.sh").read_text(encoding="utf-8")
    return f"/bin/bash -c {shlex.quote(script)} install-camera {checksum}"


def tunnel(args, port, *, pair=False):
    if not 1024 <= port <= 65535:
        raise ValueError("Choose a local port between 1024 and 65535")
    cmd = args[:-1] + ["-T" if pair else "-NT", "-o", "ExitOnForwardFailure=yes",
                       "-o", "ServerAliveInterval=15", "-o", "ServerAliveCountMax=3",
                       "-L", f"127.0.0.1:{port}:127.0.0.1:3773", args[-1]]
    if pair:
        # Ask the existing T3 account for a link only after SSH binds the local port.
        # Keep the same connection open for USB, which has just one stream per bridge.
        # The CLI writes directly to the user's terminal. Never put the token in argv.
        issue = ("/home/phone/.local/bin/t3 auth pairing create --ttl 5m --label Pixel-PC "
                 f"--base-url http://127.0.0.1:{port} && exec /bin/cat >/dev/null")
        cmd.append("set -e; test -e /etc/t3/installed; cd /home/phone/Projects; "
                   "exec setpriv --reuid=phone --regid=phone --init-groups --reset-env "
                   "env HOME=/home/phone LANG=C.UTF-8 XDG_RUNTIME_DIR=/run/user/$(id -u phone) "
                   "PATH=/home/phone/.local/bin:/usr/local/bin:/usr/bin:/bin "
                   "/bin/sh -c " + shlex.quote(issue))
    return cmd


def desktop_url(wlan):
    if not wlan:
        raise ValueError("Specify --wlan with the phone's Wi-Fi IPv4 address.")
    ip = ipaddress.IPv4Address(wlan)
    if ip.is_loopback or ip.is_unspecified or ip.is_multicast:
        raise ValueError("Desktop pairing needs the phone's Wi-Fi address.")
    return f"http://{ip}:3773"


def desktop_link(base, response):
    # Never pass untrusted CLI output to a Windows URL handler.
    try:
        link = json.loads(response)["pairUrl"]
    except (ValueError, KeyError, TypeError):
        raise ValueError("T3 did not return a pairing link.") from None
    if not isinstance(link, str) or not re.fullmatch(re.escape(base) + r"/pair#token=[A-Za-z0-9_-]+", link):
        raise ValueError("T3 returned an unexpected pairing address.")
    return link, "t3code://pair?pairingUrl=" + quote(link, safe="")


def desktop(args, wlan, print_link):
    base = desktop_url(wlan)
    # Verify the actual LAN endpoint against the server reached over pinned SSH
    # before minting anything. A previous browser pairing uses another session.
    path = "/.well-known/t3/environment"
    remote = sp.check_output(args + ["curl -fsS --max-time 4 http://127.0.0.1:3773" + path],
                             cwd=ROOT, timeout=18)
    expected = json.loads(remote).get("environmentId")
    connection = http.client.HTTPConnection(wlan, 3773, timeout=5)
    try:
        connection.request("GET", path)
        response = connection.getresponse()
        if response.status != 200 or not expected or json.load(response).get("environmentId") != expected:
            raise ValueError("The LAN endpoint does not match the phone's T3 server.")
    except (OSError, http.client.HTTPException):
        raise SystemExit("Cannot reach the phone directly. Check the IPs and run lan on.") from None
    finally:
        connection.close()
    issue = ("set -e; test -f /etc/t3/installed; cd /home/phone/Projects; "
             "exec setpriv --reuid=phone --regid=phone --init-groups --reset-env "
             "env HOME=/home/phone LANG=C.UTF-8 XDG_RUNTIME_DIR=/run/user/$(id -u phone) "
             "/home/phone/.local/bin/t3 auth pairing create --ttl 5m --label Pixel-Desktop "
             f"--base-url {base} --json")
    result = sp.check_output(args + [issue], cwd=ROOT, timeout=25)
    link, native = desktop_link(base, result)
    if print_link:
        print("Paste this private link into T3 Code on this PC within five minutes.")
        print(link)
        return
    try:
        os.startfile(native)
    except (AttributeError, OSError):
        raise SystemExit("Cannot open T3 Code. Use desktop --print-link in a private terminal.") from None
    print(f"Sent {base} to T3 Code. Confirm the Pixel in the desktop app.")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    link = p.add_mutually_exclusive_group()
    link.add_argument("--wlan", metavar="IP", help="Use Wi-Fi SSH instead of WinUSB")
    link.add_argument("--hid", action="store_true", help="Use the slow USB HID recovery link")
    sub = p.add_subparsers(dest="action", required=True)
    shell = sub.add_parser("ssh", help="Interactive SSH or one quoted command")
    shell.add_argument("--phone", action="store_true", help="Log into the T3 service account")
    shell.add_argument("command", nargs="?")
    sub.add_parser("install", help="Install packages and stage a guarded systemd boot")
    sub.add_parser("confirm-service", help="Confirm a working systemd boot and install T3 as phone")
    sub.add_parser("providers", help="Install pinned Codex, Claude Code and Antigravity CLIs as phone")
    sub.add_parser("build", help="Rebuild native shell and update startup scripts")
    sub.add_parser("ui", help="Push the local UI files and trigger a live reload")
    sub.add_parser("camera", help="Install the private camera bundle without opening a sensor")
    forward = sub.add_parser("tunnel", help="Forward local T3 Code over SSH until Ctrl+C")
    forward.add_argument("--port", type=int, default=13773, help="PC loopback port (default 13773)")
    forward.add_argument("--pair", action="store_true", help="Print a private one-time T3 pairing link")
    pair = sub.add_parser("desktop", help="Open a private Wi-Fi pairing invitation in T3 Code")
    pair.add_argument("--print-link", action="store_true", help="Print the private link instead of opening T3")
    sub.add_parser("lan", help="Allow this Wi-Fi PC or return to loopback only").add_argument(
        "mode", choices=("on", "off"))
    sub.add_parser("status", help="Read service and display status")
    sub.add_parser("screen", help="Save the active panel as a local PNG").add_argument("png", type=Path)
    a = p.parse_args()
    args = connection(a.wlan, a.hid)
    opts = {"cwd": ROOT, "check": True}
    if a.action == "ssh":
        sp.run(login(args, a.command, as_phone=a.phone), **opts)
    elif a.action == "confirm-service":
        data = (BASE / "debian/systemd/confirm.sh").read_bytes().replace(b"\r\n", b"\n")
        sp.run(args + ["/bin/bash -s"], input=data, timeout=75, **opts)
    elif a.action == "desktop":
        desktop(args, a.wlan, a.print_link)
    elif a.action == "lan":
        if a.mode == "on":
            desktop_url(a.wlan)
        data = (BASE / "debian/lan.sh").read_bytes().replace(b"\r\n", b"\n")
        sp.run(args + ["/bin/bash -s -- " + a.mode], input=data, timeout=75, **opts)
    elif a.action == "providers":
        script, data = providers()
        sp.run(args + [script], input=data, timeout=4500, **opts)
    elif a.action == "camera":
        with tempfile.TemporaryFile() as data:
            script = camera_bundle(data)
            sp.run(args + [script], stdin=data, timeout=600, **opts)
    elif a.action == "tunnel":
        cmd = tunnel(args, a.port, pair=a.pair)
        if a.pair:
            print("Open the private /pair link below on this PC within 5 minutes. "
                  "Leave this window open. Press Ctrl+C to disconnect.", flush=True)
        else:
            print(f"Forwarding http://127.0.0.1:{a.port} to the phone. Press Ctrl+C to stop.", flush=True)
        try:
            sp.run(cmd, **opts)
        except KeyboardInterrupt:
            pass
    elif a.action == "screen":
        data = sp.check_output(args + ["/usr/local/libexec/t3-readback"], cwd=ROOT, timeout=90)
        if not data.startswith(b"\x89PNG\r\n\x1a\n"):
            raise RuntimeError("No PNG returned")
        a.png.write_bytes(data)
    elif a.action == "status":
        cmd = """set -e
uname -srmo; date; uptime
ip -brief addr show dev wlan0 || :
if [ -d /run/systemd/system ]; then
    echo "T3 service: $(su - phone -c 'systemctl --user is-active t3code.service')"
    echo "T3 boot: $(su - phone -c 'systemctl --user is-enabled t3code.service')"
    loginctl show-user phone -p Linger || :
fi
curl -sS --max-time 2 -o /dev/null -w 'T3 Code HTTP %{http_code}\\n' http://127.0.0.1:3773/ || :
if curl -fsS --max-time 2 http://127.0.0.1:3773/api/auth/session | grep -Fq remote-reachable; then
    if [ -r /etc/t3/desktop-lan ]; then
        read -r client device </etc/t3/desktop-lan
        if [ "$device" != "$(cat /run/wlan-ip 2>/dev/null)" ]; then
            echo 'T3 LAN address changed or Wi-Fi is down. Recheck the address before running lan on.'
        else
            echo "T3 desktop http://$device:3773 (allowed PC $client)"
            set -- $SSH_CONNECTION
            if [ "$3" = "$device" ] && [ "$1" != "$client" ]; then
                echo 'This PC has a different address. Run lan on to update access.'
            fi
        fi
    fi
else
    echo 'No direct LAN listener. T3 Connect and the SSH tunnel are independent.'
fi
if [ -p /run/t3-display/control ] && timeout 2 sh -c 'echo stats >/run/t3-display/control'; then
    sleep .15
    cat /run/t3-display/stats || echo 'Display starting'
else
    echo 'Display stopped or unavailable'
fi
"""
        sp.run(args + [cmd], timeout=30, **opts)
    else:
        script, data = deploy(a.action)
        sp.run(args + [script], input=data, timeout=1200 if a.action == "install" else 90, **opts)


if __name__ == "__main__":
    try:
        main()
    except sp.CalledProcessError as error:
        # User-supplied SSH commands and deployment scripts can be sensitive.
        raise SystemExit(error.returncode) from None
    except sp.TimeoutExpired:
        raise SystemExit("Phone command timed out. Check the connection and service state.") from None
    except ValueError as error:
        raise SystemExit(str(error)) from None
