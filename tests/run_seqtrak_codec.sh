#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
bin="${TMPDIR:-/tmp}/seqtrak-codec-test-$$"
trap 'rm -f "$bin"' EXIT HUP INT TERM
${CXX:-c++} -std=c++17 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer tests/test_seqtrak_codec.cpp -o "$bin"
ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" "$bin"
