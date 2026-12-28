#!/usr/bin/env bash
# Offline only. Uses synthetic devices, a headless SDL renderer and temporary SD.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/seqtrak-sdl
python3 docs/research/seqtrak/vectors.py
bash tests/run_seqtrak_flags.sh
# Compile the production policy separately. Only synthetic peers below this
# gate may exercise destructive transactions for fault-injection coverage.
bash tests/run_seqtrak_safe_writes.sh
for suite in codec session edit device_edit; do bash tests/run_seqtrak_${suite}.sh; done
for suite in melody_roll_shared_geometry seqtrak_roll_pitch_map melody_h_gesture melody_bar_clipboard timing_window_geometry; do
    bin="build/seqtrak-sdl/test_$suite"
    "${CXX:-g++}" -I. -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions \
        "tests/test_$suite.cpp" -o "$bin"
    "$bin"
done
for suite in read_link reader matrix quick_midi; do
    bin="build/seqtrak-sdl/test_seqtrak_$suite"
    "${CXX:-g++}" -I. -std=c++17 -Wno-c++20-extensions -Wall -Wextra -Wpedantic -Werror \
        -fsanitize=address,undefined -fno-omit-frame-pointer \
        -DSEQTRAK_EDIT_SIMULATOR "tests/test_seqtrak_$suite.cpp" -o "$bin"
    ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" "$bin"
done
for suite in device_reader notifications partial_notifications nested_notifications drums drum_edit drum_paste bar_model transport_recovery transport_recovery_gate; do
    bin="build/seqtrak-sdl/test-$suite"
    "${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -I. \
        -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie \
        -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES "tests/test_seqtrak_$suite.cpp" -o "$bin"
    ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" "$bin"
done
PYTHONDONTWRITEBYTECODE=1 python3 tests/test_seqtrak_transport_recovery_bridge.py
PYTHONDONTWRITEBYTECODE=1 python3 tests/test_seqtrak_bridge_reconnect.py
make -C platform_sdl -f ../tests/seqtrak_sdl.mk -j"${JOBS:-3}" check simulator
make -C platform_sdl -f ../tests/seqtrak_sdl.mk -j"${JOBS:-3}" \
    OUT=../build/seqtrak-device-ui \
    SEQTRAK_FLAGS="-DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES" \
    ../build/seqtrak-device-ui/test_seqtrak_device_ui ../build/seqtrak-device-ui/test_editor_navigation
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_editor_navigation
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_seqtrak_device_ui
# The grid test uses the same device UI objects and fixture as the integration test.
"${CXX:-g++}" -std=c++17 -I. -Iplatform_sdl -include platform_sdl/arduino_compat.h \
    -DUSE_RETRO_THEME -DUSE_AMBER_THEME -DGROOVEPUTER_FELUCCA_ANALOG=1 \
    -DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES \
    -Wno-c++20-extensions $(sdl2-config --cflags) \
    -c tests/test_seqtrak_drum_grid.cpp -o build/seqtrak-device-ui/test_seqtrak_drum_grid.cpp.o
mapfile -t grid_objects < <(find build/seqtrak-device-ui -name '*.cpp.o' \
    ! -name 'test_*.cpp.o' \
    ! -name 'test_seqtrak_device_ui.cpp.o' ! -name 'test_seqtrak_drum_grid.cpp.o' \
    ! -name 'test_seqtrak_studio_ui.cpp.o' ! -name 'test_seqtrak_hub_unknown.cpp.o' \
    ! -name 'test_seqtrak_editor_controller.cpp.o' ! -name 'test_seqtrak_roll_pixels.cpp.o' \
    ! -name 'sdl_main.cpp.o' -print)
"${CXX:-g++}" build/seqtrak-device-ui/test_seqtrak_drum_grid.cpp.o "${grid_objects[@]}" \
    platform_sdl/felucca_analog_c.o $(sdl2-config --libs) -lSDL2_gfx \
    -o build/seqtrak-device-ui/test_seqtrak_drum_grid
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_seqtrak_drum_grid
"${CXX:-g++}" -std=c++17 -I. -Iplatform_sdl -include platform_sdl/arduino_compat.h \
    -DUSE_RETRO_THEME -DUSE_AMBER_THEME -DGROOVEPUTER_FELUCCA_ANALOG=1 \
    -DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES \
    -Wno-c++20-extensions $(sdl2-config --cflags) \
    -c tests/test_seqtrak_studio_ui.cpp -o build/seqtrak-device-ui/test_seqtrak_studio_ui.cpp.o
"${CXX:-g++}" build/seqtrak-device-ui/test_seqtrak_studio_ui.cpp.o "${grid_objects[@]}" \
    platform_sdl/felucca_analog_c.o $(sdl2-config --libs) -lSDL2_gfx \
    -o build/seqtrak-device-ui/test_seqtrak_studio_ui
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_seqtrak_studio_ui

"${CXX:-g++}" -std=c++17 -I. -Iplatform_sdl -include platform_sdl/arduino_compat.h \
    -DUSE_RETRO_THEME -DUSE_AMBER_THEME -DGROOVEPUTER_FELUCCA_ANALOG=1 \
    -DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES \
    -Wno-c++20-extensions $(sdl2-config --cflags) \
    -c tests/test_seqtrak_hub_unknown.cpp -o build/seqtrak-device-ui/test_seqtrak_hub_unknown.cpp.o
"${CXX:-g++}" build/seqtrak-device-ui/test_seqtrak_hub_unknown.cpp.o "${grid_objects[@]}" \
    platform_sdl/felucca_analog_c.o $(sdl2-config --libs) -lSDL2_gfx \
    -o build/seqtrak-device-ui/test_seqtrak_hub_unknown
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_seqtrak_hub_unknown

"${CXX:-g++}" -std=c++17 -I. tests/test_seqtrak_roll_layout.cpp \
    -o build/seqtrak-device-ui/test_seqtrak_roll_layout
build/seqtrak-device-ui/test_seqtrak_roll_layout

"${CXX:-g++}" -std=c++17 -Wall -Wextra -I. tests/test_seqtrak_roll_pitch_view.cpp \
    -o build/seqtrak-device-ui/test_seqtrak_roll_pitch_view
build/seqtrak-device-ui/test_seqtrak_roll_pitch_view

"${CXX:-g++}" -std=c++17 -Wall -Wextra -I. -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES -DSEQTRAK_EDIT_SIMULATOR tests/test_seqtrak_fine_timing.cpp \
    -o build/seqtrak-device-ui/test_seqtrak_fine_timing
build/seqtrak-device-ui/test_seqtrak_fine_timing

"${CXX:-g++}" -std=c++17 -I. -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES -DSEQTRAK_EDIT_SIMULATOR tests/test_melody_off_grid_copy.cpp \
    -o build/seqtrak-device-ui/test_melody_off_grid_copy
build/seqtrak-device-ui/test_melody_off_grid_copy
"${CXX:-g++}" -std=c++17 -I. -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES -DSEQTRAK_EDIT_SIMULATOR tests/test_melody_whole_clipboard.cpp \
    -o build/seqtrak-device-ui/test_melody_whole_clipboard
build/seqtrak-device-ui/test_melody_whole_clipboard

"${CXX:-g++}" -std=c++17 -Wall -Wextra -I. tests/test_melody_phrase_timing.cpp \
    -o build/seqtrak-device-ui/test_melody_phrase_timing
build/seqtrak-device-ui/test_melody_phrase_timing

"${CXX:-g++}" -std=c++17 -I. -Iplatform_sdl -include platform_sdl/arduino_compat.h \
    -DUSE_RETRO_THEME -DUSE_AMBER_THEME -DGROOVEPUTER_FELUCCA_ANALOG=1 \
    -DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES \
    -Wno-c++20-extensions $(sdl2-config --cflags) \
    -c tests/test_seqtrak_editor_controller.cpp -o build/seqtrak-device-ui/test_seqtrak_editor_controller.cpp.o
"${CXX:-g++}" build/seqtrak-device-ui/test_seqtrak_editor_controller.cpp.o "${grid_objects[@]}" \
    platform_sdl/felucca_analog_c.o $(sdl2-config --libs) -lSDL2_gfx \
    -o build/seqtrak-device-ui/test_seqtrak_editor_controller
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_seqtrak_editor_controller

"${CXX:-g++}" -std=c++17 -I. -Iplatform_sdl -include platform_sdl/arduino_compat.h \
    -DUSE_RETRO_THEME -DUSE_AMBER_THEME -DGROOVEPUTER_FELUCCA_ANALOG=1 \
    -DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES \
    -Wno-c++20-extensions $(sdl2-config --cflags) \
    -c tests/test_seqtrak_fold_selection.cpp -o build/seqtrak-device-ui/test_seqtrak_fold_selection.cpp.o
"${CXX:-g++}" build/seqtrak-device-ui/test_seqtrak_fold_selection.cpp.o "${grid_objects[@]}" \
    platform_sdl/felucca_analog_c.o $(sdl2-config --libs) -lSDL2_gfx \
    -o build/seqtrak-device-ui/test_seqtrak_fold_selection
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_seqtrak_fold_selection

"${CXX:-g++}" -std=c++17 -I. -Iplatform_sdl -include platform_sdl/arduino_compat.h \
    -DUSE_RETRO_THEME -DUSE_AMBER_THEME -DGROOVEPUTER_FELUCCA_ANALOG=1 \
    -DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES \
    -Wno-c++20-extensions $(sdl2-config --cflags) \
    -c tests/test_seqtrak_length_modal.cpp -o build/seqtrak-device-ui/test_seqtrak_length_modal.cpp.o
"${CXX:-g++}" build/seqtrak-device-ui/test_seqtrak_length_modal.cpp.o "${grid_objects[@]}" \
    platform_sdl/felucca_analog_c.o $(sdl2-config --libs) -lSDL2_gfx \
    -o build/seqtrak-device-ui/test_seqtrak_length_modal
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_seqtrak_length_modal

"${CXX:-g++}" -std=c++17 -I. -Iplatform_sdl -include platform_sdl/arduino_compat.h \
    -DUSE_RETRO_THEME -DUSE_AMBER_THEME -DGROOVEPUTER_FELUCCA_ANALOG=1 \
    -DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES \
    -Wno-c++20-extensions $(sdl2-config --cflags) \
    -c tests/test_melody_chord_bar_clipboard_ui.cpp -o build/seqtrak-device-ui/test_melody_chord_bar_clipboard_ui.cpp.o
"${CXX:-g++}" build/seqtrak-device-ui/test_melody_chord_bar_clipboard_ui.cpp.o "${grid_objects[@]}" \
    platform_sdl/felucca_analog_c.o $(sdl2-config --libs) -lSDL2_gfx \
    -o build/seqtrak-device-ui/test_melody_chord_bar_clipboard_ui
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_melody_chord_bar_clipboard_ui

"${CXX:-g++}" -std=c++17 -I. -Iplatform_sdl -include platform_sdl/arduino_compat.h \
    -DUSE_RETRO_THEME -DUSE_AMBER_THEME -DGROOVEPUTER_FELUCCA_ANALOG=1 \
    -DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES \
    -Wno-c++20-extensions $(sdl2-config --cflags) \
    -c tests/test_seqtrak_roll_pixels.cpp -o build/seqtrak-device-ui/test_seqtrak_roll_pixels.cpp.o
"${CXX:-g++}" build/seqtrak-device-ui/test_seqtrak_roll_pixels.cpp.o "${grid_objects[@]}" \
    platform_sdl/felucca_analog_c.o $(sdl2-config --libs) -lSDL2_gfx \
    -o build/seqtrak-device-ui/test_seqtrak_roll_pixels
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_seqtrak_roll_pixels

# Link directly so the miniature test's main never enters grid_objects.
"${CXX:-g++}" -std=c++17 -I. -Iplatform_sdl -include platform_sdl/arduino_compat.h \
    -DUSE_RETRO_THEME -DUSE_AMBER_THEME -DGROOVEPUTER_FELUCCA_ANALOG=1 \
    -DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES \
    -Wno-c++20-extensions $(sdl2-config --cflags) \
    tests/test_seqtrak_drum_import_miniature.cpp "${grid_objects[@]}" \
    platform_sdl/felucca_analog_c.o $(sdl2-config --libs) -lSDL2_gfx \
    -o build/seqtrak-device-ui/test_seqtrak_drum_import_miniature
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_seqtrak_drum_import_miniature

# Hearing a rhythm on the device's drum tracks: no SysEx, no Start/Stop/Clock.
"${CXX:-g++}" -std=c++17 -I. -Iplatform_sdl -include platform_sdl/arduino_compat.h \
    -DUSE_RETRO_THEME -DUSE_AMBER_THEME -DGROOVEPUTER_FELUCCA_ANALOG=1 \
    -DGROOVEPUTER_SEQTRAK_DIAGNOSTIC -DGROOVEPUTER_SEQTRAK_DEVICE_EDIT -DGROOVEPUTER_SEQTRAK_BENCH_WRITES \
    -Wno-c++20-extensions $(sdl2-config --cflags) \
    tests/test_seqtrak_rhythm_audition.cpp "${grid_objects[@]}" \
    platform_sdl/felucca_analog_c.o $(sdl2-config --libs) -lSDL2_gfx \
    -o build/seqtrak-device-ui/test_seqtrak_rhythm_audition
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy build/seqtrak-device-ui/test_seqtrak_rhythm_audition
