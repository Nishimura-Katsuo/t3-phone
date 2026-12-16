# T3 Phone

Turn a development handset into a headless Debian machine with a touch interface you can edit on the device. SSH, the T3 Code user service and the display run independently. A broken stylesheet or a display restart leaves the terminal and active coding sessions available.

This is a source snapshot of a working prototype. It includes the custom interface, native display host, board integration, build tools, recovery procedures and tests. Building for real hardware requires a compatible unlocked device and separate, authorized inputs. There is no downloadable system image.

The Pixel 4a 5G serves primarily as a [headless server](devices/bramble/debian/README.md#run-headless). A [camera test](devices/bramble/camera/README.md) triggered a kernel fault that remains unresolved. The camera stays disabled because it adds little to this use and the fault can interrupt remote access.

## Start here

- [Explore the UI](shell/README.md) to change screens, gestures, the keyboard or the wallpaper. It uses plain HTML, CSS and JavaScript.
- [Choose a device](devices/README.md) for hardware evidence, setup, service management and recovery. Place new ports in their own device directories.
- [Review dependencies and licenses](docs/THIRD_PARTY.md) before obtaining tools or device software.
- [Keep local state private](docs/PRIVACY.md) before preparing a commit, archive or issue report.

## Design

The boot environment verifies the intended Linux root, then hands off to systemd. The board services manage recovery, networking and power. A native process owns the panel and input devices. WPE WebKit renders the local interface and passes a small set of checked actions to the native process. A separate view can open the local T3 server.

The phone is a development system. The swipe lock provides no authentication. Anyone holding an unlocked device may be able to use its paired T3 session. Review account privileges, storage protection and network exposure before connecting personal accounts.

## Check a checkout

Run these commands in the repository root with Git and Python 3.11 or later. They inspect the Git index and run offline tests. The device guides cover native builds and hardware checks.

~~~sh
python -B tools/check_public.py
python -B -m unittest discover -s tools -p "test_*.py"
~~~

## Distribution

This independent project is unaffiliated with the device and software vendors named here. Third-party material retains its own notices. No general license has been chosen for the original work. Obtain permission before redistributing it.
