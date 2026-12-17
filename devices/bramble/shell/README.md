# Display stack

The display service runs independently of OpenSSH and the T3 user service. [The live editing guide](PHONE-GUIDE.md) explains how to back up the UI, add a screen and recover an edit. The source of the web files is [shell/ui](../../../shell/ui/). The live copy is `/srv/t3-shell`.

## Using the phone

- Tap or press Power to wake. The wake contact is consumed. Swipe up or tap the clock to unlock. Pull down from the top for Quick settings and swipe up from the bottom to go home.
- To turn the phone off, unlock it and tap **Shut down** in Quick settings or under **Settings → Device**. Hold the confirmation button for 1.2 seconds and release when prompted. Lift early or slide off to cancel the hold. **Cancel** or the bottom handle returns to the previous screen.
- The status bar shows battery temperature and available RAM (`MemAvailable`). Open **Settings → About this phone** for available and total RAM and disk space, power, GPU status, Wi-Fi address and the local T3 listener.
- Volume keys change brightness. Settings controls the screen timeout, motion, clock format and wallpaper.
- Notes imports the previous scratchpad and searches both titles and bodies. Tap the text to position the cursor. After confirming a deletion, use **Undo delete** before locking or deleting another note.
- Double-tap Shift for Caps Lock, hold Backspace to repeat and slide on Space to move the cursor. Hold 6 for `^`. In T3, hold Return to insert a newline. Tap the bottom handle to dismiss the keyboard, then tap the editor to reopen it.
- Clock saves the stopwatch, laps and timer locally. The countdown continues with the screen off. The visual alert appears on wake and does not ring or wake the phone.
- The torch is independent of the camera. [The camera is disabled](../camera/README.md).

## Shutdown

**Lock screen** leaves SSH and T3 running. **Shut down** asks systemd to power off the entire phone. This stops active work and disconnects remote sessions. Save your work first.

The buttons require the updated [native host and UI](../debian/README.md#edit-or-recover-the-display). The WebKit shell sends one fixed request on release. The [seat](seat.c) checks the active screen and a fresh, single-use [physical hold](power.h) before starting `systemctl poweroff`. Diagnostic touch messages cannot authorize shutdown. The swipe lock provides no authentication.

## Native boundary

1. [display.sh](display.sh) prepares the runtime. [seat.c](seat.c) owns KMS, input, backlight and other device controls. The offline shell runs as `shellui` in a private network namespace with no new privileges. [webkit.c](webkit.c) loads local files into a 360 × 780 CSS viewport at 3× scale.
2. [wire.h](wire.h) defines the messages and frame transport. WebKit paints a small scene marker. The host discards stale paints, removes the marker and passes complete frames to the seat. Keep [app.js](../../../shell/ui/app.js) and the native scene map in sync.
3. The six cached scenes cover lock, home, both Quick settings states, Settings and About. Home retains one full frame because the artwork exceeds the compressed page budget. Other cached pages use LZ4. Dynamic pages including notes and T3 are excluded. Cached status text can briefly predate the next live paint.
4. [motion.h](motion.h) interpolates drags and transitions using ARM64 NEON where available. KMS page-flip completion controls buffer reuse. The [GPU bridge](../gpu/README.md) reads the accelerated output before swap. The host can fall back to software without losing SSH.

## Local T3 session

The tile opens the installed T3 web client. [t3-view.py](t3-view.py) creates a separate `t3view` profile and network namespace, forwarding only `127.0.0.1:3773`. [appview.h](appview.h) and [t3-input.js](t3-input.js) handle app navigation and keyboard focus. The app does not receive the shell's hardware command channel. The optional [microphone](../audio/README.md) has separate capture checks.

A helper running as `phone` can issue a one-minute pairing credential through a private socket. If a session is revoked the local view can request another. To stop that, run `touch "$HOME/.t3/disable-phone-pairing"` as `phone` **before** revoking the session. The flag does not terminate an existing session. Keep credentials, browser profiles and pairing links private.

The swipe lock does not authenticate the operator. The stock kernel also lacks the namespaces needed for WebKit's regular sandbox. Treat the device as a trusted development console. Do not add untrusted browsing or grant the service account unnecessary privileges.

## Capture the display

With the display service running, wake the phone and show the intended screen. The [readback tool](readback.c) captures the active 1080 × 2340 panel as a PNG, including any visible T3 or Notes content. It refuses capture during camera preview. Keep captures private.

On the phone, run the following as `phone`. The shell opens the file under your account.

~~~sh
(
    set -eu
    umask 077
    mkdir -p "$HOME/Pictures/Screenshots"
    file=$(mktemp "$HOME/Pictures/Screenshots/Pixel-XXXXXXXX.png")
    trap 'rm -f -- "$file"' EXIT
    sudo /usr/local/libexec/t3-readback > "$file"
    trap - EXIT
    printf '%s\n' "$file"
)
~~~

Alternatively, from the repository root on the PC, use [the pinned SSH connection](../debian/README.md#recovery-and-deployment-from-the-pc) and save to the ignored `local/` directory. Choose a new filename for each capture.

~~~powershell
New-Item -ItemType Directory -Force local | Out-Null
python devices/bramble/debian/phone.py --wlan $ip screen local/panel.png
~~~

## Offline tests

Use a disposable non-root Linux environment with networking disconnected, no personal profile or hardware access, and the build dependencies from [provision.sh](../debian/provision.sh). The test disables WebKit's process sandbox inside that environment. From the repository root run the following.

~~~sh
T3_OFFSCREEN_TEST=1 bash devices/bramble/shell/check.sh
~~~

[check.sh](check.sh) checks JavaScript syntax, runs the [motion](test_motion.c) and [shutdown gesture](test_power.c) tests and builds the seat, display utilities, GPU bridge and WPE host. [test_shell.py](test_shell.py) runs the renderer against a simulated seat. It checks gestures, shutdown confirmation and cancellation, keyboard dismissal and reopening, tap versus hold on Return, Wi-Fi reconnect confirmation, brightness changes and the camera test pattern. It never calls the system manager, connects to a live T3 session, changes Wi-Fi, opens the camera or records sound.

Set `T3_BENCHMARK=1` for a separate run comparing cache timings. Both modes use software rendering and exclude physical presentation.

On real hardware, inspect `/run/t3-display/stats` and `/run/t3-display/frames` after the [status command](../debian/README.md#recovery-and-deployment-from-the-pc). Use completed frames for timing comparisons. Logs and captures may include private information. See [hardware results](../HARDWARE.md#graphics-and-input).
