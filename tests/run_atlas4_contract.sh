#!/usr/bin/env bash
# No external data required. A supplied archive is audited as legacy 2.6 only.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
mkdir -p build
out="$(mktemp -d "$PWD/build/atlas4.XXXXXXXX")"
trap 'rm -rf -- "$out"' EXIT
flags=(-O2 -Wall -Wextra -Werror)
"${CXX:-g++}" -std=c++17 "${flags[@]}" tests/test_atlas4_contract.cpp -o "$out/contract"
"$out/contract"
"${CXX:-g++}" -std=c++20 "${flags[@]}" tests/test_atlas4_experiment.cpp -o "$out/probe"
"$out/probe"
"${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -Wno-unused-variable \
  -Wno-unused-but-set-variable -Wno-c++20-extensions \
  -ffunction-sections -fdata-sections -Wl,--gc-sections \
  -I. -Iplatform_sdl -include platform_sdl/arduino_compat.h \
  tests/test_atlas4_legacy_scene.cpp scenes.cpp json_evented.cpp \
  src/dsp/atlas_runtime.cpp src/audio/pattern_paging.cpp \
  src/generation/generation_context.cpp -o "$out/legacy"
"$out/legacy"
if [[ $# -gt 0 ]]; then
  python3 -B tools/atlas/audit_legacy_26.py "$@"
else
  echo "SKIP optional 2.6 source comparison (pass legacy archive path)"
fi
