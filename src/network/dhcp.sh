#!/bin/busybox sh
# udhcpc hook; runs in the initramfs only.
set -eu
bb=${BUSYBOX:-/bin/busybox}
resolv=${DHCP_RESOLV_CONF:-/etc/resolv.conf}
[ "$interface" = wlan0 ] || exit 1

case "$1" in
    deconfig|nak|leasefail)
        "$bb" route del default dev wlan0 2>/dev/null || :
        "$bb" ifconfig wlan0 0.0.0.0
        : > "$resolv"
        ;;
    bound|renew)
        "$bb" ifconfig wlan0 "$ip" netmask "${subnet:-255.255.255.255}" up
        "$bb" route del default dev wlan0 2>/dev/null || :
        if [ -n "${router:-}" ]; then
            gateway=${router%% *}
            "$bb" route add default gw "$gateway" dev wlan0
        fi
        : > "$resolv"
        for server in ${dns:-}; do
            case "$server" in
                *[!0-9.]*|'') continue ;;
            esac
            printf 'nameserver %s\n' "$server" >> "$resolv"
        done
        ;;
esac
