# Carregado pelos scripts de build a partir da raiz do repositório.
profile=${HELLO_DEVICE:-samsung/sm-a015m}
if [[ ! $profile =~ ^[a-z0-9-]+/[a-z0-9-]+$ || ! -f devices/$profile/profile.sh ]]; then
  echo "Perfil desconhecido: $profile" >&2
  exit 1
fi
device_dir="$PWD/devices/$profile"
inputs=${HELLO_INPUTS:-"$PWD/local/$profile"}
tools=${HELLO_TOOLS:-"$PWD/local/tools"}
inputs=$(realpath -m -- "$inputs")
tools=$(realpath -m -- "$tools")
source "$device_dir/profile.sh"

export ARM_GCC=${ARM_GCC:-"$tools/arm-gcc/bin/real-arm-linux-androideabi-gcc"}
export MUSL_ARM_PREFIX=${MUSL_ARM_PREFIX:-"$tools/musl-arm"}
export WPA_SOURCE_DIR=${WPA_SOURCE_DIR:-"$tools/wpa_supplicant-2.11"}
export WPA_LINUX_HEADERS=${WPA_LINUX_HEADERS:-"$tools/arm-linux-headers/usr/arm-linux-gnueabihf/include"}
export DOOMGENERIC_DIR=${DOOMGENERIC_DIR:-"$tools/doomgeneric"}
QUICKJS_DIR=${QUICKJS_DIR:-"$tools/quickjs"}
MKBOOTIMG_DIR=${MKBOOTIMG_DIR:-"$tools/mkbootimg"}
STOCK_BOOT_DIR=${STOCK_BOOT_DIR:-"$inputs/boot-unpacked"}
WIFI_VENDOR_IMAGE=${WIFI_VENDOR_IMAGE:-"$inputs/vendor.img"}
WIFI_FIRMWARE_DIR=${WIFI_FIRMWARE_DIR:-"$inputs/wcnss"}
GPU_FIRMWARE_DIR=${GPU_FIRMWARE_DIR:-"$inputs/gpu-fw"}
GPU_FIRMWARE_MANIFEST=${GPU_FIRMWARE_MANIFEST:-"$device_dir/gpu-firmware.json"}
WIFI_BUSYBOX=${WIFI_BUSYBOX:-"$tools/busybox-armv7l"}
export GPU_FIRMWARE_DIR GPU_FIRMWARE_MANIFEST
