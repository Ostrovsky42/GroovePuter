#pragma once
#include "platform_sdl/sdl_display.h"
#include <cassert>
#include <string>
#include <vector>

class Screen final : public SDLDisplay {
 public:
  Screen() : SDLDisplay(240, 135) {}
  struct Box { int x, y, w, h; };
  std::string text;
  std::vector<Box> boxes;  // every drawText, for position checks
  void drawText(int x, int y, const char* t) override {
    assert(x >= 0 && y >= 0 && x + textWidth(t) <= 240 && y + fontHeight() <= 135);
    boxes.push_back({x, y, textWidth(t), fontHeight()});
    text += t;
    text += '\n';
    SDLDisplay::drawText(x, y, t);
  }
  void capture(const std::string& path) {
    auto* renderer = SDL_GetRenderer(SDL_GetWindowFromID(1));
    assert(renderer && SDL_GetRenderTarget(renderer));
    auto* surface = SDL_CreateRGBSurfaceWithFormat(0, 240, 135, 32, SDL_PIXELFORMAT_ARGB8888);
    assert(surface);
    assert(SDL_RenderReadPixels(renderer, nullptr, surface->format->format, surface->pixels,
                                surface->pitch) == 0);
    assert(SDL_SaveBMP(surface, path.c_str()) == 0);
    SDL_FreeSurface(surface);
  }
};
