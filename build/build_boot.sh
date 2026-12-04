#!/usr/bin/env bash
# build_boot.sh - remonta boot.img com kernel/DTB stock + nosso ramdisk hello-world
set -e
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
source build/profile.sh

echo "[1/2] empacotando boot.img..."
python3 "$MKBOOTIMG_DIR/mkbootimg.py" \
  --kernel "$STOCK_BOOT_DIR/kernel" \
  --ramdisk artifacts/work/rootfs.cpio.gz \
  --dtb "$STOCK_BOOT_DIR/dtb" \
  "${boot_args[@]}" \
  -o "artifacts/$image_name"

echo "[2/2] resultado:"
ls -l "artifacts/$image_name"
echo "DONE"
