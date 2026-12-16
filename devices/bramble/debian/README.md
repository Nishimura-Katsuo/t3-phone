# Installed Pixel operations

These instructions cover an installed Pixel 4a **5G** (`bramble`). Run PC commands in PowerShell from the repository root. Routine development needs neither ADB nor fastboot.

## Connect

Look up the current Wi-Fi address in **Settings → About this phone**. Replace the documentation address throughout. Verify the SSH host key through a trusted path. Use a key authorized in `/home/phone/.ssh/authorized_keys`.

~~~powershell
$ip = "192.0.2.80"
ssh "phone@$ip"
~~~

Wi-Fi uses Debian OpenSSH on port **22**. With a matching `Host` entry and `User phone` in your SSH config, plain `ssh $ip` works. The image includes sudo. Choose privileges locally. Passwordless sudo for `phone` would also give T3 and its agents root access. No personal sudoers file or SSH keys ship here.

## Run headless

Blanking the screen leaves Linux and the display service running. To run without the touch UI, first verify you can reconnect over SSH or USB. Keep an SSH session open as `phone`. Stopping the display closes the on-device views. SSH and the T3 user service run independently.

~~~sh
sudo systemctl stop t3-display
systemctl is-active ssh
systemctl --user is-active t3code
~~~

Use `sudo systemctl start t3-display` to bring the UI back. To keep it off across reboots, use `sudo systemctl disable --now t3-display`. Restore normal startup with `sudo systemctl enable --now t3-display`. If the address changes while the UI is off, use [USB recovery](#recovery-and-deployment-from-the-pc) to check the Wi-Fi lease.

## Development environment

Use Debian packages normally. Git, GCC/G++, CMake, Ninja, Python 3 with venv and pip, Node.js, npm, tmux, manuals and diagnostic tools are installed. Use a virtual environment for Python dependencies. UTF-8 and the user-local CLI directory work in login shells, single SSH commands and user services. OpenSSH supports SCP, SFTP, and local and reverse forwarding. Remote forwards bind to loopback.

~~~sh
systemctl get-default
systemctl --failed
systemctl --user status t3code
sudo journalctl -b -u ssh
networkctl status wlan0
resolvectl status wlan0
timedatectl
sudo zramctl
~~~

The normal systemd target is `multi-user.target`. Enable system services with `sudo systemctl enable --now NAME` or per-user services with `systemctl --user enable --now NAME`. Debian processes `/etc/fstab`, runs cron and timers, and keeps a persistent journal capped at 128 MiB and 14 days. The packaged zram generator provides compressed RAM swap. To check the development environment as `phone`, run `bash /opt/t3-phone/debian/test-development.sh`. It makes a disposable project, uses Debian's HTTPS mirror, and checks the local T3 server.

## Recovery and deployment from the PC

The following commands use the project key. Run them from the project root.

~~~powershell
$ip = "192.0.2.80"
python devices/bramble/debian/phone.py --wlan $ip status
python devices/bramble/debian/phone.py --wlan $ip ssh --phone
~~~

The project helper's `ssh --phone` option selects the development account. Without that option, `phone.py … ssh` uses the project's root recovery key.

~~~powershell
python devices/bramble/debian/phone.py --wlan $ip ssh
python devices/bramble/debian/phone.py --wlan $ip ssh 'cat /etc/debian_version; readlink /proc/1/exe; df -h /'
~~~

With a USB data cable, omit `--wlan $ip` to use the Windows WinUSB bulk interface. If bulk is down, try the slower HID interface. Stop any tunnel using the same USB interface first. Each bridge carries one SSH connection.

~~~powershell
python devices/bramble/debian/phone.py status
python devices/bramble/debian/phone.py ssh 'cat /run/wlan-ip'
python devices/bramble/debian/phone.py --hid ssh 'tail -15 /run/boot.log'
~~~

The [Wi-Fi setup](openssh.sh) uses the existing host identity with Debian's `ssh.service`. The [link helper](systemd/link.sh) updates its Wi-Fi binding on address changes. It leaves a stopped service stopped. The USB recovery bridges use a separate loopback-only Dropbear listener. Both paths require public keys. Keep `local/id_ed25519`, `local/known_hosts` and the matching phone identity together. The project key grants **root** on the development phone.

## T3 service and Connect

T3 Code follows the **nightly** channel and runs as the `phone` account's systemd user service. The official CLI manages `~/.config/systemd/user/t3code.service`. Lingering starts the user manager at boot and keeps it alive after logout. The local display, USB and SSH have separate lifetimes. The About screen checks for a listening socket owned by `phone` on port 3773. It cannot tell you whether Connect is reachable.

Run these inside the `phone` shell. A root shell has a different home and service manager.

~~~sh
t3 service status
t3 connect status
systemctl --user is-enabled t3code.service
systemctl --user is-active t3code.service
~~~

Use `t3 service restart` if you need to restart the server. The provider tools are on the service's PATH through a [systemd drop-in](systemd/t3code-path.conf). Keep service logs private because they can contain pairing links.

For an existing phone, run `t3 update --channel nightly` over SSH as `phone` to switch tracks. Later `t3 update` calls follow that channel. Updates restart the user service and can interrupt T3 terminals, agents and clients. Check the version with `t3 --version` and repeat the status checks above. The [bootstrap installer](t3-install.sh) pins a verified nightly archive for new phones and leaves existing launchers alone.

The tested configuration used T3 Connect with direct LAN access disabled. Its local listener was `127.0.0.1:3773`. Connect can take a little longer to become reachable while the phone gets a Wi-Fi lease and sets its clock. Check `t3 connect status` after the network comes up.

The local [T3 view](../shell/README.md#local-t3-session) can pair automatically. The swipe lock has no PIN. Review this before adding accounts.

## Optional direct Wi-Fi pairing

For direct pairing on a trusted network, enable access from this PC first. The About screen's `127.0.0.1` label refers to its local endpoint. Use the Wi-Fi row for the remote IP.

In PowerShell, `lan on` configures the filter and enables the direct listener. Then `desktop` checks the server identity over both pinned SSH and Wi-Fi, creates a five-minute, one-use link as `phone` and passes it to the registered T3 Code app.

~~~powershell
$ip = "192.0.2.80"
python devices/bramble/debian/phone.py --wlan $ip lan on
python devices/bramble/debian/phone.py --wlan $ip desktop
~~~

Confirm the Pixel address if prompted. Select the Pixel environment in the desktop app before opening **Settings → Providers**. A browser session and a desktop pairing are separate. You can close PowerShell after the invitation opens. If the app URL handler is unavailable, add `--print-link` and paste the full private link into **Add pairing link** in the desktop app. Keep the link out of chat, screenshots and logs.

### Network scope and DHCP changes

In LAN mode, T3 listens on the wildcard address and the local SSH forward keeps working. The [filter unit](systemd/t3-lan-filter.service) loads before the `phone` user manager. Only the selected pair of IPv4 addresses on `wlan0` can reach port 3773 from outside the phone. Without a configured pair, the filter blocks all external connections to that port. If the filter fails, T3 skips startup while other user services and login remain available. Inspect `sudo systemctl status t3-lan-filter.service`. Once the filter is healthy, run `systemctl --user start t3code`. Direct HTTP lacks transport encryption and an allowed client still needs to authenticate.

For a fresh install or a changed address, set `$ip` to the Pixel's current Wi-Fi address, then run the first command below from the intended PC. Run the second command to turn off LAN access. The commands can restart T3 and interrupt active work. They leave the display and SSH running.

~~~powershell
python devices/bramble/debian/phone.py --wlan $ip lan on
python devices/bramble/debian/phone.py --wlan $ip lan off
~~~

The helper derives both addresses from the pinned Wi-Fi SSH connection and stores them in the root-only file `/etc/t3/desktop-lan`. This survives restarts. Use `lan off` over USB too, by omitting `--wlan $ip`. Changing an IP can also require a fresh pairing invitation. The public T3 environment descriptor is available under `/.well-known/t3/environment`. A healthy LAN server reports `remote-reachable` at `/api/auth/session`. An unauthenticated client still needs to pair.

## Use a browser through an SSH tunnel

For first-time setup, pair the PC browser with the server on the phone. From a private PowerShell window on this PC, use the current IP from Settings → About this phone.

~~~powershell
python devices/bramble/debian/phone.py --wlan $ip tunnel --pair
~~~

1. Open the full `http://127.0.0.1:13773/pair#token=…` link from the terminal in a trusted browser on **this PC** within five minutes. Keep the terminal open. The link grants access to the phone's development environment. Keep it out of chat, logs and screenshots.
2. Use **Set up** on the Welcome screen or **Settings → Providers** in the paired T3 client. Sign in only to the providers you want. If offered, use **Another device** for Codex. For Claude and Antigravity, follow the browser prompt and enter any completion code directly in T3.
3. The tunnel runs the pairing command as the server account, `phone`. Sign in as that account to keep provider credentials available to T3. See [provider tools](#provider-tools) before storing credentials on this development device.

For subsequent connections in the same browser profile, use the ordinary tunnel. Pair again only for a new browser, expired link or lost or revoked pairing. Close a previous tunnel on the same port first.

~~~powershell
python devices/bramble/debian/phone.py --wlan $ip tunnel
~~~

Leave the terminal open and use [T3 Code on this PC](http://127.0.0.1:13773/). Ctrl+C closes the forward. If that local port is busy, append `--port 13774` and use that port consistently for pairing and future connections. For USB, omit `--wlan $ip` from either example. The forward listens only on PC loopback and targets the phone's loopback address. It works in both T3 network modes. The status command checks HTTP reachability without opening a session.

## Provider tools

The reference installation used Codex 0.178.0, Claude Code 2.1.345 and Antigravity CLI 1.5.31 on the running server's PATH. All three passed offline version checks with temporary home directories as user `phone`. Codex app-server help, Claude stream options and Antigravity ACP help were available. A linked T3 session later ran work on the phone. Each additional provider still needs its own account setup and end-to-end check.

On a new installation after `phone.py install`, the optional command below installs pinned Linux ARM64 builds as `phone`. It verifies the downloaded bytes before extraction, keeps the complete Codex runtime and refuses to replace an independent installation. The phone needs working DNS, HTTPS and enough free storage. The tested tools occupy about 1 GiB total. This step does not restart the server, copy desktop credentials or sign in.

~~~powershell
python devices/bramble/debian/phone.py --wlan $ip providers
~~~

Use the paired T3 client's provider settings to sign in when needed. See the upstream instructions for [Codex](https://github.com/pingdotgg/t3code/blob/main/docs/user/providers-codex.md), [Claude Code](https://github.com/pingdotgg/t3code/blob/main/docs/user/providers-claude.md) and [Antigravity](https://github.com/pingdotgg/t3code/blob/main/docs/user/providers-antigravity.md). The phone has an unlocked bootloader and unencrypted storage. Review that risk before putting real accounts on it.

## Edit or recover the display

Use the [current editing guide](../shell/PHONE-GUIDE.md). Initial provisioning creates `~/AGENTS.md` only when absent, so a phone's copy can predate the current UI. Preserve any local instructions. See the [display guide](../shell/README.md) for the renderer, private captures and tests.

~~~powershell
python devices/bramble/debian/phone.py --wlan $ip ui
python devices/bramble/debian/phone.py --wlan $ip build
~~~

- `ui` uploads the editable web files as user `phone` and triggers a reload. It replaces matching names and leaves unrelated files alone. Compare on-device edits against `shell/ui/` first. See [sharing source safely](../../../docs/PRIVACY.md#sync-from-a-device).
- `build` recompiles the native programs, updates service scripts and preserves the existing live UI tree. It leaves current processes running. It needs the packages in [provision.sh](provision.sh), including `liblz4-dev`. The `install` subcommand is for initial provisioning or refreshing those dependencies.
- For a broken edit, correct the source and push `ui` again. A useful independent check is `python devices/bramble/debian/phone.py --wlan $ip ssh 'tail -20 /run/t3-display/display.log'`. Review logs privately.
- After a native rebuild, restart just the UI when ready for a **brief display interruption**. This loses transient app state and returns to the lock screen. Skip this step when [running headless](#run-headless).

~~~sh
sudo systemctl restart t3-display
~~~

## Lost connection

1. If the display service is running, tap once or press Power to wake the screen. Open Settings → About this phone for the current IP. While connected, tap **Reconnect** and then **Confirm** within 3.2 seconds to request reassociation. When offline, a single tap requests it immediately. Give DHCP time to finish and open a fresh SSH session.
2. If Wi-Fi fails, connect USB and try bulk, then HID. Check `journalctl -b -u wpa_supplicant -u systemd-networkd -u t3-link -u ssh`, `/run/hardware.log` and `/run/wlan-ip`. Debian uses `/etc/wpa_supplicant/wpa_supplicant-wlan0.conf` (root only), [networkd](systemd/20-bramble.network) and resolved. On USB, `wpa_cli -i wlan0 reassociate` can restore a lost link. This may interrupt active LAN sessions. The installed recovery init retains the original `/etc/t3/wifi.conf`, [network supervisor](network.sh) and [DHCP hook](dhcp.sh). Its log is `/run/network.log`.
3. If the display alone repeatedly crashes, setting `/etc/t3/native-panel` before a clean reboot selects the simple diagnostic panel on the following boot. Remove that marker and reboot to return to WPE. Use `sudo systemctl reboot` or `sudo systemctl poweroff` from `phone` for an orderly shutdown. The root recovery shell also supports `/usr/local/sbin/reboot` and `/usr/local/sbin/poweroff`. Avoid a forced restart while storage is active.
4. If the initramfs cannot identify, check or mount the Debian volume, it can stay in RAM recovery. Connect USB and inspect `/run/boot.log`, `readlink /proc/1/exe` and `/proc/mounts` before considering repairs. Normal PID 1 is `/usr/lib/systemd/systemd`. The installed fallback uses `/usr/local/sbin/t3-init` and provides board access without the T3 user service. In RAM recovery, PID 1 is `/init` and Wi-Fi credentials are unavailable.
5. If normal startup is impossible, hold Volume Down during restart to reach the bootloader. On a host with matching private recovery inputs, `python devices/bramble/debian/device.py boot --profile system` checks the pinned device, slot and local image before a temporary boot. The system image will still try to mount a recognized Debian root. This is not a factory restore. Stop on a device, slot or image mismatch. Keep the bootloader unlocked.

## First service installation on a newly provisioned Pixel

Skip this section on an installed phone. After the first Debian boot, use `phone.py install` over SSH to install dependencies and stage the [board units](systemd/install.sh). Keep a USB data cable available. Reboot and run `confirm-service` from the PC **within 180 seconds of the trial boot** once SSH is available. Use the current Wi-Fi IP or omit `--wlan $ip` for USB.

~~~powershell
python devices/bramble/debian/phone.py --wlan $ip install
python devices/bramble/debian/phone.py --wlan $ip ssh /usr/local/sbin/reboot
# After the phone comes back online
python devices/bramble/debian/phone.py --wlan $ip confirm-service
python devices/bramble/debian/phone.py --wlan $ip status
~~~

[Confirmation](systemd/confirm.sh) checks the board services, enables lingering, starts the user manager and runs `t3 service install` as `phone` if needed. It records `/etc/t3/systemd-ready` after the unit is enabled and active. A missed confirmation triggers a reboot into the installed fallback. Correct the issue there and rerun `install` to stage another trial. Normal boots have no confirmation timer.

## Build and recovery assets

A new build generates a random volume identifier in `local/debian/volume.uuid`. The boot image and formatter must agree on this value. Restore the original pin for an existing installation. Losing it is a recovery issue and generating another one can prevent booting the existing volume.

The [early boot code](boot.h) checks the partition name and size, ext4 signature, label and UUID before running `e2fsck -p`. Only a complete Debian tree proceeds through `switch_root`. Debian's standard generators and default target run after the handoff. The [board target](systemd/t3-phone.target) groups USB recovery, radio hardware, battery monitoring and the T3 LAN filter. The [hardware service](hardware.sh) mounts modem firmware read-only and starts the Qualcomm helpers. The display has its own unit. The RTC starts at the epoch. Early boot uses the later of the image timestamp and the last saved sync time. Debian's timesyncd corrects the clock over Wi-Fi.

The factory 4.19 kernel predates systemd 257's supported kernel baseline. It lacks devtmpfs, so early boot populates the initial nodes and a [udev rule](systemd/05-bramble-devices.rules) handles later additions and removals. A full `mdev -s` during normal use resets Debian's device permissions. Avoid it. The vendor kernel also lacks PID and user namespaces, System V IPC, POSIX message queues and autofs. Conventional Docker or rootless containers and some sandboxes cannot run here. Updating Debian packages does not replace the kernel or vendor firmware.

Keep the original `local/capture/` images, `local/original-boot.sha256` from the initial read-only capture, `local/device.sha256`, authorized recovery files, `local/debian/volume.uuid`, `local/debian/installed.sha256` and its signed boot image. The WSL state under `~/.local/state/t3-phone/` includes the private AVB key, SSH host identity, Debian staging tree and Wi-Fi profile. Retain a private backup. Never publish generated images or vendor files.

### Rebuilding the private inputs

Start from a private backup, and check [device identity and use restrictions](../README.md#private-inputs). These stages describe the dependencies of the reference build. They require a compatible, authorized source of each component.

1. The [baseline capture](../capture.py) saves the original partition backups and checksums and pins the original boot image. The [radio capture](capture.py) records the hardware pin and checks the build, slot and SKU. Its optional `--wifi` mode assumes a pre-existing single SAE profile in the earlier development environment. It is not a general Android Wi-Fi importer. The alternative is to supply your own private `~/.local/state/t3-phone/debian/wifi.conf` in WSL, mode 0600. No Wi-Fi profile goes in source control.
2. Use the [host toolchain](../RAM-TRIALS.md#host-setup), including your own recovery key. [board.ps1](board.ps1) builds the board adapter with the Windows NDK. Under WSL, [bootstrap.sh](bootstrap.sh) stages the Debian root, [qcom.sh](qcom.sh) builds the radio helpers and the [GPU steps](../RAM-TRIALS.md#build-the-gpu-image) supply the locally built renderer. The Debian build expects these in the private state tree.
3. [make.py](make.py) checks the original inputs and adds the board programs and a per-installation volume pin. [root.sh](root.sh) packages the same pin into the Debian tree. [sign.sh](sign.sh) adds and verifies the AVB footer. The root archive contains an SSH host key and other non-public inputs. Never publish these outputs.
4. Keep recovery and installation separate. [device.py](device.py) checks the selected device and supports a temporary boot and Wi-Fi test. Verify USB recovery, storage geometry, idle partitions, image digests and the network before considering a first install. The installer's `verify` mode requires the matching RAM recovery environment. It is not an everyday health check.

[install.py](install.py) is a destructive first-install tool. Its write modes replace boot or format userdata. They have no place in a normal update. The old boot backup alone cannot recreate the erased Android userdata. See the [hardware evidence](../HARDWARE.md) and [private input requirements](../README.md#private-inputs).
