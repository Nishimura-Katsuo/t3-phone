"""Save only bramble's radio firmware and the two native helpers. Run on Windows."""
import argparse
import hashlib
from pathlib import Path
import subprocess as sp
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import trial

WLAN = "dda91bde84cd48243e00960703865ebe56a58796eeed3ce58c1a1f4699107789"
FW = [
    "wlan/qca_cld/WCNSS_qcom_cfg.ini", "modemuw.jsn", "wlanmdsp.mbn",
    "google_wifi_firmware_config_info.pb",
    "bdwlan-bramble.bin", "bdwlan-bramble-MMW.bin",
    "bdwlan-u-bramble.bin", "bdwlan-u-bramble-MMW.bin",
    "ipa_fws.elf", "ipa_fws.mdt", *(f"ipa_fws.b0{i}" for i in range(5)),
]
LIBS = {
    "/apex/com.android.runtime/lib64/bionic/": "libc libdl libdl_android libm",
    "/apex/com.android.vndk.v34/lib64/": "libbase libbinder libc++ libcrypto libcutils libnl libutils",
    "/system/lib64/": "liblog libvndksupport",
    "/vendor/lib64/": "google_wifi_firmware_config_info_cc_proto "
                       "google_wifi_firmware_config_version_c_wrapper libcld80211 libidl "
                       "libmdmdetect libperipheral_client libprotobuf-cpp-lite-21.7 "
                       "libqmi_cci libqmi_common_so libqmi_encdec libqmiservices",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wifi", action="store_true", help="privately migrate the phone's single T3 WLAN profile")
    args = parser.parse_args()
    serial = trial.run(trial.ADB, "-d", "get-serialno")

    def phone(command):
        return sp.check_output([trial.ADB, "-s", serial, "exec-out", "su -c '" + command + "'"],
                               timeout=40)

    def pull(path):
        raw = phone("cat " + path)
        if not raw or hashlib.sha256(raw).hexdigest().encode() != phone("sha256sum " + path).split()[0]:
            sys.exit("Failed verification for " + path)
        return raw

    for prop, want in [("ro.product.device", b"bramble"), ("ro.boot.slot_suffix", b"_a"),
                       ("ro.vendor.build.id", b"UP1A.231105.001.B2"),
                       ("ro.boot.hardware.sku", b"G025E")]:
        if phone("getprop " + prop).strip() != want:
            sys.exit("Unexpected " + prop)
    local = trial.LOCAL
    pin = local / "device.sha256"
    device = hashlib.sha256(serial.encode()).hexdigest()
    if pin.exists() and pin.read_text().strip() != device:
        sys.exit("Different phone")
    pin.write_text(device + "\n")
    dst = local / "debian" / "vendor"
    sources = {"/vendor/lib/modules/wlan.ko": "wlan.ko",
               "/apex/com.android.runtime/bin/linker64": "native/linker64",
               "/vendor/bin/hvdcp_opti": "native/hvdcp_opti",
               "/vendor/bin/cnss-daemon": "native/cnss-daemon"}
    sources.update({"/vendor/firmware/" + k: "firmware/" + k for k in FW})
    for prefix, libraries in LIBS.items():
        for lib in libraries.split():
            sources[prefix + lib + ".so"] = "native/" + lib + ".so"
    checksums = []
    for source, rel in sources.items():
        path = dst / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        raw = pull(source)
        digest = hashlib.sha256(raw).hexdigest()
        if rel == "wlan.ko" and digest != WLAN:
            sys.exit("Unexpected WLAN driver")
        path.write_bytes(raw)
        checksums.append(digest + "  " + rel)
    (dst / "SHA256SUMS").write_text("\n".join(checksums) + "\n", newline="\n")
    print(len(sources), "driver, firmware and support files verified")
    if args.wifi:
        profile = pull("/data/vendor/wifi/wpa/pixel-debian.conf")
        if len(profile) > 4096 or profile.count(b"network={") != 1 or b"sae_password=" not in profile:
            sys.exit("Expected a single SAE profile")
        sp.run(["wsl.exe", "-d", "Ubuntu", "--", "bash", "-c",
                "set -eu; umask 077; mkdir -p ~/.local/state/t3-phone/debian; "
                "cd ~/.local/state/t3-phone/debian; cat > wifi.conf; chmod 600 wifi.conf"],
               input=profile, check=True)
        print("Saved the existing WLAN profile in private WSL state")


if __name__ == "__main__":
    main()
