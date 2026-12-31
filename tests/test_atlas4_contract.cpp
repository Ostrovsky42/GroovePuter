// Host-only synthetic data. No Atlas 4 corpus or algorithms are shipped here.
#include "../src/atlas4/provider.h"
#include "../src/atlas4/data_contract.h"
#include "../src/ui/drum_lane_order.h"

#include <cassert>
#include <cstdio>

using namespace Atlas4;

static_assert(!available(), "an unverified provider must stay unavailable");

int main() {
  const Event b{Part::B, Tone::None, 1, 1, 43, 90, -2, false};
  Event dx = b;
  dx.part = Part::DX;
  Event pair[]{b, dx};
  Entry entries[]{{0x4001, 16, pair, 2}, {0x4002, 16, pair, 2}};
  Catalog source{DraftRevision, entries, 2};
  const Entry* selected = &entries[0];
  assert(lookup(source, 0x4002, selected) == Status::Ok);
  assert(selected == &entries[1]);
  assert(selected->events[0].part != selected->events[1].part);
  auto reject = [&](Status error, uint16_t id = 0x4001) {
    assert(lookup(source, id, selected) == error);
    assert(selected == &entries[1]);  // Never publish a partial lookup.
  };
  reject(Status::UnknownId, 0x4fff);
  source.revision = 0x0206;
  reject(Status::Version);
  source.revision = DraftRevision;
  source.count = 0;
  reject(Status::Missing);
  source.count = kMaxEntries + 1;
  reject(Status::Capacity);
  source.count = 2;
  source.entries = nullptr;
  reject(Status::Missing);
  source.entries = entries;
  entries[1].id = 6;
  reject(Status::ReservedId);
  entries[1].id = 0x4001;
  reject(Status::DuplicateId);
  entries[1].id = 0x4002;
  entries[1].events = nullptr;
  reject(Status::Missing);
  entries[1].events = pair;
  entries[1].count = 0;
  reject(Status::Missing);
  entries[1].count = kMaxEvents + 1;
  reject(Status::Capacity);
  entries[1].count = 2;
  entries[1].steps = 0;
  reject(Status::Range);
  entries[1].steps = 16;
  pair[1] = b;
  reject(Status::Collision);
  auto invalid = [&](Event value, Status error) {
    pair[1] = value;
    reject(error);
    pair[1] = dx;
  };
  auto bad = dx;
  bad.part = static_cast<Part>(88);
  invalid(bad, Status::Target);
  bad = dx;
  bad.tone = Tone::Kick;
  invalid(bad, Status::Target);
  bad = dx;
  bad.velocity = 128;
  invalid(bad, Status::Range);
  bad = dx;
  bad.offset = -24;
  invalid(bad, Status::Range);
  bad = dx;
  bad.note = -1;
  invalid(bad, Status::Range);
  bad = dx;
  bad.length = 16;
  invalid(bad, Status::Range);
  bad = dx;
  bad.step = 65535;
  invalid(bad, Status::Range);
  const Tone tones[]{Tone::Kick, Tone::Snare, Tone::Clap, Tone::Hat1, Tone::Hat2,
                     Tone::MidTom, Tone::Rim, Tone::HighTom, Tone::Cymbal};
  const int lane[]{0, 1, 2, 3, 4, 5, 5, 6, 6};
  const int voice[]{0, 1, 7, 2, 3, 4, 6, 5, 5};
  for (int i = 0; i < 9; ++i) {
    pair[1] = {Part::Drums, tones[i], 2, 1, -1, 127, 23, true};
    assert(lookup(source, 0x4002, selected) == Status::Ok);
    assert(drumVoice(tones[i]) == voice[i]);
    assert(GroovePuterUi::drumVoiceLane(drumVoice(tones[i])) == lane[i]);
  }
  pair[0] = pair[1];
  pair[0].tone = Tone::HighTom;
  reject(Status::Collision);  // Cymbal and high tom share storage.
  pair[0].tone = Tone::MidTom;
  pair[1].tone = Tone::Rim;
  assert(lookup(source, 0x4002, selected) == Status::Ok);
  pair[1].tone = static_cast<Tone>(254);
  reject(Status::Target);
  std::puts("PASS synthetic contract / unavailable product / 3 parts / 7 lanes / 9 tones");
}
