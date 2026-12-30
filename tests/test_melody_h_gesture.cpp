#include "src/input/melody_h_gesture.h"
#include <cassert>
#include <cstdint>
using MelodyHGesture::Action;
using MelodyHGesture::Recognizer;
int main() {
  Recognizer g;
  assert(g.update(true, true, false, 1) == Action::None);
  assert(g.update(false, true, false, 350) == Action::Harmony);
  assert(g.update(true, true, false, 500) == Action::None);
  assert(g.update(true, true, false, 850) == Action::ShowHints);
  assert(g.update(true, true, false, 900) == Action::None);
  assert(g.update(false, true, false, 901) == Action::HideHints);
  assert(g.update(true, true, false, 1000) == Action::None);
  assert(g.update(true, false, true, 1001) == Action::None);
  assert(g.update(true, true, false, 1500) == Action::None);
  assert(g.update(false, true, false, 1501) == Action::None);
  assert(g.update(true, true, false, UINT32_MAX - 100) == Action::None);
  assert(g.update(true, true, false, 249) == Action::ShowHints);
  assert(g.update(true, false, true, 250) == Action::HideHints);
  assert(g.update(false, true, false, 251) == Action::None);
}
