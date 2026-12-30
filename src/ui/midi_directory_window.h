#pragma once
#ifndef GROOVEPUTER_UI_MIDI_DIRECTORY_WINDOW_H
#define GROOVEPUTER_UI_MIDI_DIRECTORY_WINDOW_H

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace GroovePuterUi {

// FAT returns files in the order they were copied. The browser shows folders,
// then files, by name, and still keeps only one small window in RAM: each pass
// over the directory picks the names next to one that is already known.
struct MidiEntryKey {
    uint8_t kind{0};
    const char* name{nullptr};
};

inline int compareMidiNames(const char* a, const char* b) {
    const char* x = a;
    const char* y = b;
    for (; *x && *y; ++x, ++y) {
        const int left = std::tolower(static_cast<unsigned char>(*x));
        const int right = std::tolower(static_cast<unsigned char>(*y));
        if (left != right) return left < right ? -1 : 1;
    }
    if (*x != *y) return *x ? 1 : -1;
    return std::strcmp(a, b);
}

inline int compareMidiEntries(const MidiEntryKey& a, const MidiEntryKey& b) {
    if (a.kind != b.kind) return a.kind < b.kind ? -1 : 1;
    return compareMidiNames(a.name, b.name);
}

template <typename Entry>
MidiEntryKey midiEntryKey(const Entry& entry) {
    return {static_cast<uint8_t>(entry.kind), entry.name};
}

// One pass. Ascending keeps the smallest `want` keys from `bound` on, descending
// the largest ones up to it. A null bound means the end of the list. `each`
// calls its visitor for every entry and returns false on a read error.
template <typename Entry, std::size_t N, typename Each>
bool collectMidiEntries(std::array<Entry, N>& out,
                        int want,
                        const Entry* bound,
                        bool inclusive,
                        bool ascending,
                        Each&& each) {
    want = std::max(0, std::min(want, static_cast<int>(N)));
    for (Entry& entry : out) entry = Entry{};
    int count = 0;
    const bool read = each([&](const MidiEntryKey& key) {
        if (want == 0) return;
        if (bound) {
            const int order = compareMidiEntries(key, midiEntryKey(*bound));
            if (order == 0 ? !inclusive : (order < 0) == ascending) return;
        }
        int position = 0;
        while (position < count &&
               compareMidiEntries(midiEntryKey(out[position]), key) < 0) ++position;
        if (count < want) {
            for (int i = count; i > position; --i) out[i] = out[i - 1];
            ++count;
        } else if (ascending) {
            if (position == want) return;
            for (int i = want - 1; i > position; --i) out[i] = out[i - 1];
        } else {
            if (position == 0) return;
            --position;
            for (int i = 0; i < position; ++i) out[i] = out[i + 1];
        }
        out[position] = Entry{};
        out[position].kind = static_cast<decltype(out[position].kind)>(key.kind);
        std::snprintf(out[position].name, sizeof(out[position].name), "%s", key.name);
    });
    return read && count == want;
}

// Fill `window` with entries target..target+N-1 of the sorted list. A step or a
// page from the current window costs one pass, as do both ends of the list.
template <typename Entry, std::size_t N, typename Each>
bool moveMidiWindow(std::array<Entry, N>& window,
                    int& start,
                    int& count,
                    int total,
                    int target,
                    Each&& each) {
    constexpr int kSize = static_cast<int>(N);
    target = std::max(0, std::min(target, std::max(0, total - kSize)));
    const int want = std::min(kSize, total - target);
    const int last = target + want - 1;
    bool ok = false;
    if (count > 0 && target >= start && target < start + count) {
        const Entry bound = window[target - start];
        ok = collectMidiEntries(window, want, &bound, true, true, each);
    } else if (count > 0 && last >= start && last < start + count) {
        const Entry bound = window[last - start];
        ok = collectMidiEntries(window, want, &bound, true, false, each);
    } else if (target > 0 && target + want == total) {
        ok = collectMidiEntries(window, want, static_cast<const Entry*>(nullptr),
                                true, false, each);
    } else {
        ok = collectMidiEntries(window, std::min(kSize, total),
                                static_cast<const Entry*>(nullptr), true, true, each);
        int at = 0;
        while (ok && at != target) {
            const int step = std::min(kSize - 1, target - at);
            const Entry bound = window[step];
            at += step;
            ok = collectMidiEntries(window, std::min(kSize, total - at), &bound,
                                    true, true, each);
        }
    }
    start = target;
    count = ok ? want : 0;
    return ok;
}

}  // namespace GroovePuterUi

#endif  // GROOVEPUTER_UI_MIDI_DIRECTORY_WINDOW_H
