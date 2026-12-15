// Shared checks of the genre-lab "Corpus+" synth tests: take identity, distinct takes in
// windows of presses, and the take-parity index PI = sim(2) - sim(1) of gplab lead
// (scripts/genre-lab/src/gplab/lead.py: Jaccard of {(step, pitch)} attack tokens per take).
#ifndef GROOVEPUTER_TESTS_GENRE_LAB_SYNTHS_TEST_UTIL_H
#define GROOVEPUTER_TESTS_GENRE_LAB_SYNTHS_TEST_UTIL_H

#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../src/generation/idiom/genre_idiom.h"

namespace corpus_plus_test {

// A take as text: note, slide and accent of every step (two takes differ when any of it does).
inline std::string notesOf(const SynthPattern& p) {
  std::string out;
  for (const SynthStep& st : p.steps) {
    out += static_cast<char>(st.note);
    out += static_cast<char>(st.slide * 2 + st.accent);
  }
  return out;
}

// gplab tokens: (step, pitch) of every attack.
inline std::set<int> tokensOf(const SynthPattern& p) {
  std::set<int> out;
  const uint16_t mask = GenreIdiom::genre_lab::cells::onsetMask(p);
  for (int s = 0; s < 16; ++s)
    if (mask >> s & 1u) out.insert(s * 128 + p.steps[s].note);
  return out;
}

inline double jaccard(const std::set<int>& a, const std::set<int>& b) {
  if (a.empty() && b.empty()) return 1.0;
  int both = 0;
  for (int x : a) both += static_cast<int>(b.count(x));
  return static_cast<double>(both) / static_cast<double>(a.size() + b.size() - both);
}

struct Take {
  SynthPattern bass{};
  SynthPattern lead{};
};

// PI over a sequence of takes, for bass, Synth B and both (union of tokens, bass shifted).
struct Parity {
  double bass = 0, lead = 0, all = 0;
};

inline Parity parityIndex(const std::vector<Take>& takes) {
  auto sim = [&](int d, int role) {
    double sum = 0;
    int n = 0;
    for (size_t k = static_cast<size_t>(d); k < takes.size(); ++k) {
      std::set<int> a, b;
      if (role != 1) {
        a = tokensOf(takes[k].bass);
        b = tokensOf(takes[k - d].bass);
      }
      if (role != 0) {
        for (int x : tokensOf(takes[k].lead)) a.insert(x + 100000);
        for (int x : tokensOf(takes[k - d].lead)) b.insert(x + 100000);
      }
      sum += jaccard(a, b);
      ++n;
    }
    return n == 0 ? 0.0 : sum / n;
  };
  Parity p;
  p.bass = sim(2, 0) - sim(1, 0);
  p.lead = sim(2, 1) - sim(1, 1);
  p.all = sim(2, 2) - sim(1, 2);
  return p;
}

inline int distinct(const std::vector<Take>& takes, size_t begin, size_t count) {
  std::set<std::pair<std::string, std::string>> seen;
  for (size_t k = begin; k < begin + count && k < takes.size(); ++k)
    seen.insert({notesOf(takes[k].bass), notesOf(takes[k].lead)});
  return static_cast<int>(seen.size());
}

// What a listener gets from pressing G again and again: the fewest different takes in any 8
// presses in a row, presses that repeat the take before them, and the parity index.
struct Variety {
  int worst = 99;
  int repeats = 0;
  Parity pi{};
};

inline Variety varietyOf(const std::vector<Take>& takes) {
  Variety v;
  for (size_t start = 0; start + 8 <= takes.size(); ++start) {
    const int d = distinct(takes, start, 8);
    if (d < v.worst) v.worst = d;
  }
  for (size_t k = 1; k < takes.size(); ++k) v.repeats += distinct(takes, k - 1, 2) == 1;
  v.pi = parityIndex(takes);
  return v;
}

}  // namespace corpus_plus_test

#endif  // GROOVEPUTER_TESTS_GENRE_LAB_SYNTHS_TEST_UTIL_H
