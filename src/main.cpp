#include "ui/Audio.h"
#include "ui/Renderer.h"

#include <SDL.h>
#include <algorithm>
#include <cstdint>

int main(int, char**) {
  if (SDL_Init(SDL_INIT_VIDEO) != 0) return 1;

  SDL_Window* win = SDL_CreateWindow(
      "MINI RTS",
      SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
      Balance::SCREEN_W, Balance::SCREEN_H,
      SDL_WINDOW_SHOWN | SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_FULLSCREEN_DESKTOP);
  if (!win) {
    SDL_Quit();
    return 1;
  }

  SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
  if (!ren) {
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 1;
  }
  if (SDL_RenderSetLogicalSize(ren, Balance::SCREEN_W, Balance::SCREEN_H) != 0) {
    SDL_LogError(SDL_LOG_CATEGORY_RENDER, "Unable to set renderer logical size: %s", SDL_GetError());
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 1;
  }

  Audio::init();

  World world;
  UIState ui;
  ui.fullscreen = true;
  ui.windowedBoundsSaved = true;
  ui.windowedX = SDL_WINDOWPOS_CENTERED;
  ui.windowedY = SDL_WINDOWPOS_CENTERED;
  ui.windowedW = Balance::SCREEN_W;
  ui.windowedH = Balance::SCREEN_H;
  world.reset();
  Input::resetForNewGame(world, ui);

  bool running = true;
  uint64_t last = SDL_GetPerformanceCounter();
  const double freq = static_cast<double>(SDL_GetPerformanceFrequency());

  while (running) {
    uint64_t now = SDL_GetPerformanceCounter();
    float dt = static_cast<float>(static_cast<double>(now - last) / freq);
    last = now;
    dt = std::min(dt, 0.05f);

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
      if (ev.type == SDL_QUIT) {
        running = false;
      } else if (ev.type == SDL_KEYDOWN) {
        Input::handleKeyDown(ev.key, world, ui);
      } else if (ev.type == SDL_MOUSEBUTTONDOWN) {
        Input::handleMouseDown(ev.button, world, ui, win, running);
      } else if (ev.type == SDL_MOUSEBUTTONUP) {
        Input::handleMouseUp(ev.button, world, ui);
      } else if (ev.type == SDL_MOUSEMOTION) {
        Input::handleMouseMotion(ev.motion.x, ev.motion.y, ui);
      } else if (ev.type == SDL_MOUSEWHEEL) {
        Input::handleMouseWheel(ev.wheel, ui);
      }
    }

    Input::updateCamera(ui, dt);
    if (ui.screen == ScreenState::Playing) {
      world.update(dt);
      Input::pruneSelection(world, ui);
    }

    Audio::flushWorld(world, ui.cam, ui.zoom, ui.screen == ScreenState::Paused);

    Renderer::render(ren, world, ui);
    SDL_RenderPresent(ren);
  }

  Audio::shutdown();
  SDL_DestroyRenderer(ren);
  SDL_DestroyWindow(win);
  SDL_Quit();
  return 0;
}