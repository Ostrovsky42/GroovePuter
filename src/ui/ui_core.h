#pragma once

#ifndef GROOVEPUTER_SRC_UI_UI_CORE_H_
#define GROOVEPUTER_SRC_UI_UI_CORE_H_

#ifndef USE_RETRO_THEME
#define USE_RETRO_THEME
#endif
#ifndef USE_AMBER_THEME
#define USE_AMBER_THEME
#endif

#include <functional>
#include <memory>
#include <string>
#include <vector>

class MiniAcid;
namespace UI { struct UiViewContinuityState; }
#include "display.h"
#include "key_normalize.h"

enum EventType {
  GROOVEPUTER_NO_TYPE = 0,
  GROOVEPUTER_KEY_DOWN,
  GROOVEPUTER_MOUSE_MOVE,
  GROOVEPUTER_MOUSE_DOWN,
  GROOVEPUTER_MOUSE_UP,
  GROOVEPUTER_MOUSE_DRAG,
  GROOVEPUTER_MOUSE_SCROLL,
  GROOVEPUTER_APPLICATION_EVENT,
  GROOVEPUTER_KEY_UP,
};

enum ApplicationEventType {
  GROOVEPUTER_APP_EVENT_NONE = 0,
  GROOVEPUTER_APP_EVENT_COPY,
  GROOVEPUTER_APP_EVENT_PASTE,
  GROOVEPUTER_APP_EVENT_CUT,
  GROOVEPUTER_APP_EVENT_UNDO,

  GROOVEPUTER_APP_EVENT_TOGGLE_SONG_MODE,
  GROOVEPUTER_APP_EVENT_SAVE_SCENE,
  
  GROOVEPUTER_APP_EVENT_START_RECORDING,
  GROOVEPUTER_APP_EVENT_STOP_RECORDING,

  GROOVEPUTER_APP_EVENT_MULTIPAGE_DOWN,
  GROOVEPUTER_APP_EVENT_MULTIPAGE_UP,

  GROOVEPUTER_APP_EVENT_TOGGLE_MODE,
  GROOVEPUTER_APP_EVENT_OPEN_GENRE,
  GROOVEPUTER_APP_EVENT_SET_VISUAL_STYLE,

  // External keyboard note offered to the active page first (step entry): x = MIDI note,
  // y = velocity, 0 = note off. A page that does not consume it lets PERFORM play the note.
  GROOVEPUTER_APP_EVENT_EXTERNAL_NOTE,
  // External keyboard pitch button: x = -1 / +1. The active page may use it (cursor) before PERFORM.
  GROOVEPUTER_APP_EVENT_EXTERNAL_NUDGE,
  // External keyboard Mod button press: the active page may use it (notes tab: delete).
  GROOVEPUTER_APP_EVENT_EXTERNAL_MOD,
  // External keyboard gesture Sustain held + Mod: clear the whole melody on the notes tab.
  GROOVEPUTER_APP_EVENT_EXTERNAL_CLEAR,
  // Cardputer Opt key (one key for Alt+R): a synth page switches its source
  // STEPS <-> MELODY, from any tab.
  GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE,
  // Cardputer Aa (Shift) tapped alone: the Melody editor steps its grid
  // (G there generates, as everywhere; Ctrl+G is the same grid step for SDL).
  GROOVEPUTER_APP_EVENT_CYCLE_GRID,
};

enum class GrooveboxStyle { MINIMAL, MINIMAL_DARK, RETRO_CLASSIC, AMBER };
using VisualStyle = GrooveboxStyle;

enum MouseButtonType {
  MOUSE_BUTTON_NONE = 0,
  MOUSE_BUTTON_LEFT,
  MOUSE_BUTTON_MIDDLE,
  MOUSE_BUTTON_RIGHT,
};

struct UIEvent {
  EventType event_type = GROOVEPUTER_NO_TYPE;
  KeyScanCode scancode = GROOVEPUTER_NO_SCANCODE;
  ApplicationEventType app_event_type = GROOVEPUTER_APP_EVENT_NONE;
  char key = 0;
  bool alt = false;
  bool ctrl = false;
  bool shift = false;
  bool meta = false;
  bool repeat = false;
  int x = 0;
  int y = 0;
  int dx = 0;
  int dy = 0;
  int wheel_dx = 0;
  int wheel_dy = 0;
  MouseButtonType button = MOUSE_BUTTON_NONE;
};

class Point {
  public:
    int x = 0;
    int y = 0;
};

class Rect {
  public:
    Rect() = default;
    Rect(int x_, int y_, int w_, int h_) : x(x_), y(y_), w(w_), h(h_) {}
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
  
    bool contains(Point p) const {
      return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h;
    }
};
class Frame {
  public:
    virtual ~Frame() = default;
    virtual const Rect& getBoundaries() const  { return boundaries_; }
    virtual void setBoundaries(const Rect& rect) { boundaries_ = rect; }
    int dx() const { return getBoundaries().x; }
    int dy() const { return getBoundaries().y; }
    int width() const { return getBoundaries().w; }
    int height() const { return getBoundaries().h; }
    bool contains(int x, int y) const { return boundaries_.contains(Point{x, y}); }

    virtual void draw(IGfx& gfx) = 0;
  private:
    Rect boundaries_;
};

class EventHandler {
  public:
    virtual bool handleEvent(UIEvent& ui_event) = 0;
    virtual ~EventHandler() = default;
};

class Component : public Frame, public EventHandler {
 public:
  bool handleEvent(UIEvent& ui_event) override { (void)ui_event; return false; }
  virtual bool isFocusable() const { return false; }
  virtual bool isFocused() const { return false; }
  virtual void setFocused(bool focused) { (void)focused; }
  virtual ~Component() = default;
};

class FocusableComponent : public Component {
 public:
  bool isFocusable() const override { return focusable_; }
  void setFocusable(bool focusable) { focusable_ = focusable; }
  bool isFocused() const override { return focused_; }
  void setFocused(bool focused) override { focused_ = focused; }

 private:
  bool focusable_ = true;
  bool focused_ = false;
};

class Container : public EventHandler, public Frame {
 public:
  void addChild(std::shared_ptr<Component> child) {
    children_.push_back(child);
    if (focus_index_ < 0) {
      if (child->isFocusable()) {
        focus_index_ = static_cast<int>(children_.size()) - 1;
        child->setFocused(true);
      }
    }
  }

  const std::vector<std::shared_ptr<Component>>& getChildren() const {
    return children_;
  }

  void focusNext() { moveFocus(1); }
  void focusPrev() { moveFocus(-1); }

  Component* focusedChild() const {
    if (focus_index_ < 0 ||
        focus_index_ >= static_cast<int>(children_.size())) {
      return nullptr;
    }
    return children_[focus_index_].get();
  }

  bool handleEvent(UIEvent& ui_event) override {
    if (isMouseEvent(ui_event.event_type)) {
      return handleMouseEvent(ui_event);
    }

    Component* focused = focusedChild();
    if (focused) {
      if (focused->handleEvent(ui_event)) {
        return true;
      }
    }
    for (auto& child : children_) {
      if (child.get() == focused) {
        continue;
      }
      if (child->handleEvent(ui_event)) {
        return true;
      }
    }
    return false;
  }

  void draw(IGfx& gfx) override {
    for (auto& child : children_) {
      child->draw(gfx);
    }
  }

 private:
  static bool isMouseEvent(EventType type) {
    switch (type) {
      case GROOVEPUTER_MOUSE_MOVE:
      case GROOVEPUTER_MOUSE_DOWN:
      case GROOVEPUTER_MOUSE_UP:
      case GROOVEPUTER_MOUSE_DRAG:
      case GROOVEPUTER_MOUSE_SCROLL:
        return true;
      default:
        return false;
    }
  }

  Component* childAt(int x, int y) {
    for (int i = static_cast<int>(children_.size()) - 1; i >= 0; --i) {
      if (children_[i]->contains(x, y)) {
        return children_[i].get();
      }
    }
    return nullptr;
  }

  bool handleMouseEvent(UIEvent& ui_event) {
    if (ui_event.event_type == GROOVEPUTER_MOUSE_DOWN) {
      Component* target = childAt(ui_event.x, ui_event.y);
      if (target && target->isFocusable()) {
        setFocusIndex(indexOf(target));
      }
      if (target && target->handleEvent(ui_event)) {
        mouse_capture_ = target;
        return true;
      }
      mouse_capture_ = nullptr;
      return target != nullptr;
    }

    if (ui_event.event_type == GROOVEPUTER_MOUSE_UP) {
      Component* target = mouse_capture_ ? mouse_capture_ : childAt(ui_event.x, ui_event.y);
      bool handled = target ? target->handleEvent(ui_event) : false;
      mouse_capture_ = nullptr;
      return handled;
    }

    if (ui_event.event_type == GROOVEPUTER_MOUSE_DRAG) {
      Component* target = mouse_capture_ ? mouse_capture_ : childAt(ui_event.x, ui_event.y);
      if (target) {
        if (target->handleEvent(ui_event)) {
          return true;
        }
      }
      return mouse_capture_ != nullptr;
    }

    if (ui_event.event_type == GROOVEPUTER_MOUSE_MOVE || ui_event.event_type == GROOVEPUTER_MOUSE_SCROLL) {
      Component* target = childAt(ui_event.x, ui_event.y);
      if (target && target->handleEvent(ui_event)) {
        return true;
      }
      return false;
    }

    return false;
  }

  int indexOf(Component* target) const {
    for (int i = 0; i < static_cast<int>(children_.size()); ++i) {
      if (children_[i].get() == target) {
        return i;
      }
    }
    return -1;
  }

  void setFocusIndex(int index) {
    if (index == focus_index_) {
      return;
    }
    if (Component* prev = focusedChild()) {
      prev->setFocused(false);
    }
    focus_index_ = index;
    if (Component* next = focusedChild()) {
      next->setFocused(true);
    }
  }

  void moveFocus(int delta) {
    if (children_.empty()) {
      return;
    }
    int index = focus_index_;
    int count = static_cast<int>(children_.size());
    for (int i = 0; i < count; ++i) {
      index += delta;
      if (index < 0) {
        index = count - 1;
      } else if (index >= count) {
        index = 0;
      }
      if (children_[index]->isFocusable()) {
        setFocusIndex(index);
        return;
      }
    }
  }

  std::vector<std::shared_ptr<Component>> children_;
  int focus_index_ = -1;
  Component* mouse_capture_ = nullptr;
};

class MultiPageHelpDialog;
class IPage : public Container {
 public:
  virtual const std::string& getTitle() const = 0;
  virtual void setVisualStyle(VisualStyle style) { (void)style; }
  virtual std::unique_ptr<MultiPageHelpDialog> getHelpDialog();

  virtual ~IPage() = default;
  virtual bool fullScreenRollVisible() const { return false; }

  virtual bool handleEvent(UIEvent& ui_event) = 0;
  void draw(IGfx& gfx) override {
      drawHeader(gfx);
      drawContent(gfx);
      drawFooter(gfx);
  }

  virtual void drawHeader(IGfx& gfx) { (void)gfx; }
  virtual void drawContent(IGfx& gfx) { (void)gfx; }
  virtual void drawFooter(IGfx& gfx) { (void)gfx; }

  bool hasPageRequest() const { return requestedPage_ >= 0; }
  int getRequestedPage() const { return requestedPage_; }
  int getRequestedContext() const { return requestedContext_; }
  void clearPageRequest() { requestedPage_ = -1; requestedContext_ = -1; }

  virtual void onEnter(int context) { (void)context; }
  virtual void onExit() {}
  virtual void tick() {}
  // A page with a live edit can include a global mute in its Undo receipt.
  virtual bool recordTrackMute() { return false; }
  // True while the page is typing a name. Alt/Fn+digit then neither jumps pages
  // nor opens TEMPO: the display swallows the digit, so the typed text survives.
  virtual bool capturesTextEntry() const { return false; }
  // Modified keys never auto-repeat (a held Alt+Enter or Ctrl+Z must not fire
  // twice). A page whose Alt+Up/Down only scrolls its view opts in here.
  virtual bool repeatsAltVertical() const { return false; }
  // A modal page (NOTE SETTINGS) owns [ and ]: the display must not switch
  // pages or views for them while it is open.
  virtual bool ownsBracketKeys() const { return false; }
  // Prefix of the help line to open Alt+H at; nullptr opens at the top.
  virtual const char* helpAnchor() const { return nullptr; }
  virtual void setContext(int context) { onEnter(context); }
  virtual void captureViewContinuity(UI::UiViewContinuityState& state) const {
    (void)state;
  }
  virtual void restoreViewContinuity(const UI::UiViewContinuityState& state) {
    (void)state;
  }

 protected:
  void requestPageTransition(int pageIndex, int context = 0) {
      requestedPage_ = pageIndex;
      requestedContext_ = context;
  }

 private:
  int requestedPage_ = -1;
  int requestedContext_ = -1;
};

class MultiPage : public IPage {
 public:
  void addPage(std::shared_ptr<Container> page) {
    pages_.push_back(page);
    if (active_index_ < 0) {
      active_index_ = 0;
    }
  }

  int pageCount() const { return static_cast<int>(pages_.size()); }
  int activePageIndex() const { return active_index_; }

  bool handleEvent(UIEvent& ui_event) override {
    if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT) {
      switch (ui_event.app_event_type) {
        case GROOVEPUTER_APP_EVENT_MULTIPAGE_DOWN:
          return stepActivePage(1);
        case GROOVEPUTER_APP_EVENT_MULTIPAGE_UP:
          return stepActivePage(-1);
        default:
          break;
      }
    }
    Container* active = activePage();
    if (!active) return false;
    active->setBoundaries(getBoundaries());
    return active->handleEvent(ui_event);
  }

  void draw(IGfx& gfx) override {
    Container* active = activePage();
    if (!active) return;
    active->setBoundaries(getBoundaries());
    active->draw(gfx);
  }

 protected:
  bool setActivePageIndex(int index) {
    int count = static_cast<int>(pages_.size());
    if (count <= 0) return false;
    if (index < 0) index = 0;
    if (index >= count) index = count - 1;
    if (index == active_index_) return true;
    active_index_ = index;
    return true;
  }

  bool stepActivePage(int delta) {
    int count = static_cast<int>(pages_.size());
    if (count <= 0) return false;
    if (count == 1) return true;
    int next = active_index_;
    if (next < 0) next = 0;
    next = (next + delta) % count;
    if (next < 0) next += count;
    active_index_ = next;
    return true;
  }

  Container* activePage() const {
    if (active_index_ < 0 ||
        active_index_ >= static_cast<int>(pages_.size())) {
      return nullptr;
    }
    return pages_[active_index_].get();
  }

  std::shared_ptr<Container> getPagePtr(int index) const {
      if (index < 0 || index >= static_cast<int>(pages_.size())) return nullptr;
      return pages_[index];
  }

 private:
  std::vector<std::shared_ptr<Container>> pages_;
  int active_index_ = -1;
};

typedef void (*AudioGuardLockFn)(void*);

struct AudioGuard {
  AudioGuardLockFn lock = nullptr;
  AudioGuardLockFn unlock = nullptr;
  void* context = nullptr;

  template <typename F>
  void operator()(F&& fn) const {
    if (lock) lock(context);
    fn();
    if (unlock) unlock(context);
  }

  explicit operator bool() const { return lock != nullptr && unlock != nullptr; }
};

#endif  // GROOVEPUTER_SRC_UI_UI_CORE_H_
