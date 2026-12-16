# Display acceleration on bramble

Two different paths use the Adreno 620.

- The early RAM trial runs the [Vulkan compute test](render.c). It checks changing shader output and compares a displayed region with the expected pixels.
- The installed shell and T3 view use Mesa Zink on Turnip through KGSL. [The supervisor](../shell/display.sh) grants the renderer accounts access to `/dev/kgsl-3d0` and checks a rendered pixel with [the EGL probe](probe.c). If the probe fails, the display can run in software. A seat crash also triggers a software retry.

The GPU could render correct colors and still show a black panel. With this WPE shared-memory backend the useful buffer must be read **before EGL swap**. The [bridge](bridge.c) hooks the libepoxy swap entry point and copies BGRA into shared pages. The app alternates full-resolution pages. The native seat handles KMS, row copies and transitions. WebKit still uses CPU for JavaScript and layout. Recheck this path after Mesa, libepoxy or WPE changes.

[The build scripts](../RAM-TRIALS.md#build-the-gpu-image) produce the private `/t3/gpu/libvulkan_freedreno.so` input used by [turnip.json](turnip.json). A normal native build compiles the bridge and probe. The driver itself is outside the repository.

On an installed phone, open T3 and check both renderers locally with `sudo grep 'Pixel compositor' /run/t3-display/display.log`. For a software-only session use `sudo touch /run/t3-gpu-off` followed by `sudo systemctl restart t3-display`. To restore the default, remove just that marker and restart the display again. Restarting closes the open views.

Measured Settings scrolling improved from roughly 12 to 40–43 frames per second in a repeated gesture test. Use frame completion times for comparisons. A delayed display counter during a drag once suggested a freeze even when frames were arriving.
