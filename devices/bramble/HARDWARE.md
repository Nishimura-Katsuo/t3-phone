# Hardware evidence

Observations from one Pixel 4a 5G (`bramble`). The [reference build](README.md) matters. This record omits serials, addresses, boot IDs, account state and locally signed image hashes.

## How the system got here

1. **Android-hosted baseline.** With Android init still running, a Debian chroot could query touch coordinates 0–1079 by 0–2339, the 1080 × 2340 DSI panel at 60 Hz, MSM DRM and KGSL. Device enumeration alone did not prove scanout.
2. **RAM-only Linux.** The stock kernel and matching modules ran a custom PID 1, touch feedback, direct KMS display and public-key SSH. One early return to fastboot exhausted slot retries on an unconfirmed slot. Booting from RAM can still affect [A/B slot metadata](https://source.android.com/docs/core/architecture/bootloader/updating). The final trials left checked partition contents unchanged. See the [RAM archive](RAM-TRIALS.md).
3. **Installed Debian.** The bootloader required an AVB footer even while unlocked. A matching developer-signed image now selects the dedicated `T3_DEBIAN` ext4 root on userdata. The initramfs verifies it, runs a filesystem check and switches root. Normal PID 1 is Debian systemd. The smaller installed init and RAM recovery remain separate fallback paths.

## Installed system

| Area | What was verified | Limits and lessons |
| --- | --- | --- |
| Boot and services | A clean reboot returned to Debian, Wi-Fi, the display and a lingering T3 user service without an interactive login. Brightness and timeout persisted. | The latest on-demand audio units still need a cold-start test. An old device kernel limits namespaces, IPC and sandboxing. |
| Access | Key-only SSH worked over USB bulk, USB HID and 5 GHz Wi-Fi. Physical cable reconnect and five independent 256 KiB transfers after reassociation passed checksum checks. | OpenSSH uses port 22 on Wi-Fi. Dropbear serves USB via loopback. A lease change requires rediscovering the address. |
| T3 | A linked desktop opened a thread and ran work on the phone. The observed server was `0.1.17-nightly.20261216.6303`. The on-device client uses an isolated loopback forward. | Direct LAN mode was also tested with a single allowed address pair. Its HTTP transport is unencrypted. A socket check alone cannot establish Connect availability. |
| Power | One 60-second USB charging sample added 23,016 µAh. The unplugged phone reported discharge and retained Wi-Fi SSH. Blanking and wake worked. | A development wake lock keeps Linux running. RAM trials showed inconsistent BMS readings during USB idle. Standby time, suspend and low-charge recovery are open. |
| Camera | A test returned 45 rear-camera buffers before a kernel fault and RCU stalls. | A forced restart was necessary. [Keep the camera disabled](camera/README.md). The torch uses separate LED control. |
| Audio | The audio DSP and ALSA capture path came up. A synthetic speech fixture reached a T3 draft. A physical level check produced a signal after both mixer settings changed. | [Audio notes](audio/README.md) distinguish signal from speech recognition. No speaker route has been verified. |

## Graphics and input

Three RAM boots each loaded 221 modules, passed a short Turnip compute test, matched all 196,608 pixels of the 768 × 256 tile in the active KMS framebuffer and recovered USB after a software rebind. Longer runs reached 1,200 dispatches. The panel also showed an initial `msm_drm` delayed-work warning seen on the Android-hosted baseline. Flips continued.

The installed display now uses Zink on Turnip for both WPE views. A working EGL probe was insufficient until the [bridge](gpu/README.md) copied the rendered page before swap. Repeated T3 Settings scrolling improved from about 12 to 40–43 fps. A simulated-seat test recorded 20 cache hits out of 20 warm transitions. The median first frame from Settings to home dropped from about 106 ms to 8 ms. Those timings exclude animation and physical presentation.

The Prism review recorded 134 touch events and checked 17 screen states in an isolated renderer. On the handset, T3 opened in dark mode without a token prompt. The keyboard reopened after dismissal and remained available after returning from Quick settings. A separate [panel readback](shell/README.md#capture-the-display) produced a 1080 × 2340 PNG. The [repeatable offscreen tests](shell/README.md#offline-tests) exercise the checked-in renderer without the panel.

## Operating limits

The 4.19 kernel lacks devtmpfs, PID and user namespaces, System V IPC, POSIX message queues and autofs. The port supplies initial device nodes and handles subsequent events through udev. A full `mdev -s` can undo Debian device permissions. Keep it out of normal startup. See [Debian recovery](debian/README.md#lost-connection) before changing init or storage.

T3's separate Chromium preview failed its sandbox check on this kernel even with the missing shared libraries installed. The temporary packages were removed. The on-device T3 client uses WPE WebKit and remained functional. Use a desktop browser through the [SSH tunnel](debian/README.md#use-a-browser-through-an-ssh-tunnel) for the web client, or use the offscreen tests above to check the phone shell.
