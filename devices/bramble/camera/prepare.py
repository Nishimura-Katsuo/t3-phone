"""Fetch public AOSP camera headers into the private build tree (WSL)."""
from base64 import b64decode
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess as sp
import sys

OUT = Path(__file__).resolve().parents[3] / "local" / "camera"
TAG = "android-14.0.0_r12"


def headers():
    sources = {
        "hardware/libhardware/include/hardware": "camera3 camera_common hardware fb gralloc gralloc1",
        "system/core/libcutils/include/cutils": "compiler native_handle",
        "system/core/libsystem/include/system":
            "camera graphics graphics-sw graphics-base graphics-base-v1.0 graphics-base-v1.1 graphics-base-v1.2",
        "system/media/camera/include/system": "camera_metadata camera_metadata_tags camera_vendor_tags",
    }

    def fetch(pair):
        group, name = pair
        out = OUT / "include" / Path(group).name / (name + ".h")
        out.parent.mkdir(exist_ok=True, parents=True)
        repo, project, path = group.split("/", 2)
        url = f"https://android.googlesource.com/platform/{repo}/{project}/+/refs/tags/{TAG}/{path}/{name}.h?format=TEXT"
        data = b64decode(sp.check_output(["curl", "-fsSL", "--retry", "3", "--max-time", "30", url]))
        if len(data) < 128:
            raise ValueError(name)
        out.write_bytes(data)

    with ThreadPoolExecutor(5) as pool:
        list(pool.map(fetch, [(key, name) for key, names in sources.items() for name in names.split()]))
    for remote, name in (
        ("hardware/google/camera", "common/hal/common/hal_types.h"),
        ("hardware/google/camera", "common/hal/common/thermal_types.h"),
        ("hardware/google/camera", "common/hal/google_camera_hal/camera_provider_callback.h"),
        ("hardware/google/camera", "common/hal/utils/hal_camera_metadata.h"),
        ("system/core", "libutils/include/utils/Errors.h"),
    ):
        dest = OUT / "include" / ("utils" if name.endswith("/Errors.h") else "google")
        dest.mkdir(exist_ok=True, parents=True)
        url = f"https://android.googlesource.com/platform/{remote}/+/refs/tags/{TAG}/{name}?format=TEXT"
        data = b64decode(sp.check_output(["curl", "-fsSL", "--retry", "3", "--max-time", "30", url]))
        (dest / Path(name).name).write_bytes(data)


if __name__ == "__main__":
    if sys.argv[1:] != ["headers"]:
        sys.exit("Usage: prepare.py headers")
    headers()
