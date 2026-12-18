#include "Font.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>

namespace {

struct Glyph {
  uint8_t rows[7];
};

const Glyph& glyphFor(char raw) {
  unsigned char uc = static_cast<unsigned char>(raw);
  char c = static_cast<char>(std::toupper(uc));

  static const Glyph SPACE   = {{0b00000, 0b00000, 0b00000, 0b00000, 0b00000, 0b00000, 0b00000}};
  static const Glyph DIGITS[10] = {
      {{0b01110, 0b10001, 0b10011, 0b10101, 0b11001, 0b10001, 0b01110}},  // 0
      {{0b00100, 0b01100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}},  // 1
      {{0b01110, 0b10001, 0b00001, 0b00110, 0b01000, 0b10000, 0b11111}},  // 2
      {{0b01110, 0b10001, 0b00001, 0b00110, 0b00001, 0b10001, 0b01110}},  // 3
      {{0b00010, 0b00110, 0b01010, 0b10010, 0b11111, 0b00010, 0b00010}},  // 4
      {{0b11111, 0b10000, 0b11110, 0b00001, 0b00001, 0b10001, 0b01110}},  // 5
      {{0b01110, 0b10000, 0b11110, 0b10001, 0b10001, 0b10001, 0b01110}},  // 6
      {{0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b01000, 0b01000}},  // 7
      {{0b01110, 0b10001, 0b10001, 0b01110, 0b10001, 0b10001, 0b01110}},  // 8
      {{0b01110, 0b10001, 0b10001, 0b01111, 0b00001, 0b00001, 0b01110}},  // 9
  };
  static const Glyph LETTERS[26] = {
      {{0b01110, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}},  // A
      {{0b11110, 0b10001, 0b10001, 0b11110, 0b10001, 0b10001, 0b11110}},  // B
      {{0b01110, 0b10001, 0b10000, 0b10000, 0b10000, 0b10001, 0b01110}},  // C
      {{0b11100, 0b10010, 0b10001, 0b10001, 0b10001, 0b10010, 0b11100}},  // D
      {{0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b11111}},  // E
      {{0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b10000}},  // F
      {{0b01110, 0b10001, 0b10000, 0b10111, 0b10001, 0b10001, 0b01110}},  // G
      {{0b10001, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}},  // H
      {{0b01110, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}},  // I
      {{0b00111, 0b00010, 0b00010, 0b00010, 0b10010, 0b10010, 0b01100}},  // J
      {{0b10001, 0b10010, 0b10100, 0b11000, 0b10100, 0b10010, 0b10001}},  // K
      {{0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b11111}},  // L
      {{0b10001, 0b11011, 0b10101, 0b10101, 0b10001, 0b10001, 0b10001}},  // M
      {{0b10001, 0b11001, 0b10101, 0b10011, 0b10001, 0b10001, 0b10001}},  // N
      {{0b01110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}},  // O
      {{0b11110, 0b10001, 0b10001, 0b11110, 0b10000, 0b10000, 0b10000}},  // P
      {{0b01110, 0b10001, 0b10001, 0b10001, 0b10101, 0b10010, 0b01101}},  // Q
      {{0b11110, 0b10001, 0b10001, 0b11110, 0b10100, 0b10010, 0b10001}},  // R
      {{0b01111, 0b10000, 0b10000, 0b01110, 0b00001, 0b00001, 0b11110}},  // S
      {{0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100}},  // T
      {{0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}},  // U
      {{0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01010, 0b00100}},  // V
      {{0b10001, 0b10001, 0b10001, 0b10101, 0b10101, 0b11011, 0b10001}},  // W
      {{0b10001, 0b10001, 0b01010, 0b00100, 0b01010, 0b10001, 0b10001}},  // X
      {{0b10001, 0b10001, 0b01010, 0b00100, 0b00100, 0b00100, 0b00100}},  // Y
      {{0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b10000, 0b11111}},  // Z
  };
  static const Glyph COLON   = {{0b00000, 0b00100, 0b00100, 0b00000, 0b00100, 0b00100, 0b00000}};
  static const Glyph SLASH   = {{0b00001, 0b00010, 0b00010, 0b00100, 0b01000, 0b01000, 0b10000}};
  static const Glyph DASH    = {{0b00000, 0b00000, 0b00000, 0b11111, 0b00000, 0b00000, 0b00000}};
  static const Glyph DOT     = {{0b00000, 0b00000, 0b00000, 0b00000, 0b00000, 0b00100, 0b00100}};
  static const Glyph EXCL    = {{0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00000, 0b00100}};
  static const Glyph LBRACK  = {{0b01110, 0b01000, 0b01000, 0b01000, 0b01000, 0b01000, 0b01110}};
  static const Glyph RBRACK  = {{0b01110, 0b00010, 0b00010, 0b00010, 0b00010, 0b00010, 0b01110}};
  static const Glyph LPAREN  = {{0b00010, 0b00100, 0b01000, 0b01000, 0b01000, 0b00100, 0b00010}};
  static const Glyph RPAREN  = {{0b01000, 0b00100, 0b00010, 0b00010, 0b00010, 0b00100, 0b01000}};
  static const Glyph PLUS    = {{0b00000, 0b00100, 0b00100, 0b11111, 0b00100, 0b00100, 0b00000}};
  static const Glyph PERCENT = {{0b11001, 0b11010, 0b00010, 0b00100, 0b01000, 0b01011, 0b10011}};
  static const Glyph PIPE    = {{0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100}};

  if (c >= '0' && c <= '9') return DIGITS[c - '0'];
  if (c >= 'A' && c <= 'Z') return LETTERS[c - 'A'];
  switch (c) {
    case ':': return COLON;
    case '/': return SLASH;
    case '-': return DASH;
    case '.': return DOT;
    case '!': return EXCL;
    case '[': return LBRACK;
    case ']': return RBRACK;
    case '(': return LPAREN;
    case ')': return RPAREN;
    case '+': return PLUS;
    case '%': return PERCENT;
    case '|': return PIPE;
    default:  return SPACE;
  }
}

}  // namespace

namespace Draw {

void rect(SDL_Renderer* r, int x, int y, int w, int h, int R, int G, int B, int A) {
  SDL_SetRenderDrawColor(r, R, G, B, A);
  SDL_Rect rc{x, y, w, h};
  SDL_RenderFillRect(r, &rc);
}

void frame(SDL_Renderer* r, int x, int y, int w, int h, int R, int G, int B, int A) {
  SDL_SetRenderDrawColor(r, R, G, B, A);
  SDL_Rect rc{x, y, w, h};
  SDL_RenderDrawRect(r, &rc);
}

void circle(SDL_Renderer* r, int cx, int cy, int rad) {
  SDL_Point p[25];
  for (int i = 0; i <= 24; i++) {
    float a = i * 6.2831853f / 24.f;
    p[i] = {cx + static_cast<int>(std::cos(a) * rad), cy + static_cast<int>(std::sin(a) * rad)};
  }
  SDL_RenderDrawLines(r, p, 25);
}

void dashedLine(SDL_Renderer* r, int x0, int y0, int x1, int y1, int dashLen, int gapLen) {
  float dx = static_cast<float>(x1 - x0);
  float dy = static_cast<float>(y1 - y0);
  float total = std::sqrt(dx * dx + dy * dy);
  if (total < 1.f) return;
  float ux = dx / total;
  float uy = dy / total;
  float step = static_cast<float>(dashLen + gapLen);
  for (float d = 0.f; d < total; d += step) {
    float d2 = std::min(total, d + dashLen);
    SDL_RenderDrawLine(r,
                       static_cast<int>(x0 + ux * d),
                       static_cast<int>(y0 + uy * d),
                       static_cast<int>(x0 + ux * d2),
                       static_cast<int>(y0 + uy * d2));
  }
}

int textWidth(const std::string& str, int scale) {
  if (str.empty()) return 0;
  return static_cast<int>(str.size()) * 6 * scale - scale;
}

int textHeight(int scale) { return 7 * scale; }

void text(SDL_Renderer* r, int x, int y, const std::string& str, int scale, int R, int G, int B, int A) {
  SDL_SetRenderDrawColor(r, R, G, B, A);
  int cx = x;
  for (char ch : str) {
    const Glyph& g = glyphFor(ch);
    for (int row = 0; row < 7; row++) {
      for (int col = 0; col < 5; col++) {
        if ((g.rows[row] >> (4 - col)) & 1) {
          SDL_Rect rc{cx + col * scale, y + row * scale, scale, scale};
          SDL_RenderFillRect(r, &rc);
        }
      }
    }
    cx += 6 * scale;
  }
}

void textCentered(SDL_Renderer* r, int cx, int cy, const std::string& str, int scale, int R, int G, int B, int A) {
  int w = textWidth(str, scale);
  int h = textHeight(scale);
  text(r, cx - w / 2, cy - h / 2, str, scale, R, G, B, A);
}

}  // namespace Draw