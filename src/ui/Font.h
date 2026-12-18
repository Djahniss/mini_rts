#pragma once

#include <SDL2/SDL.h>
#include <string>

namespace Draw {

void rect(SDL_Renderer* r, int x, int y, int w, int h, int R, int G, int B, int A = 255);
void frame(SDL_Renderer* r, int x, int y, int w, int h, int R, int G, int B, int A = 255);
void circle(SDL_Renderer* r, int cx, int cy, int rad);
void dashedLine(SDL_Renderer* r, int x0, int y0, int x1, int y1, int dashLen, int gapLen);

// Police bitmap 5x7 (ASCII majuscules, chiffres et ponctuation basique)
int textWidth(const std::string& text, int scale);
int textHeight(int scale);
void text(SDL_Renderer* r, int x, int y, const std::string& str, int scale, int R, int G, int B, int A = 255);
void textCentered(SDL_Renderer* r, int cx, int cy, const std::string& str, int scale, int R, int G, int B, int A = 255);

}  // namespace Draw