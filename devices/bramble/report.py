"""Read one complete vendor-defined USB input report stream on Windows."""
import sys
from pathlib import Path
import time

local = Path(__file__).resolve().parents[2] / "local"
sys.path.insert(0, str(local / "python"))
import hid


def read_report():
    matches = [d for d in hid.enumerate(0x1d6b, 0x0104)
               if d["usage_page"] == 0xff00 and (d["serial_number"] or "").lower() in
               ("t3-bramble-02", "t3-bramble-03", "t3-bramble-05")]
    if len(matches) != 1:
        sys.exit(f"Expected one bramble telemetry device, got {len(matches)}")
    dev = hid.device()
    dev.open_path(matches[0]["path"])
    try:
        end = time.monotonic() + 12
        raw = bytearray()
        while time.monotonic() < end and len(raw) < 100000:
            raw += bytes(dev.read(65, 500)).replace(b"\0", b"")
            if b">>> bramble" in raw:
                start = raw.index(b">>> bramble")
                if b"<<< bramble" in raw[start:]:
                    return raw[start:raw.index(b"<<< bramble", start)].decode("ascii", errors="replace")
        sys.exit(f"No complete status report in {len(raw)} bytes")
    finally:
        dev.close()


if __name__ == "__main__":
    print(read_report())
