#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
bin="${TMPDIR:-/tmp}/seqtrak-device-edit-test-$$"
trap 'rm -f "$bin"' EXIT HUP INT TERM
${CXX:-c++} -I. -std=c++17 -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DSEQTRAK_EDIT_SIMULATOR -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer tests/test_seqtrak_device_edit.cpp -o "$bin"
ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" "$bin"
