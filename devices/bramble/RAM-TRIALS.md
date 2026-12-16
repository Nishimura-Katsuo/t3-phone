# Bramble RAM trial archive

**Historical instructions.** The development phone now boots installed Debian. Use the [installed phone guide](debian/README.md) for SSH, updates and recovery. The ADB launcher, timed return and old Android recovery steps below only apply to the earlier Android-hosted setup.

This experiment targets the unlocked Pixel 4a 5G, Android 14 build UP1A.231105.001.B2, slot A. Keep an authorized recovery path and the original boot backups private. The phone still depends on its installed bootloader, vendor boot and device tree. Never use a sunfish image.

## Run on a configured host

From the repository root in PowerShell with the installed Android-based system running, ADB authorized and a USB data cable attached:

~~~powershell
python devices/bramble/demo.py --check
~~~

This uses the local image selected by `local/image.sha256`. It rechecks the phone, asks fastboot to boot from RAM once, verifies hardware and an exact Vulkan-to-KMS frame match, and tests a software USB disconnect and reconnect. It then starts the moving waves. Allow the check to finish before tapping. A touch over the waves adds an overlay that can make the pixel comparison fail. Use `python devices/bramble/demo.py` for a demonstration without the rebind and readback tests.

Try the two crosses and Volume Up. Touching the screen moves the orange outline. Run one SSH command at a time. A new connection replaces the previous USB session.

~~~powershell
python devices/bramble/trial.py ssh 'cat /run/input.log'
python devices/bramble/trial.py ssh 'sh /t3/status.sh'
python devices/bramble/trial.py ssh 'touch /run/extend'
python devices/bramble/trial.py ssh
~~~

The trial reboots at 180 seconds of kernel uptime. Each extension gives it ten more minutes. The display and input logs live in RAM. To finish early, use `python devices/bramble/trial.py ssh 'touch /run/return'`. The prototype has a battery temperature and low-charge return path. Do not rely on this as production thermal management.

## Host setup

Windows uses Python 3.11+, OpenSSH and Android platform-tools in the default Android SDK path. WSL Ubuntu uses Python 3, an ARM64 cross GCC with static libc and Linux headers, cpio, lz4, readelf, SSH and qemu-user-static with ARM64 binfmt enabled. Point T3_ARM_TOOLS inside WSL at a directory containing static ARM64 BusyBox, Dropbear and dropbearkey. The default is `~/.local/state/t3-phone/tools/bin`. Tested versions are BusyBox 1.37.0 and Dropbear 2025.89.

For an authorized, compatible test device, review the [private input requirements](README.md#private-inputs) before using the read-only capture. This assumes an existing rooted, ADB-authorized installation. From the project root in PowerShell:

~~~powershell
python -m pip install --only-binary=:all: --no-deps --target local/python hidapi==0.16.0
python devices/bramble/capture.py
# Generate once. Keep this key on the PC.
ssh-keygen -t ed25519 -f local/id_ed25519 -C t3-phone-usb
python devices/bramble/test_bramble.py
~~~

The capture is read-only. The build checks the installed kernel, vendor_boot and DTBO against factory digests. It creates a new generic ramdisk and sets `rdinit=/init` in the temporary v3 header. The temporary file has no partition padding or AVB footer. The smoke test uses a disposable WSL chroot, loopback SSH and noninteractive sudo. Local images include the test server's host key and proprietary device files. Keep everything under local/ private. Rebuilding reuses the host key under ~/.local/state/t3-phone in WSL. The client private key stays on the PC.

### Build the GPU image

These steps use Ubuntu 24.04, uv, GCC 13, ninja, pkg-config and the existing Debian ARM64 libz under `~/.local/state/t3-phone/debian/root/usr/lib/aarch64-linux-gnu/`. The setup script extracts cross-build packages into the user's WSL state directory. It checks the [Mesa 26.1.2 archive](https://archive.mesa3d.org/mesa-26.1.2.tar.xz) before unpacking. Place the archive in ignored `local/`. Set `T3_ARM_ZLIB` to the ARM64 `libz.so.1` file if needed.

~~~powershell
wsl.exe -d Ubuntu -- bash devices/bramble/gpu/prepare.sh local/mesa-26.1.2.tar.xz
wsl.exe -d Ubuntu -- bash devices/bramble/gpu/build.sh
wsl.exe -d Ubuntu -- env T3_GPU=1 python3 devices/bramble/build.py
wsl.exe -d Ubuntu -- bash devices/bramble/smoke.sh
~~~

Omit `env T3_GPU=1` for a smaller image without the Vulkan test. The smaller image supports the plain demo and SSH. The optional `T3_TELEMETRY=1` build flag exposes diagnostic logs and touch coordinates to the connected USB host without SSH authentication. It is off by default. Read it with `python devices/bramble/report.py` only on a trusted development USB link.

## Manual one-time boot

~~~powershell
python devices/bramble/trial.py enter
# Review the bootloader output, then submit the RAM image.
python devices/bramble/trial.py boot
~~~

The commands have no flash path. ADB goes away during the trial. Windows drives a vendor-defined HID endpoint through its standard driver. OpenSSH uses a local Python ProxyCommand to exchange a single byte stream with the phone's bridge to 127.0.0.1:2222. Dropbear accepts public keys only. The host key is pinned. The bridge needs no host IP configuration, network or ADB. It is a debug link with limited throughput.

~~~powershell
python devices/bramble/check.py --gpu --rebind
python devices/bramble/trial.py ssh 'LD_LIBRARY_PATH=/t3/gpu /t3/gpu/render 100'
python devices/bramble/trial.py ssh 'touch /run/return'
~~~

## Recovery

A hung kernel may prevent the timed reboot. Hold Power to force a restart, or hold Volume Down during restart to reach the bootloader, then select Start. Verify that the phone returns to the known ADB installation. The launcher checks for a successful slot A before sending the image. If that flag is missing, stop and inspect the installed system and retry count. The headless Android installation can skip the normal boot-success callback. Never relock or erase the phone to diagnose a RAM trial.
