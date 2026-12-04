#!/usr/bin/env bash
set -euo pipefail

serial=
if [[ ${1:-} == --serial && $# -ge 2 ]]; then
  serial=$2
  shift 2
fi
if [[ $# == 1 && -d $1 ]]; then
  shopt -s nullglob
  ap=("$1"/AP_*.tar.md5)
  bl=("$1"/BL_*.tar.md5)
  if [[ ${#ap[@]} == 1 && ${#bl[@]} == 1 ]]; then
    set -- "${ap[0]}" "${bl[0]}"
  else
    echo "A pasta $1 deve conter exatamente um AP e um BL extraídos da ROM." >&2
    exit 2
  fi
fi
if [[ $# != 2 || ! -f $1 || ! -f $2 ||
      ! ${1##*/} =~ ^AP_([A-Z0-9]+)_.*\.tar\.md5$ ]]; then
  echo "Uso: bash tools/pre-porting.sh [--serial SERIAL] <pasta-da-ROM | AP BL>" >&2
  exit 2
fi
revision=${BASH_REMATCH[1]}
if [[ ${2##*/} != BL_"$revision"_*.tar.md5 ]]; then
  echo "AP e BL precisam pertencer à mesma revisão: $revision." >&2
  exit 2
fi

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
adb=${ADB:-adb}
if [[ -z ${ADB:-} ]] && ! command -v adb >/dev/null; then
  adb=adb.exe
fi
if [[ -z $serial ]]; then
  if ! serial=$("$adb" get-serialno); then
    echo "Conecte um aparelho com ADB autorizado; use --serial se houver mais de um." >&2
    exit 1
  fi
  serial=${serial%$'\r'}
fi
if [[ -z $serial || $serial == unknown ]]; then
  echo "Conecte um aparelho com ADB autorizado ou indique --serial." >&2
  exit 1
fi

unpack_dir=${MKBOOTIMG_DIR:-"${HELLO_TOOLS:-"$root/local/tools"}/mkbootimg"}
if [[ ! -f "$unpack_dir/unpack_bootimg.py" ]]; then
  echo "Prepare o mkbootimg conforme docs/build.md ou indique MKBOOTIMG_DIR." >&2
  exit 1
fi
mkdir -p "$root/local/probes"
out=$(mktemp -d "$root/local/probes/pre-porting-$revision-XXXXXX")
echo "Relatório: $out"
ADB="$adb" bash "$root/tools/collect-device.sh" "$serial" "$out/device"
tar -tf "$1" > "$out/AP.txt"
tar -tf "$2" > "$out/BL.txt"
if grep -Fxq boot.img.lz4 "$out/AP.txt"; then
  tar -xOf "$1" boot.img.lz4 | lz4 -dc > "$out/boot-stock.img"
else
  tar -xOf "$1" boot.img > "$out/boot-stock.img"
fi
python3 "$unpack_dir/unpack_bootimg.py" --boot_img "$out/boot-stock.img" \
  --out "$out/boot-unpacked" | tee "$out/boot-header.txt"

installed=$(sed -n 's/^ro\.bootloader=//p' "$out/device/identity.txt" | tr -d '\r')
{
  printf 'Firmware selecionado: %s\n' "$revision"
  printf 'Bootloader informado pelo aparelho: %s\n' "${installed:-desconhecido}"
  if [[ -n $installed && $installed != "$revision" ]]; then
    echo "As revisões são diferentes. Confirme a ROM de referência antes de preparar o port."
  fi
} | tee "$out/resumo.txt"

python3 "$unpack_dir/unpack_bootimg.py" --boot_img "$out/boot-stock.img" \
  --out "$out/boot-unpacked" --format=mkbootimg -0 > "$out/mkbootimg-args.nul"
python3 "$root/tools/draft-profile.py" "$out" "$revision"
