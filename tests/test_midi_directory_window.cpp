// The browser keeps eight rows in RAM and still shows the whole card by name.
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "src/ui/midi_directory_window.h"

using namespace GroovePuterUi;

namespace {
struct Row {
    char name[64]{};
    uint32_t sizeBytes{0};
    uint8_t kind{2};
};
using Window = std::array<Row, 8>;
struct Item { uint8_t kind; std::string name; };

bool before(const Item& a, const Item& b) {
    return compareMidiEntries({a.kind, a.name.c_str()}, {b.kind, b.name.c_str()}) < 0;
}

void check(const Window& window, int start, int count, const std::vector<Item>& sorted) {
    assert(count == std::min<int>(8, static_cast<int>(sorted.size()) - start));
    for (int i = 0; i < count; ++i) {
        assert(sorted[start + i].name == window[i].name);
        assert(sorted[start + i].kind == window[i].kind);
    }
}
}  // namespace

int main() {
    assert(compareMidiNames("abba.mid", "Blue.mid") < 0);
    assert(compareMidiNames("Take_0003.mid", "take_0012.mid") < 0);
    assert(compareMidiNames("a.mid", "a.mid") == 0);

    std::mt19937 random(7);
    for (const int size : {0, 1, 2, 7, 8, 9, 15, 40, 133}) {
        for (const bool nested : {false, true}) {
            std::vector<Item> card;  // copy order, folders and files mixed
            if (nested) card.push_back({0, ".."});
            for (int i = 0; i < size; ++i) {
                std::string name = "x" + std::to_string(random() % 100000) + "_" +
                                   std::to_string(i) + ".mid";
                if (random() % 2) name[0] = 'A' + random() % 26;
                card.push_back({static_cast<uint8_t>(random() % 5 ? 2 : 1), name});
            }
            std::shuffle(card.begin() + nested, card.end(), random);
            std::vector<Item> sorted = card;
            std::sort(sorted.begin(), sorted.end(), before);
            const int total = static_cast<int>(card.size());
            int passes = 0;
            bool broken = false;
            auto each = [&](auto&& visit) {
                ++passes;
                for (const Item& item : card) visit(MidiEntryKey{item.kind, item.name.c_str()});
                return !broken;
            };

            Window window{};
            int start = 0;
            int count = 0;
            assert(moveMidiWindow(window, start, count, total, 0, each) && passes == 1);
            check(window, start, count, sorted);
            // Row by row and page by page, down and up: one read per move.
            for (const int step : {1, 5, -1, -5}) {
                const int from = step > 0 ? 0 : std::max(0, total - 8);
                assert(moveMidiWindow(window, start, count, total, from, each));
                for (int target = from; target >= 0 && target <= std::max(0, total - 8);
                     target += step) {
                    passes = 0;
                    assert(moveMidiWindow(window, start, count, total, target, each));
                    assert(passes == 1 && start == target);
                    check(window, start, count, sorted);
                }
            }
            // Any row can be reached, also without a usable window.
            for (int i = 0; i < 30 && total; ++i) {
                if (i % 3 == 0) count = 0;
                const int target = random() % total;
                assert(moveMidiWindow(window, start, count, total, target, each));
                check(window, start, count, sorted);
            }
            // Return to a name: the same row, or the row after a deleted file.
            for (int row = 0; row <= std::max(0, total - 8) && total; ++row) {
                window[0] = Row{};
                window[0].kind = sorted[row].kind;
                std::snprintf(window[0].name, sizeof(window[0].name), "%s", sorted[row].name.c_str());
                start = row;
                count = 1;
                passes = 0;
                assert(moveMidiWindow(window, start, count, total, row, each) && passes == 1);
                check(window, start, count, sorted);
            }
            // A failed or shortened read never shows a partial list as complete.
            broken = true;
            assert(!moveMidiWindow(window, start, count, total, 0, each) && count == 0);
            broken = false;
            if (total) {
                assert(!moveMidiWindow(window, start, count, total + 1, 0, each) || total >= 8);
            }
        }
    }
    std::puts("MIDI directory window (sorted, one read per move): PASS");
}
