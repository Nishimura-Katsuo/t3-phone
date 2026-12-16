"""Synthetic privacy regressions. No personal files, phone or network required."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import uuid

import check_public as guard


class SourcePolicy(unittest.TestCase):
    def test_paths(self):
        for name in ("local/private.md", "drivers/setup.py", "any/.ssh/config", "app/.env.demo",
                     "devices/test/firmware/readme.md", "key.pem", "capture.png", "recording.wav",
                     "old/original-boot.sha256", "../escape.sh", "nested/.t3/config.json", "vendor/runtime.so"):
            with self.subTest(name=name):
                self.assertIsNotNone(guard.path_issue(name))
        for name in ("devices/test/vendor.sha256", "shell/ui/app.js", "assets/icon.svg", ".gitignore"):
            self.assertIsNone(guard.path_issue(name))

    def test_private_data(self):
        samples = [
            b"/home/" + b"operator/project", b"C:" + b"\\Users" + b"\\operator\\temp",
            b"/mnt/d/" + b"Users/" + b"operator", b"192." + b"168.5.10",
            b"172." + b"31.5.10", b"10." + b"1.2.3", b"aa:bb:cc:" + b"dd:ee:ff",
            b"user" + b"@mail.test", str(uuid.uuid4()).encode(),
            b"t3-thread:" + b"//private", b"mcp:" + b"launch:session",
            b"#token=" + b"x" * 20, b"ssh-ed25519 " + b"A" * 36,
            b"-----BEGIN " + b"OPENSSH PRIVATE KEY-----", b"psk=" + b'"' + b"x" * 10 + b'"',
            b"\0", b"\xff\x80",
        ]
        for i, sample in enumerate(samples):
            with self.subTest(case=i):
                self.assertTrue(list(guard.content_issues("demo.txt", sample)))

    def test_safe_examples_and_changed_art(self):
        text = b"192.0.2.80 127.0.0.1 /home/phone/Projects smoke@example.invalid"
        self.assertFalse(list(guard.content_issues("file.md", text)))
        for name in guard.ART:
            self.assertTrue(list(guard.content_issues(name, b"replacement")))

    def test_staged_content_and_history(self):
        # Never inherit the parent repository's alternate index or work tree.
        env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
        with tempfile.TemporaryDirectory() as temp:
            def run(*args):
                return subprocess.run(args, cwd=temp, env=env, capture_output=True, text=True)

            def git(*args):
                result = run("git", *args)
                self.assertEqual(result.returncode, 0, result.stderr)

            def scan(*args):
                return run(sys.executable, "-B", str(Path(guard.__file__).resolve()), *args)

            git("init", "-q")
            file = Path(temp, "example.md")
            file.write_text("safe text\n", encoding="utf-8")
            git("add", "example.md")
            git("-c", "user.name=Test", "-c", "user.email=test@example.invalid",
                "-c", "commit.gpgsign=false", "commit", "-q", "-m", "Example")
            private = str(uuid.uuid4())
            file.write_text(private + "\n", encoding="utf-8")
            git("add", "example.md")
            file.write_text("safe again\n", encoding="utf-8")
            result = scan()
            self.assertEqual(result.returncode, 1)
            self.assertIn("unique identifier", result.stderr)
            self.assertNotIn(private, result.stdout + result.stderr)
            self.assertEqual(scan("HEAD").returncode, 0)
            git("add", "example.md")
            self.assertEqual(scan().returncode, 0)


if __name__ == "__main__":
    unittest.main()
