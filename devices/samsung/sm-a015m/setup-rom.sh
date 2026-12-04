#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../../.."
source build/profile.sh

firmware_ready() {
  [[ -s "$inputs/boot.img" && -s "$STOCK_BOOT_DIR/kernel" &&
     -s "$STOCK_BOOT_DIR/dtb" && -s "$WIFI_VENDOR_IMAGE" ]] || return 1
  if ! python3 - "$device_dir/wifi-files.json" "$WIFI_FIRMWARE_DIR" <<'PY'
import json
import sys
from pathlib import Path

layout = json.loads(Path(sys.argv[1]).read_text())
folder = Path(sys.argv[2])
sys.exit(any(not (folder / name).is_file() or not (folder / name).stat().st_size
             for name in layout["firmware"]))
PY
  then
    return 1
  fi
  python3 "$PWD/build/extract_gpu_firmware.py" \
    --manifest "$GPU_FIRMWARE_MANIFEST" --verify-dir "$GPU_FIRMWARE_DIR" >/dev/null 2>&1 || return 1
}

if [[ ${1:-} == --check ]]; then
  firmware_ready && exit 0
  exit 3
fi
if [[ $# == 1 && -d $1 ]]; then
  shopt -s nullglob
  ap_files=("$1"/AP_A015MUBS5CWI3_*.tar.md5)
  bl_files=("$1"/BL_A015MUBS5CWI3_*.tar.md5)
  if [[ ${#ap_files[@]} == 1 && ${#bl_files[@]} == 1 ]]; then
    set -- "${ap_files[0]}" "${bl_files[0]}"
  fi
fi
if [[ $# != 2 || ! -f $1 || ! -f $2 || ${1##*/} != AP_A015MUBS5CWI3_*.tar.md5 ||
      ${2##*/} != BL_A015MUBS5CWI3_*.tar.md5 ]]; then
  echo "Forneça uma pasta com um AP e um BL A015MUBS5CWI3, ou os dois arquivos (AP, BL)." >&2
  exit 2
fi
if firmware_ready; then
  echo "Insumos do A01 já preparados em $inputs."
  exit 0
fi

ap=$(realpath -- "$1")
bl=$(realpath -- "$2")
mkdir -p -- "$inputs"
stage=$(mktemp -d "$inputs/.rom.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
[[ $(sha256sum < "$bl") == "9e1ee45928858e5422289a73511b03cefafc3a61471e5c3c4b7d2d7c2e913c8f  -" ]] || {
  echo "O SHA-256 do pacote BL não corresponde ao firmware A015MUBS5CWI3." >&2
  exit 1
}

echo "Extraindo boot, kernel e DTB do AP..."
HELLO_INPUTS="$stage" STOCK_BOOT_DIR="$stage/boot-unpacked" \
  bash "$device_dir/extract-boot.sh" "$ap"
echo "Extraindo Vendor da imagem super do AP..."
tar -xOf "$ap" super.img.lz4 | lz4 -dc > "$stage/super.img"
python3 "$tools/lpunpack/lpunpack.py" -p vendor "$stage/super.img" "$stage"
(cd "$stage"; sha256sum --check <<< "732e27bfcbd76ebf842cde80e0b42a36aeb3591a1cb57ab83f626d823b9ac805  vendor.img")
python3 - "$device_dir/wifi-files.json" "$stage" <<'PY'
import json
import subprocess
import sys
from pathlib import Path

layout = json.loads(Path(sys.argv[1]).read_text())
stage = Path(sys.argv[2])
for source in layout["vendor"]:
    # Use cwd para que o caminho passado ao debugfs não contenha espaços.
    name = Path(source).name
    subprocess.run(["debugfs", "-R", f"dump {source} {name}", "vendor.img"],
                   cwd=stage, check=True)
    if not (stage / name).is_file() or not (stage / name).stat().st_size:
        sys.exit(f"Arquivo ausente no Vendor stock: {source}")
PY

echo "Extraindo firmware e GPU zap do BL..."
tar -xOf "$bl" NON-HLOS.bin.lz4 | lz4 -dc > "$stage/NON-HLOS.bin"
mkdir "$stage/wcnss"
mcopy=${MCOPY:-"$tools/mtools/usr/bin/mcopy"}
"$mcopy" -i "$stage/NON-HLOS.bin" '::/image/wcnss.*' "$stage/wcnss/"
python3 build/extract_gpu_firmware.py \
  --manifest "$GPU_FIRMWARE_MANIFEST" \
  --vendor-image "$stage/vendor.img" \
  --non-hlos "$stage/NON-HLOS.bin" \
  --output-dir "$stage/gpu-fw"
(inputs=$stage STOCK_BOOT_DIR=$stage/boot-unpacked WIFI_VENDOR_IMAGE=$stage/vendor.img \
  WIFI_FIRMWARE_DIR=$stage/wcnss GPU_FIRMWARE_DIR=$stage/gpu-fw; firmware_ready)

install_input() {
  if [[ ! -e $2 ]]; then
    mkdir -p -- "$(dirname -- "$2")"
    mv -T -- "$1" "$2"
  fi
}
install_input "$stage/boot.img" "$inputs/boot.img"
install_input "$stage/boot-unpacked" "$STOCK_BOOT_DIR"
install_input "$stage/vendor.img" "$WIFI_VENDOR_IMAGE"
install_input "$stage/wcnss" "$WIFI_FIRMWARE_DIR"
if ! python3 build/extract_gpu_firmware.py --manifest "$GPU_FIRMWARE_MANIFEST" \
    --verify-dir "$GPU_FIRMWARE_DIR" >/dev/null 2>&1; then
  if [[ $GPU_FIRMWARE_DIR != "$inputs/gpu-fw" && -e $GPU_FIRMWARE_DIR ]]; then
    echo "Cache GPU inválido em $GPU_FIRMWARE_DIR. Verifique com extract_gpu_firmware.py --verify-dir e mova o cache antes de repetir." >&2
    exit 1
  fi
  if [[ -d $GPU_FIRMWARE_DIR ]]; then
    for blob in "$stage/gpu-fw/"*; do
      mv -fT -- "$blob" "$GPU_FIRMWARE_DIR/${blob##*/}"
    done
  else
    install_input "$stage/gpu-fw" "$GPU_FIRMWARE_DIR"
  fi
fi
if ! firmware_ready; then
  echo "Insumos incompletos em $inputs. Mova os arquivos locais incompletos e rode o setup novamente." >&2
  exit 1
fi
echo "Firmware pronto em $inputs."
