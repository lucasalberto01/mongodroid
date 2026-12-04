#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
build_after_setup=false
if [[ ${1:-} == --build ]]; then
  build_after_setup=true
  shift
fi

if [[ $# -gt 0 && $1 != --check-rom ]]; then
  if [[ $# == 1 && -d $1 ]]; then
    shopt -s nullglob
    ap_files=("$1"/AP_*.tar.md5)
    bl_files=("$1"/BL_*.tar.md5)
    if [[ ${#ap_files[@]} == 1 && ${#bl_files[@]} == 1 ]]; then
      set -- "${ap_files[0]}" "${bl_files[0]}"
    fi
  fi
  if [[ $# != 2 || ! -f $1 || ! -f $2 ||
        ! ${1##*/} =~ ^AP_([A-Z0-9]+)_.*\.tar\.md5$ ]]; then
    echo "Informe um AP e um BL originais, ou uma pasta com exatamente um de cada." >&2
    exit 2
  fi
  revision=${BASH_REMATCH[1]}
  if [[ ${2##*/} != BL_"$revision"_*.tar.md5 ]]; then
    echo "AP e BL precisam pertencer à mesma revisão da ROM: $revision." >&2
    exit 2
  fi
  matched=
  for candidate in devices/samsung/*/profile.sh; do
    if (source "$candidate"; [[ ${samsung_firmware:-} == "$revision" ]]); then
      matched=${candidate#devices/}
      matched=${matched%/profile.sh}
      break
    fi
  done
  if [[ -z $matched ]]; then
    echo "ROM Samsung $revision sem perfil de build. Veja docs/porting.md." >&2
    exit 2
  fi
  if [[ -n ${HELLO_DEVICE:-} && $HELLO_DEVICE != "$matched" ]]; then
    echo "A ROM $revision corresponde a $matched, não a $HELLO_DEVICE." >&2
    exit 2
  fi
  export HELLO_DEVICE=$matched
fi
source build/profile.sh

if [[ ! -f "$device_dir/setup-rom.sh" ]]; then
  echo "O perfil $profile não oferece preparação automática da ROM." >&2
  exit 1
fi
if [[ ${1:-} == --check-rom ]]; then
  exec bash "$device_dir/setup-rom.sh" --check
fi

missing=()
for command in git curl make gcc python3 lz4 debugfs file flock dpkg-deb apt-get; do
  command -v "$command" >/dev/null || missing+=("$command")
done
if ((${#missing[@]})); then
  echo "Ferramentas do host ausentes: ${missing[*]}" >&2
  echo "No Ubuntu/WSL, instale: sudo apt install build-essential git curl python3 lz4 e2fsprogs file util-linux ca-certificates" >&2
  exit 1
fi

if [[ $# == 0 ]] && ! bash "$device_dir/setup-rom.sh" --check; then
  echo "Informe a pasta da ROM: make build ROM_DIR=/caminho/para/ROM" >&2
  exit 3
fi

mkdir -p -- "$tools"
exec 9>"$tools/.setup.lock"
flock 9
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

fetch_git() {
  local destination=$1 url=$2 revision=$3
  if [[ -d "$destination" ]]; then return; fi
  local checkout="$work/$(basename -- "$destination")"
  git init -q "$checkout"
  git -C "$checkout" fetch -q --depth 1 "$url" "$revision"
  git -C "$checkout" -c core.symlinks=true checkout -q --detach FETCH_HEAD
  mkdir -p -- "$(dirname -- "$destination")"
  mv -T -- "$checkout" "$destination"
}

download() {
  local url=$1 checksum=$2 destination=$3
  curl -fLSs --retry 3 --connect-timeout 20 -o "$destination" "$url"
  sha256sum --check <<< "$checksum  $destination"
}

install_package() {
  local package=$1 destination=$2
  mkdir "$work/$package"
  (
    cd "$work/$package"
    apt-get download "$package"
    dpkg-deb -x ./*.deb payload
    mv -T -- payload "$destination"
  )
}

if [[ ! -x "$ARM_GCC" ]]; then
  fetch_git "$tools/arm-gcc" \
    https://github.com/LineageOS/android_prebuilts_gcc_linux-x86_arm_arm-linux-androideabi-4.9.git \
    111258a10e017f067b27e6cfcea7619d753f3309
fi
fetch_git "$QUICKJS_DIR" https://github.com/bellard/quickjs.git \
  1febd3c32a91a246a452428b33020a4a5ebc2c21
fetch_git "$MKBOOTIMG_DIR" https://github.com/LineageOS/android_system_tools_mkbootimg.git \
  d2bb0af5ba6d3198a3e99529c97eda1be0b5a093
fetch_git "$DOOMGENERIC_DIR" https://github.com/ozkl/doomgeneric.git \
  e257a09527062bfb986b6e5e0780839b6cbd5b71

if [[ ! -f "$MUSL_ARM_PREFIX/lib/libc.a" ]]; then
  download https://musl.libc.org/releases/musl-1.2.5.tar.gz \
    a9a118bbe84d8764da0ea0d28b3ab3fae8477fc7e4085d90102b8596fc7c75e4 "$work/musl.tar.gz"
  tar -xf "$work/musl.tar.gz" -C "$work"
  (
    cd "$work/musl-1.2.5"
    gcc_dir=$(dirname -- "$ARM_GCC")
    CC="$ARM_GCC" AR="$gcc_dir/arm-linux-androideabi-ar" \
      RANLIB="$gcc_dir/arm-linux-androideabi-ranlib" CFLAGS=-mfloat-abi=soft \
      ./configure --target=arm-linux --disable-shared --prefix=/ --exec-prefix=/
    make -j"$(nproc)" > "$work/musl-build.log" 2>&1 || { tail -60 "$work/musl-build.log"; exit 1; }
    make DESTDIR="$work/musl-install" install > "$work/musl-install.log" 2>&1 || {
      tail -60 "$work/musl-install.log"; exit 1;
    }
  )
  mkdir -p -- "$(dirname -- "$MUSL_ARM_PREFIX")"
  mv -T -- "$work/musl-install" "$MUSL_ARM_PREFIX"
fi
if [[ ! -d "$WPA_SOURCE_DIR" ]]; then
  download https://w1.fi/releases/wpa_supplicant-2.11.tar.gz \
    912ea06f74e30a8e36fbb68064d6cdff218d8d591db0fc5d75dee6c81ac7fc0a "$work/wpa.tar.gz"
  tar -xf "$work/wpa.tar.gz" -C "$work"
  mv -T -- "$work/wpa_supplicant-2.11" "$WPA_SOURCE_DIR"
fi
if [[ ! -d "$WPA_LINUX_HEADERS" ]]; then
  install_package linux-libc-dev-armhf-cross "$tools/arm-linux-headers"
fi
if [[ ! -s "$WIFI_BUSYBOX" ]]; then
  download https://busybox.net/downloads/binaries/1.31.0-defconfig-multiarch-musl/busybox-armv7l \
    cd04052b8b6885f75f50b2a280bfcbf849d8710c8e61d369c533acf307eda064 "$work/busybox"
  install -m 755 -- "$work/busybox" "$WIFI_BUSYBOX"
fi

if ! bash "$device_dir/setup-rom.sh" --check; then
  fetch_git "$tools/lpunpack" https://github.com/unix3dgforce/lpunpack.git \
    c59b8f3b069c5a8aa438a049fa4a091177172434
  if [[ ! -x "$tools/mtools/usr/bin/mcopy" ]]; then
    install_package mtools "$tools/mtools"
  fi
  bash "$device_dir/setup-rom.sh" "$@"
fi
echo "Setup concluído para $profile."
if $build_after_setup; then
  flock -u 9
  bash build/build_all.sh
  bash build/prepare_artifacts.sh
fi
