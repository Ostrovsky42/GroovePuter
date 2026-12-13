#!/usr/bin/env bash
# Offline only. Uses synthetic devices, a headless SDL renderer and temporary SD.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/seqtrak-sdl
python3 docs/research/seqtrak/vectors.py
bash tests/run_seqtrak_flags.sh
for suite in codec session edit device_edit; do bash tests/run_seqtrak_${suite}.sh; done
for suite in read_link reader matrix; do
    bin="build/seqtrak-sdl/test_seqtrak_$suite"
    "${CXX:-g++}" -I. -std=c++17 -Wno-c++20-extensions -Wall -Wextra -Wpedantic -Werror \
        -fsanitize=address,undefined -fno-omit-frame-pointer \
        -DSEQTRAK_EDIT_SIMULATOR "tests/test_seqtrak_$suite.cpp" -o "$bin"
    ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" "$bin"
done
for suite in device_reader notifications partial_notifications nested_notifications drums; do
    bin="build/seqtrak-sdl/test-$suite"
    "${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -I. \
        -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie \
        -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT "tests/test_seqtrak_$suite.cpp" -o "$bin"
    ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" "$bin"
done
make -C platform_sdl -f ../tests/seqtrak_sdl.mk -j"${JOBS:-3}" check simulator
make -C platform_sdl -f ../tests/seqtrak_sdl.mk -j"${JOBS:-3}" \
    OUT=../build/seqtrak-device-ui \
    SEQTRAK_FLAGS="-DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT" \
    ../build/seqtrak-device-ui/test_seqtrak_device_ui
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_seqtrak_device_ui
