#!/usr/bin/env bash
# The Arduino staging pass rewrites a sketch header. The same TU may also
# include the original header through the project's second include root.
set -euo pipefail
cd "$(dirname "$0")/.."
scratch="$(mktemp -d)"
trap 'rm -rf -- "$scratch"' EXIT
{ echo '#line 1 "src/state/generation_access.h"'; cat src/state/generation_access.h; } >"$scratch/staged.h"
cat >"$scratch/device.cpp" <<'CPP'
#include "staged.h"
#include "src/state/generation_access.h"
int main() { return GroovePuterState::legacyGenerationAllowed(); }
CPP
flags=(-std=c++17 -DARDUINO -DESP_PLATFORM -I.)
"${CXX:-g++}" "${flags[@]}" "$scratch/device.cpp" -o "$scratch/device"
"$scratch/device"
if "${CXX:-g++}" "${flags[@]}" -include tests/legacy_generation_fixture.h -fsyntax-only "$scratch/device.cpp" 2>"$scratch/fixture.log"; then
  echo 'Legacy fixture was accepted in a device build' >&2
  exit 1
fi
grep -q 'Legacy generation fixtures are host-only' "$scratch/fixture.log"
echo 'PASS staged header identity, device generation OFF, fixture rejected'
