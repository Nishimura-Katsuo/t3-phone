"""Private ext4 identity shared by the ramdisk builder and first-install tool."""
from pathlib import Path
import uuid


def volume_id(directory: Path, *, create: bool = False) -> uuid.UUID:
    path = directory / "volume.uuid"
    if create and not path.exists():
        # An existing image needs its original pin. Never invent a replacement.
        if any((directory / name).exists() for name in ("system.sha256", "installed.sha256")):
            raise ValueError("Restore local/debian/volume.uuid from the original installation")
        with path.open("x", encoding="ascii", newline="\n") as stream:
            stream.write(str(uuid.uuid4()) + "\n")
    if path.is_symlink() or not path.is_file():
        raise ValueError("Missing private local/debian/volume.uuid")
    raw = path.read_text(encoding="ascii").strip()
    value = uuid.UUID(raw)
    if str(value) != raw or value.version != 4:
        raise ValueError("Expected a canonical version 4 volume UUID")
    return value
