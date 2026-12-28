#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${ROOT}/build/host-tests/performance-macro-engine"
CXX="${CXX:-g++}"
mkdir -p "${BUILD}"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions \
  -I"${ROOT}" \
  "${ROOT}/tests/test_performance_macro_engine.cpp" \
  -o "${BUILD}/test_performance_macro_engine"

"${BUILD}/test_performance_macro_engine"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions \
  -I"${ROOT}" \
  "${ROOT}/tests/test_performance_macro_cc.cpp" \
  -o "${BUILD}/test_performance_macro_cc"

"${BUILD}/test_performance_macro_cc"
"${CXX}" -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions \
  -I"${ROOT}" \
  "${ROOT}/tests/test_live_control_macros.cpp" \
  -o "${BUILD}/test_live_control_macros"

"${BUILD}/test_live_control_macros"
# Live Control reuses these macro and input invariants without project-schema changes.
for test in test_live_control_mix test_live_control_editor_ops test_tilt_axis; do
  "${CXX}" -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions \
    -I"${ROOT}" -I"${ROOT}/platform_sdl" \
    "${ROOT}/tests/${test}.cpp" -o "${BUILD}/${test}"
  "${BUILD}/${test}"
done
echo "Performance macro and Live Control tests: PASS"
