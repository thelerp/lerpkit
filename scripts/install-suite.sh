#!/usr/bin/env bash
# Build and install the LerpKit SDK plus all sibling standalone Lerp app repos.
set -euo pipefail

SDK_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORKSPACE="$(cd "$SDK_ROOT/.." && pwd)"
PREFIX="${PREFIX:-$HOME/.local}"

echo "=== [1/2] Building & installing LerpKit SDK ==="
PREFIX="$PREFIX" "$SDK_ROOT/install.sh"

APPS=(
  lerp-files
  lerp-calculator
  lerp-editor
  lerp-viewer
  lerp-documents
  lerp-archive
  lerp-fonts
  lerp-media
  lerp-sysmon
  lerp-settings
)

echo "=== [2/2] Building & installing standalone Lerp apps ==="
BUILT=()
SKIPPED=()
for app in "${APPS[@]}"; do
  dir="$WORKSPACE/$app"
  if [[ ! -f "$dir/CMakeLists.txt" ]]; then
    SKIPPED+=("$app (not present)")
    continue
  fi
  echo "--- $app ---"
  if cmake -S "$dir" -B "$dir/build" -G Ninja \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" \
        -DCMAKE_PREFIX_PATH="$PREFIX"; then
    cmake --build "$dir/build" -j"$(nproc)"
    cmake --install "$dir/build" --prefix "$PREFIX"
    BUILT+=("$app")
  else
    echo "WARN: skipping $app (missing optional system dependency)"
    SKIPPED+=("$app (configure failed)")
  fi
done

systemctl --user restart lerpkit-pool.service || true
echo "Built (${#BUILT[@]}): ${BUILT[*]:-none}"
if [[ ${#SKIPPED[@]} -gt 0 ]]; then
  echo "Skipped (${#SKIPPED[@]}): ${SKIPPED[*]}"
fi
