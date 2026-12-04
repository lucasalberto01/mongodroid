#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
rm -rf -- artifacts logs
rm -f -- apps/*.hlapp apps/doom/doom-arm32 apps/doom/LICENSE
printf '%s\n' 'Limpeza concluída: artifacts/, logs/ e pacotes gerados removidos.'
