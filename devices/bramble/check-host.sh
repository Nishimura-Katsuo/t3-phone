#!/bin/bash
# Offline only. This does not open the phone or read the private build inputs.
set -euo pipefail
cd "$(dirname "$0")"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
while IFS= read -r -d '' script; do
    bash -n "$script"
done < <(find . -type f \( -name '*.sh' -o -name start -o -name prepare -o -name mic-switch \) -print0)
cc -O2 -Wall -Wextra -Werror shell/test_motion.c -o "$work/motion"
"$work/motion"
cc -O2 -Wall -Wextra -Werror shell/test_power.c -o "$work/power"
"$work/power"
cross() {
    aarch64-linux-gnu-gcc -Os -s -static -Wall -Wextra -Werror "$@"
}
for program in init panel input bridge debian/bulk debian/restart; do
    cross "$program.c" -o "$work/$(basename "$program")"
done
cross -DT3_DEBIAN init.c -o "$work/init-debian"
echo "Seven ARM64 programs compiled"
python3 -B -m unittest discover -s . -p 'test_*.py'
