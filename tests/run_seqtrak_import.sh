#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
make -C platform_sdl -f ../tests/seqtrak_sdl.mk -j2 ../build/seqtrak-sdl/test_seqtrak_import
build/seqtrak-sdl/test_seqtrak_import
