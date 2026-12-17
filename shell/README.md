# Touch interface

The [UI](ui/) loads directly from disk in WPE WebKit. Edit the files in place. There is no package manager, browser server or bundler. A device port supplies the viewport, display host and hardware actions. The current design uses a portrait 360 × 780 CSS viewport at 3× scale. Check safe areas, touch ranges and scaling for each port.

| File | Where to make a change |
| --- | --- |
| [index.html](ui/index.html) and [style.css](ui/style.css) | Screens, controls, layout, focus feedback and the reserved scene marker |
| [app.js](ui/app.js) | Navigation, touch gestures, preferences, scene transitions and native state |
| [icons.js](ui/icons.js) and [wallpaper.js](ui/wallpaper.js) | Local vector glyphs, generated backgrounds and wallpaper selection |
| [clock.js](ui/clock.js) | Stopwatch, laps, countdown and visual alert. The timer uses an absolute deadline. |
| [notes.js](ui/notes.js) | Local notes, search, undo and migration of the earlier scratchpad |
| [keyboard.js](ui/keyboard.js) | Shared touch keyboard for notes and the T3 view |

Prism is the default. Tide, Iris, Ember and Graphite are alternatives. The artwork and deployment boundaries are described in [third-party notes](../docs/THIRD_PARTY.md). Keep notes, browser storage and T3 sessions on the device.

## Integration contract

- Use local deferred scripts. The content security policy blocks remote scripts and connections. Treat every edit as trusted application code.
- `window.shellReady` announces startup. `window.deviceState` updates fields from the host. `window.phoneAction` receives native actions. `send()` carries a fixed set of requests to the host. Render data as text and enforce allowed actions and numeric ranges in native code.
- Keep `#scene-mark` and the warm-up styles intact. IDs 1–11 are assigned, including separate locked and unlocked Quick settings and the [shutdown screen](../devices/bramble/shell/README.md#shutdown). Use 12–15 for new local scenes. Values from 16 are reserved for rendering. Keep the native cache policy and JavaScript scene map consistent.
- The local T3 view has a separate renderer and profile. The shell provides the keyboard and window controls. The app loads the installed server's client. No T3 application bundle is stored in this tree.

On the Pixel 4a 5G, see [deployment](../devices/bramble/debian/README.md#edit-or-recover-the-display), [live edits and rollback](../devices/bramble/shell/PHONE-GUIDE.md) and [offscreen tests](../devices/bramble/shell/README.md#offline-tests). On a host with Node.js, `node --check shell/ui/app.js` checks syntax without opening the UI. A normal desktop browser has no native bridge.
