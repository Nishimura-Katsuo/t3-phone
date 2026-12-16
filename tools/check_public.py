"""Check the index or one Git tree without reading unstaged files or printing secrets."""
import argparse
import hashlib
from pathlib import PurePosixPath
import re
import subprocess
import sys

# Reviewed artwork is the only binary content in the source distribution.
ART = {
    "shell/ui/glass.png": "73bd918281109c02d487c02ee39d9d555c07304dca1bf99f0e729069dcddbc07",
    "shell/ui/prism.png": "b55b8bee9644a0df7f583f56e0bf8f8ffbe3d5bce66f2a315c1832d6dac75889",
}
TEXT_LIMIT = 512 * 1024
# The public USB interface class and the intact upstream license are shared
# by installations. Do not allow other UUIDs or email addresses in their place.
USB_CLASS_HASH = "c85b256b1f95d4152e684482d8d3e4b44ad71a1e19bd706e5fcef643756e7f2f"
NOTICE_HASH = "7dee823e01767086947374629f3a5d03870c8c487d81f28e754eb2643f634362"
TEXT_SUFFIXES = set("""
    .c .cpp .h .py .ps1 .sh .comp .css .html .js .json .md .patch .svg .txt
    .conf .link .network .pa .path .rules .service .target
""".split())
TEXT_NAMES = {
    ".gitignore", ".gitattributes", "LICENSE", "vendor.sha256", "mic-switch", "order", "prepare", "start",
}
PRIVATE = re.compile(
    r"(?:^|/)(?:local|private|capture|drivers|firmware|vendor|node_modules|__pycache__|"
    r"\.(?:ssh|t3|codex|git|env(?:\..*)?)|id_(?:rsa|ed25519|ecdsa)[^/]*|authorized_keys|"
    r"known_hosts[^/]*|wifi\.conf|wpa_supplicant[^/]*\.conf)(?:/|$)", re.I
)
PATTERNS = {
    "personal path": re.compile(
        r"(?:[A-Za-z]:[/\\]+Users[/\\]+|/mnt/[a-z]/Users[/]|/Users[/]|/home/(?!phone(?:/|\b))[a-z0-9_.-]+)", re.I
    ),
    "private network": re.compile(
        r"(?<![\w.])(?:10\.\d{1,3}|192\.168|172\.(?:1[6-9]|2\d|3[01])|169\.254)\.\d{1,3}\.\d{1,3}(?![\w.])"
    ),
    "network hardware address": re.compile(r"(?i)(?<![\w:])(?:[0-9a-f]{2}:){5}[0-9a-f]{2}(?![\w:])"),
    "session or pairing data": re.compile(
        r"t3-thread:/{2}|mcp[:]launch:|(?:[?#&](?:token|pairingUrl)=|Bearer\s+)[\w%.-]{16,}", re.I
    ),
    "key material": re.compile(
        r"-----BEGIN [A-Z0-9 ]*PRIVATE KEY-----|ssh-(?:rsa|ed25519)\s+[A-Za-z0-9+/]{24,}|"
        r"\b(?:sk-(?:proj-)?[\w-]{24,}|gh[pousr]_[\w]{28,}|github_pat_[\w]{20,})"
    ),
    "literal Wi-Fi credential": re.compile(r"""(?i)^\s*(?:ssid|psk)\s*=\s*(?:["'][^"'$\s]+["']|[0-9a-f]{8,})\s*$"""),
}
EMAIL = re.compile(r"[\w.+-]+@[\w.-]+\.[a-zA-Z]{2,}\b")
UUID = re.compile(r"(?i)\b[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}\b")
# Early installed boot headers encode the private filesystem UUID as bytes,
# split across lines. The public header only allocates a buffer for the pin.
UUID_ARRAY = re.compile(r"(?i)\b(?=\w*uuid)\w+\s*\[[^\]\n]*\]\s*=\s*\{([^{}]*)\}")
BYTE_LITERAL = re.compile(r"(?i)\b(?:0x[0-9a-f]{1,2}|[0-9]{1,3})u?\b")


def sha(data):
    return hashlib.sha256(data).hexdigest()


def path_issue(name):
    path = PurePosixPath(name)
    if PRIVATE.search(name) or ".." in path.parts or path.is_absolute() or "\\" in name:
        return "private or unsafe path"
    if not re.fullmatch(r"[A-Za-z0-9_./+-]+", name):
        return "unexpected filename"
    if name not in ART and path.name not in TEXT_NAMES and path.suffix not in TEXT_SUFFIXES:
        return "unreviewed file type"
    return None


def content_issues(name, data):
    if name in ART:
        if sha(data) != ART[name]:
            yield "artwork changed, inspect image and provenance"
        return
    if b"\0" in data:
        yield "binary content"
        return
    try:
        body = data.decode("utf-8")
    except UnicodeDecodeError:
        yield "non-UTF-8 content"
        return
    notice = name.endswith("/LICENSE") and sha(data) == NOTICE_HASH
    for match in UUID_ARRAY.finditer(body):
        if len(BYTE_LITERAL.findall(match[1])) >= 16:
            line = body.count("\n", 0, match.start()) + 1
            yield f"line {line}, embedded volume identifier"
    for n, line in enumerate(body.splitlines(), 1):
        for reason, regex in PATTERNS.items():
            if regex.search(line):
                yield f"line {n}, {reason}"
        for value in EMAIL.findall(line):
            if not notice and not value.lower().endswith(".invalid"):
                yield f"line {n}, email address"
        for value in UUID.findall(line):
            if sha(value.lower().encode("ascii")) != USB_CLASS_HASH:
                yield f"line {n}, unique identifier"


def git(*args, data=None):
    return subprocess.run(["git", "--no-replace-objects", *args], input=data,
                          stdout=subprocess.PIPE, check=True).stdout


def entries(revision):
    if revision:
        tree = git("rev-parse", "--verify", "--end-of-options", f"{revision}^{{tree}}").strip().decode("ascii")
        raw = git("ls-tree", "--full-tree", "-rz", tree)
    else:
        raw = git("ls-files", "--full-name", "--stage", "-z")
    for item in raw.split(b"\0"):
        if not item:
            continue
        fields, name = item.split(b"\t", 1)
        mode, middle, last = fields.decode("ascii").split()
        if not revision and last != "0":
            mode = "unmerged"
        yield name.decode("utf-8", "surrogateescape"), mode, last if revision else middle


def review(revision=None):
    if git("rev-parse", "--show-prefix").strip():
        raise SystemExit("Run from the repository root")
    failed = False
    seen = {}
    ignored = set() if revision else set(git("ls-files", "-ci", "--exclude-standard", "-z").split(b"\0"))
    for name, mode, oid in entries(revision):
        issue = path_issue(name)
        if mode not in {"100644", "100755"}:
            issue = "unmerged, symlink or submodule"
        elif name.encode("utf-8", "surrogateescape") in ignored:
            issue = "ignored file tracked"
        if issue:
            print(f"{name!a} - {issue}", file=sys.stderr)
            failed = True
        else:
            seen[name] = oid
    if not seen:
        print("No source files found", file=sys.stderr)
        return 1
    request = "".join(oid + "\n" for oid in seen.values()).encode("ascii")
    info = git("cat-file", "--batch-check", data=request).splitlines()
    allowed = {}
    for (name, oid), header in zip(seen.items(), info, strict=True):
        object_id, kind, size = header.decode("ascii").split()
        if object_id != oid or kind != "blob" or int(size) > (4 * 1024 * 1024 if name in ART else TEXT_LIMIT):
            print(f"{name} - unexpected or oversized blob", file=sys.stderr)
            failed = True
        else:
            allowed[name] = oid
    with subprocess.Popen(["git", "--no-replace-objects", "cat-file", "--batch"],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
        for name, oid in allowed.items():
            process.stdin.write((oid + "\n").encode("ascii"))
            process.stdin.flush()
            blob, kind, size = process.stdout.readline().decode("ascii").split()
            data = process.stdout.read(int(size))
            if blob != oid or kind != "blob" or len(data) != int(size) or process.stdout.read(1) != b"\n":
                raise SystemExit("Could not verify Git object")
            for issue in content_issues(name, data):
                print(f"{name} - {issue}", file=sys.stderr)
                failed = True
        process.stdin.close()
        if process.wait():
            raise SystemExit("git cat-file failed")
    print(f"Checked {len(allowed)} source files in {'the requested tree' if revision else 'the Git index'}")
    return int(failed)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("revision", nargs="?", help="commit or tree (default: index)")
    sys.exit(review(parser.parse_args().revision))
