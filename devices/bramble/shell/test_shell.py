"""Exercise the real t3-webkit backend against a simulated seat on Linux.

Run from a disposable, offline test system as a non-root test account.
The only device here is a socketpair. No camera, network, KMS or input node.
"""
import mmap
import os
from pathlib import Path
import select
import socket
import statistics
import struct
import subprocess
import time

HERE = Path(__file__).resolve().parent
FRAME, PRESENTED, DOWN, MOVE, UP, BRIGHTNESS, STATE, WAKE, BLANK, HOME, RELOAD, TORCH, LOCK, \
    TIMEOUT, ACTIVE, CAMERA, LENS, SHUTTER, RECONNECT, SETTLE, APP_KEY, APP_MIC, POWER_OFF = range(1, 24)
WIRE = struct.Struct("=III10i")
SIZE = 1080 * 2340 * 4
STILL, SHADE_DOWN, SHADE_UP, APP_IN, APP_OUT, UNLOCK, FADE = range(7)


def check(condition, msg):
    if not condition:
        raise AssertionError(msg)


class Host:
    def __init__(self, cache=True):
        self.sock, channel = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        self.buffer = os.memfd_create("test-ui")
        os.ftruncate(self.buffer, 2*SIZE)
        self.pixels = mmap.mmap(self.buffer, SIZE, access=mmap.ACCESS_READ)
        self.events = []
        self.held = False
        self.first_frame = None
        self.cached = 0

        def setup():
            os.dup2(channel.fileno(), 3, inheritable=True)
            os.dup2(self.buffer, 4, inheritable=True)
            os.set_inheritable(3, True)
            os.set_inheritable(4, True)

        env = os.environ.copy()
        if not cache:
            env["T3_SHELL_NO_CACHE"] = "1"
        self.worker = subprocess.Popen([HERE / "t3-webkit"], close_fds=False, preexec_fn=setup, env=env)
        channel.close()

    def send(self, code, *nums, address=0):
        now = int(1000 * time.monotonic()) & 0xffffffff
        self.sock.sendall(WIRE.pack(code, now, address, *nums, *([0] * (10-len(nums)))))

    def receive(self, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end and select.select([self.sock], [], [], max(0, end-time.monotonic()))[0]:
            msg = self.sock.recv(WIRE.size)
            check(len(msg) == WIRE.size, f"renderer stopped, exit {self.worker.poll()}")
            code, _, _, *fields = WIRE.unpack(msg)
            self.events.append((code, *fields))
            if code == FRAME and fields[0] and self.first_frame is None:
                self.first_frame = time.monotonic()
                self.cached = fields[5]
            if code == FRAME and fields[2]:
                self.held = True
            elif code == FRAME or code == SETTLE and self.held:
                self.held = False
                self.send(PRESENTED)

    def expect(self, *fields, wait=2):
        end = time.monotonic()+wait
        while not any(event[:len(fields)] == fields for event in self.events):
            check(time.monotonic() < end,
                  f"expected {fields}, saw {[e[:4] for e in self.events[-10:]]}")
            self.receive(.04)
        self.events.clear()

    def wait_for_pixels(self, timeout=5):
        # ACTIVE is a JavaScript readiness signal. The first SHM paint can
        # follow it by several hundred milliseconds on a cold ARM64 start.
        end = time.monotonic() + timeout
        while len(set(self.pixels[0:SIZE:4096])) <= 20:
            check(time.monotonic() < end, "empty framebuffer after waiting for first paint")
            self.receive(.04)

    def finger(self, *points):
        self.events.clear()
        self.send(DOWN, *points[0])
        self.receive(.055)
        for p in points[1:-1]:
            self.send(MOVE, *p)
            self.receive(.08)
        self.send(UP, *points[-1])
        self.receive(.13)

    def drag(self, kind, origin, middle, release, commit=1):
        self.events.clear()
        self.send(DOWN, 185, origin)
        self.receive(.07)
        self.send(MOVE, 185, middle)
        self.expect(FRAME, kind, {SHADE_DOWN:290, SHADE_UP:235, UNLOCK:240, APP_OUT:210}[kind],
                    origin+1)
        check(self.held, "drag did not hold previous and next pages")
        self.send(MOVE, 185, release)
        self.receive(.04)
        self.send(UP, 185, release)
        self.expect(SETTLE, commit)
        self.receive(.15)

    def close(self):
        self.sock.close()
        self.pixels.close()
        os.close(self.buffer)
        self.worker.terminate()
        self.worker.wait(timeout=3)


def check_keyboard(host):
    # Only the shell runs here. The simulated seat stands in for the T3 view.
    host.finger((221, 564))
    host.expect(FRAME, APP_IN)
    host.send(APP_KEY, 1)
    host.receive(.15)
    host.send(DOWN, 334, 716)
    host.expect(APP_KEY, 10)  # Holding Return emits Shift+Return.
    host.send(UP, 334, 716)
    host.receive(.15)
    check(not any(e[0] == APP_KEY for e in host.events), "held Return sent a second key on release")
    host.finger((180, 763))
    host.expect(APP_KEY, 0)  # The handle dismisses the keyboard before exiting.
    host.send(APP_KEY, 0)
    host.send(APP_KEY, 1)
    host.receive(.15)
    host.finger((334, 716))
    host.expect(APP_KEY, 13)
    host.send(APP_KEY, 0)
    host.finger((180, 763))
    host.expect(FRAME, APP_OUT)


def check_reconnect(host):
    host.finger((166, 650))  # Settings → About this phone
    host.expect(FRAME, FADE)
    host.finger((275, 415))
    check(not any(e[0] == RECONNECT for e in host.events), "reconnected without confirmation")
    host.finger((275, 415))
    host.expect(RECONNECT)
    host.send(STATE, 87, 0, 0, 1, 512, 278, 0, 120, 3150, -320)
    host.finger((275, 415))
    host.expect(RECONNECT)  # A single tap is enough when already offline.
    host.finger((44, 78))
    host.expect(FRAME, FADE)


def check_power(host):
    # Only the WebKit process is running. All requests end at this socket.
    host.finger((265, 697))
    host.expect(FRAME, FADE, 185, 0, 11)
    confirm = (180, 458)
    host.finger(confirm)
    check(not any(e[0] == POWER_OFF for e in host.events), "tap requested shutdown")
    host.send(DOWN, *confirm)
    host.receive(.15)
    host.send(MOVE, 180, 521)
    host.receive(1.25)
    host.send(UP, *confirm)
    host.receive(.15)
    check(not any(e[0] == POWER_OFF for e in host.events), "canceled hold requested shutdown")
    host.send(DOWN, *confirm)
    host.receive(1.45)
    check(not any(e[0] == POWER_OFF for e in host.events), "shutdown before release")
    host.send(UP, *confirm)
    host.expect(POWER_OFF)
    host.send(POWER_OFF, 0)  # Simulate rejection and verify navigation recovers.
    host.finger((180, 522))
    host.expect(FRAME, FADE, 185, 0, 5)


def exercise():
    check(os.getuid() and os.environ.get("T3_OFFSCREEN_TEST") == "1", "Use a disposable test user")
    host = Host()
    try:
        host.send(STATE, 87, 0, 1, 1, 512, 278, 0, 120, 3150, -320, address=0xc0000202)
        host.expect(ACTIVE, wait=10)
        host.send(LENS, 1, 0, 0, 0, 1, 480, 640)
        host.wait_for_pixels()
        host.drag(UNLOCK, 678, 520, 665, 0)
        host.drag(UNLOCK, 678, 565, 223)
        host.drag(SHADE_DOWN, 25, 225, 35, 0)
        host.drag(SHADE_DOWN, 25, 225, 425)
        host.finger((266, 623))
        host.expect(FRAME, SHADE_UP, 235, 0, 11)
        host.finger((180, 763))  # Back returns to Quick settings.
        host.expect(FRAME, SHADE_DOWN, 290, 0, 3)
        host.drag(SHADE_UP, 610, 452, 590, 0)
        host.drag(SHADE_UP, 610, 452, 280)
        check_keyboard(host)
        host.finger((305, 565))
        host.expect(FRAME, APP_IN)
        check_reconnect(host)
        check_power(host)
        host.drag(APP_OUT, 761, 642, 507)
        host.finger((145, 695))
        host.expect(CAMERA, 0)
        host.send(LENS, 1, 2, 0, 0, 1, 480, 640)
        host.receive(.15)
        host.finger((180, 695))
        check(not any(e[0] == SHUTTER for e in host.events), "test shutter was enabled")
        host.finger((300, 695))
        host.expect(CAMERA, 1)
        host.send(LENS, 1, 2, 1, 0, 1, 480, 640)
        host.finger((135, 619))
        host.expect(CAMERA, 2)
        host.finger((305, 24))
        host.expect(CAMERA, -1)
        host.finger((314, 79))
        host.expect(FRAME, SHADE_UP)
        host.finger((82, 695))
        host.expect(TORCH, 1)
        host.finger((280, 695))
        host.expect(LOCK)
        host.send(BLANK)
        host.receive(.1)
        host.send(WAKE)
        host.receive(.2)
        host.finger((310, 695))
        host.expect(FRAME, SHADE_DOWN)
        host.finger((266, 623))
        check(not any(e[0] == FRAME and e[4] == 11 for e in host.events),
              "shutdown opened from locked Quick settings")
        host.finger((150, 350), (200, 350), (260, 350))
        light = [e for e in host.events if e[0] == BRIGHTNESS]
        check(len(light) >= 2 and all(e[2] == 1 for e in light[:-1]) and light[-1][2] == 0,
              "expected brightness previews followed by one commit")
        check(light[-1][1] > light[0][1], "brightness did not increase on drag")
        host.send(RELOAD)
        host.expect(ACTIVE, wait=5)
        print("WPE shell checks passed")
    finally:
        host.close()


def benchmark(cache):
    """Measure touch release to availability of a complete transition target."""
    check(os.getuid() and os.environ.get("T3_OFFSCREEN_TEST") == "1", "Use a disposable test user")
    host = Host(cache)
    timings = {}
    hits = 0
    try:
        host.send(STATE, 95, 1, 1, 1, 512, 278, 0, 120, 3150, 300, address=0xc0000202)
        host.expect(ACTIVE, wait=10)
        host.send(LENS, 0, 0)
        host.receive(3)
        resident = next(s for s in Path(f"/proc/{host.worker.pid}/status").read_text().splitlines()
                        if s.startswith("VmRSS"))
        print("Cache", cache, "WPE host memory", resident, flush=True)
        host.finger((180, 680))
        host.expect(FRAME, UNLOCK)
        host.receive(.4)
        for _ in range(5):
            for name, x, y, kind in [("open", 305, 560, APP_IN), ("close", 314, 80, APP_OUT),
                                     ("down", 235, 24, SHADE_DOWN), ("up", 314, 80, SHADE_UP)]:
                host.events.clear()
                host.send(DOWN, x, y)
                host.receive(.055)
                host.first_frame = None
                sent = time.monotonic()
                host.send(UP, x, y)
                host.expect(FRAME, kind)
                hits += host.cached
                timings.setdefault(name, []).append((host.first_frame-sent)*1000)
                host.receive(.34)
        print("Cache hits", hits, "/ 20", flush=True)
        for name, values in timings.items():
            print(name, "median ms", round(statistics.median(values), 1),
                  "samples", [round(v, 1) for v in values], flush=True)
    finally:
        host.close()


if __name__ == "__main__":
    if os.environ.get("T3_BENCHMARK"):
        benchmark(False)
        benchmark(True)
    else:
        exercise()
