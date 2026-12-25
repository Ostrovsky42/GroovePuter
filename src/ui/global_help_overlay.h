#pragma once

#include "ui_common.h"
#include "arrangement_style.h"
#include "display.h"
#include "ui_colors.h"
#include "ui_core.h"
#include "global_help_content.h"

#include "components/relief.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

class GlobalHelpOverlay {
public:
    GlobalHelpOverlay() = default;
    void setPageContext(int pageIndex) { page_index_ = pageIndex; }
    void setSeqtrakMode(bool enabled) { seqtrak_mode_ = enabled; }
    
    bool isVisible() const { return visible_; }
    
    void toggle(int startLine = 0) {
        visible_ = !visible_;
        if (visible_) scroll_line_ = startLine;  // Top, or the page's own section
    }
    
    void close() {
        visible_ = false;
        seqtrak_mode_ = false;
    }
    
    void draw(IGfx& gfx) {
        if (!visible_) return;
        
        int w = gfx.width();
        int h = gfx.height();
        
        // Fullscreen dark overlay
        gfx.fillRect(0, 0, w, h, UI::arrangementStyle().background);
        
        // Title bar
        int title_h = 14;
        UI::drawShellBand(gfx, 0, 0, w, title_h, true);
        gfx.setTextColor(UI::arrangementStyle().ink);
        char title[48];
        std::snprintf(title, sizeof(title), "HELP: %s",
                      seqtrak_mode_ ? "SEQTRAK" : HelpContent::pageTitle(page_index_));
        gfx.drawText(4, 3, title);
        gfx.setTextColor(UI::arrangementStyle().text);
        gfx.drawText(w - 4 - gfx.textWidth("ESC BACK"), 3, "ESC BACK");
        gfx.setTextColor(UI::arrangementStyle().secondary);
        gfx.drawText(w - 4 - gfx.textWidth("ESC BACK"), 3, "ESC");
        
        // Content area
        int content_y = title_h + 2;
        int content_h = h - content_y - 2;
        int line_h = gfx.fontHeight() + 2;
        if (line_h < 10) line_h = 10;
        
        int visible_lines = content_h / line_h;
        int total_lines = seqtrak_mode_
            ? HelpContent::getSeqtrakTotalLines()
            : HelpContent::getTotalLines(page_index_);
        
        // Clamp scroll
        int max_scroll = total_lines - visible_lines;
        if (max_scroll < 0) max_scroll = 0;
        if (scroll_line_ > max_scroll) scroll_line_ = max_scroll;
        if (scroll_line_ < 0) scroll_line_ = 0;
        
        // Draw lines
        int y = content_y;
        for (int i = 0; i < visible_lines && (scroll_line_ + i) < total_lines; i++) {
            const char* line = seqtrak_mode_
                ? HelpContent::getSeqtrakLine(scroll_line_ + i)
                : HelpContent::getLine(page_index_, scroll_line_ + i);
            if (!line) continue;
            
            drawLine(gfx, y, w - 8, line);
            y += line_h;
        }
        
        // Scrollbar
        if (total_lines > visible_lines) {
            int bar_x = w - 4;
            int bar_h = content_h;
            int thumb_h = (visible_lines * bar_h) / total_lines;
            if (thumb_h < 8) thumb_h = 8;
            int thumb_y = content_y + (scroll_line_ * (bar_h - thumb_h)) / max_scroll;
            
            gfx.drawLine(bar_x, content_y, bar_x, content_y + bar_h - 1, UI::arrangementStyle().rule);
            gfx.fillRect(bar_x - 1, thumb_y, 3, thumb_h, UI::arrangementStyle().secondary);
        }
        
        gfx.setTextColor(UI::arrangementStyle().text);
    }
    
    bool handleEvent(UIEvent& event) {
        if (!visible_) return false;
        
        if (event.event_type != GROOVEPUTER_KEY_DOWN) return false;
        
        // Close on Escape or the same Alt+H shortcut used to open help
        if (event.scancode == GROOVEPUTER_ESCAPE || event.key == 0x1B) {
            close();
            return true;
        }
        
        if (event.alt && (event.key == 'h' || event.key == 'H')) {
            close();
            return true;
        }
        
        // Scroll
        int scroll_step = 1;
        
        switch (event.scancode) {
            case GROOVEPUTER_UP:
                scroll_line_ -= scroll_step;
                if (scroll_line_ < 0) scroll_line_ = 0;
                return true;
                
            case GROOVEPUTER_DOWN:
                scroll_line_ += scroll_step;
                return true;
                
            case GROOVEPUTER_LEFT:
                scroll_line_ = 0;  // Go to top
                return true;
                
            case GROOVEPUTER_RIGHT:
                scroll_line_ = seqtrak_mode_
                    ? HelpContent::getSeqtrakTotalLines()
                    : HelpContent::getTotalLines(page_index_);  // Go to bottom
                return true;
                
            default:
                break;
        }
        
        // Consume all other keys while help is open
        return true;
    }
    
private:
    static bool isSection(const char* line) {
        return !std::strncmp(line, "===", 3) || !std::strncmp(line, "---", 3);
    }
    // Length of the keys at the start of a line, 0 for plain text.
    static int keyLength(const char* line) {
        if (line[0] == ' ') return 0;
        if (const char* gap = std::strstr(line, "  ")) return int(gap - line);
        const int word = int(std::strcspn(line, " "));
        return std::memchr(line, '+', word) && line[word] ? word : 0;
    }
    // "=== TITLE ===" is a header chip; "Key   what it does" shows the key apart.
    static void drawLine(IGfx& gfx, int y, int w, const char* line) {
        const auto p = UI::arrangementStyle();
        char part[48];
        const auto copy = [&](const char* from, int n) {
            n = std::clamp<int>(n, 0, sizeof(part) - 1);
            std::memcpy(part, from, n);
            part[n] = '\0';
        };
        if (isSection(line)) {
            const char* from = line + 3 + std::strspn(line + 3, " ");
            int n = int(std::strlen(from));
            while (n > 0 && (from[n - 1] == ' ' || from[n - 1] == line[0])) --n;
            copy(from, n);
            const int chip = gfx.textWidth(part) + 8;
            Relief::raised(gfx, 2, y - 1, chip, 9, p.chip);
            gfx.fillRect(2 + chip, y + 3, std::max(0, w - chip - 2), 1, p.rule);
            gfx.setTextColor(p.chipText);
            gfx.drawText(6, y, part);
            return;
        }
        const int keys = keyLength(line);
        // CLEAN has one bright ink: there the explanation steps back instead.
        gfx.setTextColor(p.ink.color24() == p.cursor.color24() ? p.secondary : p.text);
        if (keys) {
            const int rest = keys + int(std::strspn(line + keys, " "));
            copy(line, rest);
            gfx.drawText(4 + gfx.textWidth(part), y, line + rest);
            copy(line, keys);
            gfx.setTextColor(p.track(0));
            gfx.drawText(4, y, part);
        } else {
            gfx.setTextColor(p.secondary);
            gfx.drawText(4, y, line);
        }
    }

    bool visible_ = false;
    bool seqtrak_mode_ = false;
    int scroll_line_ = 0;
    int page_index_ = -1;
};
