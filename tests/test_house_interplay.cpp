#include "arduino_compat.h"
#include "src/generation/idiom/genre_idiom.h"
#include "paired_groove_writer.h"
#include <cassert>
#include <cstdio>
#include <set>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GenreIdiom;
namespace cells = GenreIdiom::genre_lab::cells;

void verify(int key) {
  Request r{};
  r.generativeMode = 9;
  r.rootPitchClass = key;
  StepChords chords{};
  chords.valid = true;
  for (int s = 0; s < 16; ++s) {
    Request local = r;
    local.rootPitchClass = (key + (s < 2 ? 0 : s < 9 ? 5 : 7)) % 12;
    auto& chord = chords.steps[s];
    chord = cells::tonicChord(local);
    if (s >= 9) chord.chordPcs = 1u << chord.rootPc; // no third or fifth
  }
  r.chords = &chords;
  unsigned held = 0, accented = 0, adapted = 0, revoiced = 0;
  unsigned shorter[3]{};
  std::set<uint16_t> replies;
  for (int press = 0; press < 26; ++press) {
    r.press = press;
    for (int depth = 0; depth <= 2; ++depth) {
      for (int density = 0; density <= 2; ++density) {
        r.liveliness = density;
        SynthPattern a{}, b{};
        r.recipe = 0;
        r.kickFromKept = r.hasKeptBass = false;
        writePairedGroove(r, depth, a, b, nullptr);
        auto mask = cells::onsetMask(a);
        auto answer = cells::onsetMask(b);
        assert(mask && answer && !(mask & answer));
        for (int i = 0; i < 16; ++i) {
          for (auto p : {&a, &b}) {
            const auto& n = p->steps[i];
            if (n.note < 0) continue;
            const int low = depth && density == 1 ? 53 : 60;
            assert(n.note >= (p == &a ? 33 : low) && n.note <= (p == &a ? 52 : 79));
            assert(chords.steps[i].chordPcs & (1u << (n.note % 12)));
            if (n.slide) {
              ++held;
              assert(i > 0 && i != 2 && i != 9 && !n.accent && p->steps[i-1].note == n.note);
            }
            accented += n.accent;
          }
        }
        r.recipe = 22;
        r.keptKickMask = 0xffff;
        SynthPattern aa{}, bb{};
        writePairedGroove(r, depth, aa, bb, nullptr);
        const auto clubAnswer = cells::onsetMask(bb);
        assert(!std::memcmp(&aa, &a, sizeof a));
        assert(clubAnswer && !(clubAnswer & mask));
        if (clubAnswer != answer) {
          assert(depth && density == 1);
          assert(__builtin_popcount(answer) == __builtin_popcount(clubAnswer));
          assert(__builtin_ctz(answer) == __builtin_ctz(clubAnswer));
          assert(__builtin_clz(clubAnswer) > __builtin_clz(answer));
          ++shorter[depth];
        }
        for (int s = 0; s < 16; ++s) {
          assert(aa.steps[s].note == a.steps[s].note && aa.steps[s].velocity == a.steps[s].velocity);
          const auto& club = bb.steps[s];
          if (!depth || !density) {
            assert(club.note == b.steps[s].note && club.velocity == b.steps[s].velocity);
          } else {
            if (clubAnswer == answer)
              assert(club.slide == b.steps[s].slide && club.accent == b.steps[s].accent);
            if (club.note >= 0) {
              assert(club.note >= (density == 1 ? 53 : 60) && club.note <= 79);
              assert(chords.steps[s].chordPcs & (1u << (club.note % 12)));
              if (club.slide)
                assert(s && s != 2 && s != 9 && !club.accent && bb.steps[s-1].note == club.note);
              revoiced += b.steps[s].note >= 0 && club.note != b.steps[s].note;
            }
          }
        }
        r.kickFromKept = true;
        r.keptKickMask = 0;
        writePairedGroove(r, depth, aa, bb, nullptr);
        assert(cells::onsetMask(aa) == mask);
        r.keptKickMask = 0x4484;
        writePairedGroove(r, depth, aa, bb, nullptr);
        adapted += cells::onsetMask(aa) != mask;
        assert(cells::onsetMask(aa) && !(cells::onsetMask(aa) & cells::onsetMask(bb)));
        r.hasKeptBass = true;
        r.keptBassMask = 0x1144;
        aa.steps[0].note = 93;
        writePairedGroove(r, depth, aa, bb, nullptr);
        assert(aa.steps[0].note == 93 && !(cells::onsetMask(bb) & r.keptBassMask));
        if (depth == 1 && density == 1 && cells::onsetMask(bb)) replies.insert(cells::onsetMask(bb));
        r.keptBassMask = 0;
        writePairedGroove(r, depth, aa, bb, nullptr);
        assert(aa.steps[0].note == 93 && cells::onsetMask(bb) == clubAnswer);
        r.hasKeptBass = false;
        writePairedGroove(r, depth, aa, bb, nullptr);
        assert(aa.steps[0].note != 93 && cells::onsetMask(aa));
        r.hasKeptBass = true;
        r.keptBassMask = 0xffff;
        writePairedGroove(r, depth, aa, bb, nullptr);
        assert(!cells::onsetMask(bb));
      }
    }
  }
  assert(held && accented && adapted && revoiced && replies.size() >= 3);
  assert(!shorter[0] && shorter[1] && shorter[2]);
  r.hasKeptBass = r.kickFromKept = false;
  r.phraseBars = 4;
  r.barOrdinal = 2;
  IdeaPlan plan{};
  plan.protectedLeadSilence[2] = 0xffff;
  plan.protectedBassSilence[2] = 0x00f0;
  SynthPattern a{}, b{};
  writePairedGroove(r, 1, a, b, &plan);
  assert(!cells::onsetMask(b));
  for (int s = 4; s <= 7; ++s) assert(a.steps[s].note < 0);
}
void checkDevelopment() {
  using F = GroovePuterRhythm::BarFunction;
  Request r{};
  r.generativeMode = 9;
  r.phraseBars = 4;
  SynthPattern a{}, b{};
  for (int press = 0; press < 26; ++press) {
    r.press = press;
    for (int depth = 0; depth <= 2; ++depth) {
      r.barOrdinal = 0;
      r.barFunction = F::Statement;
      writePairedGroove(r, depth, a, b, nullptr);
      const auto motif = cells::onsetMask(a);
      const auto reply = cells::onsetMask(b);
      for (auto fn : {F::Build, F::RepeatWithGhosts, F::Turnaround}) {
        r.barOrdinal = fn == F::Build ? 1 : fn == F::RepeatWithGhosts ? 2 : 3;
        r.barFunction = fn;
        writePairedGroove(r, depth, a, b, nullptr);
        const auto base = grooveBar(chooseGrooveIdea(r), r.barOrdinal, 4, depth, 1);
        const auto mask = cells::onsetMask(a);
        assert((mask & base.bass) == base.bass && !(mask & cells::onsetMask(b)));
        if (fn == F::Turnaround) {
          assert(!((mask | cells::onsetMask(b)) & 0x8000u));
          assert(cells::onsetMask(b) != base.answer);
        }
      }
      r.barOrdinal = 2;
      r.barFunction = F::Break;
      writePairedGroove(r, depth, a, b, nullptr);
      const auto bar = grooveBar(chooseGrooveIdea(r), 2, 4, depth, 1);
      assert(cells::onsetMask(a) == (bar.accents | 0x8000u) && !cells::onsetMask(b));
      assert(a.steps[15].velocity < 90 && !a.steps[15].accent);
      r.barOrdinal = 3;
      r.barFunction = F::Return;
      writePairedGroove(r, depth, a, b, nullptr);
      assert(cells::onsetMask(a) == motif && cells::onsetMask(b) == reply);
    }
  }
}
} // namespace

int main() {
  verify(0);
  verify(6);
  checkDevelopment();
  std::puts("House interplay: harmony, gates, protected rests, KEEP and shared recipe rhythm passed");
}
