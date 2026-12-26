#!/usr/bin/env bash
# Run both trees with this same harness and toolchain. Each uses its own SDL objects.
# bash tests/run_09752_pcm.sh --record build/752/before build/752/pcm-reference
# bash tests/run_09752_pcm.sh --compare . build/752/pcm-reference
set -euo pipefail
if [[ $# != 3 || ( $1 != --record && $1 != --compare ) ]]; then
    echo "usage: $0 --record|--compare SOURCE_TREE PCM_REFERENCE_DIR" >&2
    exit 2
fi
mode=$1
tree=$(cd "$2" && pwd)
test_src=$(cd "$(dirname "$0")" && pwd)/test_09752_pcm.cpp
if [[ $mode == --record ]]; then mkdir -p "$3"; fi
reference=$(cd "$3" && pwd)
make -C "$tree/platform_sdl" -j"${JOBS:-4}" CXX="${CXX:-g++}" PCM_SRC="$test_src" \
    -f ../tests/live_0966.mk -f - pcm-09752 <<'MAKE'
.PHONY: pcm-09752
pcm-09752: $(filter-out ../build/obj/sdl_main.cpp.o,$(objects)) felucca_analog_c.o $(PCM_SRC)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o ../build/test-09752-pcm
MAKE
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
export GROOVEPUTER_LEARN_PATH="$work/learn.dat"
cases=(tone live-mono synth-a synth-b drums dry fx automation)
for name in "${cases[@]}"; do
    "$tree/build/test-09752-pcm" "$name" "$name.pcm"
    if [[ $mode == --record ]]; then
        "$tree/build/test-09752-pcm" "$name" repeat.raw
        cmp "$name.pcm" repeat.raw
    else
        cmp "$reference/$name.pcm" "$name.pcm"
    fi
done
for pair in 'dry fx' 'fx automation' 'synth-a synth-b'; do
    read -r a b <<< "$pair"
    if cmp -s "$a.pcm" "$b.pcm"; then
        echo "Expected different PCM for $a and $b" >&2
        exit 1
    fi
done
sha256sum ./*.pcm
if [[ $mode == --record ]]; then
    cp ./*.pcm "$reference/"
    echo "PCM: repeated renders identical, saved reference in $reference"
else
    echo "PCM: all ${#cases[@]} renders bit-identical to $reference"
fi
