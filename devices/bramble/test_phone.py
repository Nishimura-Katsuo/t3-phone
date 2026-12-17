"""Host-only command and upload checks. Never open a USB or network connection."""
import hashlib
import io
import json
import os
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
import uuid
from unittest.mock import patch, MagicMock
from urllib.parse import parse_qs, urlsplit

with patch.dict(os.environ, {"LOCALAPPDATA": os.environ.get("LOCALAPPDATA", ".")}):
    sys.path.insert(0, str(Path(__file__).resolve().parent / "debian"))
    import phone
    import install
    from volume import volume_id
    sys.path.pop(0)


class PrivateInputTests(unittest.TestCase):
    def test_volume_identity_is_unique_stable_and_canonical(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            with self.assertRaises(ValueError):
                volume_id(root)
            first = volume_id(root, create=True)
            self.assertEqual(first.version, 4)
            self.assertEqual(volume_id(root), first)
            self.assertEqual(volume_id(root, create=True), first)
            other = root / "other"
            other.mkdir()
            self.assertNotEqual(volume_id(other, create=True), first)
            for bad in ("", "garbage", first.hex, str(uuid.UUID(int=0, version=1))):
                (root / "volume.uuid").write_text(bad, encoding="ascii")
                with self.assertRaises(ValueError):
                    volume_id(root, create=True)

    def test_missing_pin_never_regenerated_for_existing_images(self):
        for manifest in ("system.sha256", "installed.sha256"):
            with tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                (root / manifest).touch()
                with self.assertRaises(ValueError):
                    volume_id(root, create=True)
                self.assertFalse((root / "volume.uuid").exists())

    def test_original_boot_requires_matching_private_pin_size_and_bytes(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(install, "LOCAL", Path(tmp)), \
                patch.object(install, "SIZE", 4):
            backup = Path(tmp, "capture", "boot_a.img")
            backup.parent.mkdir()
            backup.write_bytes(b"test")
            with self.assertRaises(SystemExit):
                install.original_boot()
            digest = hashlib.sha256(b"test").hexdigest()
            Path(tmp, "original-boot.sha256").write_text(digest + "\n", encoding="ascii")
            self.assertEqual(install.original_boot(), digest)
            for replacement in (b"tEst", b"test!"):
                backup.write_bytes(replacement)
                with self.assertRaises(SystemExit):
                    install.original_boot()

    def test_rootfs_and_ramdisk_must_match_the_private_pin(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(install, "STAGE", Path(tmp)), \
                patch.object(install, "SIZE", 8192), patch.object(install.device, "image") as source, \
                patch.object(install, "command") as command:
            stage = Path(tmp)
            pin = volume_id(stage, create=True)
            raw = bytes(4096)
            source.return_value.read_bytes.return_value = raw
            boot = bytearray(raw + b"AVB0" + bytes(4092))
            install.struct.pack_into(">4sII3Q", boot, len(boot) - 64, b"AVBf", 1, 0, 4096, 4096, 256)
            name = "bramble-installed-" + hashlib.sha256(raw).hexdigest()[:12] + ".img"
            (stage / name).write_bytes(boot)
            (stage / "installed.sha256").write_text(hashlib.sha256(boot).hexdigest() + "  " + name)
            root = stage / "rootfs.tar.gz"
            for contents, live, ok in ((bytes(16), pin.bytes, False), (pin.bytes, bytes(16), False),
                                       (pin.bytes, pin.bytes, True)):
                with tarfile.open(root, "w:gz") as archive:
                    member = tarfile.TarInfo("./t3/volume.uuid")
                    member.size = len(contents)
                    archive.addfile(member, io.BytesIO(contents))
                (stage / "rootfs.sha256").write_text(install.digest(root) + "  " + root.name)
                command.return_value = hashlib.sha256(live).hexdigest() + "  /t3/volume.uuid"
                if ok:
                    self.assertEqual(install.payloads()[2], root)
                else:
                    with self.assertRaises(SystemExit):
                        install.payloads()


class ConnectionTests(unittest.TestCase):
    def test_phone_login_uses_t3_account(self):
        args = phone.connection("192.0.2.80")
        self.assertEqual(phone.login(args), args)
        self.assertEqual(phone.login(args, as_phone=True)[-3:],
                         ["-t", "root@192.0.2.80", "exec su - phone"])
        self.assertEqual(phone.login(args, "t3 service status", as_phone=True)[-1],
                         "exec su - phone -c 't3 service status'")

    def test_transports_share_pinned_host(self):
        usb = phone.connection()
        hid = phone.connection(hid=True)
        wifi = phone.connection("192.0.2.2")
        for args in (usb, hid, wifi):
            self.assertIn("HostKeyAlias=t3-bramble", args)
            self.assertIn("StrictHostKeyChecking=yes", args)
            self.assertIn("IdentitiesOnly=yes", args)
            self.assertIn("BatchMode=yes", args)
        self.assertIn("ProxyCommand=python devices/bramble/debian/winusb.py", usb)
        self.assertIn("ProxyCommand=python devices/bramble/proxy.py", hid)
        self.assertFalse(any(str(v).startswith("ProxyCommand=") for v in wifi))
        self.assertEqual(wifi[-3:], ["-p", "22", "root@192.0.2.2"])

    def test_reject_invalid_targets(self):
        for bad in ("::1", "192.0.2.256", "192.0.2.2 -v", "example.org"):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                phone.connection(bad)

    def test_tunnel_is_local(self):
        for args in (phone.connection(), phone.connection("192.0.2.2")):
            cmd = phone.tunnel(args, 13773)
            self.assertEqual(cmd[-3:], ["-L", "127.0.0.1:13773:127.0.0.1:3773", args[-1]])
            self.assertIn("ExitOnForwardFailure=yes", cmd)
            self.assertIn("-NT", cmd)
            self.assertFalse(any("pairing create" in str(s) for s in cmd))
            for bad in (0, 1023, 65536):
                with self.assertRaises(ValueError):
                    phone.tunnel(args, bad)

    def test_pairing_uses_service_account_and_matching_port(self):
        for args in (phone.connection(), phone.connection(hid=True), phone.connection("192.0.2.2")):
            cmd = phone.tunnel(args, 14567, pair=True)
            self.assertIn("-T", cmd)
            self.assertNotIn("-NT", cmd)
            self.assertEqual(cmd[-4:-1], ["-L", "127.0.0.1:14567:127.0.0.1:3773", args[-1]])
            self.assertIn("--reuid=phone --regid=phone", cmd[-1])
            self.assertIn("t3 auth pairing create --ttl 5m", cmd[-1])
            self.assertIn("--base-url http://127.0.0.1:14567 ", cmd[-1])
            self.assertNotIn("#token=", cmd[-1])


class DesktopTests(unittest.TestCase):
    ip = "192.0.2.80"
    base = "http://192.0.2.80:3773"
    link = base + "/pair#token=demo-test_123"

    def test_direct_link_round_trip(self):
        self.assertEqual(phone.desktop_url(self.ip), self.base)
        link, native = phone.desktop_link(self.base, json.dumps({"pairUrl": self.link}))
        self.assertEqual(link, self.link)
        parsed = urlsplit(native)
        self.assertEqual((parsed.scheme, parsed.netloc), ("t3code", "pair"))
        self.assertEqual(parse_qs(parsed.query), {"pairingUrl": [self.link]})
        for bad in (None, "0.0.0.0", "127.0.0.1", "::1", "224.0.0.1"):
            with self.assertRaises(ValueError):
                phone.desktop_url(bad)

    def test_reject_wrong_or_injected_link(self):
        for bad in ("http://127.0.0.1:13773/pair#token=x", self.link + "&other=1",
                    self.link + "\n", self.base + "/pair#token=", "file:///tmp/test", None):
            with self.assertRaises(ValueError):
                phone.desktop_link(self.base, json.dumps({"pairUrl": bad}))

    def test_desktop_checks_identity_before_pairing(self):
        for matches in (False, True):
            local = MagicMock()
            response = io.BytesIO(json.dumps({"environmentId": "pixel" if matches else "other"}).encode())
            response.status = 200
            local.getresponse.return_value = response
            with patch.object(phone.http.client, "HTTPConnection", return_value=local), \
                 patch.object(phone.sp, "check_output", side_effect=[
                     b'{"environmentId":"pixel"}', json.dumps({"pairUrl": self.link}).encode()]) as ssh, \
                 patch.object(os, "startfile", create=True) as launch, patch("builtins.print") as output:
                if matches:
                    phone.desktop(phone.connection(self.ip), self.ip, False)
                    self.assertEqual(ssh.call_count, 2)
                    self.assertIn("--reuid=phone", ssh.call_args.args[0][-1])
                    self.assertIn("--base-url " + self.base, ssh.call_args.args[0][-1])
                    launch.assert_called_once()
                    self.assertNotIn("demo-test", str(output.call_args_list))
                else:
                    with self.assertRaises(ValueError):
                        phone.desktop(phone.connection(self.ip), self.ip, False)
                    self.assertEqual(ssh.call_count, 1)
                    launch.assert_not_called()
                local.close.assert_called_once()


class UploadTests(unittest.TestCase):
    def test_provider_account_and_digest(self):
        command, data = phone.providers()
        self.assertIn("--reuid=phone --regid=phone", command)
        self.assertIn(hashlib.sha256(data).hexdigest(), command)
        self.assertNotIn(b"\r", data)
        self.assertIn(b"sha512sum --check", data)
        self.assertIn(b"sha256sum --check", data)

    def test_local_assets_only(self):
        with tempfile.TemporaryDirectory() as name, patch.object(phone, "UI", Path(name)):
            folder = Path(name)
            (folder / "index.html").write_bytes(b"hello\r\n")
            (folder / "id_ed25519").write_bytes(b"excluded")
            (folder / "tmp.js.bak").touch()
            script, data = phone.deploy("ui")
            self.assertIn("setpriv --reuid=phone", script)
            with tarfile.open(fileobj=io.BytesIO(data)) as archive:
                self.assertEqual(archive.getnames(), ["index.html"])
                self.assertEqual(archive.extractfile("index.html").read(), b"hello\n")
            (folder / "bad name.js").touch()
            with self.assertRaises(ValueError):
                phone.bundle(True)

    def test_build_inputs(self):
        with tarfile.open(fileobj=io.BytesIO(phone.bundle(False))) as archive:
            paths = archive.getnames()
            self.assertEqual(len(paths), len(set(paths)))
            self.assertIn("shell/ui/index.html", paths)
            for asset in ("prism.png", "glass.png", "keyboard.js", "clock.js", "notes.js"):
                self.assertEqual(archive.extractfile("shell/ui/" + asset).read(),
                                 (phone.UI / asset).read_bytes())
            for name in ("shell/app.h", "shell/appview.h", "shell/t3-view.py", "shell/t3-input.js",
                         "shell/mic-web.h", "shell/mic-seat.h", "shell/check.sh",
                         "gpu/bridge.c", "gpu/probe.c", "gpu/turnip.json", "audio/install.sh",
                         "audio/mapper/bramble.patch", "audio/mapper/LICENSE", "audio/mapper/build.sh",
                         "audio/t3-audio-map.service", "audio/pixel-pulse.service", "audio/pixel-audio.service"):
                self.assertIn(name, paths)
            self.assertEqual([p for p in paths if p.startswith("camera/")], ["camera/size.h"])
            for path in paths:
                self.assertFalse(set(Path(path).parts) & {"local", "firmware", "vendor", "drivers", ".."})
                self.assertFalse(path.endswith((".img", ".so", ".pem", ".ko", ".bin", ".uuid", ".tar.gz")))

            self.assertIn("shell/motion.h", paths)
            self.assertIn("shell/test_motion.c", paths)
            self.assertIn("shell/power.h", paths)
            self.assertIn("shell/test_power.c", paths)
            self.assertIn("shell/test_shell.py", paths)
            self.assertIn("debian/test-development.sh", paths)
            guide = archive.extractfile("shell/PHONE-GUIDE.md").read()
            self.assertIn(b"~/Projects/Phone", guide)
            self.assertNotIn(b"\r", guide)
            self.assertIn("debian/network.sh", paths)
            self.assertIn("debian/openssh.sh", paths)
            self.assertTrue(all(member.isfile() and member.mode == 0o644 for member in archive))
            self.assertNotIn("debian/t3-service.sh", paths)
            self.assertIn("debian/systemd/t3-board.service", paths)
            for name in ("t3-hardware.service", "t3-display.service", "t3-link.service",
                         "t3-link.path", "link.sh", "05-bramble-devices.rules",
                         "10-bramble.link", "20-bramble.network"):
                self.assertIn("debian/systemd/" + name, paths)
            self.assertIn("debian/hardware.sh", paths)
            self.assertEqual({p for p in paths if p.endswith(".conf")}, {
                "debian/systemd/phone-system.conf", "debian/systemd/phone-user.conf",
                "debian/systemd/phone-logind.conf", "debian/systemd/t3code-path.conf",
                "debian/systemd/phone-sysctl.conf", "debian/systemd/phone-journal.conf",
                "debian/systemd/phone-wpa.conf", "debian/systemd/phone-resolved.conf",
            })
            for path in paths:
                if path.startswith("debian/systemd/"):
                    self.assertNotIn(b"\r", archive.extractfile(path).read(), path)
            self.assertFalse(any(p.endswith((".img", ".so", ".pem")) for p in paths))
        with self.assertRaises(ValueError):
            phone.deploy("erase-userdata")


if __name__ == "__main__":
    unittest.main()
