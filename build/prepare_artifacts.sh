#!/usr/bin/env bash
# prepare_artifacts.sh - gera TAR para Odin (AP) e TAR de restauracao
set -e
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
source build/profile.sh
if [[ $profile != samsung/* ]]; then
  echo "Empacotamento Odin requer um perfil Samsung" >&2
  exit 1
fi
cd artifacts
odin_name="${odin_name:-${image_name%.img}_AP.tar}"

stage=$(mktemp -d)
trap 'rm -f -- "$stage/boot.img"; rmdir -- "$stage"' EXIT

# 1) nosso boot hello-world empacotado como boot.img
cp "$image_name" "$stage/boot.img"
tar --format=ustar -cf "$odin_name" -C "$stage" boot.img

# 2) restauracao: boot stock como boot.img
cp "$inputs/boot.img" "$stage/boot.img"
tar --format=ustar -cf stock-boot-restore.tar -C "$stage" boot.img

echo "================ HASHES SHA256 ================"
sha256sum "$image_name" "$odin_name" stock-boot-restore.tar
echo
echo "================ TAMANHOS ================"
ls -l "$image_name" "$odin_name" stock-boot-restore.tar
echo
echo "================ CONTEUDO DOS TAR ================"
tar -tvf "$odin_name"
tar -tvf stock-boot-restore.tar
echo "DONE"
