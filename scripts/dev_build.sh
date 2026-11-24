#!/usr/bin/env bash
set -euo pipefail
export PATH="/usr/local/cuda/bin:$PATH"
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
echo "Build succeeded: $ROOT_DIR/build/solver_studio"
