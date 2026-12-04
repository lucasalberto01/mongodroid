#!/usr/bin/env bash
# Build independente para validar WPA2 no TWRP antes de integrar a UI.
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
root=$PWD
source build/profile.sh
musl=$MUSL_ARM_PREFIX
headers=$WPA_LINUX_HEADERS
source_dir=$WPA_SOURCE_DIR
compiler=$ARM_GCC
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cp -r "$source_dir"/{src,wpa_supplicant} "$work/"
cd "$work/wpa_supplicant"
cat > .config <<EOF
CONFIG_DRIVER_WEXT=y
CONFIG_CTRL_IFACE=y
CONFIG_TLS=internal
CONFIG_CRYPTO=internal
CONFIG_INTERNAL_LIBTOMMATH=y
CONFIG_NO_WPS=y
CFLAGS += ${arm_flags[*]} -fno-pie -isystem $musl/include -idirafter $headers
LDFLAGS += -static -nostdlib -L$musl/lib $musl/lib/crt1.o $musl/lib/crti.o
LIBS += -Wl,--start-group $musl/lib/libc.a -lgcc -Wl,--end-group $musl/lib/crtn.o
LIBS_c += -Wl,--start-group $musl/lib/libc.a -lgcc -Wl,--end-group $musl/lib/crtn.o
EOF
make -j8 CC="$compiler" wpa_supplicant wpa_cli
mkdir -p "$root/artifacts/work"
cp wpa_supplicant wpa_cli "$root/artifacts/work/"
