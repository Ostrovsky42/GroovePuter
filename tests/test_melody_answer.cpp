#include "src/phrase/melody_answer.h"
#include "src/phrase/runtime_phrase_edit.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
using MelodyAnswer::Buffer;
using MelodyAnswer::Direction;
using MelodyAnswer::prepare;
constexpr auto major = GroovePuterRhythm::kScaleMajor;
constexpr uint32_t seed = 17;

Buffer motif() {
  Buffer b{};
  b.count = 5;
  b.events[0] = {32, 195, 40, 1};
  b.events[1] = {97, 151, 41, 72, 57, 3, 1, 2};
  b.events[2] = {193, 120, 43};
  b.events[3] = {265, 169, 45};
  b.events[4] = {313, 193, 45};
  return b;
}

void checkCopy(const Buffer& src, const Buffer& out) {
  assert(out.lengthTicks == 768 && out.count == src.count * 2);
  assert(RuntimePhraseEdit::validate(out));
  assert(!std::memcmp(src.events, out.events, src.count * sizeof(src.events[0])));
  for (int i = 0; i < src.count; ++i) {
    auto expected = src.events[i];
    const auto& answer = out.events[src.count + i];
    assert(answer.startTick >= 384);
    assert((answer.startTick - 384 - expected.startTick) % 24 == 0);
    expected.startTick = answer.startTick;
    expected.note = answer.note;
    assert(!std::memcmp(&expected, &answer, sizeof(expected)));
  }
}

void continuePastTonic() {
  Buffer src{}, out{};
  const DrumPatternSet drums{};
  src.count = 4;
  src.events[0] = {0, 64, 40};
  src.events[1] = {96, 64, 45};
  src.events[2] = {192, 64, 47};
  src.events[3] = {288, 64, 50};
  assert(prepare(src, drums, 0, major, seed, Direction::Continue, out));
  checkCopy(src, out);
  assert(out.events[6].note == 47 && out.events[7].note == 52);
  assert(out.events[7].startTick == 384 + 288);

  // In the middle register there is room to continue in either direction.
  src.count = 2;
  unsigned total = 0;
  for (int root = 0; root < 12; ++root) {
    for (int scale = 0; scale < GroovePuterRhythm::kScaleTypeCount; ++scale) {
      for (int first = 36; first <= 72; ++first) {
        if (!ProjectKey::inScale(first, root, scale)) continue;
        for (int last = first - 12; last <= first + 12; ++last) {
          if (!ProjectKey::inScale(last, root, scale)) continue;
          src.events[0].note = first;
          src.events[1].note = last;
          assert(prepare(src, drums, root, scale, seed, Direction::Continue, out));
          const int target = out.events[3].note;
          assert(out.events[2].note == first && target != last);
          assert(ProjectKey::inScale(target, root, scale) && target % 12 != root);
          assert((last < first) ? target < first : target > first);
          ++total;
        }
      }
    }
  }
  assert(total != 0);
}

void endingsAndKick() {
  const auto src = motif();
  DrumPatternSet drums{};
  for (int step : {0, 6, 12}) drums.voices[0].steps[step].hit = true;
  Buffer a{}, b{}, c{}, repeat{};
  std::srand(42);
  const int next = std::rand();
  std::srand(42);
  assert(prepare(src, drums, 0, major, seed, Direction::Resolve, a));
  assert(prepare(src, drums, 0, major, seed, Direction::Continue, b));
  assert(prepare(src, drums, 0, major, seed, Direction::Return, c));
  assert(prepare(src, drums, 0, major, seed, Direction::Resolve, repeat));
  assert(std::rand() == next);
  assert(!std::memcmp(&a, &repeat, sizeof(a)));
  for (auto out : {&a, &b, &c}) {
    checkCopy(src, *out);
    for (int i = 0; i < 3; ++i) {
      assert(out->events[5+i].startTick == 384 + src.events[i].startTick);
      assert(out->events[5+i].note == src.events[i].note);
    }
  }
  assert(a.events[8].note == 47 && a.events[9].note == 48);
  assert(b.events[8].note == 45 && b.events[9].note == 47);
  assert(c.events[8].note == 36 && c.events[9].note == 38);
  assert(c.events[9].startTick == 384 + 361);
  assert(a.events[9].startTick == 384 + 289);
  drums.voices[0].steps[12].hit = false;
  assert(prepare(src, drums, 0, major, seed, Direction::Resolve, repeat));
  assert(repeat.events[9].startTick == 384 + 313);
  drums.voices[0].steps[12].hit = true;
  drums.voices[0].steps[12].probability = 0;
  assert(prepare(src, drums, 0, major, seed, Direction::Resolve, repeat));
  assert(repeat.events[9].startTick == 384 + 313);
}

void returnFollowsFirstPlayableAttack() {
  auto src = motif();
  src.events[0].startTick = 0;
  Buffer out{};
  DrumPatternSet drums{};
  assert(prepare(src, drums, 0, major, seed, Direction::Return, out));
  assert(out.events[9].startTick == 384 + 337);
  // A zero-probability note isn't a pickup. Neither is storage order.
  src.events[0].probability = 0;
  src.events[1].startTick = 32;
  std::swap(src.events[1], src.events[3]);
  assert(prepare(src, drums, 0, major, seed, Direction::Return, out));
  checkCopy(src, out);
  assert(out.events[9].note == 40 && out.events[9].startTick == 384 + 361);
}

void preserveChordsAndTails() {
  auto src = motif();
  src.lengthTicks = 768;
  src.events[3].durationSubticks = 24 * 16 + 1;  // blocks the kick at 289
  src.events[4] = {313, 177, 52, 77, 87, 5, 1, 3};
  src.events[5] = {313, 71 * 16, 45, 1, 100, 2, 2, 4};
  src.count = 6;
  DrumPatternSet drums{};
  drums.voices[0].steps[12].hit = true;
  Buffer out{};
  for (auto d : {Direction::Resolve, Direction::Continue, Direction::Return}) {
    assert(prepare(src, drums, 0, major, seed, d, out));
    checkCopy(src, out);
    assert(out.events[10].startTick == 697 && out.events[11].startTick == 697);
    assert(out.events[10].note == out.events[11].note + 7);
    if (d == Direction::Resolve) assert(out.events[11].note == 48);
  }
}

void capacityAndRejection() {
  DrumPatternSet drums{};
  Buffer src{}, out = motif();
  const auto rejected = [&]() {
    const auto before = out;
    assert(!prepare(src, drums, 0, major, seed, Direction::Resolve, out));
    assert(!std::memcmp(&out, &before, sizeof(out)));
  };
  rejected();
  src = motif();
  assert(!prepare(src, drums, 0, major, seed, Direction::Resolve, src));
  src.lengthTicks = 1536;
  rejected();
  src.lengthTicks = 768;
  src.events[4].startTick = 384;
  rejected();
  src.events[4].startTick = 383;
  src.events[4].durationSubticks = 17;
  rejected();
  src.events[4].durationSubticks = 0;
  rejected();
  for (int i = 0; i < 65; ++i)
    src.events[i] = {uint16_t(i * 5), 77, uint8_t(40 + i % 7), 1};
  src.count = 64;
  assert(prepare(src, drums, 0, major, seed, Direction::Continue, out));
  checkCopy(src, out);
  assert(out.count == 128);
  src.count = 65;
  rejected();
  src.count = 65535;
  rejected();
}

void legatoDoesNotStealVoice() {
  // Resolving to the held C48 would cause acceptChordOnset to release it.
  Buffer src{};
  src.count = 2;
  src.events[0] = {0, 384 * 16, 48};
  src.events[1] = {288, 193, 47};
  Buffer out{};
  assert(prepare(src, {}, 0, major, seed, Direction::Resolve, out));
  checkCopy(src, out);
  assert(out.events[3].note % 12 == 0 && out.events[3].note != 48);
}

void movingAndFlatLines() {
  auto src = motif();
  src.events[4].note = 47;
  Buffer out{};
  assert(prepare(src, {}, 0, major, seed, Direction::Continue, out));
  assert(out.events[9].note > 47 && out.events[9].note % 12 != 0);
  for (int i = 0; i < 5; ++i) src.events[i].note = 48;
  assert(prepare(src, {}, 0, major, 0, Direction::Continue, out));
  assert(out.events[9].note < out.events[8].note && out.events[8].note < 48);
  assert(prepare(src, {}, 0, major, 1, Direction::Continue, out));
  assert(out.events[9].note > out.events[8].note && out.events[8].note > 48);
  for (int i = 0; i < 5; ++i) src.events[i].probability = 0;
  assert(prepare(src, {}, 0, major, seed, Direction::Return, out));
  checkCopy(src, out);
}

void limitsAndGroove() {
  auto src = motif();
  src.events[5] = {313, 71, 127};
  src.count = 6;
  DrumPatternSet drums{};
  drums.voices[0].steps[12].hit = true;
  drums.voices[0].steps[12].timing = 12;
  Buffer out{};
  assert(prepare(src, drums, 0, major, seed, Direction::Resolve, out));
  checkCopy(src, out);
  assert(out.events[10].startTick == 697);
  assert(out.events[10].note == 36 && out.events[11].note == 118);
  drums.voices[0].steps[13].hit = true;
  assert(prepare(src, drums, 0, major, seed, Direction::Continue, out));
  assert(out.events[10].startTick != 697);
}

}  // namespace

int main() {
  continuePastTonic();
  endingsAndKick();
  returnFollowsFirstPlayableAttack();
  preserveChordsAndTails();
  capacityAndRejection();
  legatoDoesNotStealVoice();
  movingAndFlatLines();
  limitsAndGroove();
  std::puts("MELODY ANSWER PASS");
}
