# Pixel 4a 5G · bramble

This port targets the **5G** model on Qualcomm lito. The Pixel 4a without 5G (`sunfish`) needs a different port. Do not reuse this device's images, partition addresses or module list on another model.

The reference system boots Debian 13 arm64 on a dedicated ext4 volume. It uses the factory 4.19.278 kernel, matching vendor boot and device tree from Android 14 build `UP1A.231105.001.B2`, slot A. Android init and the Android framework are absent. The bootloader remains unlocked and userdata is unencrypted.

## Choose a task

| Task | Guide |
| --- | --- |
| SSH on port 22, systemd, T3 nightly, Connect, updates or USB recovery | [Installed system](debian/README.md) |
| Run SSH and T3 with the display service stopped | [Headless operation](debian/README.md#run-headless) |
| Edit the live UI or add a screen | [On-device guide](shell/PHONE-GUIDE.md) |
| Understand and test the seat, renderer and T3 client | [Display stack](shell/README.md) |
| Diagnose graphics, microphone or camera | [GPU](gpu/README.md) · [Audio](audio/README.md) · [Disabled camera](camera/README.md) |
| Review previous tests, caveats and open work | [Evidence](HARDWARE.md) · [Roadmap](ROADMAP.md) |
| Investigate the original Android-hosted RAM experiments | [RAM trials](RAM-TRIALS.md) |

**Do not run the first-install tool to update a working phone.** Its write modes replace boot or format userdata. A boot backup cannot restore erased personal data. The normal path for web changes is `phone.py ui`. Use `phone.py build` for the native host. Check the [access and recovery instructions](debian/README.md) first.

## Private inputs

Google documents the [factory images and their terms](https://developers.google.com/android/images#bramble) and [device binaries and their terms](https://developers.google.com/android/drivers#bramble) separately. These links identify upstream resources and restrictions. They grant no additional rights. A listed build or a matching checksum does not authorize extraction, modification or redistribution. Only proceed with inputs and operations for which you have permission. For kernel source research, see [Android's MSM kernel repository](https://android.googlesource.com/kernel/msm/) and [Android kernel releases](https://source.android.com/docs/core/architecture/kernel).

The repository contains the integration code and compatibility checks. It excludes boot images, manufacturer archives, device trees, kernel modules, HALs, firmware, calibration, Android runtime files, SDKs, keys and personal state. The two `vendor.sha256` lists describe build inputs by filename and digest. They contain no vendor payloads. See [third-party dependencies](../../docs/THIRD_PARTY.md) for tooling and notices.

The Qualcomm build fetches pinned sources for [QRTR](https://github.com/linux-msm/qrtr), [pd-mapper](https://github.com/linux-msm/pd-mapper), [tqftpserv](https://github.com/linux-msm/tqftpserv) and [rmtfs](https://github.com/linux-msm/rmtfs). See [qcom.sh](debian/qcom.sh) for revisions and the UIO adapter. The separate [audio mapper patch](audio/mapper/bramble.patch) targets [Debian's 1.0 source archive](https://packages.debian.org/source/trixie/protection-domain-mapper). Its [upstream BSD notices](audio/mapper/LICENSE) are retained verbatim. The build checks the archive and license before patching.

## Build boundaries

Run commands from the repository root. The host tools use Windows, Python 3.11+, OpenSSH and WSL Ubuntu. The [RAM guide](RAM-TRIALS.md#host-setup) describes static ARM64 tools and the hardware baseline. The [Debian guide](debian/README.md#build-and-recovery-assets) describes staging, volume identity and signing. The initial build depends on the private captures and keys from that hardware. A public checkout alone cannot make a flashable image.

~~~powershell
python -B -m unittest discover -s devices/bramble -p "test_*.py"
python -B devices/bramble/debian/phone.py --help
~~~

These commands run on the host without hardware or secrets. For Linux or WSL with Python 3.11+, native GCC and a static ARM64 cross-toolchain, run `bash devices/bramble/check-host.sh`. It also parses the shell scripts, runs the motion tests and cross-compiles both PID 1 variants and the recovery tools in a temporary directory.

Keep the original boot and recovery materials, WSL private state and `local/debian/volume.uuid` in a separate secure backup. Do not copy them into a different phone's build.
