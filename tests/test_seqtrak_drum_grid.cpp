#include "src/ui/seqtrak_drums.h"
#include "seqtrak_drum_fixture.h"
#include "seqtrak_ui_screen.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>

SerialMock Serial;
SDMock SD;

int main() {
  using namespace seqtrak;
  auto& profile = GroovePuterMidi::midiDeviceProfileRuntime();
  profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  auto& reader = deviceReader();
  auto& grid = drumPatterns();
  Screen gfx;
  std::array<DrumPeer, kDrumLanes> devices{};
  grid.enter(false);
  uint32_t now = 0;
  static constexpr const char* names[] = {"KICK","SNARE","CLAP","HAT1","HAT2","PERC1","PERC2"};
  for (unsigned lane = 0; lane < kDrumLanes; ++lane) {
    devices[lane].lane = lane;
    static constexpr unsigned lengths[] = {16, 16, 16, 1, 17, 33, 64};
    devices[lane].length = lengths[lane];
    devices[lane].fourOnFloor = true;
    bool ready = false;
    for (unsigned i = 0; i < 3000 && !ready; ++i) {
      devices[lane].now = now++;
      devices[lane].pump(reader);
      grid.tick(false, now);
      gfx.text.clear();
      grid.draw(gfx);
      ready = gfx.text.find(std::string(names[lane]) + "\n") != std::string::npos;
    }
    assert(ready && devices[lane].types == 2);
  }
  gfx.text.clear();
  grid.draw(gfx);
  for (const char* name : {"KICK", "SNARE", "CLAP", "HAT1", "HAT2", "PERC1", "PERC2"})
    assert(gfx.text.find(name) != std::string::npos);
  UIEvent down{}; down.event_type = GROOVEPUTER_KEY_DOWN; down.key = '7';
  grid.handle(down);
  UIEvent right{}; right.event_type = GROOVEPUTER_KEY_DOWN;
  right.scancode = GROOVEPUTER_RIGHT; right.ctrl = true;
  grid.handle(right);
  gfx.text.clear();
  grid.draw(gfx);
  assert(gfx.text.find("BAR 2/4") != std::string::npos);
  assert(gfx.text.find("PERC2 STEP 17/64") != std::string::npos);
  // Partial final bars use ceiling division and navigation clamps at the
  // selected lane's actual last step, independently of other lanes.
  UIEvent left = right; left.scancode = GROOVEPUTER_LEFT;
  for (const auto& test : {std::pair<char, unsigned>{'4', 1}, {'5', 17}, {'6', 33}}) {
    UIEvent select{}; select.event_type = GROOVEPUTER_KEY_DOWN; select.key = test.first;
    grid.handle(select);
    for (int i = 0; i < 8; ++i) grid.handle(left);
    gfx.text.clear(); grid.draw(gfx);
    const unsigned bars = (test.second + 15) / 16;
    assert(gfx.text.find("BAR 1/" + std::to_string(bars)) != std::string::npos);
    for (int i = 0; i < 8; ++i) grid.handle(right);
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("BAR " + std::to_string(bars) + "/" + std::to_string(bars)) != std::string::npos);
    assert(gfx.text.find("STEP " + std::to_string(test.second) + "/" + std::to_string(test.second)) != std::string::npos);
  }
  grid.handle(down);
  gfx.text.clear(); grid.draw(gfx);
  assert(gfx.text.find("BAR 2/4") != std::string::npos);
  assert(gfx.text.find("PERC2 STEP 17/64") != std::string::npos);
  UIEvent kick{}; kick.event_type = GROOVEPUTER_KEY_DOWN; kick.key = '1';
  grid.handle(kick);
  gfx.text.clear(); grid.draw(gfx);
  assert(gfx.text.find("KICK STEP 1/16") != std::string::npos);
  grid.handle(down);
  gfx.text.clear(); grid.draw(gfx);
  assert(gfx.text.find("PERC2 STEP 17/64") != std::string::npos);
  // During PLAY, drums auto-follow the active bar and revert to cursor bar on STOP.
  grid.tick(true, now, 32u * 24u);
  gfx.text.clear(); grid.draw(gfx);
  assert(gfx.text.find("BAR 3/4") != std::string::npos);
  grid.tick(false, now, 0u);
  gfx.text.clear(); grid.draw(gfx);
  assert(gfx.text.find("BAR 2/4") != std::string::npos);
  grid.close();

  // Stage 4 comprehensive USB-peer tests:
  // shared 3-theme grid, boundary steps (0/15/16/127), hold/repeat guard,
  // custom/locked confirm, inactive-lane dirty mask, Rhythm Browser 8->7 import & fault halt.
  {
    struct EditablePeer {
      struct LaneState {
        uint8_t type{1};
        uint8_t slot{0};
        std::array<uint16_t, 6> steps{16, 16, 16, 16, 16, 16};
        std::array<std::array<std::array<uint8_t, 6>, 128>, 6> raw{};
        std::array<std::array<bool, 128>, 6> hit{};
        std::array<std::array<bool, 128>, 6> paramLock{};
      };
      uint8_t project{4};
      uint8_t mode{1};
      uint32_t generation{1};
      bool connected{true};
      std::array<LaneState, kDrumLanes> lanes{};
      std::array<bool, kDrumLanes> timeoutReads{};
      Assembler rxAsm{0};
      std::vector<Packet> toHost;
      unsigned addFrames{0}, delFrames{0};
      unsigned readsPerLane[kDrumLanes]{};
      // SEQTRAK transport playing while the Cardputer is stopped; statusReads counts polls.
      bool notifyBeforeDraw{};
      bool devicePlays{};
      bool statusSilent{};
      unsigned statusReads{};
      bool failNextWriteVerify{false};
      bool condLockUnsupported{false};  // cond-lock replies carry 2 payload bytes
      bool timingIgnored{false};        // 70 10|p writes are received but not stored
      unsigned timingWrites{0};
      uint8_t lockAfterDeleteLane{0xff}, lockAfterDeleteStep{0};  // a lock appears after this Delete
      uint8_t silentProbeGroup{0};      // 0x40 step, 0x50 param lock, 0x60 cond lock: never answered

      void enqueue(const seqtrak::Frame& f) {
        for (size_t pos = 0; pos < f.size;) {
          const size_t rem = f.size - pos;
          const size_t cnt = rem > 3 ? 3 : rem;
          Packet p{};
          p.bytes[0] = static_cast<uint8_t>(rem > 3 ? 4 : 4 + cnt);
          for (size_t i = 0; i < cnt; ++i) p.bytes[i + 1] = f.bytes[pos++];
          toHost.push_back(p);
        }
      }
      void pushNotify(const std::vector<uint8_t>& body) {
        seqtrak::Frame f{};
        f.bytes = {0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c};
        f.size = 6;
        for (uint8_t b : body) f.bytes[f.size++] = b;
        f.bytes[f.size++] = 0xf7;
        enqueue(f);
      }
      void pump(Reader& r, DrumPatterns& d, uint32_t& t, bool playing = false) {
        r.service(t, generation, connected, true, true, [&](const Packet& p) {
          if (!connected) return false;
          if (rxAsm.consume(p) != AssembleResult::Complete) return true;
          const seqtrak::Frame f = rxAsm.frame();
          if (f.bytes[6] == 0x70 && (f.bytes[7] & 0xf0) == 0x10) assert(f.size == 12 && "pinned micro timing form only");
          if (f.bytes[6] == 0x30 && f.bytes[7] == 0x00 && f.bytes[8] >= 0x70 && f.bytes[8] <= 0x73) {
            assert(false && "30 00 70..73 forbidden");
          }
          if (f.bytes[2] == 0x30) {
            const Address a{f.bytes[6], f.bytes[7], f.bytes[8]};
            if (silentProbeGroup != 0 && a.high == 0x70 &&
                static_cast<uint8_t>(a.middle & 0xf0) == silentProbeGroup) {
              return true;  // Probe is consumed and never answered.
            }
            if (a.high == 0x01 && a.low == 0x3c && a.middle >= 0x10 && a.middle < 0x10 + kDrumLanes) {
              ++readsPerLane[a.middle - 0x10];
              if (timeoutReads[a.middle - 0x10]) return true;
            }
            seqtrak::Frame rep{};
            rep.bytes = {0xf0, 0x43, 0x10, 0x7f, 0x1c, 0x0c, f.bytes[6], f.bytes[7], f.bytes[8]};
            rep.size = 9;
            if (a == statusAddress()) {
              ++statusReads;
              if (statusSilent) return true;
              rep.bytes[rep.size++] = uint8_t(playing || devicePlays ? 1 : 0);
            }
            else if (a == projectAddress()) rep.bytes[rep.size++] = project;
            else if (a == modeAddress()) rep.bytes[rep.size++] = mode;
            else if (a.high == 0x01 && a.low == 0x3c) rep.bytes[rep.size++] = lanes[a.middle - 0x10].type;
            else if (a.high == 0x30 && a.middle >= 0x50) {
              const uint8_t ln = uint8_t(a.middle - 0x50);
              if (a.low == 0x0f) rep.bytes[rep.size++] = lanes[ln].slot;
              else {
                const uint16_t len = lanes[ln].steps[(a.low - 0x16) / 2];
                rep.bytes[rep.size++] = uint8_t(len / 128u);
                rep.bytes[rep.size++] = uint8_t(len % 128u);
              }
            } else if (a.high == 0x70) {
              const uint8_t grp = uint8_t(a.middle & 0xf0);
              const uint8_t ln = uint8_t(a.middle & 0x0f);
              const uint8_t s = lanes[ln].slot;
              if (grp == 0x40 && lanes[ln].hit[s][a.low]) {
                for (uint8_t b : lanes[ln].raw[s][a.low]) rep.bytes[rep.size++] = b;
              } else if (grp == 0x50 && lanes[ln].paramLock[s][a.low]) {
                rep.bytes[rep.size++] = 0x01;
                rep.bytes[rep.size++] = 0x40;
              } else if (grp == 0x60 && condLockUnsupported) {
                rep.bytes[rep.size++] = 0x01;
                rep.bytes[rep.size++] = 0x02;
              }
            }
            rep.bytes[rep.size++] = 0xf7;
            enqueue(rep);
          } else {
            assert(f.bytes[2] == 0x10 && f.bytes[6] == 0x70);
            const uint8_t grp = uint8_t(f.bytes[7] & 0xf0);
            const uint8_t ln = uint8_t(f.bytes[7] & 0x0f);
            const uint8_t st = f.bytes[9];
            const uint8_t s = lanes[ln].slot;
            if (grp == 0x00) {
              assert(f.size == 15);
              ++addFrames;
              if (!failNextWriteVerify) {
                lanes[ln].hit[s][st] = true;
                lanes[ln].raw[s][st] = std::array<uint8_t, 6>{
                    f.bytes[10], f.bytes[11], 0, 60, f.bytes[12], f.bytes[13]};
              }
            } else if (grp == 0x10) {
              assert(f.size == 12);
              ++timingWrites;
              if (!timingIgnored && lanes[ln].hit[s][st]) lanes[ln].raw[s][st][3] = f.bytes[10];
            } else {
              assert(grp == 0x20 && f.size == 11);
              ++delFrames;
              if (ln == lockAfterDeleteLane && st == lockAfterDeleteStep) lanes[ln].paramLock[s][st] = true;
              if (!failNextWriteVerify) {
                lanes[ln].hit[s][st] = false;
                lanes[ln].raw[s][st] = {};
              }
            }
            failNextWriteVerify = false;
            enqueue(f);
          }
          return true;
        });
        auto q = std::move(toHost);
        toHost.clear();
        for (const auto& p : q) {
          if (r.engaged()) r.receive(p, t, generation);  // dispatcher gate
        }
        if (notifyBeforeDraw && r.status() == SessionState::Ready &&
            r.drumView() && r.drumView()->globalPart == 6) {
          // A hardware edit arrives between publishing the last snapshot and
          // consuming that snapshot in the UI. Do not count the stale step.
          notifyBeforeDraw = false;
          pushNotify({0x70, 0x06, 0x00, 0x15, 60, 100, 0x00, 0x78});
          for (const auto& packet : toHost) r.receive(packet, t, generation);
          toHost.clear();
        }
        t += 2;
        d.tick(playing, t);
      }
    } peer;

    // Independent slots & lengths across lanes, plus an empty lane (2:CLAP) and custom/locked hits.
    peer.lanes[0].slot = 0; peer.lanes[0].steps[0] = 16;
    peer.lanes[1].slot = 1; peer.lanes[1].steps[1] = 64;
    peer.lanes[2].slot = 2; peer.lanes[2].steps[2] = 16;  // completely empty
    peer.lanes[3].slot = 0; peer.lanes[3].steps[0] = 16;
    peer.lanes[3].hit[0][2] = true;
    peer.lanes[3].raw[0][2] = {60, 115, 0, 60, 0, 120};  // custom velocity!
    peer.lanes[3].hit[0][3] = true;
    peer.lanes[3].raw[0][3] = {60, 100, 0, 60, 0, 120};
    peer.lanes[3].paramLock[0][3] = true;                  // param lock!
    peer.lanes[6].slot = 3; peer.lanes[6].steps[3] = 128;

    auto keyEv = [](char k, KeyScanCode sc = GROOVEPUTER_NO_SCANCODE,
                    bool alt = false, bool ctrl = false, bool rep = false) {
      UIEvent e{};
      e.event_type = GROOVEPUTER_KEY_DOWN;
      e.key = k;
      e.scancode = sc;
      e.alt = alt;
      e.ctrl = ctrl;
      e.repeat = rep;
      return e;
    };

    uint32_t t = 5000;
    grid.enter(false);
    for (int i = 0; i < 6000; ++i) {
      peer.pump(reader, grid, t);
      if (i > 400 && !grid.canSwitchView()) continue;
      gfx.text.clear(); grid.draw(gfx);
      if (gfx.text.find("PERC2") != std::string::npos &&
          gfx.text.find("P4") != std::string::npos &&
          gfx.text.find("SCANNING") == std::string::npos) break;
    }

    // Check all 3 VisualStyles render cleanly via shared DrumGridView.
    for (auto st : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC, VisualStyle::AMBER}) {
      UI::currentStyle = st;
      gfx.text.clear();
      grid.draw(gfx);
      assert(gfx.text.find("HAT1") != std::string::npos);
    }
    UI::currentStyle = VisualStyle::RETRO_CLASSIC;

    if (!kBenchWrites) {
      // The production image can only add. The old hit on step 17 must
      // survive a cut after the device received the second of three additions.
      auto draw = [&]() {
        gfx.text.clear();
        gfx.boxes.clear();
        grid.draw(gfx);
      };
      auto waitFor = [&](const char* text) {
        for (int i = 0; i < 16000; ++i) {
          peer.pump(reader, grid, t);
          if (i % 8) continue;
          draw();
          if (gfx.text.find(text) != std::string::npos) return;
        }
        std::fprintf(stderr, "Expected %s, screen:\n%s\n", text, gfx.text.c_str());
        assert(false);
      };
      const char* shots = std::getenv("GP_DRUM_CHECK_SHOTS");
      if (shots) gfx.begin();
      auto capture = [&](const char* file) {
        if (shots) gfx.capture(std::string(shots) + "/" + file + ".bmp");
      };
      const auto ctrlC = keyEv(0x03, GROOVEPUTER_NO_SCANCODE, false, true);
      const auto ctrlV = keyEv(0x16, GROOVEPUTER_V, false, true);
      auto& snare = peer.lanes[1];
      auto& perc = peer.lanes[6];
      for (int i : {0, 2, 4, 16}) {
        snare.hit[1][i] = true;
        snare.raw[1][i] = {60, 87, 0, 60, 0, 110};
      }
      perc.hit[3][5] = true;
      perc.raw[3][5] = {60, 105, 0, 60, 0, 92};
      grid.handle(keyEv('r'));
      waitFor("ENT EDIT");
      grid.handle(keyEv('2'));
      grid.handle(ctrlC);
      grid.handle(right);
      grid.handle(ctrlV);
      draw();
      assert(gfx.text.find("ADD 3  REPLACE 0  DELETE 0") != std::string::npos);
      grid.handle(keyEv('\n'));
      for (int i = 0; i < 16000 && peer.addFrames < 2; ++i) peer.pump(reader, grid, t);
      assert(peer.addFrames == 2 && !peer.delFrames);
      peer.connected = false;
      waitFor("PASTE STOPPED");
      assert(gfx.text.find("CHECK DEVICE") != std::string::npos);
      assert(gfx.text.find("R CHECK BAR") != std::string::npos);
      capture("drum-interrupted");
      grid.handle(keyEv(27));
      peer.connected = true;
      ++peer.generation;
      peer.rxAsm.reset();
      peer.toHost.clear();
      for (int i = 0; i < 10; ++i) peer.pump(reader, grid, t);

      // Do not accept the same lane number in a different project.
      ++peer.project;
      grid.handle(keyEv('r'));
      for (int i = 0; i < 3000; ++i) peer.pump(reader, grid, t);
      draw();
      assert(reader.editUnknown() && gfx.text.find("MISSING") == std::string::npos);
      --peer.project;
      // Changing a second lane must not count as success, even when the
      // lane that was being written now reads back correctly.
      perc.slot = 1;
      grid.handle(keyEv('r'));
      waitFor("CHECK PATTERN");
      assert(!reader.editUnknown());
      grid.handle(ctrlV);
      assert(peer.addFrames == 2 && !peer.delFrames);
      perc.slot = 3;
      peer.timeoutReads[6] = true;
      grid.handle(keyEv('r'));
      waitFor("READ INCOMPLETE");
      assert(gfx.text.find("MISSING") == std::string::npos);
      peer.timeoutReads[6] = false;
      grid.handle(keyEv('r'));
      peer.pump(reader, grid, t);
      peer.notifyBeforeDraw = true;
      waitFor("READ INCOMPLETE");
      assert(!peer.notifyBeforeDraw && gfx.text.find("MISSING") == std::string::npos);
      const auto before = peer.readsPerLane[6];
      grid.handle(keyEv('r'));
      waitFor("2/3  1 MISSING");
      assert(peer.readsPerLane[6] > before);
      assert(gfx.text.find("VERIFIED") == std::string::npos);
      assert(gfx.text.find("L7") != std::string::npos);
      assert(snare.hit[1][16] && snare.raw[1][16][1] == 87 && !perc.hit[3][21]);
      assert(peer.addFrames == 2 && !peer.delFrames);
      capture("drum-readback");
      grid.handle(keyEv(27));
      grid.handle(ctrlV);
      draw();
      assert(gfx.text.find("ADD 1  REPLACE 0  DELETE 0") != std::string::npos);
      assert(peer.addFrames == 2 && !peer.delFrames);
      capture("drum-retry");
      grid.handle(keyEv('\n'));
      waitFor("PASTE COMPLETE");
      assert(peer.addFrames == 3 && !peer.delFrames && perc.hit[3][21]);
      grid.handle(keyEv(27));

      // When the grid closes its clipboard is freed. Comparison must still
      // work, without offering Ctrl+V on a lost clipboard or replaying a hit.
      grid.handle(keyEv('2'));
      grid.handle(left);
      grid.handle(left);
      snare.hit[1][32] = true;
      snare.raw[1][32] = snare.raw[1][0];
      grid.handle(keyEv('r'));
      waitFor("ENT EDIT");
      grid.handle(ctrlC);
      grid.handle(right);
      grid.handle(right);
      grid.handle(ctrlV);
      draw();
      assert(gfx.text.find("ADD 3  REPLACE 0  DELETE 0") != std::string::npos);
      grid.handle(keyEv('\n'));
      for (int i = 0; i < 16000 && peer.addFrames == 3; ++i) peer.pump(reader, grid, t);
      assert(peer.addFrames == 4);
      // A profile change closes the grid even between ADD and its reply.
      profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::GeneralMidi);
      grid.tick(false, t);
      assert(!grid.open());
      peer.connected = false;
      peer.pump(reader, grid, t);
      profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
      ++peer.generation;
      peer.connected = true;
      peer.rxAsm.reset();
      peer.toHost.clear();
      peer.pump(reader, grid, t);
      grid.enter(false);
      assert(grid.open());
      snare.raw[1][32][1] = 104;  // an original hit was changed elsewhere
      grid.handle(keyEv('r'));
      waitFor("CHANGED / CHECK HITS");
      assert(gfx.text.find("L2 STEP 33") != std::string::npos);
      assert(gfx.text.find("MISSING") == std::string::npos);
      capture("drum-changed");
      snare.raw[1][32][1] = 87;
      grid.handle(keyEv('r'));
      waitFor("1/3  2 MISSING");
      assert(gfx.text.find("CTRL+V") == std::string::npos);
      assert(gfx.text.find("COPY SOURCE AGAIN") != std::string::npos);
      const auto total = peer.addFrames;
      grid.handle(keyEv('\n'));
      grid.handle(ctrlV);
      for (int i = 0; i < 40; ++i) peer.pump(reader, grid, t);
      assert(peer.addFrames == total && peer.delFrames == 0);
      // A new USB connection must invalidate the displayed count immediately.
      ++peer.generation;
      peer.pump(reader, grid, t);
      draw();
      assert(gfx.text.find("MISSING") == std::string::npos);
      // USB can be up in the dispatcher before the UI notices the replug.
      ++peer.generation;
      reader.service(t++, peer.generation, true, true, true, [](const Packet&) { return true; });
      grid.handle(keyEv('r'));
      waitFor("1/3  2 MISSING");
      grid.handle(keyEv(27));
      grid.close();
      std::puts("SEQTRAK production drum bar readback and explicit retry PASS");
      return 0;
    }

    // Boundary steps 0 & 15 on KICK (lane 0), repeat suppression & cursor preservation.
    assert(grid.handle(keyEv('1')));
    assert(grid.handle(keyEv('\n', GROOVEPUTER_NO_SCANCODE, false, false, true)));  // repeat ignored!
    assert(peer.addFrames == 0);
    assert(grid.handle(keyEv('\n')));  // Add at step 0
    // Extra Enter while in flight must NOT issue a duplicate write.
    assert(!grid.canSwitchView());
    assert(grid.handle(keyEv('\n')));
    for (int i = 0; i < 1000 && !grid.canSwitchView(); ++i) peer.pump(reader, grid, t);
    assert(peer.addFrames == 1 && peer.lanes[0].hit[0][0]);
    for (int s = 0; s < 15; ++s) assert(grid.handle(keyEv(0, GROOVEPUTER_RIGHT)));
    assert(grid.handle(keyEv('\n')));  // Add at step 15
    for (int i = 0; i < 1000 && !grid.canSwitchView(); ++i) peer.pump(reader, grid, t);
    assert(peer.addFrames == 2 && peer.lanes[0].hit[0][15]);
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("KICK STEP 16/16 P1") != std::string::npos);  // Cursor preserved!

    // Boundary steps 16 & 127 on 128-step PERC2 (lane 6, slot 3 -> P4).
    assert(grid.handle(keyEv('7')));
    assert(grid.handle(keyEv(0, GROOVEPUTER_RIGHT)));  // 15 -> step 16 (BAR 2)
    assert(grid.handle(keyEv('\n')));
    for (int i = 0; i < 1000 && !grid.canSwitchView(); ++i) peer.pump(reader, grid, t);
    assert(peer.addFrames == 3 && peer.lanes[6].hit[3][16]);
    for (int b = 0; b < 7; ++b) assert(grid.handle(keyEv(0, GROOVEPUTER_RIGHT, false, true)));
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("PERC2 STEP 128/128 P4") != std::string::npos);
    assert(gfx.text.find("BAR 8/8") != std::string::npos);
    assert(grid.handle(keyEv('\n')));  // Add step 127
    for (int i = 0; i < 1000 && !grid.canSwitchView(); ++i) peer.pump(reader, grid, t);
    assert(peer.lanes[6].hit[3][127]);
    assert(grid.handle(keyEv(8)));     // Backspace Delete step 127
    for (int i = 0; i < 1000 && !grid.canSwitchView(); ++i) peer.pump(reader, grid, t);
    assert(peer.delFrames == 1 && !peer.lanes[6].hit[3][127]);

    // Select '4' -> HAT1 (lane 3), custom velocity step 2 & param-locked step 3:
    // First Delete -> Locked confirmation; Esc cancels with 0 writes; Enter forces Delete.
    assert(grid.handle(keyEv('4')));
    assert(grid.handle(keyEv(0, GROOVEPUTER_LEFT, false, true)));  // clamp back to bar 1 step 0
    for (int s = 0; s < 2; ++s) assert(grid.handle(keyEv(0, GROOVEPUTER_RIGHT)));
    const unsigned delsBefore = peer.delFrames;
    assert(grid.handle(keyEv(8)));  // step 2 custom velocity -> preflight detects Locked
    for (int i = 0; i < 1000 && !grid.canSwitchView(); ++i) peer.pump(reader, grid, t);
    assert(peer.delFrames == delsBefore);
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("CUSTOM/LOCK ENT=DEL") != std::string::npos);
    assert(grid.handle(keyEv(27)));  // Esc cancels confirm cleanly -> still in Drums!
    assert(grid.open() && peer.lanes[3].hit[0][2] && peer.delFrames == delsBefore);

    // A pending forced delete belongs to the hit that prompted it. Reconnect
    // with a different pattern under the same cursor, then change it back
    // and notify a hit change. Neither scan may carry the old permission across.
    auto expectLockedPrompt = [&](char key) {
      assert(grid.handle(keyEv(key)));
      for (int i = 0; i < 500; ++i) peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      assert(gfx.text.find("CUSTOM/LOCK ENT=DEL") != std::string::npos);
      assert(peer.delFrames == delsBefore);
    };
    auto expectFreshHat = [&](const char* label) {
      for (int i = 0; i < 4000; ++i) peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      assert(gfx.text.find("CUSTOM/LOCK ENT=DEL") == std::string::npos);
      assert(gfx.text.find(label) != std::string::npos);
    };
    expectLockedPrompt(8);
    peer.connected = false;
    peer.pump(reader, grid, t);
    peer.lanes[3].slot = 1;
    peer.lanes[3].hit[1][2] = true;
    peer.lanes[3].raw[1][2] = {60, 88, 0, 60, 0, 120};
    peer.connected = true;
    ++peer.generation;
    expectFreshHat("HAT1 STEP 3/16 P2");
    expectLockedPrompt('\n');
    peer.lanes[3].slot = 0;
    peer.pushNotify({0x70, 0x03, 0x00, 0x02, 60, 115, 0x00, 0x78});
    expectFreshHat("HAT1 STEP 3/16 P1");
    expectLockedPrompt('\n');
    // No unsolicited dirty notification. The device changed the hit under the
    // same cursor, so the confirmation must fail during its own preflight.
    peer.lanes[3].raw[0][2][1] = 111;
    assert(grid.handle(keyEv('\n')));
    expectFreshHat("HAT1 STEP 3/16 P1");
    assert(peer.delFrames == delsBefore && peer.lanes[3].raw[0][2][1] == 111);
    expectLockedPrompt('\n');
    assert(peer.lanes[3].hit[0][2] && peer.lanes[3].hit[1][2]);
    assert(grid.handle(keyEv(27)));

    // Param-locked step 3 -> Backspace (Locked) -> Enter confirms Delete.
    assert(grid.handle(keyEv(0, GROOVEPUTER_RIGHT)));
    assert(grid.handle(keyEv(8)));
    for (int i = 0; i < 1000 && !grid.canSwitchView(); ++i) peer.pump(reader, grid, t);
    assert(peer.delFrames == delsBefore);
    assert(grid.handle(keyEv('\n')));  // confirm forced Delete
    for (int i = 0; i < 1000 && !grid.canSwitchView(); ++i) peer.pump(reader, grid, t);
    assert(peer.delFrames == delsBefore + 1 && !peer.lanes[3].hit[0][3]);

    // Inactive-lane notification for SNARE (lane 1) while viewing HAT1 (lane 3):
    // marks SNARE dirty (`CHG`), Ctrl+R refreshes SNARE cleanly.
    peer.pushNotify({0x70, 0x01, 0x00, 0x05, 60, 100, 0x00, 0x78});
    peer.pump(reader, grid, t);
    assert(grid.handle(keyEv('2')));
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find(" CACHE") != std::string::npos);
    assert(grid.handle(keyEv('r', GROOVEPUTER_R, false, true)));  // Ctrl+R refreshes lane 1
    for (int i = 0; i < 2000; ++i) {
      peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      if (gfx.text.find("CHG") == std::string::npos &&
          gfx.text.find("SCANNING") == std::string::npos) break;
    }
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("CHG") == std::string::npos);

    // Coalesced auto-refresh on STOP across multiple lanes, preserving cursor!
    assert(grid.handle(keyEv('4')));  // cursor on HAT1 (lane 3)
    assert(grid.handle(keyEv(0, GROOVEPUTER_RIGHT)));  // step 3
    peer.lanes[1].hit[1][6] = true;
    peer.lanes[1].raw[1][6] = {60, 100, 0, 60, 0, 120};
    peer.lanes[5].hit[0][4] = true;
    peer.lanes[5].raw[0][4] = {60, 100, 0, 60, 0, 120};
    const unsigned r1Before = peer.readsPerLane[1];
    const unsigned r5Before = peer.readsPerLane[5];
    peer.pushNotify({0x70, 0x01, 0x00, 0x06, 60, 100, 0x00, 0x78});
    peer.pushNotify({0x70, 0x21, 0x00, 0x07});
    peer.pushNotify({0x70, 0x05, 0x00, 0x04, 60, 100, 0x00, 0x78});
    for (int i = 0; i < 3000; ++i) {
      peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      if (peer.readsPerLane[5] >= r5Before + 2 &&
          gfx.text.find("SCANNING") == std::string::npos) break;
    }
    assert(peer.readsPerLane[1] == r1Before + 2);
    assert(peer.readsPerLane[5] == r5Before + 2);
    assert(gfx.text.find("HAT1 STEP 5/16") != std::string::npos);  // Cursor preserved!

    // Other-lane notification during active write on lane 0: write finishes AND lane 4 auto-refreshes!
    assert(grid.handle(keyEv('1')));
    assert(grid.handle(keyEv(0, GROOVEPUTER_LEFT, false, true)));
    for (int s = 0; s < 5; ++s) assert(grid.handle(keyEv(0, GROOVEPUTER_RIGHT)));
    const unsigned r4Before = peer.readsPerLane[4];
    peer.lanes[4].hit[0][10] = true;
    peer.lanes[4].raw[0][10] = {60, 100, 0, 60, 0, 120};
    assert(grid.handle(keyEv('\n')));  // Add KICK step 5
    bool injectedDuringWrite = false;
    for (int i = 0; i < 4000; ++i) {
      if (!injectedDuringWrite && !grid.canSwitchView()) {
        injectedDuringWrite = true;
        peer.pushNotify({0x70, 0x04, 0x00, 0x0a, 60, 100, 0x00, 0x78});
      }
      peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      if (injectedDuringWrite && peer.readsPerLane[4] >= r4Before + 2 &&
          gfx.text.find("SCANNING") == std::string::npos) break;
    }
    assert(injectedDuringWrite && peer.lanes[0].hit[0][5] &&
           peer.readsPerLane[4] == r4Before + 2);

    // PLAY -> STOP transition automatically refreshes lanes while preserving cursor.
    for (int i = 0; i < 5; ++i) peer.pump(reader, grid, t, true);
    const unsigned r2Before = peer.readsPerLane[2];
    peer.lanes[2].hit[2][1] = true;
    peer.lanes[2].raw[2][1] = {60, 100, 0, 60, 0, 120};
    for (int i = 0; i < 4000; ++i) {
      peer.pump(reader, grid, t, false);
      gfx.text.clear(); grid.draw(gfx);
      if (i > 40 && peer.readsPerLane[2] >= r2Before + 2 &&
          gfx.text.find("SCANNING") == std::string::npos) break;
    }
    assert(peer.readsPerLane[2] >= r2Before + 2);
    assert(gfx.text.find("KICK STEP 6/16") != std::string::npos);

    // A PLAY reply pauses the entire scan. Keep showing the cache, poll only
    // status, and resume every queued lane when the SEQTRAK stops.
    assert(grid.handle(keyEv('3')));  // CLAP (lane 2)
    peer.devicePlays = true;
    const auto playingScanStart = t;
    const unsigned playingStatusStart = peer.statusReads;
    const unsigned writesBeforePlayingScan = peer.addFrames + peer.delFrames + peer.timingWrites;
    std::array<unsigned, kDrumLanes> beforePlayingScan{};
    for (unsigned lane = 0; lane < kDrumLanes; ++lane) {
      beforePlayingScan[lane] = peer.readsPerLane[lane];
    }
    assert(grid.handle(keyEv('r')));
    bool sawNotice = false;
    for (int i = 0; i < 6000; ++i) {
      peer.pump(reader, grid, t);
      t += 10;
      if (i % 20 == 0) {
        gfx.text.clear(); grid.draw(gfx);
        sawNotice = sawNotice || gfx.text.find("CLAP STOP SEQTRAK CACHE") != std::string::npos;
        if (sawNotice && gfx.text.find("SCANNING") == std::string::npos) break;
      }
    }
    assert(sawNotice && reader.devicePlaying());
    std::printf("drum PLAY notice: %u status requests, %u simulated ms\n",
                peer.statusReads - playingStatusStart, unsigned(t - playingScanStart));
    std::fflush(stdout);
    assert(peer.statusReads - playingStatusStart == 1);
    assert(t - playingScanStart < 300);
    const unsigned polls0 = peer.statusReads;
    for (int i = 0; i < 300; ++i) { peer.pump(reader, grid, t); t += 10; }  // idle 3 s
    const unsigned polls = peer.statusReads - polls0;
    assert(polls >= 2 && polls <= 4);  // about one short status read per second
    for (unsigned lane = 0; lane < kDrumLanes; ++lane) {
      assert(peer.readsPerLane[lane] == beforePlayingScan[lane]);
    }
    peer.devicePlays = false;
    for (int i = 0; i < 1500; ++i) {
      peer.pump(reader, grid, t);
      t += 10;
      if (peer.readsPerLane[kDrumLanes - 1] == beforePlayingScan.back() + 2) {
        gfx.text.clear(); grid.draw(gfx);
        if (gfx.text.find("SCANNING") == std::string::npos) break;
      }
    }
    for (unsigned lane = 0; lane < kDrumLanes; ++lane) {
      assert(peer.readsPerLane[lane] == beforePlayingScan[lane] + 2);
    }
    assert(peer.addFrames + peer.delFrames + peer.timingWrites == writesBeforePlayingScan);
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("STOP SEQTRAK") == std::string::npos);
    assert(gfx.text.find("CLAP STEP") != std::string::npos);

    // A lost stop probe leaves the cache visible as STALE. R and Ctrl+R
    // recover once the status replies again.
    for (bool singleLane : {true, false}) {
      peer.devicePlays = true;
      assert(grid.handle(keyEv('r', GROOVEPUTER_R, false, true)));
      for (int i = 0; i < 100 && !reader.devicePlaying(); ++i) peer.pump(reader, grid, t);
      assert(reader.devicePlaying());
      peer.statusSilent = true;
      for (int i = 0; i < 4; ++i) peer.pump(reader, grid, t);
      assert(!reader.probeLost());
      for (int i = 0; i < 1000 && !reader.probeLost(); ++i) peer.pump(reader, grid, t);
      assert(reader.probeLost());
      gfx.text.clear(); grid.draw(gfx);
      assert(gfx.text.find("CLAP STALE CACHE") != std::string::npos);
      assert(gfx.text.find("R REFRESH") != std::string::npos);
      const unsigned clapBeforeManualRefresh = peer.readsPerLane[2];
      const unsigned kickBeforeManualRefresh = peer.readsPerLane[0];
      peer.devicePlays = peer.statusSilent = false;
      assert(grid.handle(keyEv('r', GROOVEPUTER_R, false, singleLane)));
      for (int i = 0; i < 6000; ++i) {
        peer.pump(reader, grid, t);
        gfx.text.clear(); grid.draw(gfx);
        if (gfx.text.find("CLAP STEP") != std::string::npos &&
            gfx.text.find("ENT EDIT") != std::string::npos) break;
      }
      assert(peer.readsPerLane[2] == clapBeforeManualRefresh + 2);
      assert(peer.readsPerLane[0] == kickBeforeManualRefresh + (singleLane ? 0 : 2));
      assert(gfx.text.find("ENT EDIT") != std::string::npos);
    }

    // Local playback takes over a paused scan. Local STOP then schedules the
    // usual refresh even when no SEQTRAK STOP probe was received.
    peer.devicePlays = true;
    assert(grid.handle(keyEv('r')));
    for (int i = 0; i < 100 && !reader.devicePlaying(); ++i) peer.pump(reader, grid, t);
    assert(reader.devicePlaying());
    const unsigned statusBeforeLocalPlay = peer.statusReads;
    for (int i = 0; i < 100; ++i) peer.pump(reader, grid, t, true);
    assert(peer.statusReads == statusBeforeLocalPlay);
    peer.devicePlays = false;
    for (int i = 0; i < 6000; ++i) {
      peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      if (i > 40 && gfx.text.find("ENT EDIT") != std::string::npos) break;
    }
    assert(gfx.text.find("ENT EDIT") != std::string::npos);

    // Timeout preserves last valid cache, stops retrying after bounded attempts, and shows TIMEOUT.
    assert(grid.handle(keyEv('3')));  // CLAP (lane 2), cached hit on step 1!
    peer.timeoutReads[2] = true;
    const unsigned readsBeforeTimeout = peer.readsPerLane[2];
    const unsigned writesBeforeTimeout = peer.addFrames + peer.delFrames;
    assert(grid.handle(keyEv('r', GROOVEPUTER_R, false, true)));
    for (int i = 0; i < 4000; ++i) {
      peer.pump(reader, grid, t);
      t += 10;
      gfx.text.clear(); grid.draw(gfx);
      if (i > 20 && gfx.text.find("SCANNING") == std::string::npos &&
          gfx.text.find("TIMEOUT") != std::string::npos) break;
    }
    assert(peer.readsPerLane[2] == readsBeforeTimeout + 3);  // 1 initial + 2 retries, no infinite loop!
    assert(peer.addFrames + peer.delFrames == writesBeforeTimeout);  // zero write retries!
    assert(gfx.text.find("CLAP TIMEOUT") != std::string::npos);
    assert(gfx.text.find("CACHE") != std::string::npos);
    assert(gfx.text.find("R REFRESH") != std::string::npos);
    assert(gfx.text.find("ENT EDIT") == std::string::npos);
    assert(gfx.text.find("CLAP\n") != std::string::npos);  // Last valid label/grid cache kept!
    // Edits are refused while lane failed/dirty.
    assert(grid.handle(keyEv('\n')));
    assert(peer.addFrames + peer.delFrames == writesBeforeTimeout);
    // Recover lane 2 after timeout clears.
    peer.timeoutReads[2] = false;
    assert(grid.handle(keyEv('r', GROOVEPUTER_R, false, true)));
    for (int i = 0; i < 2000; ++i) {
      peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      if (gfx.text.find("SCANNING") == std::string::npos &&
          gfx.text.find("TIMEOUT") == std::string::npos) break;
    }
    assert(gfx.text.find("CLAP STEP") != std::string::npos);

    // USB disconnect discards the paused scan and reconnect starts a new one.
    peer.devicePlays = true;
    assert(grid.handle(keyEv('r')));
    for (int i = 0; i < 100 && !reader.devicePlaying(); ++i) peer.pump(reader, grid, t);
    assert(reader.devicePlaying());
    peer.connected = false;
    peer.pump(reader, grid, t);
    assert(grid.handle(keyEv('r')));
    for (int i = 0; i < 100; ++i) peer.pump(reader, grid, t);
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("SCANNING") == std::string::npos);
    assert(gfx.text.find("OFFLINE") != std::string::npos || gfx.text.find("USB ERR") != std::string::npos || gfx.text.find("STALE") != std::string::npos);
    for (int step : {16, 32, 112}) {
      peer.lanes[6].hit[3][step] = true;
      peer.lanes[6].raw[3][step] = {60, 100, 0, 60, 0, 120};
    }
    peer.devicePlays = false;
    peer.connected = true;
    peer.generation = 2;
    peer.rxAsm.reset();
    peer.toHost.clear();
    for (int i = 0; i < 6000; ++i) {
      peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      if (i > 40 && gfx.text.find("SCANNING") == std::string::npos &&
          gfx.text.find("CLAP STEP") != std::string::npos) break;
    }
    assert(gfx.text.find("CLAP STEP") != std::string::npos);
    // Reset to lane 0 / known state before Import tests below.
    assert(grid.handle(keyEv('1')));

    // Alt+R Rhythm Browser Import: Browse -> Preview (8->7 + MRG + LEN!=16 + OMIT) -> Sequential Verified USB writes!
    assert(grid.handle(keyEv('r', GROOVEPUTER_R, true, false)));
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("SEQTRAK IMPORT") != std::string::npos);
    assert(grid.handle(keyEv('\n')));  // Preview
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("MAP 8->7") != std::string::npos);
    assert(gfx.text.find("OMIT:TIM/FX/PRB/VEL") != std::string::npos);
    assert(gfx.text.find("LOCAL SCENE UNTOUCHED") != std::string::npos);
    const unsigned totalWritesBeforeImport = peer.addFrames + peer.delFrames;
    assert(grid.handle(keyEv('\n')));  // Start import, then cancel before the first TX.
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("WRITTEN 0") != std::string::npos);
    assert(gfx.text.find("DO NOT DISCONNECT USB") != std::string::npos);
    grid.tick(false, t);              // Queue the first operation.
    assert(grid.handle(keyEv(27)));
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("STOPPING / CHECKING") != std::string::npos);
    for (int i = 0; i < 100; ++i) {
      peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      if (gfx.text.find("IMPORT STOPPED") != std::string::npos) break;
    }
    assert(gfx.text.find("IMPORT STOPPED") != std::string::npos);
    assert(gfx.text.find("UNVERIFIED 0") != std::string::npos);
    assert(peer.addFrames + peer.delFrames == totalWritesBeforeImport);
    assert(grid.handle(keyEv(27)));
    assert(grid.handle(keyEv('r', GROOVEPUTER_R, true, false)));
    assert(grid.handle(keyEv('\n')));  // Recreate preview.
    assert(grid.handle(keyEv('\n')));  // Start sequential verified writes
    for (int i = 0; i < 25000; ++i) {
      peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      if (gfx.text.find("IMPORT COMPLETE") != std::string::npos) break;
    }
    assert(gfx.text.find("IMPORT COMPLETE") != std::string::npos);
    assert(peer.addFrames + peer.delFrames > totalWritesBeforeImport);
    assert(grid.handle(keyEv(27)));  // Close summary back to Drums grid.

    // SNARE reaches bar 4, PERC2 reaches bar 8. Verify absolute USB writes and isolation.
    for (int first : {1, 7}) {
      assert(grid.handle(keyEv('7')));
      for (int n = 0; n < 8; ++n) grid.handle(left);
      for (int n = 0; n < first; ++n) grid.handle(right);
      const auto before = peer.lanes;
      const unsigned frames = peer.addFrames + peer.delFrames;
      assert(grid.handle(keyEv('r', GROOVEPUTER_R, true)));
      grid.handle(keyEv('='));
      grid.handle(keyEv('-'));
      grid.handle(keyEv('='));
      grid.handle(keyEv('\n'));
      gfx.text.clear(); grid.draw(gfx);
      assert(gfx.text.find(first == 1 ? "BARS 2-3" : "BAR 8") != std::string::npos);
      assert(peer.addFrames + peer.delFrames == frames);
      grid.handle(keyEv('\n'));
      for (int n = 0; n < 10000 && !grid.canSwitchView(); ++n) peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      assert(gfx.text.find("IMPORT COMPLETE") != std::string::npos);
      assert(peer.addFrames + peer.delFrames > frames);
      for (unsigned l : {0u, 2u, 3u, 4u, 5u}) assert(peer.lanes[l].hit == before[l].hit);
      for (int s = 0; s < 128; ++s) {
        assert(peer.lanes[1].hit[1][s] == before[1].hit[1][first == 1 && s >= 16 && s < 48 ? s % 16 : s]);
        if (s / 16 == first || s / 16 == first + 1)
          assert(peer.lanes[6].hit[3][s] == before[6].hit[3][s % 16]);
        else assert(peer.lanes[6].hit[3][s] == before[6].hit[3][s]);
      }
      grid.handle(keyEv(27));
    }
    grid.handle(keyEv('1'));
    for (int n = 0; n < 8; ++n) grid.handle(left);

    // Unseen param locks (not discovered by initial 0x40 scan, so LOCKED 0 in preview)
    // on both an Add target and a Delete target must be safely skipped in preflight
    // without aborting the remaining import operations!
    {
      for (int i = 0; i < 4000; ++i) {
        t += 5;
        peer.pump(reader, grid, t);
        gfx.text.clear(); grid.draw(gfx);
        if (i > 30 && gfx.text.find("SCANNING") == std::string::npos &&
            gfx.text.find("CHG") == std::string::npos &&
            gfx.text.find("R REFRESH") == std::string::npos) break;
      }
      peer.lanes[0].paramLock[0][4] = true;
      peer.lanes[0].paramLock[0][7] = true;
      const unsigned writesBeforeLockSkip = peer.addFrames + peer.delFrames;
      assert(grid.handle(keyEv('r', GROOVEPUTER_R, true, false)));
      for (int g = 0; g < 12; ++g) {
        gfx.text.clear(); grid.draw(gfx);
        if (gfx.text.find("SEQTRAK IMPORT [LO-FI]") != std::string::npos) break;
        assert(grid.handle(keyEv('g')));
      }
      assert(gfx.text.find("Dusty Chillhop") != std::string::npos);
      assert(grid.handle(keyEv('\n')));  // Preview
      gfx.text.clear(); grid.draw(gfx);
      assert(gfx.text.find("LOCKED ") != std::string::npos);
      assert(gfx.text.find("SKIP NEW LOCKS") != std::string::npos);
      assert(grid.handle(keyEv('\n')));  // Apply
      for (int i = 0; i < 25000; ++i) {
        peer.pump(reader, grid, t);
        gfx.text.clear(); grid.draw(gfx);
        if (gfx.text.find("IMPORT COMPLETE") != std::string::npos ||
            gfx.text.find("IMPORT STOPPED") != std::string::npos) break;
      }
      assert(gfx.text.find("IMPORT COMPLETE") != std::string::npos);
      assert(gfx.text.find("UNVERIFIED 0  LEFT 0") != std::string::npos);
      assert(gfx.text.find("NEW LOCKS 2") != std::string::npos);
      assert(peer.lanes[0].hit[0][4]);
      assert(!peer.lanes[0].hit[0][7]);
      assert(!peer.lanes[0].hit[0][8]);
      assert(peer.lanes[0].hit[0][10]);
      assert(peer.addFrames + peer.delFrames > writesBeforeLockSkip);
      peer.lanes[0].paramLock[0][4] = false;
      peer.lanes[0].paramLock[0][7] = false;
      assert(grid.handle(keyEv(27)));
      assert(grid.handle(keyEv('1')));
      assert(grid.handle(keyEv('r', GROOVEPUTER_R, false, true)));
      for (int i = 0; i < 3000; ++i) {
        t += 5;
        peer.pump(reader, grid, t);
        gfx.text.clear(); grid.draw(gfx);
        if (i > 30 && gfx.text.find("SCANNING") == std::string::npos &&
            gfx.text.find("CHG") == std::string::npos &&
            gfx.text.find("R REFRESH") == std::string::npos) break;
      }
    }

    // Ctrl+C / Ctrl+V drum bar copy/paste across pages (BAR 1 -> BAR 4):
    // Raw 0x03 must NOT trigger Ctrl+LEFT; Esc cancels preview with 0 writes;
    // Enter writes verified ops to long lanes (SNARE 64, PERC2 128) while skipping 16-step lanes.
    {
      assert(grid.handle(keyEv('2')));  // SNARE (64 steps = 4 bars)
      for (int n = 0; n < 8; ++n) grid.handle(left);
      assert(grid.handle(keyEv(0, GROOVEPUTER_RIGHT)));  // step 1 on BAR 1
      // Raw ASCII Ctrl+C (0x03) must copy BAR 1 without jumping left!
      assert(grid.handle(keyEv(0x03, GROOVEPUTER_NO_SCANCODE, false, true)));
      gfx.text.clear(); grid.draw(gfx);
      assert(gfx.text.find("SNARE STEP 2/64") != std::string::npos);
      // Ensure BAR 1 on SNARE (slot 1) and PERC2 (slot 3) differs from BAR 4 so paste has work.
      peer.lanes[1].hit[1][50] = !peer.lanes[1].hit[1][2];
      if (peer.lanes[1].hit[1][50]) peer.lanes[1].raw[1][50] = {60, 100, 0, 60, 0, 120};
      assert(grid.handle(keyEv('r', GROOVEPUTER_R, false, true)));
      for (int i = 0; i < 3000; ++i) {
        t += 5;
        peer.pump(reader, grid, t);
        gfx.text.clear(); grid.draw(gfx);
        if (i > 30 && gfx.text.find("SCANNING") == std::string::npos &&
            gfx.text.find("CHG") == std::string::npos &&
            gfx.text.find("R REFRESH") == std::string::npos) break;
      }
      // Jump to BAR 4 (steps 48..63) via 3x Ctrl+Right.
      for (int n = 0; n < 3; ++n) grid.handle(right);
      gfx.text.clear(); grid.draw(gfx);
      assert(gfx.text.find("BAR 4/4") != std::string::npos);
      const unsigned writesBeforeBarPaste = peer.addFrames + peer.delFrames;
      assert(grid.handle(keyEv(0x16, GROOVEPUTER_V, false, true)));  // Ctrl+V -> Preview
      gfx.text.clear(); grid.draw(gfx);
      assert(gfx.text.find("PASTE BAR 1 -> BAR 4") != std::string::npos);
      assert(gfx.text.find("SKIPPED LANES 5") != std::string::npos);  // was SKIP:5 (paste rewrite)
      // Esc in bar-paste preview returns straight to the grid with zero writes.
      assert(grid.handle(keyEv(27)));
      gfx.text.clear(); grid.draw(gfx);
      assert(gfx.text.find("PASTE BAR 1 -> BAR 4") == std::string::npos);
      assert(peer.addFrames + peer.delFrames == writesBeforeBarPaste);
      // Re-open Ctrl+V and confirm with Enter.
      assert(grid.handle(keyEv('v', GROOVEPUTER_V, false, true)));
      assert(grid.handle(keyEv('\n')));
      for (int i = 0; i < 15000; ++i) {
        peer.pump(reader, grid, t);
        gfx.text.clear(); grid.draw(gfx);
        if (gfx.text.find("PASTE COMPLETE") != std::string::npos ||
            gfx.text.find("PASTE STOPPED") != std::string::npos) break;
      }
      assert(gfx.text.find("PASTE COMPLETE") != std::string::npos);
      assert(gfx.text.find("WRITTEN ") != std::string::npos);  // was UNK:0 LEFT:0 (paste rewrite)
      assert(peer.addFrames + peer.delFrames > writesBeforeBarPaste);
      for (int s = 0; s < 16; ++s) {
        assert(peer.lanes[1].hit[1][48 + s] == peer.lanes[1].hit[1][s]);
        assert(peer.lanes[6].hit[3][48 + s] == peer.lanes[6].hit[3][s]);
      }
      assert(grid.handle(keyEv(27)));
      for (int i = 0; i < 3000; ++i) {
        t += 5;
        peer.pump(reader, grid, t);
        gfx.text.clear(); grid.draw(gfx);
        if (i > 30 && gfx.text.find("SCANNING") == std::string::npos &&
            gfx.text.find("CHG") == std::string::npos &&
            gfx.text.find("R REFRESH") == std::string::npos) break;
      }
      grid.handle(keyEv('1'));
    }

    // Paste preview (FIX 1, FIX 3, FIX 4). Every drawn line must sit inside CONTENT.
    {
      auto insideContent = [&gfx]() {
        for (const auto& bx : gfx.boxes) {
          assert(bx.x >= 0 && bx.y >= Layout::CONTENT.y &&
                 bx.y + bx.h <= Layout::CONTENT.y + Layout::CONTENT.h);
        }
      };
      auto drawNow = [&gfx, &grid]() {
        gfx.text.clear();
        gfx.boxes.clear();
        grid.draw(gfx);
      };
      auto rescanSnare = [&]() {
        assert(grid.handle(keyEv('2')));
        assert(grid.handle(keyEv('r', GROOVEPUTER_R, false, true)));
        for (int i = 0; i < 3000; ++i) {
          t += 5;
          peer.pump(reader, grid, t);
          drawNow();
          if (i > 30 && gfx.text.find("SCANNING") == std::string::npos &&
              gfx.text.find("CHG") == std::string::npos &&
              gfx.text.find("R REFRESH") == std::string::npos) break;
        }
      };
      auto copyBar1PasteBar4Preview = [&]() {
        for (int n = 0; n < 8; ++n) grid.handle(left);
        assert(grid.handle(keyEv(0x03, GROOVEPUTER_NO_SCANCODE, false, true)));  // Ctrl+C bar 1
        for (int n = 0; n < 3; ++n) grid.handle(right);
        assert(grid.handle(keyEv(0x16, GROOVEPUTER_V, false, true)));            // Ctrl+V preview
      };

      // (1) An off-centre source hit: TIMING starts ON and T toggles it. Preview only:
      // the mock refuses a 70 10|p write, so nothing is sent here.
      const bool oldHit1 = peer.lanes[1].hit[1][1];
      const auto oldRaw1 = peer.lanes[1].raw[1][1];
      peer.lanes[1].hit[1][1] = true;
      peer.lanes[1].raw[1][1] = {60, 100, 0, 40, 0, 120};
      rescanSnare();
      copyBar1PasteBar4Preview();
      drawNow();
      assert(gfx.text.find("TIMING ON (T)") != std::string::npos);
      insideContent();
      assert(grid.handle(keyEv('t')));
      drawNow();
      assert(gfx.text.find("TIMING OFF (T)") != std::string::npos);
      assert(grid.handle(keyEv('T')));
      drawNow();
      assert(gfx.text.find("TIMING ON (T)") != std::string::npos);
      assert(grid.handle(keyEv(27)));  // Esc: closes with nothing written
      drawNow();
      assert(gfx.text.find("PASTE BAR") == std::string::npos);
      peer.lanes[1].hit[1][1] = oldHit1;
      peer.lanes[1].raw[1][1] = oldRaw1;
      rescanSnare();

      // (2) USB lost before the first write: the summary says USB LOST: REPLUG, nothing
      // is sent, Esc closes it, and after the reconnect (generation 2) the grid scans again.
      const bool oldHit55 = peer.lanes[1].hit[1][55], oldHit57 = peer.lanes[1].hit[1][57];
      const auto oldRaw55 = peer.lanes[1].raw[1][55], oldRaw57 = peer.lanes[1].raw[1][57];
      peer.lanes[1].hit[1][55] = true;
      peer.lanes[1].raw[1][55] = {60, 100, 0, 60, 0, 120};
      peer.lanes[1].hit[1][57] = true;
      peer.lanes[1].raw[1][57] = {60, 100, 0, 60, 0, 120};
      rescanSnare();
      copyBar1PasteBar4Preview();
      drawNow();
      assert(gfx.text.find("PASTE BAR 1 -> BAR 4") != std::string::npos);
      insideContent();
      const unsigned writesBeforeUsbLoss = peer.addFrames + peer.delFrames;
      peer.connected = false;
      assert(grid.handle(keyEv('\n')));
      for (int i = 0; i < 300; ++i) {
        peer.pump(reader, grid, t);
        drawNow();
        if (gfx.text.find("PASTE STOPPED") != std::string::npos) break;
      }
      assert(gfx.text.find("PASTE STOPPED") != std::string::npos);
      assert(gfx.text.find("USB LOST: REPLUG") != std::string::npos);
      insideContent();
      assert(peer.addFrames + peer.delFrames == writesBeforeUsbLoss);
      for (int i = 0; i < 50; ++i) peer.pump(reader, grid, t);
      assert(peer.addFrames + peer.delFrames == writesBeforeUsbLoss);
      assert(grid.handle(keyEv(27)));  // Esc closes the summary
      drawNow();
      assert(gfx.text.find("PASTE") == std::string::npos);

      peer.connected = true;
      peer.generation = 2;
      peer.rxAsm.reset();
      peer.toHost.clear();
      bool scannedAgain = false;
      for (int i = 0; i < 6000; ++i) {
        t += 5;
        peer.pump(reader, grid, t);
        drawNow();
        if (gfx.text.find("SCANNING") != std::string::npos) scannedAgain = true;
        if (scannedAgain && gfx.text.find("SCANNING") == std::string::npos) break;
      }
      assert(scannedAgain);
      assert(gfx.text.find("SCANNING") == std::string::npos);

      peer.lanes[1].hit[1][55] = oldHit55;
      peer.lanes[1].raw[1][55] = oldRaw55;
      peer.lanes[1].hit[1][57] = oldHit57;
      peer.lanes[1].raw[1][57] = oldRaw57;
      rescanSnare();
      assert(grid.handle(keyEv('1')));
    }

    // HIT TIMING (Alt+E), the paste summary at a hole, and a USB cut in the middle of a
    // paste (FIX B). The device lanes are saved and restored; every lane is read again.
    {
      const auto savedLanes = peer.lanes;
      auto drawNow = [&]() {
        gfx.text.clear();
        gfx.boxes.clear();
        grid.draw(gfx);
      };
      auto toastNow = [&]() {
        gfx.text.clear();
        UI::drawToast(gfx);
        return gfx.text;
      };
      auto insideContent = [&]() {
        for (const auto& bx : gfx.boxes) {
          assert(bx.x >= 0 && bx.y >= Layout::CONTENT.y &&
                 bx.y + bx.h <= Layout::CONTENT.y + Layout::CONTENT.h);
        }
      };
      auto settled = [&]() {
        drawNow();
        return gfx.text.find("SCANNING") == std::string::npos &&
               gfx.text.find("CHG") == std::string::npos &&
               gfx.text.find("R REFRESH") == std::string::npos;
      };
      auto rescanLane = [&](char key) {
        assert(grid.handle(keyEv(key)));
        assert(grid.handle(keyEv('r', GROOVEPUTER_R, false, true)));
        for (int i = 0; i < 3000; ++i) {
          t += 5;
          peer.pump(reader, grid, t);
          if (i > 30 && settled()) break;
        }
      };
      auto pumpUntil = [&](auto done) {
        for (int i = 0; i < 15000 && !done(); ++i) peer.pump(reader, grid, t);
      };

      // (1) Empty step: NO HIT. Hit at bar 1 step 6: the window opens and edits nothing.
      peer.lanes[1].hit[1][0] = false;
      peer.lanes[1].hit[1][5] = true;
      peer.lanes[1].raw[1][5] = {60, 100, 0, 60, 0, 120};
      rescanLane('2');
      for (int n = 0; n < 8; ++n) grid.handle(left);
      assert(grid.handle(keyEv('e', GROOVEPUTER_E, true, false)));
      assert(toastNow().find("NO HIT") != std::string::npos);
      for (int n = 0; n < 5; ++n) grid.handle(keyEv(0, GROOVEPUTER_RIGHT));
      drawNow();
      assert(gfx.text.find("SNARE STEP 6/64") != std::string::npos);
      const unsigned writesBeforeTiming = peer.addFrames + peer.delFrames;
      assert(grid.handle(keyEv('e', GROOVEPUTER_E, true, false)));
      drawNow();
      assert(gfx.text.find("HIT TIMING  SNARE S6") != std::string::npos);
      assert(gfx.text.find("TIMING +0 TICKS") != std::string::npos);
      assert(gfx.text.find("WAS +0 TICKS") != std::string::npos);
      insideContent();

      // (2) Left by 10, Ctrl+Left by 1; Esc closes and sends nothing.
      assert(grid.handle(keyEv(0, GROOVEPUTER_LEFT)));
      gfx.outlines.clear();
      gfx.fills.clear();
      drawNow();
      assert(gfx.text.find("TIMING -10 TICKS") != std::string::npos);
      // The draft is drawn on the grid while the window is open: SNARE step 6 (index 5, lane 1)
      // has a CYBER focus outline, the original micro tick (dim, at +0) and the draft tick (-10,
      // one tick-width left of it). The window keeps off the edited cell.
      {
        const auto& cb = Layout::CONTENT;
        DrumGridView::LayoutMetrics m{};
        DrumGridView::computeMetrics(cb.x + 2, cb.y + 10, cb.w - 4, 72, 34, 7, m);
        const int cellX = m.gridX + 5 * m.cellW + 4;  // one gap between beats
        const int laneY = m.gridY + m.stripeH;
        const uint32_t focus = RetroTheme::TEXT_PRIMARY;
        const int cellW = m.cellW - 1, cellH = m.stripeH - 1;
        bool outlined = false, frameSeen = false, frameClear = true;
        for (const auto& o : gfx.outlines) {
          if (o.rgb == focus && o.x == cellX && o.y == laneY && o.w == cellW && o.h == cellH) {
            outlined = true;
          }
          if (o.rgb == RetroTheme::NEON_ORANGE && o.w == 160 && o.h == 33) {
            frameSeen = true;
            const bool overlapsCell = o.x < cellX + m.cellW && cellX < o.x + o.w &&
                                      o.y < laneY + m.stripeH && laneY < o.y + o.h;
            frameClear = frameClear && !overlapsCell;
          }
        }
        bool draftTick = false, originalTick = false;
        for (const auto& f : gfx.fills) {
          if (f.w == 2 && f.y == laneY + 1 && f.x == cellX + 4) draftTick = true;   // -10 ticks
          if (f.w == 2 && f.y == laneY + 1 && f.x == cellX + 5) originalTick = true;  // +0 ticks
        }
        assert(outlined && frameSeen && frameClear && draftTick && originalTick);
      }
      // Off the shown page the edited cell has no outline. With PLAY running the page follows
      // the playhead: step 21 (index 20) shows page 16..31, so the hit (step 6) is off it.
      {
        const auto& cb = Layout::CONTENT;
        DrumGridView::LayoutMetrics m{};
        DrumGridView::computeMetrics(cb.x + 2, cb.y + 10, cb.w - 4, 72, 34, 7, m);
        grid.tick(true, t + 10, 20u * 24u);
        gfx.outlines.clear();
        gfx.fills.clear();
        drawNow();
        bool cellOutline = false;
        for (const auto& o : gfx.outlines) {
          if (o.rgb == RetroTheme::TEXT_PRIMARY && o.w == m.cellW - 1 && o.h == m.stripeH - 1) cellOutline = true;
        }
        assert(!cellOutline);
        // Stopping rescans the lane; let it settle before the next step opens the window.
        grid.tick(false, t + 20);
        for (int i = 0; i < 3000; ++i) {
          t += 5;
          peer.pump(reader, grid, t);
          drawNow();
          if (i > 30 && settled()) break;
        }
      }
      assert(grid.handle(keyEv(0, GROOVEPUTER_LEFT, false, true)));
      drawNow();
      assert(gfx.text.find("TIMING -11 TICKS") != std::string::npos);
      assert(grid.handle(keyEv(27)));
      gfx.outlines.clear();
      drawNow();
      assert(gfx.text.find("HIT TIMING") == std::string::npos);
      // Esc: the window frame is gone with the window; the grid is drawn as before.
      for (const auto& o : gfx.outlines) assert(!(o.w == 160 && o.h == 33));
      for (int i = 0; i < 50; ++i) peer.pump(reader, grid, t);
      assert(peer.timingWrites == 0 && peer.addFrames + peer.delFrames == writesBeforeTiming);

      // (3) Enter with no change closes without a write.
      assert(grid.handle(keyEv('e', GROOVEPUTER_E, true, false)));
      assert(grid.handle(keyEv('\n')));
      drawNow();
      assert(gfx.text.find("HIT TIMING") == std::string::npos);
      for (int i = 0; i < 50; ++i) peer.pump(reader, grid, t);
      assert(peer.timingWrites == 0);

      // (4) Clamp at both ends, Backspace sets the centre.
      assert(grid.handle(keyEv('e', GROOVEPUTER_E, true, false)));
      for (int n = 0; n < 7; ++n) grid.handle(keyEv(0, GROOVEPUTER_LEFT));
      drawNow();
      assert(gfx.text.find("TIMING -60 TICKS") != std::string::npos);
      assert(grid.handle(keyEv(8)));  // Backspace
      drawNow();
      assert(gfx.text.find("TIMING +0 TICKS") != std::string::npos);
      for (int n = 0; n < 7; ++n) grid.handle(keyEv(0, GROOVEPUTER_RIGHT));
      drawNow();
      assert(gfx.text.find("TIMING +59 TICKS") != std::string::npos);
      assert(grid.handle(keyEv(8)));
      for (int n = 0; n < 3; ++n) grid.handle(keyEv(0, GROOVEPUTER_RIGHT));
      drawNow();
      assert(gfx.text.find("TIMING +30 TICKS") != std::string::npos);

      // (5) Enter writes once. The toast and the next window come from the readback.
      const unsigned readsBeforeTiming = peer.readsPerLane[1];
      assert(grid.handle(keyEv('\n')));
      pumpUntil([&]() { return toastNow().find("TIMING +30 WRITTEN") != std::string::npos; });
      assert(toastNow().find("TIMING +30 WRITTEN") != std::string::npos);
      assert(peer.timingWrites == 1 && peer.lanes[1].raw[1][5][3] == 90);
      assert(peer.addFrames + peer.delFrames == writesBeforeTiming);
      // Only the preflight and verification read the lane type. The exact echo
      // does not trigger a further scan of the lane.
      for (int i = 0; i < 100; ++i) peer.pump(reader, grid, t);
      assert(peer.readsPerLane[1] == readsBeforeTiming + 2);
      assert(settled());
      assert(grid.handle(keyEv('e', GROOVEPUTER_E, true, false)));
      drawNow();
      assert(gfx.text.find("WAS +30 TICKS") != std::string::npos);
      assert(grid.handle(keyEv(27)));

      // (6) A locked step: STEP LOCKED, nothing sent.
      peer.lanes[1].paramLock[1][5] = true;
      rescanLane('2');
      assert(grid.handle(keyEv('e', GROOVEPUTER_E, true, false)));
      assert(grid.handle(keyEv(0, GROOVEPUTER_RIGHT)));
      assert(grid.handle(keyEv('\n')));
      pumpUntil([&]() { return toastNow().find("STEP LOCKED") != std::string::npos; });
      assert(toastNow().find("STEP LOCKED") != std::string::npos);
      assert(peer.timingWrites == 1);
      peer.lanes[1].paramLock[1][5] = false;
      rescanLane('2');

      // (7) Timing ignored by the device: TIMING NOT ACCEPTED, the cell keeps its value.
      peer.timingIgnored = true;
      assert(grid.handle(keyEv('e', GROOVEPUTER_E, true, false)));
      assert(grid.handle(keyEv(0, GROOVEPUTER_RIGHT)));
      assert(grid.handle(keyEv('\n')));
      pumpUntil([&]() { return toastNow().find("TIMING NOT ACCEPTED") != std::string::npos; });
      assert(toastNow().find("TIMING NOT ACCEPTED") != std::string::npos);
      assert(peer.timingWrites == 2);
      peer.timingIgnored = false;
      pumpUntil([&]() { return settled(); });
      assert(grid.handle(keyEv('e', GROOVEPUTER_E, true, false)));
      drawNow();
      assert(gfx.text.find("WAS +30 TICKS") != std::string::npos);
      assert(grid.handle(keyEv(27)));
      rescanLane('2');

      // (8) A paste that stops at a hole: the target hit is removed, its locked ADD is
      // refused. The summary shows the hole and the lock reason, all inside CONTENT.
      peer.lanes[1].hit[1][2] = true;
      peer.lanes[1].raw[1][2] = {60, 100, 0, 60, 0, 120};
      peer.lanes[1].hit[1][50] = true;
      peer.lanes[1].raw[1][50] = {60, 50, 0, 60, 0, 120};
      peer.lockAfterDeleteLane = 1;
      peer.lockAfterDeleteStep = 50;
      rescanLane('2');
      for (int n = 0; n < 8; ++n) grid.handle(left);
      assert(grid.handle(keyEv(0x03, GROOVEPUTER_NO_SCANCODE, false, true)));  // Ctrl+C bar 1
      for (int n = 0; n < 3; ++n) grid.handle(right);
      assert(grid.handle(keyEv(0x16, GROOVEPUTER_V, false, true)));
      assert(grid.handle(keyEv('\n')));
      pumpUntil([&]() {
        drawNow();
        return gfx.text.find("PASTE STOPPED") != std::string::npos ||
               gfx.text.find("PASTE COMPLETE") != std::string::npos;
      });
      drawNow();
      assert(gfx.text.find("PASTE STOPPED") != std::string::npos);
      assert(gfx.text.find("LOCKED AFTER REMOVE") != std::string::npos);
      assert(gfx.text.find("OLD HIT REMOVED, LANE 2, STEP 51") != std::string::npos);
      assert(gfx.text.find("WRITTEN") != std::string::npos);
      insideContent();
      assert(grid.handle(keyEv(27)));  // Esc closes the summary
      drawNow();
      assert(gfx.text.find("PASTE") == std::string::npos);
      peer.lockAfterDeleteLane = 0xff;
      peer.lanes[1].paramLock[1][50] = false;

      // (9) USB cut after the first write of a paste: the paste stops, the lane is marked
      // for re-read, and nothing more is sent.
      peer.lanes[1].hit[1][52] = true;
      peer.lanes[1].raw[1][52] = {60, 50, 0, 60, 0, 120};
      peer.lanes[1].hit[1][4] = true;
      peer.lanes[1].raw[1][4] = {60, 100, 0, 60, 0, 120};
      rescanLane('2');
      for (int n = 0; n < 8; ++n) grid.handle(left);
      assert(grid.handle(keyEv(0x03, GROOVEPUTER_NO_SCANCODE, false, true)));
      for (int n = 0; n < 3; ++n) grid.handle(right);
      assert(grid.handle(keyEv(0x16, GROOVEPUTER_V, false, true)));
      const unsigned writesBeforeCut = peer.addFrames + peer.delFrames;
      assert(grid.handle(keyEv('\n')));
      for (int i = 0; i < 15000; ++i) {
        peer.pump(reader, grid, t);
        if (peer.addFrames + peer.delFrames > writesBeforeCut) {
          peer.connected = false;
          break;
        }
      }
      const unsigned writesAtCut = peer.addFrames + peer.delFrames;
      pumpUntil([&]() {
        drawNow();
        return gfx.text.find("PASTE STOPPED") != std::string::npos;
      });
      for (int i = 0; i < 300; ++i) peer.pump(reader, grid, t);
      drawNow();
      assert(gfx.text.find("PASTE STOPPED") != std::string::npos);
      assert(gfx.text.find("CHECK DEVICE") != std::string::npos);
      insideContent();
      assert(peer.addFrames + peer.delFrames == writesAtCut);
      assert(grid.handle(keyEv(27)));
      drawNow();
      assert(gfx.text.find("PASTE") == std::string::npos);
      // The cut lane is marked for re-read: the device state is unknown (CHECK DEV badge).
      assert(gfx.text.find("CHECK DEV") != std::string::npos);

      // Put the device and the grid back as they were, then read every lane again.
      peer.connected = true;
      peer.generation = 2;
      peer.rxAsm.reset();
      peer.toHost.clear();
      peer.lanes = savedLanes;
      peer.timingIgnored = false;
      // Ctrl+R re-reads the lane the device could not confirm: the scan starts.
      for (int i = 0; i < 20; ++i) peer.pump(reader, grid, t);
      assert(grid.handle(keyEv('r', GROOVEPUTER_R, false, true)));
      // The re-read answers the device: the CHECK DEV badge goes away.
      bool resolved = false;
      for (int i = 0; i < 6000 && !resolved; ++i) {
        t += 5;
        peer.pump(reader, grid, t);
        drawNow();
        resolved = gfx.text.find("CHECK DEV") == std::string::npos &&
                   gfx.text.find("SCANNING") == std::string::npos;
      }
      assert(resolved);
      for (unsigned lane = 0; lane < kDrumLanes; ++lane) {
        rescanLane(char('1' + lane));
      }
      assert(grid.handle(keyEv('1')));
    }

    // Every planned op is probe-locked (unseen param lock on every step): zero writes,
    // and the summary must say NOTHING WRITTEN, never IMPORT COMPLETE.
    {
      for (auto& ln : peer.lanes)
        for (auto& slotLocks : ln.paramLock) slotLocks.fill(true);
      const unsigned writesBeforeAllLocked = peer.addFrames + peer.delFrames;
      assert(grid.handle(keyEv('r', GROOVEPUTER_R, true, false)));
      for (int g = 0; g < 12; ++g) {
        gfx.text.clear(); grid.draw(gfx);
        if (gfx.text.find("SEQTRAK IMPORT [LO-FI]") != std::string::npos) break;
        assert(grid.handle(keyEv('g')));
      }
      assert(grid.handle(keyEv('\n')));  // Preview
      assert(grid.handle(keyEv('\n')));  // Apply
      for (int i = 0; i < 25000; ++i) {
        peer.pump(reader, grid, t);
        gfx.text.clear(); grid.draw(gfx);
        if (gfx.text.find("NOTHING WRITTEN") != std::string::npos ||
            gfx.text.find("IMPORT STOPPED") != std::string::npos ||
            gfx.text.find("IMPORT COMPLETE") != std::string::npos) break;
      }
      assert(gfx.text.find("NOTHING WRITTEN") != std::string::npos);
      assert(gfx.text.find("IMPORT COMPLETE") == std::string::npos);
      assert(gfx.text.find("WRITTEN 0") != std::string::npos);
      assert(peer.addFrames + peer.delFrames == writesBeforeAllLocked);
      for (int i = 0; i < 100; ++i) peer.pump(reader, grid, t);
      assert(peer.addFrames + peer.delFrames == writesBeforeAllLocked);
      assert(grid.handle(keyEv(27)));  // Close summary.

      // Restore: clear the locks, then re-read every lane so probe-skipped steps
      // no longer carry the custom flag cached on the grid rows.
      for (auto& ln : peer.lanes)
        for (auto& slotLocks : ln.paramLock) slotLocks.fill(false);
      for (unsigned lane = 0; lane < kDrumLanes; ++lane) {
        assert(grid.handle(keyEv(char('1' + lane))));
        assert(grid.handle(keyEv('r', GROOVEPUTER_R, false, true)));
        for (int i = 0; i < 3000; ++i) {
          t += 5;
          peer.pump(reader, grid, t);
          gfx.text.clear(); grid.draw(gfx);
          if (i > 30 && gfx.text.find("SCANNING") == std::string::npos &&
              gfx.text.find("CHG") == std::string::npos &&
              gfx.text.find("R REFRESH") == std::string::npos) break;
        }
      }
      assert(grid.handle(keyEv('1')));
    }

    // An unreadable cond-lock reply (2 payload bytes) stops the import with
    // LOCK READ FAILED before any write. The lane is not marked dirty or custom.
    {
      peer.condLockUnsupported = true;
      const unsigned writesBeforeUnreadable = peer.addFrames + peer.delFrames;
      assert(grid.handle(keyEv('r', GROOVEPUTER_R, true, false)));
      for (int g = 0; g < 12; ++g) {
        gfx.text.clear(); grid.draw(gfx);
        if (gfx.text.find("SEQTRAK IMPORT [LO-FI]") != std::string::npos) break;
        assert(grid.handle(keyEv('g')));
      }
      assert(grid.handle(keyEv('\n')));  // Preview
      assert(grid.handle(keyEv('\n')));  // Apply
      for (int i = 0; i < 25000; ++i) {
        peer.pump(reader, grid, t);
        gfx.text.clear(); grid.draw(gfx);
        if (gfx.text.find("IMPORT STOPPED") != std::string::npos ||
            gfx.text.find("IMPORT COMPLETE") != std::string::npos ||
            gfx.text.find("NOTHING WRITTEN") != std::string::npos) break;
      }
      assert(gfx.text.find("IMPORT STOPPED") != std::string::npos);
      assert(gfx.text.find("LOCK READ FAILED") != std::string::npos);
      assert(gfx.text.find("IMPORT COMPLETE") == std::string::npos);
      assert(!reader.editUnknown());
      assert(peer.addFrames + peer.delFrames == writesBeforeUnreadable);
      for (int i = 0; i < 100; ++i) peer.pump(reader, grid, t);
      assert(peer.addFrames + peer.delFrames == writesBeforeUnreadable);
      peer.condLockUnsupported = false;
      assert(grid.handle(keyEv(27)));  // Close summary.
      assert(grid.handle(keyEv('1')));
    }

    // Manual Enter-add with an unreadable cond-lock reply: LOCK READ FAILED toast, no
    // REFRESH LANE / STEP LOCKED, zero writes, row stays clean. Once the reply is readable
    // the same Enter adds the hit. Then the hit is removed again to restore the lane.
    {
      assert(!peer.lanes[0].hit[0][9] && !peer.lanes[0].paramLock[0][9]);
      assert(grid.handle(keyEv(0, GROOVEPUTER_LEFT, false, true)));  // bar 1 step 0
      for (int s = 0; s < 9; ++s) assert(grid.handle(keyEv(0, GROOVEPUTER_RIGHT)));
      peer.condLockUnsupported = true;
      const unsigned writesBeforeManual = peer.addFrames + peer.delFrames;
      const unsigned addsBeforeManual = peer.addFrames;
      assert(grid.handle(keyEv('\n')));
      for (int i = 0; i < 1000 && !grid.canSwitchView(); ++i) peer.pump(reader, grid, t);
      gfx.text.clear();
      UI::drawToast(gfx);  // toast is shown for 1.2 s of real time; read it right away
      assert(gfx.text.find("LOCK READ FAILED") != std::string::npos);
      assert(gfx.text.find("REFRESH LANE") == std::string::npos);
      assert(gfx.text.find("STEP LOCKED") == std::string::npos);
      assert(peer.addFrames + peer.delFrames == writesBeforeManual);
      assert(!peer.lanes[0].hit[0][9]);
      peer.condLockUnsupported = false;
      assert(grid.handle(keyEv('\n')));
      for (int i = 0; i < 1000 && !grid.canSwitchView(); ++i) peer.pump(reader, grid, t);
      assert(peer.addFrames == addsBeforeManual + 1 && peer.lanes[0].hit[0][9]);
      const unsigned delsBeforeRestore = peer.delFrames;
      assert(grid.handle(keyEv(8)));  // restore: Delete the step again
      for (int i = 0; i < 1000 && !grid.canSwitchView(); ++i) peer.pump(reader, grid, t);
      assert(peer.delFrames == delsBeforeRestore + 1 && !peer.lanes[0].hit[0][9]);
      assert(grid.handle(keyEv(0, GROOVEPUTER_LEFT, false, true)));
    }

    // Import whose cond-lock probe is never answered: stops with LOCK READ FAILED and no write.
    {
      peer.silentProbeGroup = 0x60;
      const unsigned writesBeforeSilent = peer.addFrames + peer.delFrames;
      assert(grid.handle(keyEv('r', GROOVEPUTER_R, true, false)));
      for (int g = 0; g < 12; ++g) {
        gfx.text.clear(); grid.draw(gfx);
        if (gfx.text.find("SEQTRAK IMPORT [LO-FI]") != std::string::npos) break;
        assert(grid.handle(keyEv('g')));
      }
      assert(grid.handle(keyEv('\n')));  // Preview
      assert(grid.handle(keyEv('\n')));  // Apply
      for (int i = 0; i < 25000; ++i) {
        peer.pump(reader, grid, t);
        gfx.text.clear(); grid.draw(gfx);
        if (gfx.text.find("IMPORT STOPPED") != std::string::npos ||
            gfx.text.find("IMPORT COMPLETE") != std::string::npos ||
            gfx.text.find("NOTHING WRITTEN") != std::string::npos) break;
      }
      assert(gfx.text.find("IMPORT STOPPED") != std::string::npos);
      assert(gfx.text.find("LOCK READ FAILED") != std::string::npos);
      assert(gfx.text.find("IMPORT COMPLETE") == std::string::npos);
      assert(peer.addFrames + peer.delFrames == writesBeforeSilent);
      peer.silentProbeGroup = 0;
      assert(grid.handle(keyEv(27)));  // Close summary.
      assert(grid.handle(keyEv('1')));
    }

    // Next import with fault after op 0: verify halts immediately with one unconfirmed write.
    assert(grid.handle(keyEv('r', GROOVEPUTER_R, true, false)));
    assert(grid.handle(keyEv('g')));  // switch group/rhythm so ops exist against current cached grid
    assert(grid.handle(keyEv(0, GROOVEPUTER_DOWN)));
    assert(grid.handle(keyEv('\n')));
    assert(grid.handle(keyEv('\n')));
    // Inject verify failure on the first write TX during import.
    peer.failNextWriteVerify = true;
    for (int i = 0; i < 5000; ++i) {
      peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      if (gfx.text.find("IMPORT STOPPED") != std::string::npos) break;
    }
    assert(gfx.text.find("IMPORT STOPPED") != std::string::npos);
    assert(gfx.text.find("UNVERIFIED 1") != std::string::npos);
    assert(reader.editUnknown() && reader.unknownIsDrum());
    assert(grid.handle(keyEv(27)));  // Close import summary -> grid stays locked until R refresh
    // Ctrl+R on another lane must NOT hang in SCANNING while UNKNOWN locks affected lane.
    assert(grid.handle(keyEv('7')));
    assert(grid.handle(keyEv('r', GROOVEPUTER_R, false, true)));
    peer.pump(reader, grid, t);
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("SCANNING") == std::string::npos);
    assert(gfx.text.find("CHECK DEV") != std::string::npos);
    // R recovers affected lane directly without hang.
    assert(grid.handle(keyEv('r')));
    for (int i = 0; i < 3000; ++i) {
      peer.pump(reader, grid, t);
      if (!reader.editUnknown()) break;
    }
    assert(!reader.editUnknown());
    grid.close();
    // Re-enter after Unknown from Drums must land back on Drums and clear on refresh.
    peer.failNextWriteVerify = false;
    grid.enter(false);
    for (int i = 0; i < 3000; ++i) {
      peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      if (gfx.text.find("SCANNING") == std::string::npos) break;
    }
    assert(!reader.editUnknown());

    // Hearing before writing: Enter ends the hearing first, and writes start
    // only once the transport has really stopped; the import then completes.
    {
      MiniAcid heard{44100, nullptr};
      heard.init();
      heard.setSongMode(false);
      AuditionHost host{&heard, AudioGuard{}, false};
      assert(grid.handle(keyEv('r', GROOVEPUTER_R, true, false), &host));
      assert(grid.handle(keyEv(0, GROOVEPUTER_DOWN), &host));  // a rhythm the lanes do not hold yet
      assert(grid.handle(keyEv(' '), &host));
      assert(heard.isPlaying() && grid.auditioning());
      const unsigned frames = peer.addFrames + peer.delFrames;
      unsigned reads = 0;
      for (unsigned n : peer.readsPerLane) reads += n;
      for (int i = 0; i < 40; ++i) peer.pump(reader, grid, t, heard.isPlaying());
      assert(peer.addFrames + peer.delFrames == frames);
      assert(grid.handle(keyEv('\n'), &host));  // ends hearing, shows the plan
      assert(!heard.isPlaying() && !grid.auditioning());
      gfx.text.clear(); grid.draw(gfx);
      assert(gfx.text.find("MAP 8->7") != std::string::npos);
      // No tick has seen the transport stop yet: the write is refused.
      assert(grid.handle(keyEv('\n'), &host));  // STOP FIRST
      gfx.text.clear(); grid.draw(gfx);
      assert(gfx.text.find("MAP 8->7") != std::string::npos);
      assert(peer.addFrames + peer.delFrames == frames);
      for (int i = 0; i < 20; ++i) peer.pump(reader, grid, t, false);
      unsigned readsNow = 0;
      for (unsigned n : peer.readsPerLane) readsNow += n;
      assert(readsNow == reads);  // hearing did not make the grid scan again
      assert(grid.handle(keyEv('\n'), &host));  // writes begin
      for (int i = 0; i < 25000; ++i) {
        peer.pump(reader, grid, t);
        gfx.text.clear(); grid.draw(gfx);
        if (gfx.text.find("IMPORT COMPLETE") != std::string::npos) break;
      }
      assert(gfx.text.find("IMPORT COMPLETE") != std::string::npos);
      assert(peer.addFrames + peer.delFrames > frames);
      assert(grid.handle(keyEv(27), &host));
    }

    // Cancel after a complete write frame, before readback. The result must
    // remain UNKNOWN and there must be no automatic follow-up writes.
    assert(grid.handle(keyEv('r', GROOVEPUTER_R, true, false)));
    assert(grid.handle(keyEv('g')));
    assert(grid.handle(keyEv(0, GROOVEPUTER_DOWN)));
    assert(grid.handle(keyEv('\n')));
    assert(grid.handle(keyEv('\n')));
    const unsigned beforeCancel = peer.addFrames + peer.delFrames;
    for (int i = 0; i < 5000 && peer.addFrames + peer.delFrames == beforeCancel; ++i)
      peer.pump(reader, grid, t);
    assert(peer.addFrames + peer.delFrames == beforeCancel + 1);
    assert(grid.handle(keyEv(27)));
    gfx.text.clear(); grid.draw(gfx);
    assert(gfx.text.find("STOPPING / CHECKING") != std::string::npos);
    for (int i = 0; i < 100; ++i) {
      peer.pump(reader, grid, t);
      gfx.text.clear(); grid.draw(gfx);
      if (gfx.text.find("IMPORT STOPPED") != std::string::npos) break;
    }
    assert(gfx.text.find("IMPORT STOPPED") != std::string::npos);
    assert(gfx.text.find("UNVERIFIED 1") != std::string::npos);
    assert(reader.editUnknown());
    for (int i = 0; i < 100; ++i) peer.pump(reader, grid, t);
    assert(peer.addFrames + peer.delFrames == beforeCancel + 1);
    grid.close();
  }

  std::puts("SEQTRAK seven-lane grid PASS");
}
