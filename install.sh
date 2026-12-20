#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PREFIX="${PREFIX:-$HOME/.local}"

cmake -S "$ROOT" -B "$ROOT/build" -G Ninja -DCMAKE_INSTALL_PREFIX="$PREFIX"
cmake --build "$ROOT/build" -j"$(nproc)"
cmake --install "$ROOT/build" --prefix "$PREFIX"

mkdir -p "$HOME/.config/systemd/user"
install -m 0644 "$ROOT/lerpkit-pool.service" "$HOME/.config/systemd/user/lerpkit-pool.service"
systemctl --user daemon-reload
systemctl --user enable --now lerpkit-pool.service
systemctl --user restart lerpkit-pool.service

for _ in $(seq 1 50); do
  if "$PREFIX/bin/lerpkit-launch" --ping >/dev/null 2>&1; then
    break
  fi
  sleep 0.05
done
"$PREFIX/bin/lerpkit-launch" --ping
