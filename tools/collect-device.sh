#!/usr/bin/env bash
set -euo pipefail
if [[ $# -lt 1 || $# -gt 2 ]]; then
  echo "Uso: bash $0 <serial-adb> [pasta-nova-de-saída]" >&2
  exit 2
fi
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
adb=("${ADB:-adb}" -s "$1")
state=$("${adb[@]}" get-state)
state=${state%$'\r'}
case $state in
  device|recovery) ;;
  *) echo "Modo sem shell Android/recovery: $state" >&2; exit 1 ;;
esac
out=${2:-"$root/local/probes/$(date -u +%Y%m%dT%H%M%SZ)-$state"}
mkdir -p -- "$(dirname -- "$out")"
mkdir -- "$out"
echo "$state" > "$out/adb-state.txt"

collect() {
  local name=$1 command=$2 status=0
  "${adb[@]}" shell "$command" > "$out/$name.txt" 2> "$out/$name.stderr" || status=$?
  printf '%s\t%s\n' "$name" "$status" >> "$out/status.tsv"
}

collect identity 'for p in ro.product.manufacturer ro.product.model ro.product.device ro.build.fingerprint ro.bootloader ro.product.cpu.abilist ro.build.version.release ro.boot.slot_suffix ro.boot.dynamic_partitions ro.boot.verifiedbootstate ro.twrp.version; do printf "%s=%s\n" "$p" "$(getprop "$p")"; done; uname -a'
collect partitions 'cat /proc/partitions; ls -l /dev/block/by-name /dev/block/mapper'
collect mounts 'cat /proc/mounts'
collect display 'wm size; ls -l /dev/graphics /sys/class/graphics /sys/class/backlight /sys/class/leds; cat /sys/class/graphics/fb0/virtual_size /sys/class/graphics/fb0/bits_per_pixel'
collect input 'getevent -lp'
collect usb 'getprop sys.usb.controller; ls -l /sys/class/udc'
collect wifi 'ls -l /sys/class/net; cat /proc/modules'
echo "Relatório local em $out"
