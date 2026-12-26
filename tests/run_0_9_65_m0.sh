#!/usr/bin/env bash
# Local integration gate. Use the product SDL sources without the SEQTRAK simulator.
set -euo pipefail
cd "$(dirname "$0")/.."
source tests/lib/isolated_workdir.sh
isolated_init
out="$PWD/build/host-tests/0965-m0"
mkdir -p "$out"
export SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy

bash tests/run_genre_development_tests.sh
bash tests/run_gf2_0r_recipe_catalog_tests.sh
python3 tests/test_global_help_source_regressions.py
python3 tests/test_release_generation_routing_source_regressions.py
for test in genre_action_text global_help_content arrangement_style; do
  "${CXX:-g++}" -std=c++17 -I. -Iplatform_sdl -Wno-c++20-extensions \
    -DUSE_RETRO_THEME -DUSE_AMBER_THEME "tests/test_$test.cpp" -o "$out/test_$test"
  isolated_run "$out/test_$test"
done

# Share the UI and engine objects across tests. Keep their flags and dependencies
# in the same Makefile as the normal SDL build.
cases=(genre_page_usability performance_boundary_ui tempo_sync_ui ui_content_bounds synth_step_shortcuts
       0_9_14_pml_e_ui 0_9_40_take_reroll_ui 0_9_40_take_reroll
       house_activation house_controls house_register_routes electro_take genre_take_protection)
make -C platform_sdl -j"${JOBS:-4}" -f - OUT="$out" CASES="${cases[*]}" check-m0 <<'MAKE'
SEQTRAK_FLAGS :=
include ../tests/seqtrak_sdl.mk
$(foreach name,$(CASES),$(eval $(call compile,../tests/test_$(name).cpp)))
$(eval $(call compile,../tools/gen_probe/m3_series.cpp))
.PHONY: check-m0
check-m0: $(addprefix $(OUT)/test_,$(CASES)) $(OUT)/m3_series
MAKE
python3 tests/check_m3_series.py "$out/m3_series"
M3_SERIES_BIN="$out/m3_series" python3 tests/test_render_m3_series.py

run_case() {
  local name="$1" binary="$out/test_$1"
  shift
  local dir="$GP_WORK/$name"
  mkdir -p "$dir"
  if ! (cd "$dir" && "$binary" "$@") >"$out/$name$*.log" 2>&1; then
    tail -40 "$out/$name$*.log" >&2
    return 1
  fi
  echo "PASS $name $*"
}
for test in "${cases[@]}"; do run_case "$test"; done
run_case 0_9_40_take_reroll --house-matrix
run_case house_activation stop
cmp "$GP_WORK/house_activation/"{play,stop}.events
echo "House STOP and PLAY events match"
run_case house_activation electro
run_case house_activation electro stop
cmp "$GP_WORK/house_activation/"{electro-play,electro-stop}.events
echo "Electro STOP and PLAY events match"
bash tests/run_0_9_14_p0b_tests.sh
