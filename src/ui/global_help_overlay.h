#pragma once
#include "arrangement_style.h"

#include "display.h"
#include "ui_colors.h"
#include "ui_core.h"
#include "global_help_content.h"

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
        
        const auto p = UI::arrangementStyle();
        const int w = gfx.width(), h = gfx.height();
        gfx.setFont(GfxFont::kFont5x7);
        gfx.fillRect(0, 0, w, h, p.background);
        gfx.setTextColor(p.text);
        char title[48];
        std::snprintf(title, sizeof(title), "HELP: %s  ESC/ALT+H",
                      seqtrak_mode_ ? "SEQTRAK" : HelpContent::pageTitle(page_index_));
        gfx.drawText((w - gfx.textWidth(title)) / 2, 2, title);
        gfx.drawLine(3, 12, w - 4, 12, p.divider);

        // Nine rows at 240 x 135. Reserve the last column for the scroll thumb.
        const int top = 15, bottom = h - 13;
        const int pitch = gfx.fontHeight() + 4;
        const int rows = (bottom - top + 2) / pitch;
        visible_rows_ = rows;
        const int total = lineCount();
        const int last = total > rows ? total - rows : 0;
        if (scroll_line_ > last) scroll_line_ = last;
        if (scroll_line_ < 0) scroll_line_ = 0;

        for (int i = 0; i < rows && scroll_line_ + i < total; ++i) {
            const char* text = line(scroll_line_ + i);
            const int y = top + i * pitch;
            if (section(text)) {
                // The delimiters remain in the index used by page anchors.
                char label[39];
                const bool marked = text[0] == '=' || text[0] == '-';
                const int len = static_cast<int>(std::strlen(text));
                std::snprintf(label, sizeof(label), "%.*s", marked ? len - 8 : len,
                              text + (marked ? 4 : 0));
                gfx.fillRect(2, y - 1, w - 10, pitch - 1, p.chip);
                gfx.setTextColor(p.chipText);
                gfx.drawText(5, y + 1, label);
            } else {
                // Separate aligned shortcut labels without breaking long names.
                if (std::strlen(text) > 12 && text[0] != ' ' &&
                    text[10] == ' ' && text[11] == ' ' && text[12] != ' ') {
                    char key[11];
                    std::memcpy(key, text, 10);
                    int end = 10;
                    while (end && key[end - 1] == ' ') --end;
                    key[end] = '\0';
                    gfx.setTextColor(p.cursor);
                    gfx.drawText(4, y + 1, key);
                    gfx.drawLine(70, y + 1, 70, y + 7, p.rule);
                    gfx.setTextColor(p.text);
                    gfx.drawText(76, y + 1, text + 12);
                } else {
                    gfx.setTextColor(p.text);
                    gfx.drawText(4, y + 1, text);
                }
            }
        }

        if (last > 0) {
            const int height = bottom - top;
            const int scaled = rows * height / total;
            const int thumb = scaled < 8 ? 8 : scaled;
            const int y = top + scroll_line_ * (height - thumb) / last;
            gfx.drawLine(w - 4, top, w - 4, bottom - 1, p.rule);
            gfx.fillRect(w - 5, y, 3, thumb, p.secondary);
        }

        gfx.drawLine(3, bottom, w - 4, bottom, p.divider);
        gfx.setTextColor(p.secondary);
        gfx.drawText(4, bottom + 3, "U/D Scroll  L/R Ends  Tab Next");
        char position[24];
        std::snprintf(position, sizeof(position), "%d/%d", scroll_line_ + 1, total);
        gfx.setTextColor(p.text);
        gfx.drawText(w - 4 - gfx.textWidth(position), bottom + 3, position);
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
        
        if (!event.alt && !event.ctrl && !event.meta &&
            (event.key == '\t' || event.scancode == GROOVEPUTER_TAB)) {
            if (!event.repeat) {
                // A short final section shares the last full view. Once the
                // end is visible, wrap instead of seeking the same header.
                const int total = lineCount();
                int next = scroll_line_ + visible_rows_ >= total ? 0 : scroll_line_ + 1;
                while (next < total && !section(line(next))) ++next;
                scroll_line_ = next < total ? next : 0;
            }
            return true;
        }

        constexpr int scroll_step = 1;
        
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
                scroll_line_ = lineCount();  // Bottom is clamped to the last full view.
                return true;
                
            default:
                break;
        }
        
        // Consume all other keys while help is open
        return true;
    }
    
private:
    int lineCount() const {
        return seqtrak_mode_ ? HelpContent::getSeqtrakTotalLines()
                             : HelpContent::getTotalLines(page_index_);
    }
    const char* line(int index) const {
        return seqtrak_mode_ ? HelpContent::getSeqtrakLine(index)
                             : HelpContent::getLine(page_index_, index);
    }
    static bool section(const char* text) {
        return std::strncmp(text, "=== ", 4) == 0 || std::strncmp(text, "--- ", 4) == 0 ||
               std::strcmp(text, "HUB MIDI") == 0;
    }

    bool visible_ = false;
    bool seqtrak_mode_ = false;
    int scroll_line_ = 0;
    int visible_rows_ = 9;
    int page_index_ = -1;
};
