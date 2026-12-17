# Pixel development and UI

This is a Debian 13 arm64 development box on a Pixel 4a 5G. For UI work, start in **`~/Projects/Phone`** as `phone`. It links to `/srv/t3-shell`, the live files. The display, SSH on port 22 and T3 Code run independently.

## Edit the running UI

WPE WebKit loads `file:///srv/t3-shell/index.html` directly. There's no server, bundler or install step for web edits. Back up the live files outside the watched directory before changing them. This directory has no Git history by default.

~~~bash
cd ~/Projects/Phone
backup=$(mktemp -d "$HOME/phone-ui.XXXXXXXX")
cp -a . "$backup/"
echo "$backup"
~~~

- `index.html` holds the screens, buttons and script order. `style.css` targets 360 × 780 CSS pixels at 3× scale. Content doesn't scroll by default. Leave room for the status bar, camera cutout and bottom handle.
- `app.js` handles taps, navigation, gestures, preferences and device data. `icons.js` defines 24 × 24 SVG glyphs for `data-icon`. `wallpaper.js` paints the canvas. `prism.png` and `glass.png` are the default artwork. `clock.js` manages laps and the visual countdown. `notes.js` handles notes and search. `keyboard.js` is shared with T3.
- Save `index.html` or a top-level `.js`, `.css` or `.svg` file to reload after 250 ms. For other assets, run `touch index.html`. Reloading returns to the lock screen. Clock and notes use local storage. Leave their saved data intact. Keep the files readable by the separate `shellui` account, typically mode `0644`.
- A PC upload with `phone.py ui` replaces matching live files. Copy reviewed UI source back to the PC project’s `shell/ui/` before uploading. Exclude profiles, notes and logs. `/opt/t3-phone/shell/ui` is a deployment copy. Edits there won't appear on the display.

## Add a screen

For a small example, put this button in the Device group in `#settings`, directly before the About this phone button in `index.html`. A real button lets the shell's touch handler find it.

~~~html
<button class="row" data-do="tools"><i data-icon="terminal"></i>Tools<i class="end" data-icon="next"></i></button>
~~~

Add the destination immediately before `</main>`, alongside the other sections.

~~~html
<section class="sheet" id="tools" hidden>
  <header>
    <h1>Tools</h1>
    <button data-do="home" aria-label="Home"><i data-icon="close"></i></button>
  </header>
  <div class="row">Uptime<b class="end" data-field="uptime"></b></div>
</section>
~~~

In `app.js`, add `tools:12` to `scenes` and add this case inside `action(node)`'s `switch (op)`.

~~~js
case 'tools': show(op); break;
~~~

Unlock, open Settings, tap Tools and check the uptime. Close it with the × or swipe up from the bottom. `window.deviceState` populates `data-field` values even on hidden screens. Reuse existing fields such as `battery`, `address` and `storage` before adding native code.

Use a unique scene number. IDs 1–11 are in use. Locked Quick settings uses 4, T3 uses 10 and shutdown confirmation uses 11. IDs 12–15 are available for new screens. Only 1–6 are cached. Values from 16 up are reserved for rendering. Keep `show()`, `stamp()`, `#scene-mark` and the `data-warm` CSS intact so late frames can't replace a new screen. Downward swipes starting in the top 72 pixels open Quick settings. Upward swipes from the bottom 64 return home.

## Check or recover an edit

~~~bash
cd ~/Projects/Phone
for file in *.js; do node --check "$file" || break; done
sudo tail -n 30 /run/t3-display/display.log
sudo journalctl -b -u t3-display -n 30 --no-pager
~~~

Look for `local shell ready` after saving. For a broken example, restore just the edited files with `cp -a "$backup"/{index.html,app.js} .` in the same Bash session. If necessary, `sudo systemctl restart t3-display` restarts only the UI. SSH and T3 stay up. No reboot or flash is needed.

## Native controls and services

The local shell renderer is offline. T3 runs in a separate view with its own loopback forward, profile and keyboard focus handling. Keep scripts local, use deferred script files, and keep secrets and untrusted HTML out of the UI. The lock gesture has no PIN. Leave the camera disabled pending a driver fix.

Native sources are in `/opt/t3-phone/shell`. Trace `send()` through `message()` in `webkit.c`, the fixed operations in `wire.h` and `receive()` in `seat.c`. The seat owns hardware. Return data via `send_state()`, `update()` and `window.deviceState`. Validate each operation and its bounds. Never expose arbitrary commands. Preserve `window.shellReady` and `window.phoneAction`.

Keep the bounds of `#power-confirm` in sync with `power_touch()` in `power.h`. Use the simulated seat to test the hold. Releasing a completed hold on the real screen shuts down the phone, including active T3 and SSH sessions.

For native changes, review the diff before rebuilding. This also refreshes board scripts.

~~~bash
cd /opt/t3-phone
sudo bash debian/provision.sh build && sudo systemctl restart t3-display
~~~

Check T3 as `phone` with `t3 service status` and `t3 connect status`. The server follows nightly and listens on `127.0.0.1:3773`. Updating it can interrupt active work. UI edits need no T3 restart. To stop automatic pairing on this phone, as `phone` create `~/.t3/disable-phone-pairing` before revoking the existing session. The flag alone does not sign out a paired client. Check local authorization before administrative work. Privileges granted to `phone` also apply to its T3 processes.
