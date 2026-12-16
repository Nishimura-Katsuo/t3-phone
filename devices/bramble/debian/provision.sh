#!/bin/bash
# Post-install on the Pixel. Never touches boot or storage layout.
set -euo pipefail
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
export DEBIAN_FRONTEND=noninteractive LC_ALL=C
umask 022
cd "$(dirname "$0")/.."
test "$(id -u)" = 0
test -f /etc/t3/installed
test "$(dpkg --print-architecture)" = arm64
grep -aq 'Bramble' /sys/firmware/devicetree/base/model
test -f shell/ui/index.html
case "$1" in
    install)
        apt-get -o Acquire::ForceIPv4=true -o Acquire::Retries=2 update --error-on=any
        apt-get -o Acquire::ForceIPv4=true --no-install-recommends -y install \
            curl ca-certificates git ripgrep iproute2 iptables libwpewebkit-2.0-dev libwpebackend-fdo-1.0-dev \
            libdrm-dev libpng-dev libwayland-dev pkg-config fonts-inter fonts-noto-core \
            fontconfig gcc g++ make dbus-daemon file libatomic1 util-linux tzdata \
            acl libegl-dev libgles-dev libepoxy-dev libgl1-mesa-dri libvulkan1 v4l-utils libyuv-dev libjpeg62-turbo-dev liblz4-dev \
            systemd-sysv libpam-systemd libnss-systemd dbus-user-session \
            udev systemd-timesyncd systemd-resolved systemd-zram-generator wpasupplicant \
            cron sudo openssh-sftp-server \
            build-essential cmake ninja-build libssl-dev python3-dev python3-venv python3-pip \
            nodejs npm man-db manpages manpages-dev bash-completion tmux vim-tiny htop \
            wget jq zip unzip zstd netcat-openbsd dnsutils lsof strace patch bc libcap2-bin \
            iputils-ping ncurses-term rsync less nano
        if ! id phone >/dev/null 2>&1; then useradd -U -m -s /bin/bash phone; fi
        /bin/bash debian/openssh.sh
        if ! id shellui >/dev/null 2>&1; then
            useradd -r -U -m -d /var/lib/shellui -s /usr/sbin/nologin shellui
        fi
        chmod 700 /home/phone /var/lib/shellui
        ;;
    build) ;;
    *) exit 2 ;;
esac
test "$(id -u phone)" -ne 0
test "$(id -u shellui)" -ne 0
if ! id t3view >/dev/null 2>&1; then
    useradd -r -U -m -d /var/lib/t3view -s /usr/sbin/nologin t3view
fi
test "$(id -u t3view)" -ne 0
install -d -m 700 -o t3view -g t3view /var/lib/t3view /var/lib/t3view/run
install -d -m 755 /usr/local/libexec
out=$(mktemp -d /usr/local/libexec/.t3-install.XXXXXXXX)
trap 'rm -rf -- "$out"' EXIT
compile() {
    gcc -O2 -Wall -Wextra -Werror -Wformat=2 -D_FORTIFY_SOURCE=2 -fstack-protector-strong "$@"
}
compile shell/seat.c -o "$out/t3-seat" $(pkg-config --cflags --libs libdrm) -lyuv -ljpeg
compile shell/pattern.c -o "$out/t3-pattern"
compile shell/webkit.c -o "$out/t3-webkit" \
    $(pkg-config --cflags --libs wpe-webkit-2.0 wpebackend-fdo-1.0 wayland-server liblz4) -lyuv
compile -shared -fPIC -Wno-unused-function -I shell gpu/bridge.c -o "$out/bridge.so" -lGLESv2 -lEGL
compile gpu/probe.c -o "$out/probe" -lEGL -lGLESv2
for tool in bridge.so probe; do
    install -m 755 "$out/$tool" "gpu/$tool.new"
    mv -f "gpu/$tool.new" "gpu/$tool"
done
compile shell/readback.c -o "$out/t3-readback" $(pkg-config --cflags --libs libdrm libpng)
chmod 700 "$out/t3-seat" "$out/t3-readback"
for tool in t3-seat t3-webkit t3-readback t3-pattern; do mv -f "$out/$tool" /usr/local/libexec/; done
install -m 755 debian/t3-install.sh /usr/local/sbin/t3-install
as_phone() {
    setpriv --reuid=phone --regid=phone --init-groups --reset-env \
        env HOME=/home/phone LANG=C.UTF-8 "$@"
}
if [ "$1" = install ] && [ ! -x /home/phone/.local/bin/t3 ]; then
    as_phone /usr/local/sbin/t3-install
fi
test -x /home/phone/.local/bin/t3
install -d -m 755 -o phone -g phone /srv/t3-shell
if [ ! -f /srv/t3-shell/index.html ]; then
    as_phone install -m 644 shell/ui/* /srv/t3-shell/
fi
as_phone mkdir -p /home/phone/Projects
if [ ! -e /home/phone/Projects/Phone ] && [ ! -L /home/phone/Projects/Phone ]; then
    as_phone ln -sT /srv/t3-shell /home/phone/Projects/Phone
fi
if [ "$1" = install ]; then
    # Leave any personal instructions in the home directory alone.
    as_phone cp --update=none -T shell/PHONE-GUIDE.md /home/phone/AGENTS.md
fi
for service in shell/display.sh debian/dhcp.sh debian/network.sh debian/wifi.sh debian/hardware.sh usb.sh; do
    dest=/t3/$(basename "$service")
    install -m 755 "$service" "$dest.new"
    mv -f "$dest.new" "$dest"
done
if [ "$1" = install ]; then /bin/bash debian/systemd/install.sh; fi
echo "Installed local services and WPE host. Existing UI edits are preserved."
