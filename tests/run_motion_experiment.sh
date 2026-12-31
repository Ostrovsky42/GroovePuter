#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
cxx=${CXX:-g++}
check=("$cxx" -std=c++17 -Wall -Wextra -Werror -I. experiments/motion/test_step.cpp -o build/motion-step)
if [[ ${1:-} == --baseline ]]; then
  "${check[@]}" -DBEFORE_LOCKS
  exec build/motion-step
fi
"${check[@]}"
build/motion-step
make -C platform_sdl -j2 CXX="$cxx" -f ../tests/live_0966.mk -f - motion-test <<'MAKE'
.PHONY: motion-test
motion-test: $(filter-out ../build/obj/sdl_main.cpp.o,$(objects)) felucca_analog_c.o ../experiments/motion/test_motion.cpp
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o ../build/test-motion
MAKE
bin="$PWD/build/test-motion"
work=$(mktemp -d "$PWD/build/motion.XXXXXX")
trap 'rm -rf "$work"' EXIT
cd "$work"
export GROOVEPUTER_LEARN_PATH="$work/learn.dat"
for mode in base clear cutoff delay motion undo test reload; do "$bin" "$mode"; done
cmp base.pcm clear.pcm
cmp motion.pcm undo.pcm
for name in cutoff delay motion; do
  if cmp -s base.pcm "$name.pcm"; then echo "No PCM change for $name" >&2; exit 1; fi
done
sha256sum ./*.pcm
