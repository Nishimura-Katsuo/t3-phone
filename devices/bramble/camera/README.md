# Pixel camera experiment — unresolved and disabled

The phone's primary job is to run Debian, SSH and T3 as a headless server. None of those services needs a camera. Given the risk of losing remote access, camera work was deprioritized. The experiment is kept here to document the failure and avoid repeating it.

**Keep the camera disabled on the installed phone.** During a rear-camera timing test, the stock kernel reported a list corruption fault in `cam_vsync_qmi_work` from `cam_sensor_vsync_dev`. RCU stalls followed. Touch, network and storage responsiveness degraded and normal shutdown stalled. A forced restart was needed. Debian replayed the journal and the next orderly boot reported a clean filesystem.

The provider enumerated cameras 0 and 1. The rear stream delivered 45 valid 640 × 480 buffers over 2,586 ms with no buffer errors and five outstanding requests cancelled on flush. No photo or preview pixels were saved or sent to the PC. The underlying cause remains unknown. Later UI checks used simulated camera events and a test pattern only.

## Isolation

- The normal startup path does not load the experimental camera modules. The shell hides the camera button by default. The seat, [launcher](run.sh) and [module loader](load.sh) check the opt-in flag. Leave the flag absent.
- The [installer](install.sh) stages a private runtime separately and leaves the camera disabled. It is outside the regular UI and native deployments. The continuous flashlight uses an independent LED control.
- [pixel.cpp](pixel.cpp) connects to the stock Google camera HAL. The runtime needs matching Bionic libraries, firmware, gralloc, board shims and the light-sensor service. These are specific to the verified factory image.
- Any future sensor test should start in a disposable RAM environment with recovery and kernel logging available. First investigate the timing service and driver initialization sequence. Get fresh permission before opening a physical camera.

## Offline analysis

[prepare.py](prepare.py) fetches public [AOSP headers](https://android.googlesource.com/platform/hardware/libhardware/+/refs/tags/android-14.0.0_r12/include/hardware/) into the ignored build tree. Run `wsl.exe -d Ubuntu -- python3 devices/bramble/camera/prepare.py headers`. Check the license in each header. [modules.py](modules.py) can inspect a local directory containing authorized `modules.load`, `modules.dep` and `modules.softdep` text files and print dependency order. The experiment used 57 ordered modules.

[build.ps1](build.ps1) records the Android NDK 27.3.13750724 build for the custom client and board shim. Linking the provider also requires separately authorized libraries in `local/camera/link/`. No vendor libraries, module packages, camera firmware, image extraction scripts or ready-to-run camera runtime are distributed. See [private inputs and terms](../README.md#private-inputs). A clean checkout cannot deploy the camera.
