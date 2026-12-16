#!/bin/bash
# Keep the T3 user's direct listener restricted even when the CLI enables LAN.
# This unit only manages access to port 3773. T3 itself is a vendor user unit.
set -euo pipefail
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
allow=
if [ -e /etc/t3/desktop-lan ]; then
    read -r client device extra < /etc/t3/desktop-lan
    address='^([0-9]{1,3}\.){3}[0-9]{1,3}$'
    [[ -z "$extra" && "$client" =~ $address && "$device" =~ $address && "$client" != "$device" ]]
    allow="-A T3_PHONE -i wlan0 -s $client/32 -d $device/32 -j RETURN"
fi
filter() {
    local tool=$1 permit=$2 rule=
    if ! "$tool" -w 4 -C INPUT ! -i lo -p tcp --dport 3773 -j T3_PHONE 2>/dev/null; then
        rule='-I INPUT 1 ! -i lo -p tcp --dport 3773 -j T3_PHONE'
    fi
    "$tool-restore" --noflush --wait 4 <<RULES
*filter
:T3_PHONE - [0:0]
$permit
-A T3_PHONE -j DROP
$rule
COMMIT
RULES
    "$tool" -w 4 -C INPUT ! -i lo -p tcp --dport 3773 -j T3_PHONE
}
filter iptables-legacy "$allow"
filter ip6tables-legacy ""
touch /run/t3-lan-filter.ready
