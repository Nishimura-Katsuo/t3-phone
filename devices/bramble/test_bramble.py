"""Offline tests. No USB device or private capture required."""
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

import build
with patch.dict(os.environ, {"LOCALAPPDATA": os.environ.get("LOCALAPPDATA", ".")}):
    import trial


class HeaderTests(unittest.TestCase):
    def setUp(self):
        self.kernel = b"k" * 4097
        self.image = bytearray(3 * build.PAGE + 2)
        self.image[:8] = b"ANDROID!"
        struct.pack_into("<4I", self.image, 8, len(self.kernel), 2, 0x1c00017b, 1580)
        self.image[40] = 3
        self.image[4096:4096 + len(self.kernel)] = self.kernel
        self.image[-2:] = b"rd"
        override = patch.object(build, "KERNEL", build.sha(self.kernel))
        override.start()
        self.addCleanup(override.stop)

    def test_aligned_ramdisk(self):
        self.assertEqual(build.boot_parts(self.image), (12288, b"rd"))
        self.image[44:44 + len(build.CMDLINE)] = build.CMDLINE
        self.assertEqual(build.boot_parts(self.image), (12288, b"rd"))

    def test_reject_mutations(self):
        for offset in (0, 8, 12, 16, 20, 40, 44, 4096):
            with self.subTest(offset=offset):
                data = self.image.copy()
                data[offset] ^= 1
                with self.assertRaises(ValueError):
                    build.boot_parts(data)
        with self.assertRaises(ValueError):
            build.boot_parts(self.image[:-1])


class Modules(unittest.TestCase):
    def test_order_and_cycle(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            mods = ["msm_drm", "msm-poweroff", "watchdog_v2", "usb-dwc3-msm", "google_charger"]
            for name in mods:
                (folder / (name + ".ko")).touch()
            (folder / "modules.load").write_text("msm_drm.ko\nmsm-poweroff.ko\nusb-dwc3-msm.ko\n")
            (folder / "modules.dep").write_text("".join(name + ".ko:" +
                (" /lib/modules/watchdog_v2.ko" if name == "msm-poweroff" else "") + "\n"
                for name in mods))
            soft = folder / "modules.softdep"
            soft.write_text("softdep usb_dwc3_msm pre: google_charger\n")
            order = [Path(p).stem for p in build.order_modules(folder)]
            self.assertCountEqual(order, mods)
            self.assertLess(order.index("watchdog_v2"), order.index("msm-poweroff"))
            self.assertLess(order.index("google_charger"), order.index("usb-dwc3-msm"))
            soft.write_text("softdep watchdog_v2 pre: msm_poweroff\n")
            with self.assertRaisesRegex(ValueError, "cycle"):
                build.order_modules(folder)


class Bootloader(unittest.TestCase):
    def test_only_verified_boot_slot(self):
        good = {"product": "bramble", "unlocked": "yes", "current-slot": "a",
                "slot-unbootable:a": "no", "slot-successful:a": "yes", "slot-retry-count:a": "1",
                "version-bootloader": "b5-0.6-10489838"}
        for key, value in (("product", "sunfish"), ("unlocked", "no"), ("current-slot", "b"),
                           ("slot-unbootable:a", "yes"), ("slot-successful:a", "no"),
                           ("version-bootloader", "unknown"), (None, None)):
            state = {**good, key: value}

            def getvar(tool, flag, serial, action, name):
                self.assertEqual((tool, flag, serial, action), (trial.FB, "-s", "test", "getvar"))
                return f"{name}: {state[name]}\nFinished."

            with self.subTest(key=key), patch.object(trial, "run", getvar), patch("builtins.print"):
                if key:
                    with self.assertRaises(SystemExit):
                        trial.inspect("test")
                else:
                    trial.inspect("test")


if __name__ == "__main__":
    unittest.main()
