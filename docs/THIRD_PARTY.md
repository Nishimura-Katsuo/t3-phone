# Dependencies and redistribution

This repository contains project source, original UI artwork, build recipes, a small upstream patch and its license. It does not include a phone image or a copy of the software it installs. References to products describe compatibility. The project is independent of their vendors.

## Obtain separately

| Component | Use and upstream reference |
| --- | --- |
| Platform and vendor software | Each [device port](../devices/README.md) identifies its own kernel, driver and firmware inputs and links to the corresponding vendor terms. AOSP code has [component-specific licenses](https://source.android.com/docs/setup/about/licenses). A vendor binary or firmware package can have entirely different restrictions. |
| Build tools | Obtain [Android SDK and NDK tools](https://developer.android.com/studio/terms) separately. [AVB](https://android.googlesource.com/platform/external/avb/) is used for local boot signing where required. Keep SDKs, downloaded headers, signing material and generated images private. |
| Linux and system tools | Refer to [Linux kernel licensing](https://docs.kernel.org/process/license-rules.html), [Debian source packages](https://sources.debian.org/), [BusyBox](https://busybox.net/license.html) and [Dropbear](https://github.com/mkj/dropbear). Check the exact source version and installed `/usr/share/doc/<package>/copyright` files. |
| Rendering and fonts | The build uses [WPE WebKit](https://wpewebkit.org/) under [WebKit's component licenses](https://webkit.org/licensing-webkit/), [Mesa](https://docs.mesa3d.org/license.html), DRM, EGL, Wayland, libyuv, libjpeg, libpng, LZ4 and system fonts. Install packages locally. No libraries or font files are vendored. |
| T3 Code | Obtain the Linux runtime and web client from [upstream releases](https://github.com/pingdotgg/t3code/releases). See the [T3 Code license](https://github.com/pingdotgg/t3code/blob/main/LICENSE) and the notices for bundled dependencies. The local display adapter talks to the installed server. It does not include the T3 codebase, logos or client build. |
| Optional coding tools | [OpenAI Codex](https://github.com/openai/codex), [Claude Code](https://code.claude.com/docs/en/setup) and [Google Antigravity](https://antigravity.google/docs/cli-overview) are separate downloads. Review each provider's current terms before installing or signing in. No account, token or entitlement ships with the project. |

The device directories document additional dependencies, including any patches and their notices. A checksum verifies bytes against a particular input. It does not grant permission to use or redistribute them.

## Artwork

The project icon and interface glyphs are project assets. The two PNGs in [the UI](../shell/ui/) are generated artwork for this interface, a wallpaper and a glass sprite sheet. They retain their signed AI provenance, including the generation timestamp and asset identifier. They contain no phone screenshots, profile data or recordings. See the [generation service terms](https://openai.com/policies/terms-of-use/). Product names in text identify the services a user can open.

## Before distributing a build

- Check each component's version, origin, rights and obligations. Keep required notices, license text and corresponding source or relinking materials where applicable. This source inventory does not establish permission to distribute a system image.
- Exclude anything without clear permission. Link to its publisher's official page and terms. Do not mirror it, repack it, include a private download URL or copy an installed runtime into a release.
- Keep any third-party license attached to the relevant patch or source. No general reuse license has been selected for this project's original work.
- Follow the [privacy checks](PRIVACY.md) for every public snapshot.
