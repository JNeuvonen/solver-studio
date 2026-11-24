#!/usr/bin/env bash
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="${1:-/tmp/solver_studio_qa}"
mkdir -p "$OUT_DIR"

export DISPLAY="${DISPLAY:-:1}"

capture() {
  local name="$1"
  local w="$2"
  local h="$3"
  shift 3
  echo "Capturing ${name} (${w}x${h})..."
  env "$@" \
    SOLVER_STUDIO_WIDTH="$w" \
    SOLVER_STUDIO_HEIGHT="$h" \
    SOLVER_STUDIO_SCREENSHOT="${OUT_DIR}/${name}_${w}x${h}.png" \
    "$ROOT_DIR/build/solver_studio"
}

capture "setup_plo4" 1920 1080 SOLVER_STUDIO_PRESET=plo4_srp_btn_bb
capture "setup_plo4" 2560 1440 SOLVER_STUDIO_PRESET=plo4_srp_btn_bb
capture "explorer_plo4" 1920 1080 SOLVER_STUDIO_PRESET=plo4_3bp_river SOLVER_STUDIO_AUTOSOLVE=1
capture "explorer_nlhe" 1920 1080 SOLVER_STUDIO_PRESET=nlhe_3bp SOLVER_STUDIO_AUTOSOLVE=1

echo "Screenshots saved to $OUT_DIR"
ls -lh "$OUT_DIR"/*.png
