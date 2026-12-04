#!/bin/busybox sh
# Start WPA2 and DHCP using a private, runtime-only supplicant config.
set -eu
export PATH=/bin
umask 077
config=${1:?Informe o caminho da configuracao WPA2 temporaria}
control=/tmp/a01-wpa

[ -f "$config" ]
exec </dev/null >>/dev/kmsg 2>&1
/bin/wpa_supplicant -B -Dwext -iwlan0 -c"$config"
attempt=0
while [ "$attempt" -lt 20 ]; do
    state=$(/bin/wpa_cli -p "$control" -i wlan0 status | /bin/busybox grep '^wpa_state=' || :)
    if [ "$state" = 'wpa_state=COMPLETED' ]; then
        printf 'HELLO_INIT: WPA2 complete, starting DHCP\n'
        if /bin/busybox udhcpc -i wlan0 -n -p /tmp/a01-dhcp.pid -s /wifi/dhcp.sh; then
            exit 0
        fi
        break
    fi
    attempt=$((attempt + 1))
    /bin/busybox sleep 1
done
printf 'HELLO_INIT: Wi-Fi attempt ended: %s\n' "$state"
/bin/wpa_cli -p "$control" -i wlan0 terminate >/dev/null || :
exit 1
