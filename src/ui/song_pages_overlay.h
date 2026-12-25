#pragma once

#include "arrangement_style.h"
#include "components/relief.h"
#include "display.h"
#include "src/audio/song_page_manager.h"
#include "ui_common.h"
#include "ui_input.h"

#include <algorithm>
#include <cstdio>

// PAGES (Alt+I): the 16 pages of Patterns, what each holds and where the Song
// uses it. Opened on a SONG cell it puts an address into that cell.
// Exists only while it is open. Included by miniacid_display.cpp alone.
class SongPagesOverlay {
 public:
  struct Cell {  // the SONG cell under the cursor; track < 0: none
    int row = 0, track = -1, pattern = -1;
  };
  enum class Request : uint8_t { None, Close, OpenPage, OpenPattern, Put, Copy, Clear };

  SongPagesOverlay(int openPage, const Cell& cell)
      : cell_(cell), page_(openPage), slots_(cell.track >= 0), track_(std::max(0, cell.track)) {
    if (cell.track >= 0 && cell.pattern >= 0) {
      page_ = songPatternPage(cell.pattern);
      slot_ = cell.pattern % kPatternsPerPage;
    }
  }

  bool linking() const { return cell_.track >= 0; }
  const Cell& cell() const { return cell_; }
  int page() const { return page_; }
  bool copying() const { return ask_ == Ask::Copy; }
  bool slotCursor() const { return slots_; }
  int copySource() const { return from_; }
  int track() const { return track_; }
  int slot() const { return slot_; }
  int pattern() const { return page_ * kPatternsPerPage + slot_; }

  // Reads one page of the card per call at most.
  void service(MiniAcid& engine) { SongPages::refreshCatalog(engine, catalog_, page_); }

  // The copy or the emptied page is what the cursor stays on.
  void finishDialog() { ask_ = Ask::None; slots_ = false; }

  Request handleEvent(const UIEvent& e, MiniAcid& engine) {
    const char key = e.key >= 'A' && e.key <= 'Z' ? char(e.key + 32) : e.key;
    const bool plain = !e.alt && !e.ctrl && !e.meta;
    if (e.alt && !e.ctrl && !e.meta && (key == 'i' || e.scancode == GROOVEPUTER_I))
      return e.repeat ? Request::None : Request::Close;
    if (UIInput::isBack(e) || key == '`') {
      if (e.repeat) return Request::None;
      if (ask_ == Ask::None) return Request::Close;
      if (ask_ == Ask::Copy) page_ = from_;
      ask_ = Ask::None;
      return Request::None;
    }
    if (!plain) return Request::None;
    const int open = engine.currentPageIndex();
    if (UIInput::isConfirm(e)) {
      if (e.repeat) return Request::None;
      if (ask_ == Ask::Copy) return Request::Copy;
      if (ask_ == Ask::Clear) return Request::Clear;
      if (!slots_) return Request::OpenPage;
      return linking() ? Request::Put : Request::OpenPattern;
    }
    if (ask_ == Ask::Clear) return Request::None;
    if (UIInput::isTab(e)) {
      if (ask_ == Ask::None && !e.repeat) slots_ = !slots_;
      return Request::None;
    }
    if (UIInput::navCode(e)) {
      move(e);
      return Request::None;
    }
    if (slots_ || ask_ != Ask::None || e.repeat) return Request::None;
    if (key != 'c' && key != 'x') return Request::None;
    if (!(catalog_.known >> page_ & 1) && page_ != open) return Request::None;  // not read yet
    if (!catalog_.content[page_].any()) {
      UI::showToast("PAGE IS EMPTY", 900);
    } else if (key == 'x') {
      if (page_ == open) UI::showToast("THIS PAGE IS OPEN", 1100);
      else ask_ = Ask::Clear;
    } else {
      int target = -1;
      for (int i = 1; i < kMaxPages && target < 0; ++i) {
        const int page = (page_ + i) % kMaxPages;
        if (free(page, open)) target = page;
      }
      if (target < 0) {
        UI::showToast("NO EMPTY PAGE", 1100);
      } else {
        from_ = page_;
        page_ = target;
        ask_ = Ask::Copy;
      }
    }
    return Request::None;
  }

  void draw(IGfx& gfx, const MiniAcid& engine) const {
    const auto p = UI::arrangementStyle();
    const Scene& scene = engine.sceneManager().currentScene();
    const int open = engine.currentPageIndex(), song = engine.activeSongSlot();
    char line[48];
    const auto text = [&](int x, int y, const char* s, IGfxColor c) {
      gfx.setTextColor(c);
      gfx.drawText(x, y, s);
    };
    UI::publishPanel(linking() ? UI::Panel::PageLink : UI::Panel::Pages);
    gfx.setFont(GfxFont::kFont5x7);
    gfx.fillRect(0, 16, 240, 103, p.background);

    SongPages::PageUse use;
    for (int i = 0; i < kMaxPages; ++i) {
      const int x = 3 + (i % 8) * 29 + (i % 8 >= 4 ? 2 : 0), y = 20 + (i / 8) * 21;
      const auto here = SongPages::pageUse(scene, i, song);
      if (i == page_) use = here;
      const auto& content = catalog_.content[i];
      const bool any = content.any(), bad = missing(i, open, here);
      if (any || here.any()) Relief::raised(gfx, x, y, 27, 19, any ? p.cellBeat : p.cellFill);
      else Relief::sunken(gfx, x, y, 27, 19, Relief::shade(p.cellOff, 35));
      std::snprintf(line, sizeof line, "%d", i + 1);
      if (i == open) Relief::raised(gfx, x + 1, y + 1, i > 8 ? 14 : 9, 10, p.chip);
      text(x + 3, y + 2, line, i == open ? p.chipText : bad ? p.warning :
                               any || here.any() ? p.text : p.secondary);
      for (int t = 0; t < 3; ++t) {
        const int n = __builtin_popcount(content.fill[t]);
        if (n) gfx.fillRect(x + 16, y + 3 + t * 4, 2 + n * 7 / 16, 3, ink(p, t));
      }
      if (here.any()) gfx.fillRect(x + 3, y + 13, 8, 2, bad ? p.warning : p.live);
      if (i != page_) continue;
      gfx.drawRect(x - 1, y - 1, 29, 21, p.cursor);
      if (!slots_) gfx.drawRect(x, y, 27, 19, p.cursor);
    }

    gfx.fillRect(3, 62, 234, 1, p.rule);
    const auto& content = catalog_.content[page_];
    std::snprintf(line, sizeof line, "PAGE %d", page_ + 1);
    text(4, 66, line, p.text);
    const char* state = page_ == open ? "OPEN" : !(catalog_.known >> page_ & 1) ? "..." :
                        catalog_.unreadable >> page_ & 1 ? "UNREADABLE" :
                        missing(page_, open, use) ? "MISSING" : content.any() ? "" : "EMPTY";
    text(54, 66, state, page_ == open ? p.live :
                        missing(page_, open, use) ? p.warning : p.secondary);
    songRows(use, line, sizeof line, "NOT IN SONG");
    text(236 - gfx.textWidth(line), 66, line, p.secondary);

    const auto cellX = [](int slot) { return 20 + slot * 13 + (slot >= 8 ? 6 : 0); };
    for (int bank = 0; bank < 2; ++bank) {
      std::snprintf(line, sizeof line, "%c", 'A' + bank);
      text(cellX(bank * 8) + 3, 77, line, p.secondary);
    }
    if (slots_ && slot_ % 8) {
      std::snprintf(line, sizeof line, "%d", slot_ % 8 + 1);
      text(cellX(slot_) + 3, 77, line, p.text);
    }
    static constexpr const char* kNames[] = {"A", "B", "DR"};
    for (int t = 0; t < 3; ++t) {
      const int y = 86 + t * 11;
      const bool off = slots_ && linking() && t != track_;
      text(4, y + 1, kNames[t], off ? p.rule : ink(p, t));
      for (int i = 0; i < kPatternsPerPage; ++i) {
        const int x = cellX(i);
        const bool full = content.fill[t] >> i & 1;
        const bool melody = t < 2 && content.melody[t] >> i & 1;
        const bool cursor = slots_ && t == track_ && i == slot_;
        if (cursor) gfx.fillRect(x, y, 11, 9, p.cursor);
        else if (full && !off) Relief::pad(gfx, x, y, 11, 9, ink(p, t));
        else Relief::sunken(gfx, x, y, 11, 9, off ? Relief::shade(p.cellOff) : p.cellOff);
        const auto mark = cursor ? p.background : off ? p.rule : p.text;
        if (melody) {
          gfx.fillRect(x + 4, y + 5, 3, 3, mark);
          gfx.fillRect(x + 6, y + 1, 1, 5, mark);
          gfx.fillRect(x + 7, y + 2, 1, 2, mark);
        } else if (full && (cursor || off)) {
          gfx.fillRect(x + 3, y + 3, 5, 3, mark);
        }
        if (use.slots[t] >> i & 1)
          gfx.fillRect(x + 1, y + 8, 9, 1, off ? p.rule : full ? p.live : p.warning);
      }
    }
    if (ask_ != Ask::None) drawDialog(gfx, p, use, open);
    hints();
  }

 private:
  enum class Ask : uint8_t { None, Copy, Clear };

  static IGfxColor ink(const UI::ArrangementStyle& p, int track) {
    return track < 2 ? p.track(track) : p.drums;
  }
  // The Song names this page, but the card does not hold it.
  bool missing(int page, int open, const SongPages::PageUse& use) const {
    return use.any() && page != open && (catalog_.known >> page & 1) &&
           (!(catalog_.stored >> page & 1) || (catalog_.unreadable >> page & 1));
  }
  bool free(int page, int open) const {
    return page != open && (catalog_.known >> page & 1) &&
           !(catalog_.unreadable >> page & 1) && !catalog_.content[page].any();
  }

  void move(const UIEvent& e) {
    const int step = UIInput::isLeft(e) ? -1 : UIInput::isRight(e) ? 1 : 0;
    const int turn = UIInput::isUp(e) ? -1 : UIInput::isDown(e) ? 1 : 0;
    if (!slots_) {
      page_ = (page_ + step + turn * 8 + kMaxPages) % kMaxPages;
    } else if (step) {
      slot_ = (slot_ + step + kPatternsPerPage) % kPatternsPerPage;
    } else if (linking()) {
      page_ = (page_ + turn + kMaxPages) % kMaxPages;
    } else {
      track_ = std::clamp(track_ + turn, 0, 2);
    }
  }

  static void songRows(const SongPages::PageUse& use, char* out, size_t size, const char* none) {
    if (!use.any()) {
      std::snprintf(out, size, "%s", use.phrase ? "IN PHRASE" : none);
      return;
    }
    int at = std::snprintf(out, size, use.rows == 1 ? "SONG ROW" : "SONG ROWS");
    for (int i = 0; i < use.rows && i < 4 && at < int(size); ++i)
      at += std::snprintf(out + at, size - at, " %d", use.firstRows[i] + 1);
    if (use.rows > 4 && at < int(size)) std::snprintf(out + at, size - at, "...");
  }

  void drawDialog(IGfx& gfx, const UI::ArrangementStyle& p, const SongPages::PageUse& use,
                  int open) const {
    const bool copy = ask_ == Ask::Copy;
    const auto& content = catalog_.content[copy ? from_ : page_];
    char line[48];
    Relief::raised(gfx, 30, 66, 180, 46, p.band);
    gfx.drawRect(30, 66, 180, 46, p.frame);
    if (copy) std::snprintf(line, sizeof line, "COPY PAGE %d TO %d", from_ + 1, page_ + 1);
    else std::snprintf(line, sizeof line, "CLEAR PAGE %d?  NO UNDO", page_ + 1);
    gfx.setTextColor(p.text);
    gfx.drawText(38, 72, line);
    const int patterns = content.patterns(), melodies = content.melodies();
    std::snprintf(line, sizeof line, "%d PATTERN%s  %d MELOD%s", patterns,
                  patterns == 1 ? "" : "S", melodies, melodies == 1 ? "Y" : "IES");
    gfx.setTextColor(p.secondary);
    gfx.drawText(38, 85, line);
    bool warn = false;
    if (copy) {
      warn = !free(page_, open);
      std::snprintf(line, sizeof line, warn ? "PAGE %d IS IN USE" : "PAGE %d IS EMPTY", page_ + 1);
    } else {
      warn = use.any() || use.phrase;
      songRows(use, line, sizeof line, "NOT IN SONG");
    }
    gfx.setTextColor(warn ? p.warning : p.secondary);
    gfx.drawText(38, 98, line);
  }

  void hints() const {
    char left[48];
    const char* right = "ESC BACK";
    if (ask_ == Ask::Copy) {
      std::snprintf(left, sizeof left, "L/R U/D TARGET  ENT COPY");
      right = "ESC CANCEL";
    } else if (ask_ == Ask::Clear) {
      std::snprintf(left, sizeof left, "ENT CLEAR");
      right = "ESC CANCEL";
    } else if (!slots_) {
      std::snprintf(left, sizeof left, "ENT OPEN  C COPY  X CLEAR");
    } else {
      char address[8];
      std::snprintf(address, sizeof address, "%d%c%d", page_ + 1, 'A' + slot_ / 8, slot_ % 8 + 1);
      if (linking())
        std::snprintf(left, sizeof left, "ENT %s IN ROW %d  TAB PAGE", address, cell_.row + 1);
      else
        std::snprintf(left, sizeof left, "ENT EDIT %s  TAB PAGE", address);
    }
    UI::publishShellInfo(left, right);
    UI::publishShellFooter(left, right);
  }

  SongPages::PageCatalog catalog_{};
  Cell cell_{};
  int page_ = 0, slot_ = 0, from_ = 0;
  bool slots_ = false;  // the cursor is on a Pattern, not on a page
  int track_ = 0;
  Ask ask_ = Ask::None;
};
