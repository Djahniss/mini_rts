#include "ui/Audio.h"
#include "ui/Renderer.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Balance;

void UIState::clampCam() {
  const float viewW = SCREEN_W / zoom;
  const float viewH = SCREEN_H / zoom;
  const float mapW = static_cast<float>(MAP_W * TILE);
  const float mapH = static_cast<float>(MAP_H * TILE);
  const float keep = static_cast<float>(TILE * 2);
  cam.x = std::clamp(cam.x, keep - viewW, mapW - keep);
  cam.y = std::clamp(cam.y, keep - viewH, mapH - keep);
}

namespace {

constexpr float TWO_PI = 6.2831853f;
constexpr int RDRAG_THRESHOLD_PX = 14;
constexpr size_t RDRAG_MAX_POINTS = 512;

bool toggleFullscreen(SDL_Window* window, UIState& ui) {
  if (ui.fullscreen) {
    if (SDL_SetWindowFullscreen(window, 0) != 0) {
      SDL_LogError(SDL_LOG_CATEGORY_VIDEO, "Unable to leave fullscreen: %s", SDL_GetError());
      return false;
    }
    SDL_SetWindowBordered(window, SDL_TRUE);
    SDL_SetWindowSize(window, ui.windowedW, ui.windowedH);
    SDL_SetWindowPosition(window, ui.windowedX, ui.windowedY);
    ui.fullscreen = false;
    return true;
  }

  SDL_GetWindowPosition(window, &ui.windowedX, &ui.windowedY);
  SDL_GetWindowSize(window, &ui.windowedW, &ui.windowedH);
  ui.windowedBoundsSaved = true;
  if (SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP) != 0) {
    SDL_LogError(SDL_LOG_CATEGORY_VIDEO, "Unable to enter fullscreen: %s", SDL_GetError());
    return false;
  }
  ui.fullscreen = true;
  return true;
}

struct StaticBox {
  float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;
};

float dist2(Vec2 a, Vec2 b) {
  float dx = a.x - b.x;
  float dy = a.y - b.y;
  return dx * dx + dy * dy;
}

void clearRightDrag(UIState& ui) {
  ui.rdragPending = false;
  ui.rdragActive = false;
  ui.rdragAttackMove = false;
  ui.rdragPoints.clear();
}

void collectStaticBoxesRect(const World& w, float minX, float minY, float maxX, float maxY,
                            float pad, std::vector<StaticBox>& out) {
  out.clear();
  auto appendList = [&](const std::vector<int>& ids) {
    for (int id : ids) {
      const Entity* e = w.get(id);
      if (!e || !e->alive) continue;
      int n = stats(e->kind).tiles;
      float x0 = static_cast<float>(e->bld.tx * TILE) - pad;
      float y0 = static_cast<float>(e->bld.ty * TILE) - pad;
      float x1 = static_cast<float>((e->bld.tx + n) * TILE) + pad;
      float y1 = static_cast<float>((e->bld.ty + n) * TILE) + pad;
      if (x1 < minX || x0 > maxX || y1 < minY || y0 > maxY) continue;
      out.push_back({x0, y0, x1, y1});
    }
  };

  // Les fermes (farmIds) sont praticables, on ne les ajoute donc pas.
  appendList(w.buildingIds);
  appendList(w.mineIds);
  appendList(w.treeIds);
}

void collectStaticBoxes(const World& w, Vec2 center, float halfExtent, float pad,
                        std::vector<StaticBox>& out) {
  collectStaticBoxesRect(w, center.x - halfExtent, center.y - halfExtent,
                         center.x + halfExtent, center.y + halfExtent, pad, out);
}

bool isStaticPointFree(const World& w, Vec2 p, float pad,
                       const std::vector<StaticBox>& boxes) {
  const float mapW = static_cast<float>(MAP_W * TILE);
  const float mapH = static_cast<float>(MAP_H * TILE);
  if (p.x < pad || p.y < pad || p.x > mapW - pad || p.y > mapH - pad) return false;

  int tx0 = std::clamp(tileOf(p.x - pad), 0, MAP_W - 1);
  int tx1 = std::clamp(tileOf(p.x + pad), 0, MAP_W - 1);
  int ty0 = std::clamp(tileOf(p.y - pad), 0, MAP_H - 1);
  int ty1 = std::clamp(tileOf(p.y + pad), 0, MAP_H - 1);
  for (int ty = ty0; ty <= ty1; ty++) {
    for (int tx = tx0; tx <= tx1; tx++) {
      if (w.terrain[ty * MAP_W + tx]) return false;
    }
  }

  for (const StaticBox& b : boxes) {
    if (p.x >= b.x0 && p.x <= b.x1 && p.y >= b.y0 && p.y <= b.y1) return false;
  }
  return true;
}

bool isFarEnough(Vec2 p, const std::vector<Vec2>& reserved, float minSep) {
  if (minSep <= 0.f) return true;
  float minSep2 = minSep * minSep;
  for (const Vec2& r : reserved) {
    if (dist2(p, r) < minSep2) return false;
  }
  return true;
}

Vec2 findStaticSpotNear(const World& w, Vec2 target, float pad,
                        const std::vector<StaticBox>& boxes,
                        const std::vector<Vec2>& reserved, float minSep) {
  if (isStaticPointFree(w, target, pad, boxes) && isFarEnough(target, reserved, minSep)) {
    return target;
  }

  const float step = std::max(10.f, (minSep > 0.f ? minSep : static_cast<float>(TILE)) * 0.5f);
  for (int ring = 1; ring <= 16; ring++) {
    float rad = static_cast<float>(ring) * step;
    int samples = std::max(12, ring * 8);
    for (int k = 0; k < samples; k++) {
      float ang = (TWO_PI * static_cast<float>(k)) / static_cast<float>(samples);
      Vec2 cand{target.x + std::cos(ang) * rad, target.y + std::sin(ang) * rad};
      if (!isStaticPointFree(w, cand, pad, boxes)) continue;
      if (!isFarEnough(cand, reserved, minSep)) continue;
      return cand;
    }
  }

  if (minSep > 0.f) {
    std::vector<Vec2> empty;
    return findStaticSpotNear(w, target, pad, boxes, empty, 0.f);
  }

  const float mapW = static_cast<float>(MAP_W * TILE);
  const float mapH = static_cast<float>(MAP_H * TILE);
  return {std::clamp(target.x, pad, mapW - pad), std::clamp(target.y, pad, mapH - pad)};
}

std::vector<Vec2> buildFormationSlots(const World& w, Vec2 wp, int count,
                                      float pad, float spacing) {
  std::vector<Vec2> slots;
  if (count <= 0) return slots;

  const int cols = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(count))));
  const int rows = (count + cols - 1) / cols;
  const float halfGrid = static_cast<float>(std::max(cols, rows)) * spacing * 0.5f;

  std::vector<StaticBox> boxes;
  collectStaticBoxes(w, wp, halfGrid + 280.f, pad, boxes);

  std::vector<Vec2> none;
  Vec2 anchor = findStaticSpotNear(w, wp, pad, boxes, none, 0.f);
  if (dist2(anchor, wp) > 64.f * 64.f) {
    collectStaticBoxes(w, anchor, halfGrid + 280.f, pad, boxes);
  }

  slots.reserve(count);
  if (count == 1) {
    slots.push_back(anchor);
    return slots;
  }

  const float minSep = spacing * 0.85f;
  for (int i = 0; i < count; i++) {
    int r = i / cols;
    int c = i % cols;
    int colsInRow = (r == rows - 1) ? (count - r * cols) : cols;
    Vec2 ideal{
        anchor.x + (static_cast<float>(c) - static_cast<float>(colsInRow - 1) * 0.5f) * spacing,
        anchor.y + (static_cast<float>(r) - static_cast<float>(rows - 1) * 0.5f) * spacing};
    slots.push_back(findStaticSpotNear(w, ideal, pad, boxes, slots, minSep));
  }
  return slots;
}

Vec2 samplePolylinePos(const std::vector<Vec2>& pts, const std::vector<float>& cum, float s) {
  if (pts.empty()) return {};
  if (pts.size() == 1 || cum.empty() || s <= 0.f) return pts.front();
  const float total = cum.back();
  if (s >= total) return pts.back();

  auto it = std::upper_bound(cum.begin(), cum.end(), s);
  size_t idx = (it == cum.begin()) ? 0 : static_cast<size_t>((it - cum.begin()) - 1);
  if (idx + 1 >= pts.size()) return pts.back();
  float seg = cum[idx + 1] - cum[idx];
  float t = (seg > 0.0001f) ? (s - cum[idx]) / seg : 0.f;
  return pts[idx] + (pts[idx + 1] - pts[idx]) * t;
}

Vec2 samplePolylineTangent(const std::vector<Vec2>& pts, const std::vector<float>& cum,
                           float s, bool closedLoop) {
  float total = cum.empty() ? 0.f : cum.back();
  if (total < 0.001f) return {1.f, 0.f};

  float delta = std::min(16.f, total * 0.25f);
  float s0 = s - delta;
  float s1 = s + delta;
  if (closedLoop) {
    while (s0 < 0.f) s0 += total;
    while (s1 >= total) s1 -= total;
  } else {
    s0 = std::max(0.f, s0);
    s1 = std::min(total, s1);
  }
  Vec2 d = samplePolylinePos(pts, cum, s1) - samplePolylinePos(pts, cum, s0);
  float l = len(d);
  return (l > 0.001f) ? (d * (1.f / l)) : Vec2{1.f, 0.f};
}

std::vector<Vec2> buildDrawLineSlots(const World& w, const std::vector<Vec2>& pts,
                                     const std::vector<Vec2>& starts,
                                     float pad, float spacing) {
  const int count = static_cast<int>(starts.size());
  if (count <= 0 || pts.empty()) return {};

  if (count == 1) {
    std::vector<StaticBox> boxes;
    collectStaticBoxes(w, pts.back(), 240.f, pad, boxes);
    std::vector<Vec2> none;
    return {findStaticSpotNear(w, pts.back(), pad, boxes, none, 0.f)};
  }

  std::vector<float> cum(pts.size(), 0.f);
  float minX = pts[0].x, maxX = pts[0].x;
  float minY = pts[0].y, maxY = pts[0].y;
  for (size_t i = 1; i < pts.size(); i++) {
    cum[i] = cum[i - 1] + dist(pts[i - 1], pts[i]);
    minX = std::min(minX, pts[i].x);
    maxX = std::max(maxX, pts[i].x);
    minY = std::min(minY, pts[i].y);
    maxY = std::max(maxY, pts[i].y);
  }
  const float totalLen = cum.back();
  if (totalLen < 1.f) {
    return buildFormationSlots(w, pts.back(), count, pad, spacing);
  }

  Vec2 armyCenter{0.f, 0.f};
  for (const Vec2& st : starts) armyCenter = armyCenter + st;
  armyCenter = armyCenter * (1.f / static_cast<float>(count));

  const bool closedLoop = (count >= 3 && totalLen >= spacing * 2.5f &&
                           dist(pts.front(), pts.back()) < spacing * 0.85f);

  const int perRow = closedLoop
                         ? std::max(1, static_cast<int>(std::floor(totalLen / spacing)))
                         : std::max(1, static_cast<int>(std::floor(totalLen / spacing)) + 1);
  const int rows = (count + perRow - 1) / perRow;

  // Oriente la normale vers l'armée pour que les rangs supplémentaires se placent derrière le trait.
  Vec2 midPos = samplePolylinePos(pts, cum, totalLen * 0.5f);
  Vec2 midTan = samplePolylineTangent(pts, cum, totalLen * 0.5f, closedLoop);
  Vec2 nA{-midTan.y, midTan.x};
  Vec2 toArmy = armyCenter - midPos;
  const float sideSign = ((nA.x * toArmy.x + nA.y * toArmy.y) >= 0.f) ? 1.f : -1.f;

  const float margin = static_cast<float>(rows) * spacing + 220.f;
  std::vector<StaticBox> boxes;
  collectStaticBoxesRect(w, minX - margin, minY - margin, maxX + margin, maxY + margin, pad, boxes);

  std::vector<Vec2> slots;
  slots.reserve(count);
  const float minSep = spacing * 0.85f;

  for (int r = 0; r < rows; r++) {
    int remaining = count - r * perRow;
    int colsInRow = std::min(perRow, remaining);
    float rowOffset = static_cast<float>(r) * spacing;

    for (int c = 0; c < colsInRow; c++) {
      float s = totalLen * 0.5f;
      if (colsInRow == 1) {
        s = totalLen * 0.5f;
      } else if (closedLoop) {
        s = (totalLen * static_cast<float>(c)) / static_cast<float>(colsInRow);
      } else if (r == rows - 1 && colsInRow < perRow) {
        float stepS = (perRow > 1) ? (totalLen / static_cast<float>(perRow - 1)) : spacing;
        float span = static_cast<float>(colsInRow - 1) * stepS;
        s = (totalLen - span) * 0.5f + static_cast<float>(c) * stepS;
      } else {
        s = (totalLen * static_cast<float>(c)) / static_cast<float>(colsInRow - 1);
      }

      Vec2 base = samplePolylinePos(pts, cum, s);
      Vec2 tan = samplePolylineTangent(pts, cum, s, closedLoop);
      Vec2 normal{-tan.y * sideSign, tan.x * sideSign};
      Vec2 ideal = base + normal * rowOffset;
      slots.push_back(findStaticSpotNear(w, ideal, pad, boxes, slots, minSep));
    }
  }
  return slots;
}

Vec2 expectedUnitPos(const Entity& u, bool append) {
  if (!append) return u.pos;
  if (!u.move.queue.empty()) return u.move.queue.back().dest;
  if (u.order == Order::Move || u.order == Order::AttackMove ||
      (u.order == Order::Attack && u.move.attackMove)) {
    return u.move.attackMove ? u.move.attackMoveDest : u.move.dest;
  }
  return u.pos;
}

std::vector<int> assignSlotsNoCross(const std::vector<Vec2>& starts,
                                    const std::vector<Vec2>& slots) {
  const int n = static_cast<int>(starts.size());
  std::vector<int> assign(n);
  for (int i = 0; i < n; i++) assign[i] = i;

  for (int pass = 0; pass < 12; pass++) {
    bool improved = false;
    for (int i = 0; i < n; i++) {
      for (int j = i + 1; j < n; j++) {
        float cur = std::sqrt(dist2(starts[i], slots[assign[i]])) +
                    std::sqrt(dist2(starts[j], slots[assign[j]]));
        float swp = std::sqrt(dist2(starts[i], slots[assign[j]])) +
                    std::sqrt(dist2(starts[j], slots[assign[i]]));
        if (swp + 0.05f < cur) {
          std::swap(assign[i], assign[j]);
          improved = true;
        }
      }
    }
    if (!improved) break;
  }
  return assign;
}

void issueGroupMove(World& w, const std::vector<Entity*>& units, Vec2 wp,
                    bool attackMove, bool append) {
  if (units.empty()) return;

  float maxRad = 0.f;
  for (const Entity* u : units) {
    maxRad = std::max(maxRad, unitRadius(u->kind));
  }
  const float spacing = std::max(28.f, maxRad * 2.f + 12.f);
  std::vector<Vec2> slots = buildFormationSlots(w, wp, static_cast<int>(units.size()),
                                                maxRad, spacing);

  std::vector<Vec2> starts;
  starts.reserve(units.size());
  for (const Entity* u : units) {
    starts.push_back(expectedUnitPos(*u, append));
  }
  std::vector<int> assign = assignSlotsNoCross(starts, slots);

  for (size_t i = 0; i < units.size(); i++) {
    Entity& u = *units[i];
    Vec2 dst = slots[assign[i]];
    bool queueFlag = append && (u.order != Order::None);
    if (attackMove) w.orderAttackMove(u, dst, queueFlag);
    else w.orderMove(u, dst, queueFlag);
  }
}

bool isInMinimap(int x, int y, int& mx0, int& my0) {
  mx0 = SCREEN_W - MAP_W * MINI - 8;
  my0 = SCREEN_H - MAP_H * MINI - 8;
  return x >= mx0 && x < mx0 + MAP_W * MINI && y >= my0 && y < my0 + MAP_H * MINI;
}

Vec2 minimapToWorld(int x, int y, int mx0, int my0) {
  float tx = static_cast<float>(x - mx0) / static_cast<float>(MINI);
  float ty = static_cast<float>(y - my0) / static_cast<float>(MINI);
  return {tx * TILE, ty * TILE};
}

bool isShiftDown() {
  return (SDL_GetModState() & KMOD_SHIFT) != 0;
}

bool isVisibleOnScreen(const Entity& e, const UIState& ui) {
  Vec2 sp = ui.w2s(e.pos);
  return sp.x >= -20.f && sp.x <= SCREEN_W + 20.f &&
         sp.y >= -20.f && sp.y <= SCREEN_H + 20.f;
}

bool hasUnitSelected(const World& w, const UIState& ui) {
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && !isStructure(*e)) return true;
  }
  return false;
}

void deconstructSelectedBuildings(World& w, UIState& ui) {
  for (int id : ui.sel) {
    Entity* b = w.get(id);
    if (!b || !b->alive || b->team != 0 || !isOwnedStructure(*b) ||
        b->bld.progress < 1.f || b->bld.deconstructing || b->bld.selfDestructing) {
      continue;
    }
    if (w.startDeconstruct(*b)) {
      w.addPing(b->pos, 255, 165, 50);
    }
  }
}

void cancelDeconstructSelectedBuildings(World& w, UIState& ui) {
  for (int id : ui.sel) {
    Entity* b = w.get(id);
    if (!b || !b->alive || b->team != 0 || !isOwnedStructure(*b) ||
        !b->bld.deconstructing || b->bld.selfDestructing) {
      continue;
    }
    if (w.cancelDeconstruct(*b)) {
      w.addPing(b->pos, 220, 220, 235);
    }
  }
}

void selfDestructSelectedBuildings(World& w, UIState& ui) {
  for (int id : ui.sel) {
    Entity* b = w.get(id);
    if (!b || !b->alive || b->team != 0 || !isOwnedStructure(*b) ||
        b->bld.selfDestructing) {
      continue;
    }
    if (w.startSelfDestruct(*b)) {
      w.addPing(b->pos, 255, 65, 50);
    }
  }
}

void cancelSelfDestructSelectedBuildings(World& w, UIState& ui) {
  for (int id : ui.sel) {
    Entity* b = w.get(id);
    if (!b || !b->alive || b->team != 0 || !isOwnedStructure(*b) ||
        !b->bld.selfDestructing) {
      continue;
    }
    if (w.cancelSelfDestruct(*b)) {
      w.addPing(b->pos, 255, 195, 95);
    }
  }
}

}  // namespace

namespace Input {

bool computeDrawLinePreview(const World& w, const UIState& ui,
                            std::vector<FormationSlotPreview>& out) {
  out.clear();
  if (!ui.rdragActive || ui.rdragPoints.size() < 2) return false;

  std::vector<const Entity*> units;
  float maxRad = 0.f;
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (!e || !e->alive || e->team != 0 || isStructure(*e)) continue;
    units.push_back(e);
    maxRad = std::max(maxRad, unitRadius(e->kind));
  }
  if (units.empty()) return false;

  const bool append = isShiftDown();
  std::vector<Vec2> starts;
  starts.reserve(units.size());
  for (const Entity* u : units) {
    starts.push_back(expectedUnitPos(*u, append));
  }

  const float spacing = std::max(28.f, maxRad * 2.f + 12.f);
  std::vector<Vec2> slots = buildDrawLineSlots(w, ui.rdragPoints, starts, maxRad, spacing);
  if (slots.size() != units.size()) return false;

  std::vector<int> assign = assignSlotsNoCross(starts, slots);
  out.reserve(units.size());
  for (size_t i = 0; i < units.size(); i++) {
    out.push_back({units[i]->id, starts[i], slots[assign[i]]});
  }
  return true;
}

Entity* pickWorld(World& w, Vec2 wp, float unitPickRadius) {
  for (int i = static_cast<int>(w.unitIds.size()) - 1; i >= 0; i--) {
    Entity* e = w.get(w.unitIds[i]);
    if (!e || !e->alive || !w.seen(*e)) continue;
    if (dist(e->pos, wp) < unitPickRadius) return e;
  }
  auto pickInList = [&](const std::vector<int>& ids) -> Entity* {
    for (int id : ids) {
      Entity* e = w.get(id);
      if (!e || !e->alive || !w.seen(*e)) continue;
      int n = stats(e->kind).tiles;
      if (wp.x >= e->bld.tx * TILE && wp.x < (e->bld.tx + n) * TILE &&
          wp.y >= e->bld.ty * TILE && wp.y < (e->bld.ty + n) * TILE) {
        return e;
      }
    }
    return nullptr;
  };
  if (Entity* e = pickInList(w.buildingIds)) return e;
  if (Entity* e = pickInList(w.farmIds)) return e;
  if (Entity* e = pickInList(w.mineIds)) return e;
  return pickInList(w.treeIds);
}

Entity* pick(World& w, int screenX, int screenY, const UIState& ui) {
  float rad = std::max(14.f, 12.f / ui.zoom);
  return pickWorld(w, ui.s2w(screenX, screenY), rad);
}

void selectRect(World& w, UIState& ui, int x0, int y0, int x1, int y1) {
  ui.sel.clear();
  ui.attackMoveMode = false;

  if (std::abs(x1 - x0) < 5 && std::abs(y1 - y0) < 5) {
    Entity* p = pick(w, x1, y1, ui);
    if (!p || p->team != 0) {
      ui.lastClickTime = 0;
      ui.lastClickId = -1;
      return;
    }

    uint32_t now = SDL_GetTicks();
    bool isDouble = (ui.lastClickTime > 0) &&
                    (now - ui.lastClickTime <= 380u) &&
                    (p->id == ui.lastClickId) &&
                    (std::abs(x1 - ui.lastClickX) < 20 && std::abs(y1 - ui.lastClickY) < 20);

    if (isDouble) {
      auto addSameTypeOnScreen = [&](const std::vector<int>& ids) {
        for (int id : ids) {
          const Entity* e = w.get(id);
          if (e && e->alive && e->team == 0 && e->kind == p->kind && isVisibleOnScreen(*e, ui)) {
            ui.sel.push_back(e->id);
          }
        }
      };
      if (!isStructure(*p)) addSameTypeOnScreen(w.unitIds);
      else if (p->kind == Kind::Farm) addSameTypeOnScreen(w.farmIds);
      else addSameTypeOnScreen(w.buildingIds);
      if (ui.sel.empty()) ui.sel.push_back(p->id);
      ui.lastClickTime = 0;
      ui.lastClickId = -1;
      Audio::play(SfxType::Select, 0.95f, 1.15f);
      return;
    }

    ui.sel.push_back(p->id);
    ui.lastClickTime = now;
    ui.lastClickId = p->id;
    ui.lastClickX = x1;
    ui.lastClickY = y1;
    Audio::play(SfxType::Select, 0.85f);
    return;
  }

  ui.lastClickTime = 0;
  ui.lastClickId = -1;
  Vec2 a = ui.s2w(std::min(x0, x1), std::min(y0, y1));
  Vec2 b = ui.s2w(std::max(x0, x1), std::max(y0, y1));
  for (int id : w.unitIds) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 &&
        e->pos.x >= a.x && e->pos.x <= b.x && e->pos.y >= a.y && e->pos.y <= b.y) {
      ui.sel.push_back(e->id);
    }
  }
  if (!ui.sel.empty()) {
    Audio::play(SfxType::Select, 0.85f);
  }
}

void command(World& w, const UIState& ui, Vec2 wp, bool append) {
  std::vector<Entity*> us;
  std::vector<Entity*> prods;
  for (int id : ui.sel) {
    Entity* e = w.get(id);
    if (!e || !e->alive || e->team != 0) continue;
    if (!isStructure(*e)) us.push_back(e);
    else if (isProducer(*e)) prods.push_back(e);
  }

  Entity* t = pickWorld(w, wp);

  if (!us.empty()) {
    if (append) {
      bool issuedAtk = false;
      float maxRad = 0.f;
      for (const Entity* u : us) maxRad = std::max(maxRad, unitRadius(u->kind));
      const float spacing = std::max(28.f, maxRad * 2.f + 12.f);
      std::vector<Vec2> slots = buildFormationSlots(w, wp, static_cast<int>(us.size()),
                                                    maxRad, spacing);
      std::vector<Vec2> starts;
      starts.reserve(us.size());
      for (const Entity* u : us) starts.push_back(expectedUnitPos(*u, true));
      std::vector<int> assign = assignSlotsNoCross(starts, slots);

      for (size_t i = 0; i < us.size(); i++) {
        Entity& u = *us[i];
        Vec2 dst = slots[assign[i]];
        bool queueFlag = (u.order != Order::None);
        if (t && t->team == 1 && stats(u.kind).damage > 0.f) {
          w.orderAttackMove(u, dst, queueFlag);
          issuedAtk = true;
        } else {
          w.orderMove(u, dst, queueFlag);
        }
      }
      w.addPing(wp, 100, 245, 195);
      Audio::play(issuedAtk ? SfxType::OrderAttackMove : SfxType::OrderMove);
      return;
    }

    if (t && t->team == 1) {
      bool issuedAtk = false;
      std::vector<Entity*> walkers;
      for (auto* u : us) {
        if (stats(u->kind).damage > 0.f) {
          w.orderAttack(*u, t->id, false);
          issuedAtk = true;
        } else {
          walkers.push_back(u);
        }
      }
      issueGroupMove(w, walkers, wp, false, false);
      w.addPing(t->pos, 240, 70, 60);
      Audio::play(issuedAtk ? SfxType::OrderAttack : SfxType::OrderMove);
    } else if (t && t->team == 0 && isOwnedStructure(*t) && t->bld.deconstructing) {
      bool issuedDecon = false;
      std::vector<Entity*> walkers;
      for (auto* u : us) {
        if (u->kind == Kind::Worker) {
          w.orderDeconstruct(*u, t->id);
          issuedDecon = true;
        } else {
          walkers.push_back(u);
        }
      }
      issueGroupMove(w, walkers, wp, false, false);
      w.addPing(t->pos, 255, 165, 50);
      Audio::play(issuedDecon ? SfxType::OrderBuild : SfxType::OrderMove);
    } else if (t && t->team == 0 && isOwnedStructure(*t) &&
               t->bld.progress < 1.f && !t->bld.selfDestructing) {
      bool issuedBuild = false;
      std::vector<Entity*> walkers;
      for (auto* u : us) {
        if (u->kind == Kind::Worker) {
          w.orderBuild(*u, t->id);
          issuedBuild = true;
        } else {
          walkers.push_back(u);
        }
      }
      issueGroupMove(w, walkers, wp, false, false);
      w.addPing(t->pos, 255, 180, 50);
      Audio::play(issuedBuild ? SfxType::OrderBuild : SfxType::OrderMove);
    } else if (t && t->team == 0 && isOwnedStructure(*t) &&
               t->bld.progress >= 1.f &&
               t->hp < effectiveStats(*t, w.teamTech[0]).hp &&
               !(isDropOff(*t) && std::any_of(us.begin(),us.end(),[](const Entity* u){return u->kind==Kind::Worker&&u->gather.carried>0;}))) {
      bool issuedRepair=false;
      std::vector<Entity*> walkers;
      for(auto* u:us){
        if(u->kind==Kind::Worker){         if (w.orderRepair(*u,t->id)) issuedRepair=true; }
        else walkers.push_back(u);
      }
      issueGroupMove(w,walkers,wp,false,false);
      w.addPing(t->pos,120,255,120);
      if(issuedRepair) Audio::play(SfxType::OrderBuild); else Audio::play(SfxType::OrderMove);
    } else if (t && isGatherableFor(*t, 0)) {
      bool issuedGather = false;
      std::vector<Entity*> walkers;
      for (auto* u : us) {
        if (u->kind == Kind::Worker) {
          int targetId = t->id;
          if (t->kind == Kind::Tree && w.countWorkersOnTarget(t->id, u->id) >= 2) {
            int alt = w.nearestReachableTree(u->pos, t->pos, u->id);
            if (alt >= 0) {
              const Entity* altTree = w.get(alt);
              if (altTree && dist(altTree->pos, t->pos) <= TILE * 5.f) {
                targetId = alt;
              }
            }
          }
          if (w.orderGather(*u, targetId)) {
            issuedGather = true;
          } else if (t->kind == Kind::Farm) {
            int alt = w.nearestFreeFarm(0, t->pos, u->id, TILE * 14.f);
            if (alt >= 0 && w.orderGather(*u, alt)) issuedGather = true;
            else walkers.push_back(u);
          } else {
            walkers.push_back(u);
          }
        } else {
          walkers.push_back(u);
        }
      }
      issueGroupMove(w, walkers, wp, false, false);
      if (t->kind == Kind::Tree) w.addPing(t->pos, 150, 220, 90);
      else if (t->kind == Kind::Farm) w.addPing(t->pos, 220, 210, 80);
      else w.addPing(t->pos, 255, 220, 60);
      Audio::play(issuedGather ? SfxType::OrderGather : SfxType::OrderMove);
    } else if (t && t->team == 0 && isDropOff(*t)) {
      bool issuedDropOff = false;
      std::vector<Entity*> walkers;
      for (auto* u : us) {
        if (u->kind == Kind::Worker && u->gather.carried > 0) {
          if (u->order != Order::Gather) {
            w.releaseFarmSlot(*u);
            u->target = -1;
          }
          u->move.attackMove = false;
          u->move.queue.clear();
          u->order = Order::Gather;
          u->gather.phase = GatherPhase::Returning;
          u->move.path.clear();
          u->move.pathIdx = 0;
          u->move.repath = 0.f;
          u->move.stuckTimer = 0.f;
          issuedDropOff = true;
        } else {
          walkers.push_back(u);
        }
      }
      issueGroupMove(w, walkers, wp, false, false);
      w.addPing(t->pos, 80, 230, 100);
      Audio::play(issuedDropOff ? SfxType::OrderGather : SfxType::OrderMove);
    } else {
      issueGroupMove(w, us, wp, false, false);
      w.addPing(wp, 80, 230, 100);
      Audio::play(SfxType::OrderMove);
    }
    return;
  }

  if (!prods.empty()) {
    for (auto* b : prods) {
      w.setRallyPoint(*b, wp, t);
    }
    w.addPing(t ? t->pos : wp, 70, 220, 255);
    Audio::play(SfxType::OrderRally);
  }
}

void commandAttackMove(World& w, const UIState& ui, Vec2 wp, bool append) {
  std::vector<Entity*> us;
  for (int id : ui.sel) {
    Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && !isStructure(*e)) us.push_back(e);
  }
  if (us.empty()) return;

  Entity* t = pickWorld(w, wp);
  if (!append && t && t->team == 1) {
    bool issuedAtk = false;
    std::vector<Entity*> walkers;
    for (auto* u : us) {
      if (stats(u->kind).damage > 0.f) {
        w.orderAttack(*u, t->id, false);
        issuedAtk = true;
      } else {
        walkers.push_back(u);
      }
    }
    issueGroupMove(w, walkers, wp, false, false);
    w.addPing(t->pos, 255, 70, 60);
    Audio::play(issuedAtk ? SfxType::OrderAttack : SfxType::OrderMove);
    return;
  }

  issueGroupMove(w, us, wp, true, append);
  w.addPing(wp, 255, 85, 65);
  Audio::play(SfxType::OrderAttackMove);
}

bool hasWorkerSelected(const World& w, const UIState& ui) {
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && e->kind == Kind::Worker) return true;
  }
  return false;
}

bool hasCombatSelected(const World& w, const UIState& ui) {
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 &&
        !isStructure(*e) && stats(e->kind).damage > 0.f) {
      return true;
    }
  }
  return false;
}

bool hasProducerSelected(const World& w, const UIState& ui) {
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && isProducer(*e) &&
        e->bld.progress >= 1.f && !e->bld.deconstructing && !e->bld.selfDestructing) {
      return true;
    }
  }
  return false;
}

bool hasHallSelected(const World& w, const UIState& ui) {
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && e->kind == Kind::Hall &&
        e->bld.progress >= 1.f && !e->bld.deconstructing && !e->bld.selfDestructing) {
      return true;
    }
  }
  return false;
}

bool hasBarracksSelected(const World& w, const UIState& ui) {
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && e->kind == Kind::Barracks &&
        e->bld.progress >= 1.f && !e->bld.deconstructing && !e->bld.selfDestructing) {
      return true;
    }
  }
  return false;
}

bool hasUnderConstructionSelected(const World& w, const UIState& ui) {
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && isOwnedStructure(*e) &&
        e->bld.progress < 1.f && !e->bld.deconstructing && !e->bld.selfDestructing) {
      return true;
    }
  }
  return false;
}

bool hasDeconstructibleSelected(const World& w, const UIState& ui) {
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && isOwnedStructure(*e) &&
        e->bld.progress >= 1.f && !e->bld.deconstructing && !e->bld.selfDestructing) {
      return true;
    }
  }
  return false;
}

bool hasDeconstructingSelected(const World& w, const UIState& ui) {
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && isOwnedStructure(*e) &&
        e->bld.deconstructing && !e->bld.selfDestructing) {
      return true;
    }
  }
  return false;
}

bool hasSelfDestructibleSelected(const World& w, const UIState& ui) {
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && isOwnedStructure(*e) &&
        !e->bld.selfDestructing) {
      return true;
    }
  }
  return false;
}

bool hasSelfDestructingSelected(const World& w, const UIState& ui) {
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && isOwnedStructure(*e) &&
        e->bld.selfDestructing) {
      return true;
    }
  }
  return false;
}

void cancelSelectedBuildings(World& w, UIState& ui) {
  std::vector<int> ids = ui.sel;
  bool canceled = false;
  for (int id : ids) {
    Entity* b = w.get(id);
    if (!b || !b->alive || b->team != 0 || !isOwnedStructure(*b) ||
        b->bld.progress >= 1.f || b->bld.deconstructing || b->bld.selfDestructing) {
      continue;
    }
    Vec2 pos = b->pos;
    if (w.cancelBuild(*b)) {
      w.addPing(pos, 255, 170, 60);
      canceled = true;
    }
  }
  if (canceled) {
    pruneSelection(w, ui);
  }
}

int countIdleWorkers(const World& w) {
  int c = 0;
  for (int id : w.unitIds) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && e->kind == Kind::Worker && e->order == Order::None) {
      c++;
    }
  }
  return c;
}

void zoomAt(UIState& ui, float factor, int anchorX, int anchorY) {
  float oldZoom = ui.zoom;
  float newZoom = std::clamp(oldZoom * factor, UIState::ZOOM_MIN, UIState::ZOOM_MAX);
  if (std::abs(newZoom - oldZoom) < 0.0001f) return;

  Vec2 worldAnchor{anchorX / oldZoom + ui.cam.x, anchorY / oldZoom + ui.cam.y};
  ui.zoom = newZoom;
  ui.cam.x = worldAnchor.x - anchorX / newZoom;
  ui.cam.y = worldAnchor.y - anchorY / newZoom;
  ui.clampCam();
}

void resetZoom(UIState& ui) {
  zoomAt(ui, 1.f / ui.zoom, SCREEN_W / 2, SCREEN_H / 2);
}

void centerCameraOn(UIState& ui, Vec2 worldPos) {
  ui.cam = {worldPos.x - (SCREEN_W * 0.5f) / ui.zoom,
            worldPos.y - (SCREEN_H * 0.5f) / ui.zoom};
  ui.clampCam();
}

void selectNextIdleWorker(const World& w, UIState& ui) {
  std::vector<int> idle;
  for (int id : w.unitIds) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == 0 && e->kind == Kind::Worker && e->order == Order::None) {
      idle.push_back(id);
    }
  }
  if (idle.empty()) {
    Audio::play(SfxType::Error);
    return;
  }

  int currentId = ui.lastIdleWorkerId;
  if (ui.sel.size() == 1 && std::find(idle.begin(), idle.end(), ui.sel[0]) != idle.end()) {
    currentId = ui.sel[0];
  }

  int chosen = idle[0];
  for (size_t i = 0; i < idle.size(); i++) {
    if (idle[i] == currentId) {
      chosen = idle[(i + 1) % idle.size()];
      break;
    }
  }

  ui.sel = {chosen};
  ui.lastIdleWorkerId = chosen;
  ui.placing = false;
  ui.attackMoveMode = false;
  clearRightDrag(ui);
  if (const Entity* e = w.get(chosen)) {
    centerCameraOn(ui, e->pos);
  }
  Audio::play(SfxType::IdleWorker);
}

void assignControlGroup(const World& w, UIState& ui, int groupIdx) {
  if (groupIdx < 0 || groupIdx >= static_cast<int>(ui.groups.size())) return;

  std::vector<int> picked;
  picked.reserve(ui.sel.size());
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (!e || !e->alive || e->team != 0 || isStructure(*e)) continue;
    if (std::find(picked.begin(), picked.end(), id) == picked.end()) {
      picked.push_back(id);
    }
  }
  if (picked.empty()) {
    Audio::play(SfxType::Error);
    return;
  }

  for (auto& grp : ui.groups) {
    grp.erase(std::remove_if(grp.begin(), grp.end(), [&](int id) {
                return std::find(picked.begin(), picked.end(), id) != picked.end();
              }),
              grp.end());
  }

  ui.groups[groupIdx] = std::move(picked);
  ui.lastGroupKey = groupIdx;
  ui.lastGroupTime = 0;
  Audio::play(SfxType::GroupAssign);
}

bool unassignControlGroups(UIState& ui) {
  if (ui.sel.empty()) return false;
  bool removed = false;
  for (size_t g = 0; g < ui.groups.size(); g++) {
    auto& grp = ui.groups[g];
    size_t before = grp.size();
    grp.erase(std::remove_if(grp.begin(), grp.end(), [&](int id) {
                return std::find(ui.sel.begin(), ui.sel.end(), id) != ui.sel.end();
              }),
              grp.end());
    if (grp.size() < before) removed = true;
    if (grp.empty() && ui.lastGroupKey == static_cast<int>(g)) {
      ui.lastGroupKey = -1;
      ui.lastGroupTime = 0;
    }
  }
  return removed;
}

int unitControlGroup(const UIState& ui, int entityId) {
  for (size_t g = 0; g < ui.groups.size(); g++) {
    const auto& grp = ui.groups[g];
    if (std::find(grp.begin(), grp.end(), entityId) != grp.end()) {
      return static_cast<int>(g);
    }
  }
  return -1;
}

void selectControlGroup(const World& w, UIState& ui, int groupIdx) {
  if (groupIdx < 0 || groupIdx >= static_cast<int>(ui.groups.size())) return;
  auto& grp = ui.groups[groupIdx];
  grp.erase(std::remove_if(grp.begin(), grp.end(), [&](int id) {
              const Entity* e = w.get(id);
              return !e || !e->alive || e->team != 0 || isStructure(*e);
            }),
            grp.end());
  if (grp.empty()) return;

  ui.sel = grp;
  ui.placing = false;
  ui.attackMoveMode = false;
  clearRightDrag(ui);

  uint32_t now = SDL_GetTicks();
  bool doubleTap = (ui.lastGroupKey == groupIdx) && (now - ui.lastGroupTime <= 380u);
  Audio::play(SfxType::Select, 0.9f, doubleTap ? 1.14f : 1.f);

  if (doubleTap) {
    Vec2 avg{0.f, 0.f};
    int cnt = 0;
    for (int id : grp) {
      if (const Entity* e = w.get(id)) {
        avg = avg + e->pos;
        cnt++;
      }
    }
    if (cnt > 0) centerCameraOn(ui, avg * (1.f / static_cast<float>(cnt)));
    ui.lastGroupTime = 0;
  } else {
    ui.lastGroupKey = groupIdx;
    ui.lastGroupTime = now;
  }
}

void trainSelected(World& w, const UIState& ui) {
  int started = 0;
  int producers = 0;
  for (int id : ui.sel) {
    if (Entity* e = w.get(id)) {
      if (e->team == 0 && isProducer(*e) &&
          e->bld.progress >= 1.f && !e->bld.deconstructing && !e->bld.selfDestructing) {
        producers++;
        if (w.train(*e)) started++;
      }
    }
  }
  if (started > 0) Audio::play(SfxType::TrainStart);
  else if (producers > 0) Audio::play(SfxType::Error);
}

void trainScoutSelected(World& w, const UIState& ui) {
  int started = 0;
  int halls = 0;
  for (int id : ui.sel) {
    if (Entity* e = w.get(id)) {
      if (e->team == 0 && e->kind == Kind::Hall &&
          e->bld.progress >= 1.f && !e->bld.deconstructing && !e->bld.selfDestructing) {
        halls++;
        if (w.train(*e, Kind::Scout)) started++;
      }
    }
  }
  if (started > 0) Audio::play(SfxType::TrainStart);
  else if (halls > 0) Audio::play(SfxType::Error);
}

void trainWarriorSelected(World& w, const UIState& ui) {
  int started = 0;
  int barracks = 0;
  for (int id : ui.sel) {
    if (Entity* e = w.get(id)) {
      if (e->team == 0 && e->kind == Kind::Barracks &&
          e->bld.progress >= 1.f && !e->bld.deconstructing && !e->bld.selfDestructing) {
        barracks++;
        if (w.train(*e, Kind::Warrior)) started++;
      }
    }
  }
  if (started > 0) Audio::play(SfxType::TrainStart);
  else if (barracks > 0) Audio::play(SfxType::Error);
}

void trainKindSelected(World& w, const UIState& ui, Kind k) {
  int started=0, producers=0;
  for(int id:ui.sel) if(Entity* e=w.get(id)) {
    if(e->team==0 && isProducer(*e) && e->bld.progress>=1.f && !e->bld.deconstructing && !e->bld.selfDestructing) {
      producers++;
      if(w.train(*e,k)) started++;
    }
  }
  if(started>0) Audio::play(SfxType::TrainStart); else if(producers>0) Audio::play(SfxType::Error);
}

void placeAtMouse(World& w, UIState& ui) {
  int n = stats(ui.placeKind).tiles;
  Vec2 wp = ui.s2w(ui.mx, ui.my);
  int tx = tileOf(wp.x) - n / 2;
  int ty = tileOf(wp.y) - n / 2;
  if (Entity* b = w.tryPlace(0, ui.placeKind, tx, ty)) {
    ui.placing = false;
    for (int id : ui.sel) {
      Entity* u = w.get(id);
      if (u && u->alive && u->team == 0 && u->kind == Kind::Worker) {
        w.orderBuild(*u, b->id);
      }
    }
    w.addPing(b->pos, 255, 190, 60);
    Audio::play(SfxType::PlaceBuilding);
  } else {
    Audio::play(SfxType::Error);
  }
}

void pruneSelection(const World& w, UIState& ui) {
  auto isDead = [&](int id) {
    const Entity* e = w.get(id);
    return !e || !e->alive;
  };
  ui.sel.erase(std::remove_if(ui.sel.begin(), ui.sel.end(), isDead), ui.sel.end());
  for (auto& grp : ui.groups) {
    grp.erase(std::remove_if(grp.begin(), grp.end(), isDead), grp.end());
  }
  if (w.state != 0) {
    ui.dragging = false;
    ui.placing = false;
    ui.attackMoveMode = false;
    clearRightDrag(ui);
  }
  if (ui.attackMoveMode && !hasCombatSelected(w, ui)) {
    ui.attackMoveMode = false;
    if (ui.rdragAttackMove) clearRightDrag(ui);
  }
  if (ui.rdragPending && !hasUnitSelected(w, ui)) {
    clearRightDrag(ui);
  }
}

void centerCameraOnHall(const World& w, UIState& ui, int team) {
  for (int id : w.buildingIds) {
    const Entity* e = w.get(id);
    if (e && e->alive && e->team == team && e->kind == Kind::Hall) {
      centerCameraOn(ui, e->pos);
      return;
    }
  }
}

void resetForNewGame(const World& w, UIState& ui) {
  ui.sel.clear();
  for (auto& grp : ui.groups) grp.clear();
  ui.zoom = 1.f;
  ui.placing = false;
  ui.attackMoveMode = false;
  ui.dragging = false;
  clearRightDrag(ui);
  ui.lastIdleWorkerId = -1;
  ui.lastGroupKey = -1;
  ui.lastGroupTime = 0;
  ui.lastClickTime = 0;
  ui.lastClickId = -1;
  centerCameraOnHall(w, ui, 0);
}

void updateCamera(UIState& ui, float dt) {
  if (ui.screen != ScreenState::Playing) return;
  const Uint8* ks = SDL_GetKeyboardState(nullptr);
  const bool ctrl = ks[SDL_SCANCODE_LCTRL] || ks[SDL_SCANCODE_RCTRL];
  const SDL_Scancode cameraLeft = SDL_GetScancodeFromKey(SDLK_a);
  float speed = CAMERA_SPEED / ui.zoom;
  if (ks[SDL_SCANCODE_LEFT] ||
      (!ctrl && cameraLeft != SDL_SCANCODE_UNKNOWN && ks[cameraLeft])) {
    ui.cam.x -= speed * dt;
  }
  if (ks[SDL_SCANCODE_RIGHT] || (!ctrl && ks[SDL_SCANCODE_D])) ui.cam.x += speed * dt;
  if (ks[SDL_SCANCODE_UP]    || (!ctrl && ks[SDL_SCANCODE_W])) ui.cam.y -= speed * dt;
  if (ks[SDL_SCANCODE_DOWN]  || (!ctrl && ks[SDL_SCANCODE_S])) ui.cam.y += speed * dt;
  ui.clampCam();
}

void handleAction(UIAction action, int payload, World& w, UIState& ui,
                  SDL_Window* window, bool& running) {
  switch (action) {
    case UIAction::StartGame:
    case UIAction::RestartGame:
      Audio::play(SfxType::UIButton);
      w.reset();
      resetForNewGame(w, ui);
      ui.screen = ScreenState::Playing;
      break;
    case UIAction::ResumeGame:
      Audio::play(SfxType::UIButton);
      ui.screen = ScreenState::Playing;
      break;
    case UIAction::OpenPause:
      ui.placing = false;
      ui.attackMoveMode = false;
      ui.dragging = false;
      clearRightDrag(ui);
      ui.screen = ScreenState::Paused;
      Audio::play(SfxType::PauseToggle);
      break;
    case UIAction::MainMenu:
      Audio::play(SfxType::UIButton);
      w.reset();
      resetForNewGame(w, ui);
      ui.screen = ScreenState::MainMenu;
      break;
    case UIAction::QuitGame:
      running = false;
      break;
    case UIAction::ToggleLanguage:
      ui.language = ui.language == Language::French ? Language::English : Language::French;
      Audio::play(SfxType::UIButton);
      break;
    case UIAction::ToggleFullscreen: {
      if (toggleFullscreen(window, ui)) {
        Audio::play(SfxType::UIButton);
      }
      break;
    }
    case UIAction::PlaceFarm:
      Audio::play(SfxType::UIButton);
      ui.attackMoveMode = false;
      clearRightDrag(ui);
      ui.placing = true;
      ui.placeKind = Kind::Farm;
      break;
    case UIAction::PlaceDepot:
      Audio::play(SfxType::UIButton);
      ui.attackMoveMode = false;
      clearRightDrag(ui);
      ui.placing = true;
      ui.placeKind = Kind::Depot;
      break;
    case UIAction::PlaceBarracks:
      Audio::play(SfxType::UIButton);
      ui.attackMoveMode = false;
      clearRightDrag(ui);
      ui.placing = true;
      ui.placeKind = Kind::Barracks;
      break;
    case UIAction::PlaceHall:
      Audio::play(SfxType::UIButton);
      ui.attackMoveMode = false;
      ui.repairMode = false;
      clearRightDrag(ui);
      ui.placing = true;
      ui.placeKind = Kind::Hall;
      break;
    case UIAction::RepairMode:
      if (hasWorkerSelected(w, ui)) {
        ui.placing = false;
        ui.attackMoveMode = false;
        clearRightDrag(ui);
        ui.repairMode = !ui.repairMode;
        Audio::play(SfxType::UIButton);
      }
      break;
    case UIAction::AdvanceTech2:
      if (ui.sel.size() == 1) {
        if (Entity* b = w.get(ui.sel[0])) w.startTech2(b->team);
      }
      break;
    case UIAction::TrainUnit:
      trainSelected(w, ui);
      break;
    case UIAction::TrainScout:
      trainScoutSelected(w, ui);
      break;
    case UIAction::TrainWarrior:
      trainWarriorSelected(w, ui);
      break;
    case UIAction::AttackMoveMode:
      if (hasCombatSelected(w, ui)) {
        ui.placing = false;
        clearRightDrag(ui);
        ui.attackMoveMode = !ui.attackMoveMode;
        Audio::play(SfxType::UIButton);
      }
      break;
    case UIAction::SelectIdleWorker:
      selectNextIdleWorker(w, ui);
      break;
    case UIAction::SelectControlGroup:
      selectControlGroup(w, ui, payload);
      break;
    case UIAction::CancelQueue:
      if (ui.sel.size() == 1 && payload >= 0) {
        if (Entity* b = w.get(ui.sel[0])) {
          if (b->team == 0 && w.cancelTrain(*b, static_cast<size_t>(payload))) {
            w.addPing(b->pos, 255, 170, 60);
          }
        }
      }
      break;
    case UIAction::CancelBuild:
      cancelSelectedBuildings(w, ui);
      break;
    case UIAction::DeconstructBuild:
      deconstructSelectedBuildings(w, ui);
      break;
    case UIAction::CancelDeconstruct:
      cancelDeconstructSelectedBuildings(w, ui);
      break;
    case UIAction::SelfDestructBuild:
      selfDestructSelectedBuildings(w, ui);
      break;
    case UIAction::CancelSelfDestruct:
      cancelSelfDestructSelectedBuildings(w, ui);
      break;
    case UIAction::ResetZoom:
      resetZoom(ui);
      Audio::play(SfxType::UIButton);
      break;
    case UIAction::ToggleMute:
      Audio::toggleMute();
      if (!Audio::isMuted()) Audio::play(SfxType::UIButton);
      break;
    case UIAction::VolumeDown:
      Audio::stepVolume(-0.1f);
      Audio::play(SfxType::UIButton);
      break;
    case UIAction::VolumeUp:
      Audio::stepVolume(0.1f);
      Audio::play(SfxType::UIButton);
      break;
    case UIAction::None:
      break;
  }
}

void handleKeyDown(const SDL_KeyboardEvent& kev, World& w, UIState& ui) {
  SDL_Keycode key = kev.keysym.sym;
  SDL_Scancode sc = kev.keysym.scancode;

  if (key == SDLK_ESCAPE) {
    if (ui.screen == ScreenState::Playing) {
      if (ui.rdragPending || ui.rdragActive) {
        clearRightDrag(ui);
        Audio::play(SfxType::UIButton);
      } else if (ui.repairMode) {
        ui.repairMode = false;
        Audio::play(SfxType::UIButton);
      } else if (ui.placing) {
        ui.placing = false;
        Audio::play(SfxType::UIButton);
      } else if (ui.attackMoveMode) {
        ui.attackMoveMode = false;
        Audio::play(SfxType::UIButton);
      } else {
        ui.dragging = false;
        ui.screen = ScreenState::Paused;
        Audio::play(SfxType::PauseToggle);
      }
    } else if (ui.screen == ScreenState::Paused) {
      ui.screen = ScreenState::Playing;
      Audio::play(SfxType::PauseToggle);
    }
    return;
  }

  if (!kev.repeat && key == SDLK_m) {
    Audio::toggleMute();
    if (!Audio::isMuted()) Audio::play(SfxType::UIButton);
    return;
  }

  if (ui.screen != ScreenState::Playing || w.state != 0) return;

  if (sc == SDL_SCANCODE_KP_PLUS || key == SDLK_PLUS || key == SDLK_EQUALS) {
    zoomAt(ui, UIState::ZOOM_STEP, SCREEN_W / 2, SCREEN_H / 2);
    return;
  }
  if (sc == SDL_SCANCODE_KP_MINUS || key == SDLK_MINUS) {
    zoomAt(ui, 1.f / UIState::ZOOM_STEP, SCREEN_W / 2, SCREEN_H / 2);
    return;
  }
  if (sc == SDL_SCANCODE_KP_0) {
    resetZoom(ui);
    Audio::play(SfxType::UIButton);
    return;
  }

  const bool ctrl = (kev.keysym.mod & KMOD_CTRL) != 0;

  if (!kev.repeat) {
    if (key == SDLK_TAB) {
      selectNextIdleWorker(w, ui);
      return;
    }

    if (ctrl && (sc == SDL_SCANCODE_GRAVE || key == 0xB2)) {
      if (unassignControlGroups(ui)) Audio::play(SfxType::GroupClear);
      return;
    }

    if (ctrl && sc == SDL_SCANCODE_D) {
      if (hasSelfDestructibleSelected(w, ui)) {
        selfDestructSelectedBuildings(w, ui);
      }
      return;
    }

    int groupIdx = -1;
    if (sc == SDL_SCANCODE_1 || sc == SDL_SCANCODE_KP_1) groupIdx = 0;
    else if (sc == SDL_SCANCODE_2 || sc == SDL_SCANCODE_KP_2) groupIdx = 1;
    else if (sc == SDL_SCANCODE_3 || sc == SDL_SCANCODE_KP_3) groupIdx = 2;

    if (groupIdx >= 0) {
      if (ctrl) {
        assignControlGroup(w, ui, groupIdx);
      } else {
        selectControlGroup(w, ui, groupIdx);
      }
      return;
    }
  }

  if (ctrl) return;

  bool hasCombat = hasCombatSelected(w, ui);
  bool hasWorkers = hasWorkerSelected(w, ui);

  if (!kev.repeat && sc == SDL_SCANCODE_F) {
    if (hasCombat) {
      ui.placing = false; ui.repairMode=false; clearRightDrag(ui); ui.attackMoveMode = true;
      Audio::play(SfxType::UIButton); return;
    }
    if (hasWorkers) {
      ui.attackMoveMode=false; ui.repairMode=false; clearRightDrag(ui); ui.placing=true; ui.placeKind=Kind::Farm;
      Audio::play(SfxType::UIButton); return;
    }
  }

  if (hasWorkers && !hasProducerSelected(w, ui)) {
    if (!kev.repeat && sc == SDL_SCANCODE_E) { ui.attackMoveMode=false;ui.repairMode=false;clearRightDrag(ui);ui.placing=true; ui.placeKind=Kind::Depot; Audio::play(SfxType::UIButton); }
    else if (!kev.repeat && sc == SDL_SCANCODE_B) { ui.attackMoveMode=false;ui.repairMode=false;clearRightDrag(ui);ui.placing=true; ui.placeKind=Kind::Barracks; Audio::play(SfxType::UIButton); }
    else if (!kev.repeat && sc == SDL_SCANCODE_H) { ui.attackMoveMode=false;ui.repairMode=false;clearRightDrag(ui);ui.placing=true; ui.placeKind=Kind::Hall; Audio::play(SfxType::UIButton); }
    else if (!kev.repeat && sc == SDL_SCANCODE_T) { ui.attackMoveMode=false;ui.repairMode=false;clearRightDrag(ui);ui.placing=true; ui.placeKind=Kind::WatchTower; Audio::play(SfxType::UIButton); }
    else if (!kev.repeat && sc == SDL_SCANCODE_Y && w.teamTech[0]>=2) { ui.attackMoveMode=false;ui.repairMode=false;clearRightDrag(ui);ui.placing=true; ui.placeKind=Kind::Stable; Audio::play(SfxType::UIButton); }
    else if (!kev.repeat && sc == SDL_SCANCODE_N && w.teamTech[0]>=2) { ui.attackMoveMode=false;ui.repairMode=false;clearRightDrag(ui);ui.placing=true; ui.placeKind=Kind::Foundry; Audio::play(SfxType::UIButton); }
  }

  if (!kev.repeat && sc == SDL_SCANCODE_Q && (hasHallSelected(w, ui) || hasBarracksSelected(w, ui))) trainSelected(w, ui);
  if (!kev.repeat && sc == SDL_SCANCODE_E && !hasWorkers) {
    if (hasHallSelected(w, ui)) trainScoutSelected(w, ui);
    if (hasBarracksSelected(w, ui)) trainKindSelected(w, ui, w.teamTech[0]>=2 ? Kind::Warrior : Kind::Archer);
  }
  if (!kev.repeat && sc == SDL_SCANCODE_C && hasBarracksSelected(w, ui)) trainKindSelected(w,ui,Kind::Militia);
  if (!kev.repeat && sc == SDL_SCANCODE_V && hasBarracksSelected(w, ui)) trainKindSelected(w,ui,Kind::Pikeman);
  if (!kev.repeat && sc == SDL_SCANCODE_T && hasBarracksSelected(w, ui) && w.teamTech[0]>=2) trainKindSelected(w,ui,Kind::Musketeer);
  if (!kev.repeat && sc == SDL_SCANCODE_B && hasBarracksSelected(w, ui) && w.teamTech[0]>=2) trainKindSelected(w,ui,Kind::Skirmisher);
  if (!kev.repeat && sc == SDL_SCANCODE_Q) {
    bool started=false, failed=false;
    for(int id:ui.sel) if(Entity* b=w.get(id)){
      if(b->kind==Kind::Stable){if(w.train(*b,Kind::Hussar))started=true;else failed=true;}
      if(b->kind==Kind::Foundry){if(w.train(*b,Kind::Grenadier))started=true;else failed=true;}
    }
    if(started)Audio::play(SfxType::TrainStart);else if(failed)Audio::play(SfxType::Error);
  }
  if (!kev.repeat && sc == SDL_SCANCODE_E) {
    bool started=false, failed=false;
    for(int id:ui.sel) if(Entity* b=w.get(id)){
      if(b->kind==Kind::Stable){if(w.train(*b,Kind::Dragoon))started=true;else failed=true;}
      if(b->kind==Kind::Foundry){if(w.train(*b,Kind::Falconet))started=true;else failed=true;}
    }
    if(started)Audio::play(SfxType::TrainStart);else if(failed)Audio::play(SfxType::Error);
  }

  if (!kev.repeat && sc == SDL_SCANCODE_G) {
    if (ui.sel.size()==1) if(Entity* b=w.get(ui.sel[0])) {
      if(b->kind==Kind::Hall) w.startTech2(b->team);
      else if(b->kind==Kind::Barracks) w.startBarracksUpgrade(*b);
      else if(b->kind==Kind::WatchTower) w.startTowerUpgrade(*b);
    }
  }

  if (!kev.repeat && sc == SDL_SCANCODE_V && hasWorkers) {
    ui.placing = false;
    ui.attackMoveMode = false;
    clearRightDrag(ui);
    ui.repairMode = !ui.repairMode;
    Audio::play(SfxType::UIButton);
  }

  if (!kev.repeat && sc == SDL_SCANCODE_R &&
      !hasUnitSelected(w, ui) && hasDeconstructibleSelected(w, ui)) {
    deconstructSelectedBuildings(w, ui);
  }

  if (!kev.repeat && (sc == SDL_SCANCODE_X || sc == SDL_SCANCODE_DELETE)) {
    if (ui.sel.size()==1) if(Entity* b=w.get(ui.sel[0])) if(b->bld.upgrading) w.cancelBuildingUpgrade(*b);
    if (hasHallSelected(w,ui) && ui.sel.size()==1) w.cancelTech2(0);
    if (hasSelfDestructingSelected(w, ui)) {
      cancelSelfDestructSelectedBuildings(w, ui);
    } else if (hasDeconstructingSelected(w, ui)) {
      cancelDeconstructSelectedBuildings(w, ui);
    } else if (hasUnderConstructionSelected(w, ui)) {
      cancelSelectedBuildings(w, ui);
    }
  }
}

void handleMouseDown(const SDL_MouseButtonEvent& ev, World& w, UIState& ui,
                     SDL_Window* window, bool& running) {
  ui.mx = ev.x;
  ui.my = ev.y;

  if (ev.button == SDL_BUTTON_LEFT) {
    // Clic gauche pendant un tracé clic droit : annule la formation sans lancer de sélection.
    if (ui.rdragPending || ui.rdragActive) {
      if (!ui.rdragAttackMove) {
        clearRightDrag(ui);
        Audio::play(SfxType::UIButton);
      }
      return;
    }

    UIAction act = UIAction::None;
    int payload = -1;
    bool enabled = false;
    if (Renderer::hitTestButtons(w, ui, ev.x, ev.y, act, payload, enabled)) {
      if (enabled) handleAction(act, payload, w, ui, window, running);
      else Audio::play(SfxType::Error);
      return;
    }
    if (ui.screen == ScreenState::Playing &&
        ((ev.x >= 8 && ev.x < 683 && ev.y >= 8 && ev.y < 48) ||
         (!ui.sel.empty() && ev.x >= 8 && ev.x < 654 &&
          ev.y >= SCREEN_H - 98 && ev.y < SCREEN_H - 8))) {
      return;
    }
    if (ui.screen != ScreenState::Playing || w.state != 0) return;

    int mx0 = 0, my0 = 0;
    bool inMini = isInMinimap(ev.x, ev.y, mx0, my0);

    if (ui.attackMoveMode) {
      bool shift = isShiftDown();
      if (inMini) {
        commandAttackMove(w, ui, minimapToWorld(ev.x, ev.y, mx0, my0), shift);
        if (!shift) ui.attackMoveMode = false;
        return;
      }
      if (hasUnitSelected(w, ui)) {
        ui.rdragPending = true;
        ui.rdragActive = false;
        ui.rdragAttackMove = true;
        ui.rdragStartSX = ev.x;
        ui.rdragStartSY = ev.y;
        ui.rdragPoints.clear();
        ui.rdragPoints.push_back(ui.s2w(ev.x, ev.y));
        return;
      }
      if (!shift) ui.attackMoveMode = false;
      return;
    }

    if (inMini) {
      Vec2 wp = minimapToWorld(ev.x, ev.y, mx0, my0);
      centerCameraOn(ui, wp);
      return;
    }
    if (ui.repairMode) {
      Vec2 wp = ui.s2w(ev.x, ev.y);
      Entity* t = pickWorld(w, wp);
      if (t && t->alive && t->team == 0 && isOwnedStructure(*t) && t->bld.progress >= 1.f) {
        int issued = 0;
        for (int id : ui.sel) {
          if (Entity* u = w.get(id)) {
            if (u->alive && u->team == 0 && u->kind == Kind::Worker) {
              if (w.orderRepair(*u, t->id)) issued++;
            }
          }
        }
        if (issued > 0) {
          w.addPing(t->pos, 120, 255, 120);
          Audio::play(SfxType::OrderBuild);
        } else {
          Audio::play(SfxType::Error);
        }
      } else {
        Audio::play(SfxType::Error);
      }
      ui.repairMode = false;
      return;
    }
    if (ui.placing) {
      placeAtMouse(w, ui);
      return;
    }

    const float qmx = ev.x / ui.zoom;
    const float qmy = ev.y / ui.zoom;
    for (int id : w.buildingIds) {
      Entity* b = w.get(id);
      if (!b || !b->alive || b->team != 0 || !isProducer(*b) || b->bld.queue.empty()) continue;
      for (size_t q = 0; q < b->bld.queue.size(); q++) {
        SDL_Rect qr = Renderer::worldQueueRect(*b, q, ui);
        if (qmx >= qr.x && qmx < qr.x + qr.w && qmy >= qr.y && qmy < qr.y + qr.h) {
          if (w.cancelTrain(*b, q)) {
            w.addPing(b->pos, 255, 170, 60);
          }
          return;
        }
      }
    }

    ui.dragging = true;
    ui.dragX = ev.x;
    ui.dragY = ev.y;
  } else if (ev.button == SDL_BUTTON_RIGHT) {
    if (ui.screen != ScreenState::Playing || w.state != 0) return;
    if ((ev.x >= 8 && ev.x < 683 && ev.y >= 8 && ev.y < 48) ||
        (!ui.sel.empty() && ev.x >= 8 && ev.x < 654 &&
         ev.y >= SCREEN_H - 98 && ev.y < SCREEN_H - 8)) {
      return;
    }
    if (ui.rdragPending && ui.rdragAttackMove) {
      clearRightDrag(ui);
      ui.attackMoveMode = false;
      Audio::play(SfxType::UIButton);
      return;
    }
    if (ui.placing) {
      ui.placing = false;
      Audio::play(SfxType::UIButton);
      return;
    }
    if (ui.attackMoveMode) {
      ui.attackMoveMode = false;
      Audio::play(SfxType::UIButton);
      return;
    }

    int mx0 = 0, my0 = 0;
    if (isInMinimap(ev.x, ev.y, mx0, my0)) {
      command(w, ui, minimapToWorld(ev.x, ev.y, mx0, my0), isShiftDown());
      return;
    }

    if (hasUnitSelected(w, ui)) {
      ui.rdragPending = true;
      ui.rdragActive = false;
      ui.rdragAttackMove = false;
      ui.rdragStartSX = ev.x;
      ui.rdragStartSY = ev.y;
      ui.rdragPoints.clear();
      ui.rdragPoints.push_back(ui.s2w(ev.x, ev.y));
    } else {
      command(w, ui, ui.s2w(ev.x, ev.y), isShiftDown());
    }
  }
}

void handleMouseUp(const SDL_MouseButtonEvent& ev, World& w, UIState& ui) {
  ui.mx = ev.x;
  ui.my = ev.y;

  if (ev.button == SDL_BUTTON_LEFT && ui.dragging) {
    ui.dragging = false;
    selectRect(w, ui, ui.dragX, ui.dragY, ev.x, ev.y);
    return;
  }

  const bool finishAttackDrag = (ev.button == SDL_BUTTON_LEFT &&
                                 ui.rdragPending && ui.rdragAttackMove);
  const bool finishMoveDrag = (ev.button == SDL_BUTTON_RIGHT &&
                               ui.rdragPending && !ui.rdragAttackMove);
  if (!finishAttackDrag && !finishMoveDrag) return;

  const bool wasActive = ui.rdragActive;
  const bool isAtk = ui.rdragAttackMove;
  const bool append = isShiftDown();
  const Vec2 startWp = ui.rdragPoints.empty()
                           ? ui.s2w(ui.rdragStartSX, ui.rdragStartSY)
                           : ui.rdragPoints.front();

  if (ui.screen == ScreenState::Playing && w.state == 0) {
    if (wasActive && ui.rdragPoints.size() >= 2) {
      std::vector<FormationSlotPreview> slots;
      if (computeDrawLinePreview(w, ui, slots)) {
        for (const auto& s : slots) {
          Entity* u = w.get(s.unitId);
          if (!u || !u->alive || u->team != 0) continue;
          bool queueFlag = append && (u->order != Order::None);
          if (isAtk) w.orderAttackMove(*u, s.dest, queueFlag);
          else w.orderMove(*u, s.dest, queueFlag);
        }
        Vec2 mid = ui.rdragPoints[ui.rdragPoints.size() / 2];
        if (isAtk) {
          if (append) w.addPing(mid, 255, 115, 80);
          else w.addPing(mid, 255, 85, 65);
          Audio::play(SfxType::OrderAttackMove);
        } else {
          if (append) w.addPing(mid, 100, 245, 195);
          else w.addPing(mid, 90, 245, 130);
          Audio::play(SfxType::OrderMove);
        }
      }
    } else {
      if (isAtk) commandAttackMove(w, ui, startWp, append);
      else command(w, ui, startWp, append);
    }

    if (isAtk && !append) {
      ui.attackMoveMode = false;
    }
  }
  clearRightDrag(ui);
}

void handleMouseMotion(int x, int y, UIState& ui) {
  ui.mx = x;
  ui.my = y;
  if (!ui.rdragPending || ui.screen != ScreenState::Playing) return;

  Vec2 wp = ui.s2w(x, y);
  if (!ui.rdragActive) {
    int sdx = x - ui.rdragStartSX;
    int sdy = y - ui.rdragStartSY;
    if (sdx * sdx + sdy * sdy < RDRAG_THRESHOLD_PX * RDRAG_THRESHOLD_PX) return;
    ui.rdragActive = true;
    if (ui.rdragPoints.empty() || dist2(wp, ui.rdragPoints.back()) > 0.25f) {
      ui.rdragPoints.push_back(wp);
    }
    return;
  }

  float minSeg = std::clamp(6.f / ui.zoom, 3.f, 18.f);
  if (ui.rdragPoints.size() < RDRAG_MAX_POINTS &&
      dist2(wp, ui.rdragPoints.back()) >= minSeg * minSeg) {
    ui.rdragPoints.push_back(wp);
  }
}

void handleMouseWheel(const SDL_MouseWheelEvent& ev, UIState& ui) {
  if (ui.screen != ScreenState::Playing) return;
  int dy = ev.y;
  if (ev.direction == SDL_MOUSEWHEEL_FLIPPED) dy = -dy;
  if (dy == 0) return;

  float factor = (dy > 0) ? UIState::ZOOM_STEP : (1.f / UIState::ZOOM_STEP);
  for (int i = 0; i < std::abs(dy); i++) {
    zoomAt(ui, factor, ui.mx, ui.my);
  }
}

}  // namespace Input