"""Print the load order from locally supplied module metadata. No module packaging."""
from pathlib import Path
import sys


def order(directory):
    def lines(file):
        return (directory / ("modules." + file)).read_text(encoding="utf-8").splitlines()

    def normalize(name):
        return Path(name).stem.replace("-", "_")

    camera = {normalize(p): p for p in lines("load") if p.startswith("cam") or p == "fw-update.ko"}
    deps = {}
    for line in lines("dep"):
        path, names = line.split(":")
        deps[normalize(path)] = [normalize(n) for n in names.split()]
    for line in lines("softdep"):
        if " pre: " not in line:
            continue
        name, names = line.split(" pre: ")
        mod = normalize(name.split()[1])
        if mod in camera:
            deps[mod].extend(normalize(n) for n in names.split())
    result, visiting = [], set()

    def add(mod):
        if mod not in camera or camera[mod] in result:
            return
        if mod in visiting:
            sys.exit(f"Module dependency cycle involving {mod}")
        visiting.add(mod)
        for name in deps[mod]:
            add(name)
        visiting.remove(mod)
        result.append(camera[mod])

    for mod in camera:
        if not mod.endswith("_late"):
            add(mod)
    add("cam_cci_late")
    add("cam_req_mgr_late")
    return result


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Usage: modules.py DIRECTORY")
    for module in order(Path(sys.argv[1])):
        print(module)
