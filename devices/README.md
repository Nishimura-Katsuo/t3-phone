# Devices

| Device | Port | Current scope |
| --- | --- | --- |
| Google Pixel 4a **5G** | [bramble](bramble/README.md) | Debian boot, SSH, local T3 and a touch shell on the physical panel. See the port for experimental features and exclusions. |

## Adding a port

1. Use a new `devices/<codename>/` directory. Record the exact model, board revision where relevant, supported build and kernel, partition assumptions, input dependencies and recovery options. Keep serial numbers, per-device hashes and addresses out of the record.
2. Document where each external component comes from and what you may do with it. Keep downloaded images, vendor modules, credentials, captures and generated files outside the source tree or under ignored `local/`. Generate new identities for each device.
3. Establish recovery before changing persistent storage. If the device supports it, test a temporary boot with USB access and a timed return. Check slot metadata and verify that the original system still boots.
4. Prove the real panel, touch ranges, keys, battery reporting and USB reconnects. Verify changing frame contents and readback separately from driver enumeration. Keep a serial or USB path independent of the display.
5. Bring up the root filesystem, time, DNS, Wi-Fi, SSH and the user service. Test cold startup, unattended service recovery, cable removal and display failure. Keep destructive provisioning separate from routine updates.
6. Reuse the [shared interface](../shell/README.md). Supply the board's state and bounded actions in its native adapter. Document viewport, layout insets, display pacing and hardware fallback. Leave unverified features disabled.

Each port should have its own build entry points, dependency notes, tests, observed results and known limitations. Move code into a shared directory when a second port can use it without carrying board-specific assumptions.
