#!/usr/bin/env bash
# build_all.sh - compila init, gera ramdisk, monta boot.img e valida
set -e
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
mkdir -p artifacts/work
source build/profile.sh
MUSL=$MUSL_ARM_PREFIX
QUICKJS=$QUICKJS_DIR
WPA=$WPA_SOURCE_DIR/src

if [ ! -f "$MUSL/lib/libc.a" ]; then
  echo "musl ARM32 nao encontrada em $MUSL" >&2
  echo 'Prepare os insumos com make build ROM_DIR="/caminho/para/ROM".' >&2
  exit 1
fi

if [ ! -f "$QUICKJS/quickjs.h" ]; then
  echo "Fontes QuickJS nao encontrados em $QUICKJS" >&2
  exit 1
fi

echo "================ [1/4] COMPILANDO init ================"
stb_revision=6b5799bae8a1fe3792691ef4b72ae26434c3e799
stb_hash=dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020
if ! sha256sum --check --status <<< "$stb_hash  artifacts/work/stb_image.h" 2>/dev/null; then
  curl -fsSL --max-time 60 \
    "https://raw.githubusercontent.com/nothings/stb/$stb_revision/stb_image.h" \
    -o artifacts/work/stb_image.h.new
  sha256sum --check <<< "$stb_hash  artifacts/work/stb_image.h.new"
  mv artifacts/work/stb_image.h.new artifacts/work/stb_image.h
fi
stb_write_hash=5d89edc8bffd848f3e138b2a1dbec67aadbed591894bde16ade7c83dc233af9b
if ! sha256sum --check --status <<< "$stb_write_hash  artifacts/work/stb_image_write.h" 2>/dev/null; then
  curl -fsSL --max-time 60 \
    "https://raw.githubusercontent.com/nothings/stb/$stb_revision/stb_image_write.h" \
    -o artifacts/work/stb_image_write.h.new
  sha256sum --check <<< "$stb_write_hash  artifacts/work/stb_image_write.h.new"
  mv artifacts/work/stb_image_write.h.new artifacts/work/stb_image_write.h
fi
# Fonte e rasterizador fixados por hash para builds reproduzíveis.
font_revision=a3ce071dcb9e6fee84b92523b8064a9eee8742ad
font_hash=b35dd9d2131d5d83a9b87fe9ad22c6288fa3d17688d43302c14da29812417d63
if ! sha256sum --check --status <<< "$font_hash  artifacts/work/UbuntuMono-Regular.ttf" 2>/dev/null; then
  curl -fsSL --max-time 60 "https://raw.githubusercontent.com/google/fonts/$font_revision/ufl/ubuntumono/UbuntuMono-Regular.ttf" -o artifacts/work/UbuntuMono-Regular.ttf.new
  sha256sum --check <<< "$font_hash  artifacts/work/UbuntuMono-Regular.ttf.new"
  mv artifacts/work/UbuntuMono-Regular.ttf.new artifacts/work/UbuntuMono-Regular.ttf
fi
truetype_hash=428cfe93520f2aed5e413a220b0db5bba5b17e2ebe5a64e4a8efa9eeeb67ec5f
if ! sha256sum --check --status <<< "$truetype_hash  artifacts/work/stb_truetype.h" 2>/dev/null; then
  curl -fsSL --max-time 60 "https://raw.githubusercontent.com/nothings/stb/$stb_revision/stb_truetype.h" -o artifacts/work/stb_truetype.h.new
  sha256sum --check <<< "$truetype_hash  artifacts/work/stb_truetype.h.new"
  mv artifacts/work/stb_truetype.h.new artifacts/work/stb_truetype.h
fi
python3 -c 'from pathlib import Path; print(",".join(map(str, Path("artifacts/work/UbuntuMono-Regular.ttf").read_bytes())))' > artifacts/work/ubuntu_mono_ttf.inc
python3 - artifacts/work/ui_js.inc <<'PY'
from pathlib import Path
import sys

ui = Path("src/ui")
sources = (ui / "sources.txt").read_text().split()
bundle = b"\n".join((ui / source).read_bytes() for source in sources)
Path(sys.argv[1]).write_text(",".join(map(str, bundle + b"\0")) + "\n")
app_bundle = b"\n".join((ui / source).read_bytes() for source in ("app-components.js", "components.js", "shared-keyboard.js"))
Path(sys.argv[1]).with_name("app_components_js.inc").write_text(
    ",".join(map(str, app_bundle + b"\0")) + "\n")
PY
python3 -c 'from pathlib import Path; print(",".join(map(str, Path("src/ui/image-viewer.js").read_bytes() + b"\0")))' > artifacts/work/image_viewer_js.inc
python3 -c 'from pathlib import Path; print(",".join(map(str, Path("src/network/fetch.js").read_bytes() + b"\0")))' > artifacts/work/fetch_js.inc
"$ARM_GCC" \
  -std=gnu11 -Os "${arm_flags[@]}" -fno-pie -fwrapv \
  -ffunction-sections -fdata-sections -DCONFIG_CRYPTO_INTERNAL -DCONFIG_VERSION="\"$(cat "$QUICKJS/VERSION")\"" \
  -D_GNU_SOURCE -include "$device_dir/device.h" -I src -I "$QUICKJS" -I artifacts/work -I "$WPA" -I "$WPA/utils" \
  -nostdlib -static -Wl,--gc-sections -isystem "$MUSL/include" \
  -o artifacts/work/init "$MUSL/lib/crt1.o" "$MUSL/lib/crti.o" \
  src/init.c src/{graphics,network,runtime,storage,system,ui,usb}/*.c \
  "$QUICKJS"/{quickjs,dtoa,libregexp,libunicode,cutils}.c \
  "$WPA"/crypto/{sha1,sha1-internal,sha1-pbkdf2}.c "$WPA/utils/common.c" \
  -Wl,--start-group "$MUSL/lib/libc.a" -lgcc -Wl,--end-group \
  "$MUSL/lib/crtn.o"
file artifacts/work/init
ls -l artifacts/work/init

echo "================ [2/4] GERANDO RAMDISK ================"
curl_hash=e34d59a37903cdfc1d7807ae3b8659f708d1f44eff68790f716d33e257b101b7
if ! sha256sum --check --status <<< "$curl_hash  artifacts/work/curl-armhf" 2>/dev/null; then
  curl -fsSL --max-time 60 \
    https://github.com/moparisthebest/static-curl/releases/download/v8.21.0/curl-armhf \
    -o artifacts/work/curl-armhf.new
  sha256sum --check <<< "$curl_hash  artifacts/work/curl-armhf.new"
  mv artifacts/work/curl-armhf.new artifacts/work/curl-armhf
fi
bash build/build_wpa.sh
packages=()
for app in "${apps[@]}"; do
  package=$(bash build/build-app.sh "$app")
  packages+=("$package")
done
ramdisk_apps=()
for package in "${packages[@]}"; do
  ramdisk_apps+=(--app "$package")
done
gpu_firmware_args=()
if [[ $profile == samsung/sm-a015m || -f $GPU_FIRMWARE_MANIFEST ]]; then
  if [[ ! -f $GPU_FIRMWARE_MANIFEST ]]; then
    echo "Manifesto GPU ausente: $GPU_FIRMWARE_MANIFEST" >&2
    exit 1
  fi
  gpu_firmware_args=(--gpu-firmware-dir "$GPU_FIRMWARE_DIR"
                     --gpu-firmware-manifest "$GPU_FIRMWARE_MANIFEST")
fi
python3 build/build_ramdisk.py --wifi-layout "$device_dir/wifi-files.json" \
  "${gpu_firmware_args[@]}" "${ramdisk_apps[@]}" \
  artifacts/work/init artifacts/work/rootfs.cpio.gz \
  "$WIFI_VENDOR_IMAGE" "$WIFI_FIRMWARE_DIR" "$WIFI_BUSYBOX" \
  artifacts/work/curl-armhf "${CURL_CA_BUNDLE_FILE:-/etc/ssl/certs/ca-certificates.crt}"

echo "================ [3/4] MONTANDO BOOT.IMG ================"
bash build/build_boot.sh

echo "================ [4/4] VERIFICANDO ================"
bash build/verify_boot.sh

echo "================ BUILD OK ================"
sha256sum "artifacts/$image_name"
