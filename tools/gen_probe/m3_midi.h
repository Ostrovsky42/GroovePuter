#pragma once

// Host only. The queue is attached to the mix child after START and detached
// before STOP. The raw log contains queue events, not inferred grid notes or
// the extra gate releases used to make a finite, playable General MIDI file.
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <vector>

#include "src/dsp/miniacid_engine.h"
#include "src/input/musical_event_queue.h"
#include "src/midi/midi_song_export.h"
#include "src/midi/pattern_drum_gate_scheduler.h"

namespace M3Midi {
using namespace GroovePuterMidi;

inline void check(bool ok) {
  if (!ok) throw std::runtime_error("MIDI queue or SMF capture failed");
}

struct Bytes final : ISmfExportByteSink {
  std::vector<uint8_t> data;
  bool write(const uint8_t* p, size_t n) override {
    data.insert(data.end(), p, p + n);
    return true;
  }
};

class Capture {
  static constexpr uint32_t endTick = 16 * kSongExportPpqn;
  static constexpr int blockSize = 128;
  MusicalEventQueue queue;
  uint32_t block = 0, sequence = 0;
  const double bpm;
  std::ofstream log;
  const MidiOutputRouteProjection routes = projectMidiOutputRoutes(
      makeDefaultMidiOutputSettings(MidiDeviceProfile::GeneralMidi));
  PatternDrumGateScheduler gates;
  Bytes data[4];
  SmfExportTrackWriter tracks[4];
  bool sounding[3][128]{};

  uint32_t tick(uint32_t frame) const {
    return std::lround(frame * bpm * kSongExportPpqn / (60.0 * kSampleRate));
  }

  void emit(uint32_t time, int lane, bool on, uint8_t note, uint8_t velocity) {
    const int channel = lane == 0 ? routes.patternSynthA.channel :
                        lane == 1 ? routes.patternSynthB.channel : routes.patternDrums.at(note).channel;
    if (lane == 2) note = routes.patternDrums.at(note).note;
    check(note < 128 && tracks[lane + 1].writeChannelEvent(
        time, (on ? 0x90 : 0x80) | channel, note, velocity));
    sounding[lane][note] = on;
  }

  void releaseDrums(uint32_t through) {
    ScheduledMusicalEvent gate{};
    while (gates.peekEarliest(gate)) {
      const uint32_t frame = gate.blockSequence * blockSize + gate.frameOffset;
      if (frame > through) break;
      // Repeated hits extend the same physical drum's gate.
      emit(std::min(tick(frame), endTick), 2, false, gate.event.channel, 0);
      gates.consume(gate.event.channel);
    }
  }

  void save(const std::string& name, bool solo) {
    Bytes file;
    check(writeSmfHeader(file, solo ? 2 : 4, kSongExportPpqn));
    for (int i = 0; i < 4; ++i) {
      if (solo && i != 0 && i != 2) continue;
      check(writeSmfTrackHeader(file, data[i].data.size()));
      check(file.write(data[i].data.data(), data[i].data.size()));
    }
    std::ofstream out(name, std::ios::binary);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.write(reinterpret_cast<const char*>(file.data.data()), file.data.size());
    out.close();
  }

 public:
  Capture(MiniAcid& engine, const std::string& prefix)
      : bpm(engine.bpm()), log(prefix + "-midi.tsv") {
    log.exceptions(std::ios::failbit | std::ios::badbit);
    log << "sequence\tblock\toffset\tframe\ttick\tgeneration\ttype\ttarget\tlogical_channel\tnote\tvelocity\tflags\n";
    const char* names[] = {"Tempo", "Synth A", "Synth B", "Drums"};
    for (int i = 0; i < 4; ++i) check(tracks[i].begin(data[i], names[i]));
    check(tracks[0].writeTempo(0, std::lround(60000000.0 / bpm)));
    check(tracks[0].writeTimeSignature(0, 4, 2, 24, 8));
    queue.setPhaseReader([](void* p) { return static_cast<MiniAcid*>(p)->transportPhaseSteps(); }, &engine);
    engine.setPatternEventQueue(&queue);
  }

  void begin(MiniAcid& engine, uint16_t count) {
    queue.beginMidiRenderBlock(++block, count, engine.transportPhaseSteps(), engine.bpm(),
                               engine.sampleRate(), engine.isPlaying(), false);
  }

  void drain(uint32_t position, uint16_t count) {
    queue.endMidiRenderBlock();
    check(!queue.droppedCount() && !queue.suppressedNonRealtimeCount() &&
          !queue.takePendingAllNotesOffMask());
    ScheduledMusicalEvent item{};
    while (queue.tryPop(item)) {
      const auto& e = item.event;
      const bool on = e.type == MusicalEventType::NoteOn;
      check(item.blockSequence == block && item.frameOffset < count &&
            item.publicationSequence == ++sequence && item.generation == queue.generationFor(e.target) &&
            e.source == MusicalEventSource::PatternPlayer && (on || e.type == MusicalEventType::NoteOff));
      const int lane = e.target == MusicalEventTarget::SynthA ? 0 :
                       e.target == MusicalEventTarget::SynthB ? 1 : 2;
      check(lane < 2 || (e.target == MusicalEventTarget::Drums && on));
      const uint32_t frame = position + item.frameOffset;
      const uint32_t time = tick(frame);
      log << sequence << '\t' << block << '\t' << item.frameOffset << '\t' << frame << '\t'
          << time << '\t' << item.generation << '\t' << (on ? "on" : "off") << '\t'
          << (lane == 0 ? "A" : lane == 1 ? "B" : "drums") << '\t' << int(e.channel)
          << '\t' << int(e.note) << '\t' << int(e.velocity) << '\t' << int(e.flags) << '\n';
      // The rounded final sample can already carry the next loop's downbeat.
      if (time >= endTick) continue;
      if (lane == 2) {
        releaseDrums(frame);
        // Rebase the final partial blocks onto the scheduler's fixed frame grid.
        item.blockSequence = frame / blockSize;
        item.frameOffset = frame % blockSize;
        check(gates.scheduleOrExtend(item, routes.drumGateMs, kSampleRate, blockSize));
      }
      emit(time, lane, on, lane == 2 ? e.channel : e.note, e.velocity);
    }
  }

  void finish(MiniAcid& engine, const std::string& prefix) {
    engine.setPatternEventQueue(nullptr);
    check(sequence && !queue.approximateSize());
    log.close();
    releaseDrums(UINT32_MAX);
    // Clip held notes at the same four-bar STOP as the WAV.
    for (int v = 0; v < 2; ++v)
      for (int note = 0; note < 128; ++note)
        if (sounding[v][note]) emit(endTick, v, false, note, 0);
    for (auto& t : tracks) check(t.finish(endTick));
    save(prefix + "-mix.mid", false);
    save(prefix + "-solo.mid", true);
  }
};
}  // namespace M3Midi
