#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out="${OUT:-$root/build/host-tests}"
mkdir -p "$out"
"${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -I"$root" \
    "$root/tests/test_dx_output_bench.cpp" \
    "$root/src/midi/usb_midi_output.cpp" \
    "$root/src/platform/cardputer_uart_midi_transport.cpp" \
    -o "$out/test_dx_output_bench"
"$out/test_dx_output_bench"
"${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -I"$root" \
    "$root/tests/test_dx_bench_dispatch.cpp" -o "$out/test_dx_bench_dispatch"
"$out/test_dx_bench_dispatch"
