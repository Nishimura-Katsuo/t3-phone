"""OpenSSH ProxyCommand for bramble's diagnostic USB interface."""
import os
from pathlib import Path
import queue
import secrets
import sys
import threading
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "local/python"))
import hid

OPEN, CLOSED = 254, 255


def stdin_worker(packets):
    while True:
        data = os.read(0, 62)
        packets.put(data)
        if not data:
            return


def proxy(dev):
    seq = secrets.randbelow(256)

    def exchange(code, data=b""):
        nonlocal seq
        seq = (seq + 1) % 256
        report = bytes([0, seq, code]) + data.ljust(62, b"\0")
        if dev.write(report) != len(report):
            raise OSError("Short USB report")
        until = time.monotonic() + 4
        while time.monotonic() < until:
            reply = bytes(dev.read(64, 500))
            if len(reply) == 64 and reply[0] == seq:
                return reply[1], reply[2:]
        raise TimeoutError("Missing USB acknowledgement")

    if exchange(OPEN)[0] != OPEN:
        raise ConnectionError("No SSH listener on bramble")
    packets = queue.Queue(maxsize=64)
    threading.Thread(target=stdin_worker, args=(packets,), daemon=True).start()
    while True:
        try:
            data = packets.get_nowait()
            if not data:
                exchange(CLOSED)
                break
        except queue.Empty:
            data = b""
        length, reply = exchange(len(data), data)
        if length == CLOSED:
            break
        if length > 62:
            raise OSError("Bad USB response")
        if length:
            os.write(1, reply[:length])
        elif not data:
            time.sleep(0.002)


if __name__ == "__main__":
    import msvcrt
    for fd in (0, 1):
        msvcrt.setmode(fd, os.O_BINARY)
    devices = [d for d in hid.enumerate(0x1d6b, 0x0104)
               if d["usage_page"] == 0xff01 and (d["serial_number"] or "").lower() in
               ("t3-bramble-03", "t3-bramble-04", "t3-bramble-05", "t3-bramble-06")]
    if len(devices) != 1:
        sys.exit("Expected a single T3 bramble USB SSH endpoint")
    device = hid.device()
    device.open_path(devices[0]["path"])
    try:
        proxy(device)
    finally:
        device.close()
