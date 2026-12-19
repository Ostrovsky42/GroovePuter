#!/usr/bin/env bash
# Crash breadcrumb: record layout, double buffer, owner filter, feed hooks, boot
# capture and streak, stage text, recovery text and the recovery key rules (host).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$ROOT/build/host-tests/gp-breadcrumb"
CXX="${CXX:-g++}"
mkdir -p "$BUILD"
cd "$ROOT"

"$CXX" -std=c++17 -Wall -Wextra -Werror -I"$ROOT" \
  tests/test_gp_breadcrumb.cpp src/platform/gp_breadcrumb.cpp -pthread \
  -o "$BUILD/gp_breadcrumb"
"$BUILD/gp_breadcrumb"

# Every bounded SD loop named in the review carries a progress mark, and the
# audio gate is compiled with its diagnostics (host compile check).
progress_sites=$(grep -c "GP_PROGRESS(FileOp" src/audio/pattern_paging.cpp || true)
if [ "$progress_sites" -lt 10 ]; then
  echo "pattern_paging.cpp: expected >=10 GP_PROGRESS(FileOp) sites, found $progress_sites" >&2
  exit 1
fi
"$CXX" -std=c++17 -Wall -Wextra -Werror -I"$ROOT" -I"$ROOT/platform_sdl" -include arduino_compat.h \
  -fsyntax-only -x c++ - <<'SRC'
#include "src/audio/audio_mutation_gate.h"
int main() { AudioMutationGate gate; gate.lockControl(); gate.unlockControl(); return gate.audioBlockCount() == 0 ? 0 : 1; }
SRC
echo "gp_breadcrumb checks: OK"
