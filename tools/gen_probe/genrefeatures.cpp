// Genre feature probe (analysis, not a test): what does the product path
// "MATERIAL G -> 4-bar TAKE, then D" produce for every genre and several takes?
//
// Usage: genrefeatures [takes=6] [print]      (engine log goes to stdout: grep -v it or use the T/G/X prefixes)
//   takes  number of TAKEs per genre (each is G on MATERIAL; Ctrl+Z between them)
//   print  also dump bar 1..4 of every lane for takes 0 and 1
//
// Output (TSV on stdout, '#' lines are comments):
//   T rows   one per genre/take: comparable numeric features of the 4-bar TAKE
//            columns after the lanes: A.att412 (bass attacks on steps 4 and 12,
//            mean per bar), adjSame (1 = bar 1 equals the previous take's bar 1,
//            - for take 0), idiom (the idiom template the engine wrote, or none),
//            grow (rows D added, then the D outcome: "DEVELOP + BREAK 8B", "NO ROOM", ...)
//   G rows   one per genre: means over the takes; grow column = takes D grew,
//            distinct takes, DEVELOP + BREAK 8B count, CAN'T GROW (refused by
//            the genre) count, adjacent equal pairs
//   X rows   genre-by-genre distance of bar-1 onset masks (drums / bass / lead);
//            the diagonal is the spread inside a genre
//
// The numbers find mistakes (wrong tempo, no kick on the beat, a bass that does
// not move, takes that are all the same, D refused). They do not prove that a
// genre sounds good: only listening does.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "src/dsp/miniacid_engine.h"
#include "src/dsp/wav_header.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/generation/composition/generation_profile.h"
#include "src/generation/idiom/genre_idiom.h"
#include "src/input/performance_keyboard.h"
#include "src/platform/cardputer_material_publication_session.h"
#include "src/state/generation_request_state.h"
#include "src/state/generation_shape_state.h"
#include "src/state/generated_phrase_product_state.h"
#include "src/state/phrase_generation_request_state.h"
#include "src/generation/migration/quantized_generation_commit_impl.h"
#include <memory>
#include "src/ui/miniacid_display.h"
#include "src/ui/ui_common.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

class NullGfx : public IGfx {
 public:
  std::vector<std::string> texts;
  std::vector<std::string> toasts;
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  // The global toast is the only text drawn at y = height - 25 (ui_common drawToast).
  // Page status lines such as "NO SLOTS" or "NO ROOM" are drawn elsewhere and are not outcomes.
  void drawText(int, int y, const char* s) override {
    if (!s || !*s) return;
    texts.push_back(s);
    if (y == height() - 25) toasts.push_back(s);
  }
  void drawImage(int, int, const uint16_t*, int, int) override {}
  void drawRect(int, int, int, int, IGfxColor) override {}
  void drawCircle(int, int, int, IGfxColor) override {}
  void drawKnobFace(int, int, int, IGfxColor, IGfxColor) override {}
  void fillRect(int, int, int, int, IGfxColor) override {}
  void fillCircle(int, int, int, IGfxColor) override {}
  void drawLine(int32_t, int32_t, int32_t, int32_t, IGfxColor) override {}
  void setRotation(int) override {}
  void setTextColor(IGfxColor) override {}
  void setTextColor(uint16_t) override {}
  void setFont(GfxFont) override {}
  void startWrite() override {}
  void endWrite() override {}
  void flush() override {}
  int textWidth(const char* s) const override { return s ? std::strlen(s) * 6 : 0; }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
};

static const char* kGenre[] = {"Acid", "Synthwave", "Darksynth", "Electro", "Rave",
                               "Dub/Reggae", "TripHop", "Breaks", "Chip", "House",
                               "Techno", "HipHop", "FunkSoul", "UKGarage", "DnB", "LoFi"};

static std::string nm(int n) {
  static const char* k[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  if (n < 0) return ".";
  return std::string(k[n % 12]) + std::to_string(n / 12 - 1);
}

static UIEvent key(char c, bool ctrl = false) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = c;
  e.ctrl = ctrl;
  return e;
}

struct Bar {
  uint16_t kick = 0, snare = 0, hat = 0, perc = 0;  // bit = step
  int8_t note[2][16];
  bool slide[2][16];
  bool accent[2][16];
};

struct Take {
  std::vector<Bar> bars;
  float bpm = 0;
  int grow = -1;  // rows added by D, 0 = refused
  std::string growText;  // the D outcome (outcomeOf), "none" when the UI said nothing
  std::string idiom = "none";
};

// The D outcome as the UI words it. Only a text that STARTS with one of these
// phrases counts: "BREAKS 132 BPM" is the genre label and must not match BREAK.
// A bar count right after the phrase is kept: "DEVELOP + BREAK 8B IN SONG"
// gives "DEVELOP + BREAK 8B".
static std::string outcomeOf(const std::string& text) {
  // "HOUSE CAN'T GROW: ALT+V GENRE": the genre does not grow at all (the name
  // before the phrase varies, so this one is found anywhere in the text).
  if (text.find("CAN'T GROW") != std::string::npos) return "CAN'T GROW";
  static const char* kPhrases[] = {"GROW FAILED", "DEVELOP + BREAK", "DEVELOP ONLY",
                                   "BREAK ONLY", "GROW", "NO ROOM", "NO SLOTS", "SET 4B",
                                   "PRESS G", "THEN G", "TAKE: G"};
  for (const char* p : kPhrases) {
    const size_t n = std::strlen(p);
    if (text.compare(0, n, p) != 0) continue;
    std::string out = p;
    if (n < text.size() && text[n] == ' ') {
      size_t d = n + 1, e = d;
      while (e < text.size() && std::isdigit(static_cast<unsigned char>(text[e]))) ++e;
      if (e > d && e < text.size() && text[e] == 'B' &&
          (e + 1 == text.size() || text[e + 1] == ' '))
        out += " " + text.substr(d, e - d + 1);
    }
    return out;
  }
  return "";
}

static int pop(uint16_t v) { return __builtin_popcount(v); }

// An attack starts a note; a step with slide set and the same pitch as the
// step before it holds that note (the engine ties it).
static bool isAttack(const Bar& b, int lane, int i) {
  if (b.note[lane][i] < 0) return false;
  if (i > 0 && b.slide[lane][i] && b.note[lane][i - 1] == b.note[lane][i]) return false;
  return true;
}

static uint16_t attackMask(const Bar& b, int lane) {
  uint16_t m = 0;
  for (int i = 0; i < 16; ++i) if (isAttack(b, lane, i)) m |= static_cast<uint16_t>(1u << i);
  return m;
}

static bool readBar(MiniAcid& engine, Scene& scene, int row, Bar& out) {
  const int songSlot = std::clamp(scene.activeSongSlot, 0, 1);
  const SongPosition& pos = scene.songs[songSlot].positions[row];
  for (int lane = 0; lane < 2; ++lane) {
    const int cell = pos.patterns[lane];
    for (int i = 0; i < 16; ++i) {
      out.note[lane][i] = -1; out.slide[lane][i] = false; out.accent[lane][i] = false;
    }
    if (cell < 0) continue;
    const int bank = songPatternBank(cell), idx = songPatternIndexInBank(cell);
    const SynthPattern& p = lane == 0 ? scene.synthABanks[bank].patterns[idx]
                                      : scene.synthBBanks[bank].patterns[idx];
    for (int i = 0; i < 16; ++i) {
      out.note[lane][i] = p.steps[i].note;
      out.slide[lane][i] = p.steps[i].slide;
      out.accent[lane][i] = p.steps[i].accent;
    }
  }
  const int cell = pos.patterns[static_cast<int>(SongTrack::Drums)];
  if (cell >= 0) {
    const DrumPatternSet& d =
        scene.drumBanks[songPatternBank(cell)].patterns[songPatternIndexInBank(cell)];
    for (int i = 0; i < 16; ++i) {
      const uint16_t bit = static_cast<uint16_t>(1u << i);
      if (d.voices[0].steps[i].hit) out.kick |= bit;
      if (d.voices[1].steps[i].hit || d.voices[7].steps[i].hit) out.snare |= bit;
      if (d.voices[2].steps[i].hit || d.voices[3].steps[i].hit) out.hat |= bit;
      if (d.voices[4].steps[i].hit || d.voices[5].steps[i].hit || d.voices[6].steps[i].hit)
        out.perc |= bit;
    }
  }
  (void)engine;
  return true;
}

struct Feat {
  double bpm = 0;
  // drums
  double kickPerBar = 0, kick4 = 0, snarePerBar = 0, backbeat = 0, snareOn3 = 0;
  double hatPerBar = 0, hatOff = 0, drumOdd = 0, drumBarsDiffer = 0;
  // synth lanes
  double notes[2] = {0, 0}, lo[2] = {0, 0}, hi[2] = {0, 0}, distinct[2] = {0, 0};
  double onKick[2] = {0, 0}, off8[2] = {0, 0}, odd16[2] = {0, 0}, len[2] = {0, 0};
  double root[2] = {0, 0}, slides[2] = {0, 0}, barsDiffer[2] = {0, 0};
  double barRoots = 0;  // distinct lowest-bass-note pitch classes over the bars
  double att412 = 0;    // lane A (bass) attacks on steps 4 and 12, mean per bar (0..2)
};

static Feat measure(const Take& t, int rootPc) {
  Feat f;
  f.bpm = t.bpm;
  const double n = t.bars.empty() ? 1 : t.bars.size();
  int kickHits = 0, snareHits = 0, hatHits = 0, hatOffHits = 0, odd = 0;
  std::set<int> barRoot;
  for (size_t b = 0; b < t.bars.size(); ++b) {
    const Bar& bar = t.bars[b];
    kickHits += pop(bar.kick); snareHits += pop(bar.snare); hatHits += pop(bar.hat);
    hatOffHits += pop(bar.hat & 0x4444);
    odd += pop((bar.kick | bar.snare) & 0xAAAA);
    if ((bar.kick & 0x1111) == 0x1111) f.kick4 += 1;
    if ((bar.snare & 0x1010) == 0x1010) f.backbeat += 1;
    if ((bar.snare & 0x0100) && !(bar.snare & 0x1010)) f.snareOn3 += 1;
    if (b > 0 && (bar.kick != t.bars[0].kick || bar.snare != t.bars[0].snare ||
                  bar.hat != t.bars[0].hat || bar.perc != t.bars[0].perc))
      f.drumBarsDiffer += 1;
    int lowest = 999;
    for (int i = 0; i < 16; ++i)
      if (bar.note[0][i] >= 0) lowest = std::min<int>(lowest, bar.note[0][i]);
    if (lowest < 999) barRoot.insert(lowest % 12);
  }
  f.barRoots = static_cast<double>(barRoot.size());
  f.kickPerBar = kickHits / n; f.snarePerBar = snareHits / n; f.hatPerBar = hatHits / n;
  f.kick4 /= n; f.backbeat /= n; f.snareOn3 /= n;
  f.hatOff = hatHits ? double(hatOffHits) / hatHits : 0;
  f.drumOdd = (kickHits + snareHits) ? double(odd) / (kickHits + snareHits) : 0;

  for (int lane = 0; lane < 2; ++lane) {
    int attacks = 0, held = 0, lo = 999, hi = -1, onKick = 0, off8 = 0, odd16 = 0, root = 0,
        slides = 0;
    std::set<int> pitches;
    for (size_t b = 0; b < t.bars.size(); ++b) {
      const Bar& bar = t.bars[b];
      bool differs = false;
      for (int i = 0; i < 16; ++i) {
        if (b > 0 && (bar.note[lane][i] != t.bars[0].note[lane][i] ||
                      bar.slide[lane][i] != t.bars[0].slide[lane][i])) differs = true;
        const int note = bar.note[lane][i];
        if (note < 0) continue;
        if (!isAttack(bar, lane, i)) { ++held; continue; }
        ++attacks;
        if (bar.slide[lane][i]) ++slides;
        pitches.insert(note);
        lo = std::min(lo, note); hi = std::max(hi, note);
        if (bar.kick & (1u << i)) ++onKick;
        if ((i & 3) == 2) ++off8;
        if (i & 1) ++odd16;
        if (note % 12 == rootPc) ++root;
      }
      if (differs) f.barsDiffer[lane] += 1;
    }
    const double a = attacks ? attacks : 1;
    f.notes[lane] = attacks / n;
    f.lo[lane] = attacks ? lo : 0; f.hi[lane] = attacks ? hi : 0;
    f.distinct[lane] = static_cast<double>(pitches.size());
    f.onKick[lane] = onKick / a; f.off8[lane] = off8 / a; f.odd16[lane] = odd16 / a;
    f.len[lane] = (attacks + held) / a;
    f.root[lane] = root / a; f.slides[lane] = slides / n;
  }
  for (const Bar& bar : t.bars)
    for (int i : {4, 12})
      if (isAttack(bar, 0, i)) f.att412 += 1;
  f.att412 /= n;
  return f;
}

static void printHeader(const char* tag) {
  std::printf("%s\tgenre\ttake\tbpm\tkick/bar\tkick4fl\tsnr/bar\tbackbeat\tsnrOn3\that/bar\thatOff8\tdrOdd16\tdrBarsDiff"
              "\tA.n/bar\tA.lo\tA.hi\tA.dist\tA.onKick\tA.off8\tA.odd16\tA.len\tA.root\tA.slide/bar\tA.barsDiff\tA.barRoots"
              "\tB.n/bar\tB.lo\tB.hi\tB.dist\tB.onKick\tB.off8\tB.odd16\tB.len\tB.root\tB.barsDiff\tA.att412\tadjSame\tidiom\tgrow\n", tag);
}

static void printFeat(const char* tag, const char* genre, const char* take, const Feat& f,
                      const char* adj, const char* idiom, const char* grow) {
  std::printf("%s\t%s\t%s\t%.0f\t%.1f\t%.2f\t%.1f\t%.2f\t%.2f\t%.1f\t%.2f\t%.2f\t%.1f"
              "\t%.1f\t%s\t%s\t%.1f\t%.2f\t%.2f\t%.2f\t%.1f\t%.2f\t%.1f\t%.1f\t%.1f"
              "\t%.1f\t%s\t%s\t%.1f\t%.2f\t%.2f\t%.2f\t%.1f\t%.2f\t%.1f\t%.2f\t%s\t%s\t%s\n",
              tag, genre, take, f.bpm, f.kickPerBar, f.kick4, f.snarePerBar, f.backbeat,
              f.snareOn3, f.hatPerBar, f.hatOff, f.drumOdd, f.drumBarsDiffer,
              f.notes[0], nm(static_cast<int>(std::lround(f.lo[0]))).c_str(),
              nm(static_cast<int>(std::lround(f.hi[0]))).c_str(), f.distinct[0], f.onKick[0],
              f.off8[0], f.odd16[0], f.len[0], f.root[0], f.slides[0], f.barsDiffer[0], f.barRoots,
              f.notes[1], nm(static_cast<int>(std::lround(f.lo[1]))).c_str(),
              nm(static_cast<int>(std::lround(f.hi[1]))).c_str(), f.distinct[1], f.onKick[1],
              f.off8[1], f.odd16[1], f.len[1], f.root[1], f.barsDiffer[1], f.att412, adj, idiom,
              grow);
}

// ---------------------------------------------------------------------------
// --emit-takes-jsonl (genre lab, PR-B). Host-only. It serializes what the product
// path already writes: MATERIAL G (PhrasePage::generatePhraseToSong) writes one
// phrase of N bars into the Song, and the bars are read back from the scene.
// Generation is not changed. Contract: scripts/genre-lab/docs/CONTRACT.md.
//
// Tuple: (mode, recipe, P-level, pattern address). Take k is the k-th press of G
// from a reset attempt table, so the measured press has attempt ordinal k. The
// tool checks this against the table after every take (#ATT lines).
// ---------------------------------------------------------------------------
#ifndef GP_BUILD_SHA
#define GP_BUILD_SHA "unknown"
#endif

namespace takes_jsonl {

// kLogicalPhraseAttemptChannel (src/dsp/generated_phrase_p1r_materializer.h:36).
// The MATERIAL path keys its attempts with this address, not a physical one, so
// it is the only address this tool accepts.
constexpr int kMaterialAddress = 0xFFFF;

const char* const kFamilyName[16] = {
    "acid", "synthwave", "darksynth", "electro", "rave", "dubreggae", "triphop", "breaks",
    "chip", "house", "techno", "hiphop", "funksoul", "ukgarage", "dnb", "lofi"};

struct Options {
  std::string out;
  std::string tracePath;
  std::string listenPath;
  bool soloLead = false;
  std::ostream* trace = nullptr;
  int mode = -1;
  std::vector<int> recipes;
  int takes = 8;
  int phraseBars = 4;
  // Default = the device default (kDefaultGenerationLevel, generation_request_state.h:19-21).
  GroovePuterRhythm::RealizationLevel level = GroovePuterRhythm::RealizationLevel::P3Transformation;
  int patternAddress = kMaterialAddress;
  // undo (default): each take is a fresh project; k throwaway presses are undone.
  // sequential: one project, one reset, `takes` presses of G in a row (device order).
  bool sequential = false;
  // clear: sequential, and after each take its Song rows and the pattern slots they
  // reference are emptied (not Undo; the attempt table is not touched).
  bool clearBetween = false;
  // --g-path material (default: MATERIAL G, phrase page) | genre (GENRE G, one bar).
  std::string gPath = "material";
  // --g-address: physical slot address of GENRE G; -1 = the device's address on a fresh boot.
  int gAddress = -1;
  int manualRhythm = -1;
  int tonic = -1, scale = -1, bpm = -1;
  int workingSlot = -1;  // Select a physical slot before checking --g-address.
  // --print-grid: ASCII grid of every emitted bar (for comparison with the device screen).
  bool printGrid = false;
  // --graph: HARMONY=GRAPH (scene.genre.harmonicStrategy = 1) for A/B listening.
  // Without it HARMONY is pinned to LEGACY (strategy 0, AUTO off), not the new-project
  // default AUTO, so the default output stays byte-identical across builds.
  bool graph = false;
  // Optional nonzero decimal seed shared by all projects, including undo warmups.
  uint32_t projectSeed = 0;
  // warmup: modes whose BASE is pressed once in this process before the measured
  // recipes (checks state that survives a genre change).
  std::vector<int> warmup;
  std::map<int, std::string> variantOverride;
  // --with-lead: also write Synth B as events.lead (issue #516). Off by default, so the
  // default output stays byte-identical to builds without this flag.
  bool withLead = false;
  // --liveliness calm|normal|lively: the GEN LIVELY row for every take (-1 = leave the
  // default NORMAL; the default output stays byte-identical).
  int liveliness = -1;
};

std::string lowerCopy(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool parseInt(const std::string& s, int& v) {
  if (s.empty()) return false;
  char* end = nullptr;
  const long x = std::strtol(s.c_str(), &end, 0);  // base 0: accepts 65535 and 0xFFFF
  if (*end != '\0') return false;
  v = static_cast<int>(x);
  return true;
}

bool safeLabel(const std::string& s) {
  if (s.empty()) return false;
  for (char c : s) {
    const bool ok = std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-';
    if (!ok) return false;
  }
  return true;
}

bool parseArgs(int argc, char** argv, Options& o, std::string& err) {
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    std::string v;
    auto value = [&]() -> bool {
      if (i + 1 >= argc) {
        err = a + " needs a value";
        return false;
      }
      v = argv[++i];
      return true;
    };
    if (a == "--emit-takes-jsonl") {
      if (!value()) return false;
      o.out = v;
    } else if (a == "--listen-wav") {
      if (!value()) return false;
      o.listenPath = std::filesystem::absolute(v).string();
    } else if (a == "--solo-lead") {
      o.soloLead = true;
    } else if (a == "--mode") {
      if (!value()) return false;
      const std::string lv = lowerCopy(v);
      o.mode = -1;
      for (int m = 0; m < 16; ++m)
        if (lv == kFamilyName[m]) o.mode = m;
      if (o.mode < 0 && !(parseInt(v, o.mode) && o.mode >= 0 && o.mode < 16)) {
        err = "unknown --mode " + v;
        return false;
      }
    } else if (a == "--recipes") {
      if (!value()) return false;
      o.recipes.clear();
      std::size_t p = 0;
      while (p <= v.size()) {
        std::size_t c = v.find(',', p);
        if (c == std::string::npos) c = v.size();
        int r = -1;
        if (!parseInt(v.substr(p, c - p), r) || r < 0 || r > 255) {
          err = "bad recipe id in --recipes: " + v;
          return false;
        }
        o.recipes.push_back(r);
        p = c + 1;
      }
    } else if (a == "--takes") {
      if (!value() || !parseInt(v, o.takes) || o.takes < 1 || o.takes > 128) {
        err = "--takes must be 1..128";
        return false;
      }
    } else if (a == "--phrase-bars") {
      if (!value() || !parseInt(v, o.phraseBars) ||
          !(o.phraseBars == 1 || o.phraseBars == 2 || o.phraseBars == 4 || o.phraseBars == 8)) {
        err = "--phrase-bars must be 1, 2, 4 or 8";
        return false;
      }
    } else if (a == "--p-level") {
      if (!value()) return false;
      const std::string lv = lowerCopy(v);
      if (lv == "p1") o.level = GroovePuterRhythm::RealizationLevel::P1Canonical;
      else if (lv == "p2") o.level = GroovePuterRhythm::RealizationLevel::P2Variation;
      else if (lv == "p3") o.level = GroovePuterRhythm::RealizationLevel::P3Transformation;
      else {
        err = "--p-level must be P1, P2 or P3";
        return false;
      }
    } else if (a == "--pattern-address") {
      if (!value() || !parseInt(v, o.patternAddress)) {
        err = "bad --pattern-address";
        return false;
      }
      if (o.patternAddress != kMaterialAddress) {
        err = "MATERIAL path keys attempts with 0xFFFF only; GENRE/SYNTH addresses are not supported here";
        return false;
      }
    } else if (a == "--sequence") {
      if (!value()) return false;
      if (v == "sequential") o.sequential = true;
      else if (v == "clear") {
        o.sequential = true;
        o.clearBetween = true;
      } else if (v == "undo") o.sequential = false;
      else {
        err = "--sequence must be undo, sequential or clear";
        return false;
      }
    } else if (a == "--warmup") {
      if (!value()) return false;
      o.warmup.clear();
      std::size_t p = 0;
      while (p < v.size()) {
        std::size_t c = v.find(',', p);
        if (c == std::string::npos) c = v.size();
        const std::string item = lowerCopy(v.substr(p, c - p));
        int m = -1;
        for (int i = 0; i < 16; ++i)
          if (item == kFamilyName[i]) m = i;
        if (m < 0 && !(parseInt(item, m) && m >= 0 && m < 16)) {
          err = "unknown --warmup mode: " + item;
          return false;
        }
        o.warmup.push_back(m);
        p = c + 1;
      }
    } else if (a == "--with-lead") {
      o.withLead = true;
    } else if (a == "--liveliness") {
      if (!value()) return false;
      if (v == "calm") o.liveliness = 0;
      else if (v == "normal") o.liveliness = 1;
      else if (v == "lively") o.liveliness = 2;
      else {
        err = "--liveliness must be calm, normal or lively";
        return false;
      }
    } else if (a == "--g-path") {
      if (!value()) return false;
      if (v != "material" && v != "genre") {
        err = "--g-path must be material or genre";
        return false;
      }
      o.gPath = v;
    } else if (a == "--rhythm-id") {
      if (!value() || v.empty() || v.find_first_not_of("0123456789") != std::string::npos ||
          std::strtoull(v.c_str(), nullptr, 10) > 65534 || std::atoi(v.c_str()) == 0) {
        err = "invalid rhythm id";
        return false;
      }
      o.manualRhythm = std::atoi(v.c_str());
    } else if (a == "--tonic-pc" || a == "--scale-id" || a == "--bpm") {
      const int lo = a == "--bpm" ? 40 : 0;
      const int hi = a == "--bpm" ? 300 : a == "--scale-id" ? 9 : 11;
      if (!value() || v.empty() || v.find_first_not_of("0123456789") != std::string::npos ||
          std::strtoull(v.c_str(), nullptr, 10) > static_cast<unsigned>(hi) ||
          std::atoi(v.c_str()) < lo) {
        err = "out of range: " + a;
        return false;
      }
      (a == "--bpm" ? o.bpm : a == "--scale-id" ? o.scale : o.tonic) = std::atoi(v.c_str());
    } else if (a == "--trace-jsonl") {
      if (!value() || v.empty()) return false;
      o.tracePath = v;
    } else if (a == "--working-slot") {
      if (!value() || v.empty() || v.find_first_not_of("0123456789") != std::string::npos ||
          std::strtoull(v.c_str(), nullptr, 10) >= Bank<SynthPattern>::kPatterns) {
        err = "--working-slot must be a slot in the first bank";
        return false;
      }
      o.workingSlot = std::atoi(v.c_str());
    } else if (a == "--g-address") {
      if (!value() || !parseInt(v, o.gAddress) || o.gAddress < 0) {
        err = "bad --g-address";
        return false;
      }
    } else if (a == "--print-grid") {
      o.printGrid = true;
    } else if (a == "--project-seed") {
      if (!value()) return false;
      const auto seed = std::strtoull(v.c_str(), nullptr, 10);
      if (v.find_first_not_of("0123456789") != std::string::npos ||
          seed == 0 || seed > UINT32_MAX) {
        err = "--project-seed must be a decimal integer from 1 to 4294967295";
        return false;
      }
      o.projectSeed = static_cast<uint32_t>(seed);
    } else if (a == "--graph") {
      o.graph = true;
    } else if (a == "--variant-name") {
      // "<recipe>=<label>[,<recipe>=<label>...]", e.g. "0=house.base,9=house.deep"
      if (!value()) return false;
      std::size_t p = 0;
      while (p < v.size()) {
        std::size_t c = v.find(',', p);
        if (c == std::string::npos) c = v.size();
        const std::string item = v.substr(p, c - p);
        const std::size_t eq = item.find('=');
        int r = -1;
        if (eq == std::string::npos || !parseInt(item.substr(0, eq), r) || r < 0 ||
            !safeLabel(item.substr(eq + 1))) {
          err = "bad --variant-name item: " + item;
          return false;
        }
        o.variantOverride[r] = item.substr(eq + 1);
        p = c + 1;
      }
    } else {
      err = "unknown argument " + a;
      return false;
    }
  }
  if (o.workingSlot >= 0 && o.gPath != "genre") err = "--working-slot requires --g-path genre";
  else if (o.out.empty()) err = "--emit-takes-jsonl <out> is required";
  else if (o.mode < 0) err = "--mode is required";
  else if (o.recipes.empty()) err = "--recipes is required";
  else if (o.soloLead && o.listenPath.empty()) err = "--solo-lead requires --listen-wav";
  else if (!o.listenPath.empty()) {
    if (o.takes != 1 || o.recipes.size() != 1 || o.sequential || !o.warmup.empty() ||
        (o.gPath == "material" && o.phraseBars != 4)) {
      err = "--listen-wav needs one recipe and one fresh take (GENRE or MATERIAL 4B)";
    } else {
      auto path = std::filesystem::weakly_canonical(o.listenPath);
      for (const auto& other : {o.out, o.tracePath})
        if (!other.empty() && path == std::filesystem::weakly_canonical(std::filesystem::absolute(other)))
          err = "WAV, trace and grid outputs must be different";
    }
  }
  return err.empty();
}

std::string variantFor(const Options& o, int recipe) {
  const auto it = o.variantOverride.find(recipe);
  if (it != o.variantOverride.end()) return it->second;
  std::string v = kFamilyName[o.mode];
  v += '.';
  v += recipe == 0 ? std::string("base") : "r" + std::to_string(recipe);
  return v;
}

// Read-only view of the attempt table: the nextOrdinal stored for the key, or -1
// when the key was never allocated. Same probing as allocateGenerationAttempt.
int attemptNextOrdinal(uint8_t mode, uint8_t recipe,
                       GroovePuterRhythm::RealizationLevel level, int addr) {
  namespace D = GroovePuterState::generation_request_detail;
  uint32_t packed = 0;
  if (!D::packAttemptKey(mode, recipe, level, addr, packed)) return -1;
  const uint32_t keyPlusOne = packed + 1u;
  auto* entries = D::attemptStorage();
  const std::size_t start = D::attemptStartIndex(packed);
  for (std::size_t probe = 0; probe < D::kGenerationAttemptCapacity; ++probe) {
    const auto& e = entries[(start + probe) & (D::kGenerationAttemptCapacity - 1u)];
    if (e.keyPlusOne == keyPlusOne) return static_cast<int>(e.nextOrdinal);
    if (e.keyPlusOne == 0) return -1;
  }
  return -1;
}

std::string num(double v) {
  char b[32];
  std::snprintf(b, sizeof(b), "%.6g", v);
  return b;
}

// Events of one bar in the contract's shape. Grid time only: pos is the step
// index, so swing and per-step timing are NOT in this number (see PR body).
// vel is the stored MIDI velocity / 127. Bass dur is in grid steps, counted as the
// audit does (a slide-tied step continues the note); it is not the sounding gate.
// Contract events from patterns (shared by MATERIAL rows and GENRE slots).
// Grid time only: pos is the step index. vel = MIDI velocity / 127. Bass dur is in grid
// steps (a slide-tied step continues the note, as in the audit), not the sounding gate.
// Attacks of one synth pattern: [pos, vel, pitch, dur] (bass) or, with `flags`,
// [pos, vel, pitch, dur, accent, slide] (lead). accent/slide are the 0/1 flags of the
// attack step as stored (slide = this note is slid INTO from the previous one, as in
// genre_idiom.h connectSlides and runtime_synth_events.cpp); ghost/fx/timing are not written.
std::string synthEventList(const SynthPattern& p, bool flags, int& n) {
  std::string list;
  n = 0;
  for (int s = 0; s < 16; ++s) {
    const SynthStep& st = p.steps[s];
    if (st.note < 0) continue;
    if (s > 0 && st.slide && p.steps[s - 1].note == st.note) continue;  // tied, not an attack
    int dur = 1;
    for (int j = s + 1; j < 16; ++j) {
      const SynthStep& nx = p.steps[j];
      if (nx.note < 0 || !nx.slide || nx.note != p.steps[j - 1].note) break;
      ++dur;
    }
    if (n++) list += ",";
    list += "[" + num(s) + "," + num(std::min(1.0, st.velocity / 127.0)) + "," +
            std::to_string(static_cast<int>(st.note)) + "," + std::to_string(dur);
    if (flags) list += std::string(",") + (st.accent ? "1" : "0") + "," + (st.slide ? "1" : "0");
    list += "]";
  }
  return list;
}

std::string eventsJsonFromPatterns(const DrumPatternSet* d, const SynthPattern* p,
                                   const SynthPattern* lead = nullptr) {
  std::string out = "{";
  bool firstRole = true;

  struct DrumRole {
    const char* name;
    int voices[2];
    int count;
  };
  // kick = BD; snare = SD + CP (voice 7); hat = CH; ohat = OH. No ride/crash lane.
  const DrumRole roles[] = {
      {"kick", {0, 0}, 1}, {"snare", {1, 7}, 2}, {"hat", {2, 0}, 1}, {"ohat", {3, 0}, 1}};

  if (d != nullptr) {
    for (const DrumRole& role : roles) {
      std::string list;
      int n = 0;
      for (int s = 0; s < 16; ++s) {
        bool hit = false;
        int vel = 0;
        for (int j = 0; j < role.count; ++j) {
          const DrumStep& st = d->voices[role.voices[j]].steps[s];
          if (!st.hit) continue;
          hit = true;
          vel = std::max(vel, static_cast<int>(st.velocity));
        }
        if (!hit) continue;
        if (n++) list += ",";
        list += "[" + num(s) + "," + num(std::min(1.0, vel / 127.0)) + "]";
      }
      if (n == 0) continue;
      if (!firstRole) out += ",";
      firstRole = false;
      out += std::string("\"") + role.name + "\":[" + list + "]";
    }
  }

  if (p != nullptr) {
    int n = 0;
    const std::string list = synthEventList(*p, false, n);
    if (n > 0) {
      if (!firstRole) out += ",";
      firstRole = false;
      out += "\"bass\":[" + list + "]";
    }
  }
  if (lead != nullptr) {  // only with --with-lead
    int n = 0;
    const std::string list = synthEventList(*lead, true, n);
    if (n > 0) {
      if (!firstRole) out += ",";
      out += "\"lead\":[" + list + "]";
    }
  }
  return out + "}";
}

void applyProbeSettings(MiniAcid& engine, const Options& o) {
  auto& params = engine.sceneManager().currentScene().generatorParams;
  if (o.manualRhythm >= 0) {
    auto& genre = engine.sceneManager().currentScene().genre;
    genre.rhythmSelectionMode = static_cast<uint8_t>(GroovePuterRhythm::RhythmSelectionMode::Manual);
    genre.rhythmArchetypeId = o.manualRhythm;
  }
  if (o.tonic >= 0) params.scaleRoot = o.tonic;
  if (o.scale >= 0) params.scale = static_cast<ScaleType>(o.scale);
  if (o.bpm > 0) engine.setBpm(o.bpm);
}

// Host-only sidecar. Timing is engine projection before transport scheduling.
// Empty lanes stay distinguishable from missing song references.
void traceBar(const Options& o, MiniAcid& engine, int recipe, int take, int bar,
              const DrumPatternSet* drums, const SynthPattern* a, const SynthPattern* b) {
  if (!o.trace) return;
  auto& out = *o.trace;
  out << "{\"recipe_id\":" << recipe << ",\"mode\":" << o.mode
      << ",\"take\":" << take << ",\"bar_idx\":" << bar
      << ",\"g_path\":\"" << o.gPath << "\",\"graph\":" << o.graph
      << ",\"rhythm_id\":" << +engine.sceneManager().currentScene().genre.rhythmArchetypeId
      << ",\"rhythm_mode\":" << +engine.sceneManager().currentScene().genre.rhythmSelectionMode
      << ",\"depth\":" << 1 + int(o.level)
      << ",\"seed\":" << engine.modeManager().generationSeed()
      << ",\"ticks_per_bar\":" << PhraseRuntime::kTicksPerBar
      << ",\"subticks_per_tick\":" << PhraseRuntime::kSubticksPerTick
      << ",\"drum_hits\":[";
  bool comma = false;
  if (drums) for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
    for (int step = 0; step < DrumPattern::kSteps; ++step) {
      const auto& d = drums->voices[v].steps[step];
      if (!d.hit) continue;
      if (comma) out << ',';
      comma = true;
      out << '[' << v << ',' << step << ',' << int(d.timing) << ',' << int(d.velocity)
          << ',' << int(d.accent) << ',' << int(d.probability) << ',' << int(d.fx)
          << ',' << int(d.fxParam) << ']';
    }
  }
  out << "],\"drums_present\":" << (drums != nullptr);
  for (int voice = 0; voice < 2; ++voice) {
    const SynthPattern* pattern = voice ? b : a;
    out << (voice ? ",\"lead\":" : ",\"bass\":");
    if (!pattern) { out << "null"; continue; }
    PhraseRuntime::RuntimePatternEventBuffer runtime{};
    if (!engine.preparePatternRuntimeEvents(voice, *pattern, runtime)) {
      out.setstate(std::ios::failbit);
      return;
    }
    out << '[';
    comma = false;
    for (int step = 0; step < SynthPattern::kSteps; ++step) {
      const auto* e = runtime.eventForSourceStep(step);
      if (!e) continue;
      if (comma) out << ',';
      comma = true;
      out << '[' << step << ',' << e->startTick << ',' << e->durationSubticks
          << ',' << int(e->note) << ',' << int(e->velocity) << ',' << int(e->flags)
          << ',' << int(e->probability) << ',' << int(e->fx) << ',' << int(e->fxParam) << ']';
    }
    out << ']';
  }
  auto harmony = [&](int mask, int id, int root, int scale, const auto& events, int count) {
    out << ",\"harmonic_onsets\":" << mask << ",\"idiom_template\":" << id
        << ",\"root\":" << root << ",\"scale\":" << scale << ",\"source_chords\":[";
    for (int i = 0; i < count; ++i) {
      const auto& e = events[i];
      if (i) out << ',';
      out << '[' << int(e.degree) << ',' << int(e.quality) << ',' << int(e.rootOffsetSemitones) << ']';
    }
    out << ']';
  };
  if (o.gPath == "material") {
    const auto* origin = engine.generatedSynthAOrigin();
    if (origin && bar < origin->common.barCount) {
      const auto& c = origin->common;
      const auto& r = origin->bars[bar].harmonicRhythm;
      out << ",\"harmonic_position\":" << int(r.phraseHarmonicPosition);
      harmony(r.onsets, c.idiomTemplate, c.rootPitchClass, c.scaleTypeValue,
              c.progressionSource.events, c.progressionSource.period);
    }
  } else if (const auto* p = engine.generatedPatternHarmonyOrigin()) {
    harmony(p->onsets, p->idiomTemplate, p->rootPitchClass, p->scaleTypeValue, p->events, p->eventCount);
  }
  out << "}\n";
}

// MATERIAL: the bar at `row` of the active Song.
std::string barEventsJson(const Scene& scene, int row, const Options& o, MiniAcid& engine, int recipe, int k, int bar) {
  const int songSlot = std::clamp(scene.activeSongSlot, 0, 1);
  const SongPosition& pos = scene.songs[songSlot].positions[row];
  const DrumPatternSet* d = nullptr;
  const SynthPattern* p = nullptr;
  const int drumCell = pos.patterns[static_cast<int>(SongTrack::Drums)];
  if (drumCell >= 0)
    d = &scene.drumBanks[songPatternBank(drumCell)].patterns[songPatternIndexInBank(drumCell)];
  const int bassCell = pos.patterns[static_cast<int>(SongTrack::SynthA)];
  if (bassCell >= 0)
    p = &scene.synthABanks[songPatternBank(bassCell)].patterns[songPatternIndexInBank(bassCell)];
  const SynthPattern* l = nullptr;
  const int leadCell = (o.withLead || o.trace) ? pos.patterns[static_cast<int>(SongTrack::SynthB)] : -1;
  if (leadCell >= 0)
    l = &scene.synthBBanks[songPatternBank(leadCell)].patterns[songPatternIndexInBank(leadCell)];
  traceBar(o, engine, recipe, k, bar, d, p, l);
  return eventsJsonFromPatterns(d, p, o.withLead ? l : nullptr);
}

// ASCII grid of one bar: drums as x/., bass as note name + octave per step.
std::string gridText(const DrumPatternSet* d, const SynthPattern* p) {
  static const char* kNames[12] = {"C ", "C#", "D ", "D#", "E ", "F ", "F#", "G ", "G#", "A ", "A#", "B "};
  auto drumRow = [&](const char* name, int voice0, int voice1) {
    std::string line = std::string(name) + " ";
    for (int i = 0; i < 16; ++i) {
      bool hit = false;
      if (d != nullptr) {
        hit = d->voices[voice0].steps[i].hit || (voice1 >= 0 && d->voices[voice1].steps[i].hit);
      }
      line += hit ? " x " : " . ";
      if (i % 4 == 3 && i < 15) line += "|";
    }
    return line + "\n";
  };
  std::string out;
  out += drumRow("KICK", 0, -1);
  out += drumRow("SNRE", 1, 7);
  out += drumRow("HATC", 2, -1);
  out += drumRow("OHAT", 3, -1);
  std::string bass = "BASS ";
  for (int i = 0; i < 16; ++i) {
    std::string cell = " . ";
    if (p != nullptr) {
      const SynthStep& st = p->steps[i];
      const bool tied = i > 0 && st.slide && st.note >= 0 && p->steps[i - 1].note == st.note;
      if (st.note >= 0 && !tied) {
        cell = std::string(kNames[st.note % 12]) + std::to_string(st.note / 12 - 1);
      } else if (st.note >= 0) {
        cell = " ~ ";  // held (tie)
      }
    }
    bass += cell;
    if (i % 4 == 3 && i < 15) bass += "|";
  }
  out += bass + "\n";
  return out;
}

// Grid of the Song row `row` (MATERIAL) for --print-grid.
std::string rowGridText(const Scene& scene, int row) {
  const int songSlot = std::clamp(scene.activeSongSlot, 0, 1);
  const SongPosition& pos = scene.songs[songSlot].positions[row];
  const DrumPatternSet* d = nullptr;
  const SynthPattern* p = nullptr;
  const int drumCell = pos.patterns[static_cast<int>(SongTrack::Drums)];
  if (drumCell >= 0)
    d = &scene.drumBanks[songPatternBank(drumCell)].patterns[songPatternIndexInBank(drumCell)];
  const int bassCell = pos.patterns[static_cast<int>(SongTrack::SynthA)];
  if (bassCell >= 0)
    p = &scene.synthABanks[songPatternBank(bassCell)].patterns[songPatternIndexInBank(bassCell)];
  return gridText(d, p);
}

// Writes the rows of take k: the last o.phraseBars rows up to afterG.
void appendTakeLines(const Options& o, MiniAcid& engine, int recipe, int k, const Scene& scene, float bpm,
                     int afterG, std::vector<std::string>& lines) {
  const std::string variant = variantFor(o, recipe);
  const std::string modeName = kFamilyName[o.mode];
  const char* levelCode = o.level == GroovePuterRhythm::RealizationLevel::P1Canonical ? "P1"
                        : o.level == GroovePuterRhythm::RealizationLevel::P3Transformation ? "P3"
                                                                                           : "P2";
  for (int b = 0; b < o.phraseBars; ++b) {
    const int row = afterG - o.phraseBars + b;
    if (o.printGrid) std::printf("== MATERIAL %s take %d bar %d\n%s", variant.c_str(), k, b + 1, rowGridText(scene, row).c_str());
    lines.push_back("{\"src\":\"take:" + variant + ":" + std::to_string(k) + "\",\"variant\":\"" +
                    variant + "\",\"bar_idx\":" + std::to_string(b) + ",\"take\":" +
                    std::to_string(k) + ",\"bpm\":" + num(bpm) + ",\"events\":" +
                    barEventsJson(scene, row, o, engine, recipe, k, b) + ",\"recipe_id\":" + std::to_string(recipe) +
                    ",\"mode\":\"" + modeName + "\",\"p_level\":\"" + levelCode +
                    "\",\"pattern_address\":" + std::to_string(o.patternAddress) +
                    ",\"g_path\":\"material\",\"build_sha\":\"" + GP_BUILD_SHA + "\",\"timing\":\"grid\"}");
  }
}

// Empties Song rows [from, to) and the pattern slots they reference, as a user
// removing takes does. Undo is not involved and the attempt table is not touched.
// The generator reads these slots only for availability (localSlotIsSafeForPhrase);
// the take content is decided by the attempt ordinal and the scene genre.
void clearTakeRows(Scene& scene, int songSlot, int from, int to) {
  Song& song = scene.songs[songSlot];
  for (int row = from; row < to; ++row) {
    SongPosition& pos = song.positions[row];
    for (int track = 0; track < SongPosition::kTrackCount; ++track) {
      const int cell = pos.patterns[track];
      if (cell < 0) continue;
      const int bank = songPatternBank(cell);
      const int idx = songPatternIndexInBank(cell);
      if (track == static_cast<int>(SongTrack::SynthA)) scene.synthABanks[bank].patterns[idx] = SynthPattern{};
      else if (track == static_cast<int>(SongTrack::SynthB)) scene.synthBBanks[bank].patterns[idx] = SynthPattern{};
      else if (track == static_cast<int>(SongTrack::Drums)) scene.drumBanks[bank].patterns[idx] = DrumPatternSet{};
      // Material descriptors of the slot go back to free: the generator's availability
      // check reads them (phrase_generator.h:181, material_slot_access.h:41).
      const int localSlot = bank * Bank<SynthPattern>::kPatterns + idx;  // as phrase_page.cpp:1424
      for (int voice = 0; voice < Scene::kMaterialVoices; ++voice)
        scene.materialSlots[voice][localSlot] = GroovePuterMaterial::MaterialSlotDescriptor{};
    }
    pos = SongPosition{};
  }
  song.length = from;
}

// --sequence sequential: one reset, one project, then `takes` presses of G in a
// row, as on the device. A press that adds no rows (no room in the Song) is an
// error, not a skipped take: the take index must keep meaning the press index.
bool sequentialRecipe(const Options& o, int recipe, std::vector<std::string>& lines,
                      std::string& err) {
  GroovePuterState::resetGenerationAttemptState();
  GroovePuterState::setGenerationLevel(o.level);
  GroovePuterState::setRequestedPhraseBars(static_cast<uint8_t>(o.phraseBars));
  if (GroovePuterState::requestedPhraseBars() != o.phraseBars ||
      GroovePuterState::currentGenerationLevel() != o.level) {
    err = "could not set phrase bars or P-level";
    return false;
  }

  const auto root = std::filesystem::temp_directory_path() /
                    ("gp_takes_seq_" + std::to_string(o.mode) + "_" + std::to_string(recipe));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  GroovePuterPlatform::clearMaterialPublication("gen_probe_takes", 0);
  PatternPagingService::setProjectName("gen_probe_takes");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine(44100, &storage);
  engine.init();
  if (o.projectSeed) engine.modeManager().setGenerationSeed(o.projectSeed);
  engine.setSongMode(false);
  engine.genreManager().setGenerativeMode(static_cast<GenerativeMode>(o.mode));
  engine.genreManager().setRecipe(static_cast<GenreRecipeId>(recipe));
  auto& scene = engine.sceneManager().currentScene();
  scene.genre.harmonicAuto = false;
  scene.genre.harmonicStrategy = o.graph ? 1 : 0;
  const auto profile = GroovePuterRhythm::generationProfileFor(scene.genre);
  if (profile.corridor.suggestedBpm > 0) engine.setBpm(profile.corridor.suggestedBpm);
  applyProbeSettings(engine, o);

  NullGfx gfx;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.dismissSplash();
  display.goToPage(WorkflowPages::kPhrase);
  display.update();

  const int songSlot = std::clamp(scene.activeSongSlot, 0, 1);
  int previousLength = scene.songs[songSlot].length;
  for (int k = 0; k < o.takes; ++k) {
    auto g = key('g');
    display.handleEvent(g);
    for (int i = 0; i < 3; ++i) display.update();

    const int next = attemptNextOrdinal(static_cast<uint8_t>(o.mode), static_cast<uint8_t>(recipe),
                                        o.level, o.patternAddress);
    std::printf("#SEQ recipe=%d press=%d next_ordinal=%d length=%d\n", recipe, k, next,
                scene.songs[songSlot].length);
    if (next != k + 1) {
      err = "press " + std::to_string(k) + ": attempt table shows next_ordinal=" +
            std::to_string(next);
      return false;
    }
    const int afterG = scene.songs[songSlot].length;
    if (afterG != previousLength + o.phraseBars) {
      err = "press " + std::to_string(k) + " added no take (length " +
            std::to_string(previousLength) + " -> " + std::to_string(afterG) +
            "); the Song has no room for more takes in this order";
      return false;
    }
    appendTakeLines(o, engine, recipe, k, scene, engine.bpm(), afterG, lines);
    if (o.clearBetween) {
      clearTakeRows(scene, songSlot, previousLength, afterG);
    } else {
      previousLength = afterG;
    }
  }
  return true;
}

// Render the very same accepted take after exporting its events. A one-bar
// GENRE loop plays four times. MATERIAL plays each of its four rows once.
bool listen(const Options& o, MiniAcid& engine, int startRow, std::string& err) {
  if (o.listenPath.empty()) return true;
  std::ofstream out(o.listenPath, std::ios::binary);
  if (!out) { err = "cannot open WAV output"; return false; }
  WavHeader header;
  static_assert(sizeof(header) == 44);
  header.sample_rate = kSampleRate;
  header.byterate = header.sample_rate * header.block_align;
  const size_t samples = std::lround(960.0 * header.sample_rate / engine.bpm());
  header.data_size = samples * header.block_align;
  header.overall_size = 36 + header.data_size;
  out.write(reinterpret_cast<const char*>(&header), sizeof(header));
  engine.setSongMode(startRow >= 0);
  if (startRow >= 0) {
    engine.setLoopMode(true);
    engine.setLoopRange(startRow, startRow + 3);
    engine.setSongPosition(startRow);
  }
  // Solo only at playback. KEEP and the arranger must see the original mix.
  if (o.soloLead) {
    for (int track = 0; track < static_cast<int>(VoiceId::Count); ++track)
      engine.setTrackMuted(track, track != static_cast<int>(VoiceId::SynthB));
  }
  engine.start();
  int16_t buf[128];
  std::set<int> rows;
  for (size_t at = 0; at < samples; at += 128) {
    const size_t n = std::min<size_t>(128, samples - at);
    engine.generateAudioBuffer(buf, n);
    if (startRow >= 0) rows.insert(engine.currentSongPosition());
    out.write(reinterpret_cast<const char*>(buf), n * sizeof(*buf));
  }
  engine.stop();
  out.close();
  if (!out) { err = "incomplete WAV output"; return false; }
  if (startRow >= 0 && (rows.size() != 4 || *rows.begin() != startRow || *rows.rbegin() != startRow + 3)) {
    err = "playback did not visit the four accepted Song rows";
    return false;
  }
  return true;
}

// The k-th press of MATERIAL G for one recipe, from a reset attempt table.
bool pressTake(const Options& o, int recipe, int k, std::vector<std::string>& lines,
               std::string& err) {
  GroovePuterState::resetGenerationAttemptState();
  GroovePuterState::setGenerationLevel(o.level);
  GroovePuterState::setRequestedPhraseBars(static_cast<uint8_t>(o.phraseBars));
  if (GroovePuterState::requestedPhraseBars() != o.phraseBars) {
    err = "could not set phrase bars";
    return false;
  }
  if (GroovePuterState::currentGenerationLevel() != o.level) {
    err = "could not set P-level";
    return false;
  }

  // Fresh project per take, as in the legacy path above (unchanged).
  const auto root = std::filesystem::temp_directory_path() /
                    ("gp_takes_" + std::to_string(o.mode) + "_" + std::to_string(recipe) +
                     "_" + std::to_string(k));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  GroovePuterPlatform::clearMaterialPublication("gen_probe_takes", 0);
  PatternPagingService::setProjectName("gen_probe_takes");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine(o.listenPath.empty() ? 44100 : kSampleRate, &storage);
  engine.init();
  if (o.projectSeed) engine.modeManager().setGenerationSeed(o.projectSeed);
  engine.setSongMode(false);
  engine.genreManager().setGenerativeMode(static_cast<GenerativeMode>(o.mode));
  engine.genreManager().setRecipe(static_cast<GenreRecipeId>(recipe));
  auto& scene = engine.sceneManager().currentScene();
  scene.genre.harmonicAuto = false;
  scene.genre.harmonicStrategy = o.graph ? 1 : 0;
  const auto profile = GroovePuterRhythm::generationProfileFor(scene.genre);
  if (profile.corridor.suggestedBpm > 0) engine.setBpm(profile.corridor.suggestedBpm);
  applyProbeSettings(engine, o);

  NullGfx gfx;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.dismissSplash();
  display.goToPage(WorkflowPages::kPhrase);
  display.update();

  for (int skip = 0; skip < k; ++skip) {  // throwaway presses, each taken back
    auto g = key('g');
    display.handleEvent(g);
    for (int i = 0; i < 3; ++i) display.update();
    auto z = key('z', true);
    display.handleEvent(z);
    for (int i = 0; i < 2; ++i) display.update();
  }
  GroovePuterState::resetGeneratedPhraseProductState();
  auto g = key('g');  // the measured press
  display.handleEvent(g);
  for (int i = 0; i < 3; ++i) display.update();

  const int next = attemptNextOrdinal(static_cast<uint8_t>(o.mode), static_cast<uint8_t>(recipe),
                                      o.level, o.patternAddress);
  std::printf("#ATT recipe=%d take=%d next_ordinal=%d\n", recipe, k, next);
  if (next != k + 1) {
    err = "attempt table does not show press " + std::to_string(k) + " (next_ordinal=" +
          std::to_string(next) + ")";
    return false;
  }

  const int songSlot = std::clamp(scene.activeSongSlot, 0, 1);
  const int afterG = scene.songs[songSlot].length;
  // A rejected request can still advance the attempt counter. Never
  // report pre-existing Song rows as a freshly generated phrase.
  const auto& receipt = GroovePuterState::generatedPhraseProductState();
  if (receipt.lastOutcome != GroovePuterState::GeneratedPhraseOutcome::Accepted) {
    err = "PHRASE LENGTH " + std::string(GroovePuterState::generatedPhraseOutcomeName(receipt.lastOutcome)) +
          " (" + std::to_string(o.phraseBars) + " bars)";
    return false;
  }
  const auto& accepted = receipt.accepted;
  if (!accepted.valid || accepted.pendingNextBar || accepted.songSlot != songSlot ||
      accepted.bars != o.phraseBars || accepted.songStart < 0 ||
      accepted.songStart + accepted.bars != afterG) {
    err = "G did not commit the requested phrase at the end of the Song";
    return false;
  }

  appendTakeLines(o, engine, recipe, k, scene, engine.bpm(), afterG, lines);
  return listen(o, engine, accepted.songStart, err);
}

// ---------------------------------------------------------------------------
// GENRE G (--g-path genre). Path, measured in the code of this tree:
//   genre_page.cpp:421-436  keyG -> applyCurrent(true)
//   genre_page.cpp:347      applyCurrent -> regenerateWithQuantizedCommit (:388-400)
//   quantized_generation_commit_impl.h:664  regenerateWithQuantizedCommit
//   quantized_generation_commit_impl.h:641,651,817  the candidate is written into the
//     CURRENT working slots (one bar, 16 steps). No Song row is added.
//   attempt key: (genre mode, recipe, P-level, patternAddressFor(captureTarget))
//     quantized_generation_commit_impl.h:236-247 (allocateAttemptFor), :259-268
//     (captureTarget), :293-296 (patternAddressFor).
// One GENRE take is one bar; the MATERIAL path writes four.
// ---------------------------------------------------------------------------
namespace genre_path {

struct World {
  std::unique_ptr<SceneStorageSdl> storage;
  std::unique_ptr<MiniAcid> engine;
  NullGfx gfx;
  MusicalEventRouter router;
  std::unique_ptr<PerformanceKeyboard> keyboard;
  std::unique_ptr<MiniAcidDisplay> display;
};

// captureTarget + patternAddressFor: the address GENRE G keys its attempts with.
int deviceAddress(MiniAcid& engine) {
  namespace QD = GroovePuterRhythm::QuantizedGenerationDetail;
  return QD::patternAddressFor(QD::captureTarget(engine.sceneManager()));
}

std::unique_ptr<World> makeWorld(const Options& o, int recipe, int k, bool freshBoot) {
  (void)freshBoot;
  auto w = std::make_unique<World>();
  const auto root = std::filesystem::temp_directory_path() /
                    ("gp_genre_" + std::to_string(o.mode) + "_" + std::to_string(recipe) +
                     "_" + std::to_string(k));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  GroovePuterPlatform::clearMaterialPublication("gen_probe_genre", 0);
  PatternPagingService::setProjectName("gen_probe_genre");
  w->storage = std::make_unique<SceneStorageSdl>();
  w->storage->setCurrentSceneName("default");
  w->engine = std::make_unique<MiniAcid>(o.listenPath.empty() ? 44100 : kSampleRate, w->storage.get());
  w->engine->init();
  if (o.projectSeed) w->engine->modeManager().setGenerationSeed(o.projectSeed);
  w->engine->setSongMode(false);
  if (o.workingSlot >= 0) {
    w->engine->setDrumPatternIndex(o.workingSlot);
    for (int voice = 0; voice < 2; ++voice)
      w->engine->set303PatternIndex(voice, o.workingSlot);
  }
  w->engine->genreManager().setGenerativeMode(static_cast<GenerativeMode>(o.mode));
  w->engine->genreManager().setRecipe(static_cast<GenreRecipeId>(recipe));
  w->engine->sceneManager().currentScene().genre.harmonicAuto = false;
  w->engine->sceneManager().currentScene().genre.harmonicStrategy = o.graph ? 1 : 0;
  const auto profile = GroovePuterRhythm::generationProfileFor(w->engine->sceneManager().currentScene().genre);
  if (profile.corridor.suggestedBpm > 0) w->engine->setBpm(profile.corridor.suggestedBpm);
  applyProbeSettings(*w->engine, o);
  w->keyboard = std::make_unique<PerformanceKeyboard>(w->router);
  w->display = std::make_unique<MiniAcidDisplay>(w->gfx, *w->engine, *w->keyboard);
  w->display->dismissSplash();
  w->display->goToPage(WorkflowPages::kGenre);  // updateFromEngine() reads the genre from the scene
  w->display->update();
  return w;
}

void pressG(World& w) {
  auto g = key('g');
  w.display->handleEvent(g);
  for (int i = 0; i < 3; ++i) w.display->update();
}

void undoLast(World& w) {
  auto z = key('z', true);
  w.display->handleEvent(z);
  for (int i = 0; i < 2; ++i) w.display->update();
}

// Synth B working slot of the target (lead), or nullptr when the target has none.
const SynthPattern* leadSlot(const Scene& scene,
                             const GroovePuterRhythm::QuantizedGenerationDetail::PatternTarget& t) {
  if (t.synthBank[1] < 0 || t.synthSlot[1] < 0) return nullptr;
  return &scene.synthBBanks[t.synthBank[1]].patterns[t.synthSlot[1]];
}

// One bar: the current working slots of the target.
void appendGenreLine(const Options& o, int recipe, int k, World& w, int address,
                     std::vector<std::string>& lines) {
  namespace QD = GroovePuterRhythm::QuantizedGenerationDetail;
  Scene& scene = w.engine->sceneManager().currentScene();
  const auto t = QD::captureTarget(w.engine->sceneManager());
  const SynthPattern& bass = scene.synthABanks[t.synthBank[0]].patterns[t.synthSlot[0]];
  const DrumPatternSet& drums = scene.drumBanks[t.drumBank].patterns[t.drumSlot];
  if (o.trace) traceBar(o, *w.engine, recipe, k, 0, &drums, &bass, leadSlot(scene, t));
  const std::string variant = variantFor(o, recipe);
  const char* levelCode = o.level == GroovePuterRhythm::RealizationLevel::P1Canonical ? "P1"
                        : o.level == GroovePuterRhythm::RealizationLevel::P3Transformation ? "P3"
                                                                                           : "P2";
  if (o.printGrid) {
    std::printf("== GENRE %s take %d bar 1\n%s", variant.c_str(), k, gridText(&drums, &bass).c_str());
  }
  lines.push_back("{\"src\":\"take:" + variant + ":" + std::to_string(k) + "\",\"variant\":\"" +
                  variant + "\",\"bar_idx\":0,\"take\":" + std::to_string(k) + ",\"bpm\":" +
                  num(w.engine->bpm()) + ",\"events\":" + eventsJsonFromPatterns(&drums, &bass, o.withLead ? leadSlot(scene, t) : nullptr) +
                  ",\"recipe_id\":" + std::to_string(recipe) + ",\"mode\":\"" +
                  std::string(kFamilyName[o.mode]) + "\",\"p_level\":\"" + levelCode +
                  "\",\"pattern_address\":" + std::to_string(address) +
                  ",\"g_path\":\"genre\",\"build_sha\":\"" + GP_BUILD_SHA + "\",\"timing\":\"grid\"}");
}

// freshPerTake = true: undo-style (fresh project per take, k presses taken back with
// Ctrl+Z, then the measured press). false: one project, one reset, presses in a row.
bool run(const Options& o, int recipe, bool freshPerTake, std::vector<std::string>& lines,
         std::string& err) {
  GroovePuterState::setGenerationLevel(o.level);
  if (GroovePuterState::currentGenerationLevel() != o.level) {
    err = "could not set P-level";
    return false;
  }
  GroovePuterState::resetGenerationAttemptState();
  std::unique_ptr<World> w;
  int address = -1;
  for (int k = 0; k < o.takes; ++k) {
    if (!w || freshPerTake) {
      if (freshPerTake) GroovePuterState::resetGenerationAttemptState();
      w = makeWorld(o, recipe, k, true);
      address = deviceAddress(*w->engine);
      if (o.workingSlot >= 0) {
        const auto t = GroovePuterRhythm::QuantizedGenerationDetail::captureTarget(w->engine->sceneManager());
        if (address != o.workingSlot || t.synthBank[0] || t.synthBank[1] ||
            t.synthSlot[0] != address || t.synthSlot[1] != address) {
          err = "the three lanes did not select the requested working slot";
          return false;
        }
      }
      if (o.gAddress >= 0 && o.gAddress != address) {
        err = "--g-address " + std::to_string(o.gAddress) + " is not the device working slot (" +
              std::to_string(address) + ")";
        return false;
      }
      if (k == 0) std::printf("#GENRE recipe=%d device_address=%d\n", recipe, address);
      if (freshPerTake) {
        for (int skip = 0; skip < k; ++skip) {
          pressG(*w);
          undoLast(*w);
        }
      }
    }
    pressG(*w);
    const int next = attemptNextOrdinal(static_cast<uint8_t>(o.mode), static_cast<uint8_t>(recipe),
                                        o.level, address);
    std::printf("#ATT recipe=%d take=%d next_ordinal=%d g_path=genre\n", recipe, k, next);
    if (next != k + 1) {
      err = "take " + std::to_string(k) + ": attempt table shows next_ordinal=" + std::to_string(next);
      return false;
    }
    appendGenreLine(o, recipe, k, *w, address, lines);
    if (!listen(o, *w->engine, -1, err)) return false;
  }
  return true;
}

}  // namespace genre_path

int emitTakesJsonl(int argc, char** argv) {
  Options o;
  std::string err;
  if (!parseArgs(argc, argv, o, err)) {
    std::fprintf(stderr, "gen_probe --emit-takes-jsonl: %s\n", err.c_str());
    return 2;
  }
  if (o.liveliness >= 0)
    GroovePuterState::setGenerationLiveliness(
        static_cast<GroovePuterState::GenerationLiveliness>(o.liveliness));
  for (int recipe : o.recipes) {
    // Refuse instead of falling back to BASE: the file must say what was measured.
    if (!GroovePuterRhythm::isRecipeAvailable(static_cast<GenerativeMode>(o.mode),
                                              static_cast<GenreRecipeId>(recipe))) {
      std::fprintf(stderr, "gen_probe --emit-takes-jsonl: recipe %d is not available for mode %d\n",
                   recipe, o.mode);
      return 3;
    }
  }
  std::ofstream trace;
  if (!o.tracePath.empty()) {
    if (std::filesystem::weakly_canonical(std::filesystem::absolute(o.tracePath)) ==
        std::filesystem::weakly_canonical(std::filesystem::absolute(o.out))) {
      std::fprintf(stderr, "trace and grid outputs must be different\n");
      return 2;
    }
    trace.open(o.tracePath);
    if (!trace) return 5;
  }
  for (int m : o.warmup) {
    // One BASE press in a fresh project of mode m; its takes are discarded.
    Options w = o;
    w.mode = m;
    w.recipes = {0};
    w.takes = 1;
    w.sequential = false;
    w.clearBetween = false;
    std::vector<std::string> discard;
    const bool ok = o.gPath == "genre" ? genre_path::run(w, 0, true, discard, err)
                                        : pressTake(w, 0, 0, discard, err);
    if (!ok) {
      std::fprintf(stderr, "gen_probe --emit-takes-jsonl: warmup mode %d: %s\n", m, err.c_str());
      return 6;
    }
  }
  if (o.gPath == "genre" && o.clearBetween) {
    std::fprintf(stderr, "gen_probe --emit-takes-jsonl: --sequence clear is MATERIAL only (GENRE G overwrites its slot)\n");
    return 2;
  }
  if (trace.is_open()) o.trace = &trace;
  std::vector<std::string> lines;
  for (int recipe : o.recipes) {
    if (o.gPath == "genre") {
      if (!genre_path::run(o, recipe, !o.sequential, lines, err)) {
        std::fprintf(stderr, "gen_probe --emit-takes-jsonl: recipe %d (genre): %s\n", recipe, err.c_str());
        return 4;
      }
      continue;
    }
    if (o.sequential) {
      if (!sequentialRecipe(o, recipe, lines, err)) {
        std::fprintf(stderr, "gen_probe --emit-takes-jsonl: recipe %d (sequential): %s\n", recipe,
                     err.c_str());
        return 4;
      }
      continue;
    }
    for (int k = 0; k < o.takes; ++k) {
      if (!pressTake(o, recipe, k, lines, err)) {
        std::fprintf(stderr, "gen_probe --emit-takes-jsonl: recipe %d take %d: %s\n", recipe, k,
                     err.c_str());
        return 4;
      }
    }
  }
  if (o.trace) { trace.close(); if (!trace) return 5; }
  std::ofstream file(o.out, std::ios::binary | std::ios::trunc);
  if (!file) {
    std::fprintf(stderr, "gen_probe --emit-takes-jsonl: cannot write %s\n", o.out.c_str());
    return 5;
  }
  for (const std::string& line : lines) file << line << '\n';
  file.close();
  std::printf("#EMIT lines=%zu recipes=%zu takes=%d phrase_bars=%d out=%s\n", lines.size(),
              o.recipes.size(), o.takes, o.phraseBars, o.out.c_str());
  return file ? 0 : 5;
}

}  // namespace takes_jsonl

int main(int argc, char** argv) {
  if (argc > 1 && std::string(argv[1]) == "--emit-takes-jsonl") {
    return takes_jsonl::emitTakesJsonl(argc, argv);
  }
  const int takes = argc > 1 ? std::max(1, std::atoi(argv[1])) : 6;
  const bool print = argc > 2;
  const bool applyTempo = std::getenv("GP_PROBE_NO_TEMPO") == nullptr;
  // GP_PROBE_RECIPE=<id>: measure that recipe where the genre has it (BASE elsewhere).
  const int recipe = std::getenv("GP_PROBE_RECIPE") ? std::atoi(std::getenv("GP_PROBE_RECIPE")) : 0;
  FILE* quiet = std::freopen("/dev/null", "w", stderr);
  (void)quiet;
  std::vector<std::vector<Take>> all(kGenerativeModeCount);

  for (int mode = 0; mode < kGenerativeModeCount; ++mode) {
    // One fresh project per TAKE: k throwaway presses of G (each taken back
    // with Ctrl+Z, as a musician who does not like a TAKE would) and then the
    // TAKE that is measured, followed by D. A project that already holds a
    // grown cycle would answer the next D with NO ROOM, which says nothing
    // about the genre.
    for (int k = 0; k < takes; ++k) {
      const auto root = std::filesystem::temp_directory_path() /
                        ("gp_genrefeat_" + std::to_string(mode) + "_" + std::to_string(k));
      std::error_code ec;
      std::filesystem::remove_all(root, ec);
      std::filesystem::create_directories(root);
      std::filesystem::current_path(root);
      SD.setRoot(root);
      GroovePuterPlatform::clearMaterialPublication("genrefeat", 0);
      PatternPagingService::setProjectName("genrefeat");
      SceneStorageSdl storage;
      storage.setCurrentSceneName("default");
      MiniAcid engine(44100, &storage);
      engine.init();
      engine.setSongMode(false);
      engine.genreManager().setGenerativeMode(static_cast<GenerativeMode>(mode));
      engine.genreManager().setRecipe(recipe);
      auto& scene = engine.sceneManager().currentScene();
      if (!GroovePuterRhythm::isRecipeAvailable(static_cast<GenerativeMode>(mode),
                                                 static_cast<GenreRecipeId>(recipe))) {
        engine.genreManager().setRecipe(0);
      }
      if (applyTempo) {
        const auto profile = GroovePuterRhythm::generationProfileFor(scene.genre);
        if (profile.corridor.suggestedBpm > 0) engine.setBpm(profile.corridor.suggestedBpm);
      }
      NullGfx gfx;
      MusicalEventRouter router;
      PerformanceKeyboard keyboard(router);
      MiniAcidDisplay display(gfx, engine, keyboard);
      display.dismissSplash();
      display.goToPage(WorkflowPages::kPhrase);
      display.update();
      const int songSlot = std::clamp(scene.activeSongSlot, 0, 1);

      for (int skip = 0; skip < k; ++skip) {
        auto g = key('g');
        display.handleEvent(g);
        for (int i = 0; i < 3; ++i) display.update();
        auto z = key('z', true);
        display.handleEvent(z);
        for (int i = 0; i < 2; ++i) display.update();
      }
      auto g = key('g');
      display.handleEvent(g);
      for (int i = 0; i < 3; ++i) display.update();
      const int afterG = scene.songs[songSlot].length;
      if (std::getenv("GP_PROBE_SLOTS") != nullptr) {
        // Which of the page's 16 slots hold material right after the TAKE.
        std::printf("#S %s take %d songLength=%d slots:", kGenre[mode], k, afterG);
        for (int slot = 0; slot < 16; ++slot) {
          const bool used = !scene.synthABanks[slot / 8].patterns[slot % 8].isEmpty() ||
                            !scene.synthBBanks[slot / 8].patterns[slot % 8].isEmpty() ||
                            !scene.drumBanks[slot / 8].patterns[slot % 8].isEmpty();
          std::printf("%c", used ? 'x' : '.');
        }
        std::printf("\n");
      }
      Take take;
      take.bpm = engine.bpm();
      // The idiom template the engine wrote for this TAKE, if it kept one.
      if (const auto* origin = engine.generatedSynthAOrigin()) {
        uint8_t level = 0;
        if (const auto* v = GenreIdiom::idiomTemplateVariant(origin->common.idiomTemplate, level))
          take.idiom = v->name;
      }
      for (int row = std::max(0, afterG - 4); row < afterG; ++row) {
        Bar bar{};
        readBar(engine, scene, row, bar);
        take.bars.push_back(bar);
      }
      // Clear the toast left by G (an empty toast with 0 ms expires at once), so the
      // toast read after D is the one D showed.
      // D is growKeptPhrase (phrase_page.cpp): the same keys as the owner's path in
      // src/ui/docs/keys.md (G on the defaults, LENGTH 4B and STYLE P3, then D on the
      // unedited TAKE). Its outcome is the toast it shows: BREAK ONLY 4B means the
      // DEVELOP section was skipped (developSkipped), DEVELOP + BREAK 8B means both.
      // NO ROOM is refused here without the R step that keys.md asks for.
      UI::showToast("", 0);
      display.update();
      gfx.texts.clear();
      gfx.toasts.clear();
      auto d = key('d');
      display.handleEvent(d);
      for (int i = 0; i < 3; ++i) display.update();
      const int afterD = scene.songs[songSlot].length;
      take.grow = afterD - afterG;
      take.growText = "none";
      // GP_PROBE_TEXTS=1: every text the UI drew during D, before the outcome is picked.
      if (std::getenv("GP_PROBE_TEXTS") != nullptr)
        for (const auto& t : gfx.toasts) std::printf("#D %s t%d toast: %s\n", kGenre[mode], k, t.c_str());
      for (const auto& t : gfx.toasts) {
        const std::string outcome = outcomeOf(t);
        if (!outcome.empty()) {
          take.growText = outcome;
          break;
        }
      }
      all[mode].push_back(take);
    }
  }

  const int rootPc = 0;  // default project key is C
  printHeader("T");
  for (int mode = 0; mode < kGenerativeModeCount; ++mode) {
    for (size_t k = 0; k < all[mode].size(); ++k) {
      const Feat f = measure(all[mode][k], rootPc);
      char grow[96];
      std::snprintf(grow, sizeof(grow), "%d:%s", all[mode][k].grow,
                    all[mode][k].growText.c_str());
      // Bar 1 of this take equal to bar 1 of the previous take (all lanes, drums too).
      const char* adj = "-";
      if (k > 0 && !all[mode][k].bars.empty() && !all[mode][k - 1].bars.empty())
        adj = std::memcmp(&all[mode][k].bars[0], &all[mode][k - 1].bars[0], sizeof(Bar)) == 0
                  ? "1" : "0";
      printFeat("T", kGenre[mode], std::to_string(k).c_str(), f, adj,
                all[mode][k].idiom.c_str(), grow);
      if (print && k < 2) {
        for (size_t b = 0; b < all[mode][k].bars.size(); ++b) {
          const Bar& bar = all[mode][k].bars[b];
          std::printf("#  %s t%zu bar%zu K:", kGenre[mode], k, b + 1);
          for (int i = 0; i < 16; ++i) std::printf("%c", bar.kick & (1u << i) ? 'x' : '.');
          std::printf(" S:");
          for (int i = 0; i < 16; ++i) std::printf("%c", bar.snare & (1u << i) ? 'x' : '.');
          std::printf(" H:");
          for (int i = 0; i < 16; ++i) std::printf("%c", bar.hat & (1u << i) ? 'x' : '.');
          std::printf("\n#     A:");
          for (int i = 0; i < 16; ++i)
            std::printf(" %s%s", nm(bar.note[0][i]).c_str(), bar.slide[0][i] ? "~" : "");
          std::printf("\n#     B:");
          for (int i = 0; i < 16; ++i)
            std::printf(" %s%s", nm(bar.note[1][i]).c_str(), bar.slide[1][i] ? "~" : "");
          std::printf("\n");
        }
      }
    }
  }

  // Per-genre means, unique takes, and how often D could grow the TAKE.
  std::printf("#\n# G rows: means over the takes; uniq = distinct takes (all lanes, all bars) of N;\n"
              "# grown = takes D extended (rows added > 0) of N.\n");
  printHeader("G");
  for (int mode = 0; mode < kGenerativeModeCount; ++mode) {
    Feat sum;
    const auto& v = all[mode];
    const double c = v.empty() ? 1 : v.size();
    int grown = 0, unique = 0, developBreak8 = 0, adjSame = 0, refused = 0;
    for (size_t k = 0; k < v.size(); ++k) {
      const Feat f = measure(v[k], rootPc);
      const double* src = reinterpret_cast<const double*>(&f);
      double* dst = reinterpret_cast<double*>(&sum);
      for (size_t i = 0; i < sizeof(Feat) / sizeof(double); ++i) dst[i] += src[i] / c;
      grown += v[k].grow > 0;
      developBreak8 += v[k].growText == "DEVELOP + BREAK 8B";
      refused += v[k].growText == "CAN'T GROW";
      if (k > 0 && !v[k].bars.empty() && !v[k - 1].bars.empty())
        adjSame += std::memcmp(&v[k].bars[0], &v[k - 1].bars[0], sizeof(Bar)) == 0;
      bool same = false;
      for (size_t j = 0; j < k && !same; ++j) {
        same = v[j].bars.size() == v[k].bars.size();
        for (size_t b = 0; same && b < v[k].bars.size(); ++b)
          same = std::memcmp(&v[j].bars[b], &v[k].bars[b], sizeof(Bar)) == 0;
      }
      unique += !same;
    }
    char grow[200];
    std::snprintf(grow, sizeof(grow),
                  "grown %d/%zu uniq %d/%zu DEVELOP+BREAK8B %d/%zu CANTGROW %d/%zu adjSame %d/%zu",
                  grown, v.size(), unique, v.size(), developBreak8, v.size(), refused, v.size(),
                  adjSame, v.size() > 1 ? v.size() - 1 : 0);
    printFeat("G", kGenre[mode], "mean", sum, "-", "-", grow);
  }

  // Genre-by-genre distance: mean Hamming distance (steps of 16) between the
  // bar-1 onset masks of every take pair. The diagonal is the spread inside a
  // genre. A pair whose distance is no larger than both diagonals is not told
  // apart by its onsets (pitch and sound are not in this number).
  static const char* kLane[] = {"drums(K+S)", "bass", "lead"};
  for (int lane = 0; lane < 3; ++lane) {
    std::printf("#\n# X rows, %s: mean onset distance, steps of %d\nX.%s\t", kLane[lane],
                lane == 0 ? 32 : 16, kLane[lane]);
    for (int b = 0; b < kGenerativeModeCount; ++b) std::printf("%.4s\t", kGenre[b]);
    std::printf("\n");
    for (int a = 0; a < kGenerativeModeCount; ++a) {
      std::printf("X.%s\t%s", kLane[lane], kGenre[a]);
      for (int b = 0; b < kGenerativeModeCount; ++b) {
        double total = 0; int pairs = 0;
        for (size_t i = 0; i < all[a].size(); ++i) {
          for (size_t j = 0; j < all[b].size(); ++j) {
            if (a == b && i >= j) continue;
            if (all[a][i].bars.empty() || all[b][j].bars.empty()) continue;
            const Bar& x = all[a][i].bars[0];
            const Bar& y = all[b][j].bars[0];
            if (lane == 0) total += pop(x.kick ^ y.kick) + pop(x.snare ^ y.snare);
            else total += pop(attackMask(x, lane - 1) ^ attackMask(y, lane - 1));
            ++pairs;
          }
        }
        std::printf("\t%.1f", pairs ? total / pairs : 0.0);
      }
      std::printf("\n");
    }
  }
  return 0;
}
