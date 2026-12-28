#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
probe="${TMPDIR:-/tmp}/seqtrak-flags-$$.cpp"
log="${TMPDIR:-/tmp}/seqtrak-flags-$$.log"
trap 'rm -f "$probe" "$log"' EXIT HUP INT TERM
printf '#include "src/midi/seqtrak/device_edit.h"\n' > "$probe"
# On Cardputer, production integration is enabled without extra flags.
printf '#include "src/midi/seqtrak/config.h"\n#if !defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC) || !defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)\n#error Missing SEQTRAK production support\n#endif\nstatic_assert(!seqtrak::kBenchWrites && seqtrak::previewOnly(0, 1) && seqtrak::previewOnly(1, 0) && !seqtrak::previewOnly(0, 0));\n' > "$probe"
"${CXX:-g++}" -std=c++17 -I. -DARDUINO -fsyntax-only "$probe"
"${CXX:-g++}" -std=c++17 -I. -DARDUINO -DGROOVEPUTER_SEQTRAK_BENCH_WRITES -fsyntax-only "$probe"
printf '#include "src/midi/seqtrak/config.h"\n#if defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)\n#error Desktop simulator must opt in\n#endif\n' > "$probe"
"${CXX:-g++}" -std=c++17 -I. -fsyntax-only "$probe"
printf '%s\n' "SEQTRAK flag contract PASS"
