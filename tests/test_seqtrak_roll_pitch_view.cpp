// SEQTRAK Roll pitch window: fit on window change, a pinned target moves the
// view only when it changes and is off screen, manual scroll is free and
// persists through redraws, empty cells never move the view. Pure function.
#include <cstdio>
#include <vector>
#include "src/ui/seqtrak_roll_pitch_map.h"

namespace {
struct Note { int32_t start; int32_t length; int pitch; };
int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

constexpr int32_t kStep = 1920;
Note at(int step, int pitch) { return Note{int32_t(step) * kStep, kStep, pitch}; }

// focus < 0: empty cell (no pin). target is the focus index, used as the pin id.
SeqtrakRollPitchMap::Result run(const std::vector<Note>& notes, int activeStep, int focusStep,
                                int focusIndex, int anchor, SeqtrakRollPitchMap::View& view) {
  const bool pin = focusIndex >= 0;
  return SeqtrakRollPitchMap::build(unsigned(notes.size()), 64, 1, activeStep, focusStep,
                                    anchor, pin, focusIndex, view, nullptr,
                                    [&](unsigned i) { return notes[i]; });
}
bool onScreen(const SeqtrakRollPitchMap::Result& r, int pitch) { return r.map.rowFor(pitch) >= 0; }
}  // namespace

int main() {
  using namespace MelodyRollGeometry;
  // A. Scroll away from a focused note, redraw 5 times: rows unchanged.
  {
    std::vector<Note> notes{at(0,60), at(1,90)};
    SeqtrakRollPitchMap::View view;
    auto r = run(notes, 0, 0, 0, 60, view);
    CHECK(onScreen(r, 60));
    view.scroll = 40;                      // manual scroll well past the focus
    auto s = run(notes, 0, 0, 0, 60, view);
    CHECK(!onScreen(s, 60));
    const int scrolled = s.map.first;
    for (int i = 0; i < 5; ++i) {
      auto d = run(notes, 0, 0, 0, 60, view);
      CHECK(d.map.first == scrolled);
      CHECK(!onScreen(d, 60));
    }
    // B. Focus another off-screen note: it becomes visible.
    auto f = run(notes, 0, 1, 1, 90, view);
    CHECK(onScreen(f, 90));
    // C. Focus an edge-row note that is already visible: no movement.
    const int before = f.map.first;
    const int topPitch = f.map.pitch[0];
    auto g = run(notes, 0, 1, 1, topPitch, view);
    CHECK(g.map.first == before);
  }
  // D. Same pitch on another step after a manual scroll: visible again.
  {
    std::vector<Note> notes{at(0,60), at(2,60)};
    SeqtrakRollPitchMap::View view;
    auto r = run(notes, 0, 0, 0, 60, view);
    view.scroll = 20;
    auto s = run(notes, 0, 0, 0, 60, view);
    CHECK(!onScreen(s, 60));
    auto t = run(notes, 0, 2, 1, 60, view);  // second note, same pitch, new index
    CHECK(onScreen(t, 60));
  }
  // E. Returning to an empty cell keeps the view.
  {
    std::vector<Note> notes{at(0,50), at(1,55)};
    SeqtrakRollPitchMap::View view;
    auto r = run(notes, 0, 0, 0, 50, view);
    view.scroll = 5;
    auto s = run(notes, 0, 0, 0, 50, view);
    auto e = run(notes, 0, 9, -1, 60, view);
    CHECK(e.map.first == s.map.first);
  }
  // F. Window change refits to the notes sounding in the new window.
  {
    std::vector<Note> notes{at(0,50), at(20,80), at(21,82)};
    SeqtrakRollPitchMap::View view;
    auto r = run(notes, 0, 0, 0, 50, view);
    CHECK(!onScreen(r, 80));
    auto r2 = run(notes, 20, 20, 1, 80, view);
    CHECK(r2.firstStep == 16);
    CHECK(onScreen(r2, 80) && onScreen(r2, 82));
  }
  if (failures) { std::fprintf(stderr, "%d failures\n", failures); return 1; }
  std::puts("SEQTRAK roll pitch view PASS");
  return 0;
}
