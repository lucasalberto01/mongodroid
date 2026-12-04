#!/usr/bin/env bash
set -euo pipefail
if [[ $# != 1 || ! $1 =~ ^[a-z0-9-]+$ ]]; then
  echo "Uso: bash $0 <pasta-do-app>" >&2
  exit 2
fi
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
app="apps/$1"
if [[ ! -f "$app/manifest.json" ]]; then
  echo "App desconhecido: $1" >&2
  exit 1
fi
if [[ -f "$app/build.sh" ]]; then
  bash "$app/build.sh" >&2
fi
python3 build/build_app.py "$app"
