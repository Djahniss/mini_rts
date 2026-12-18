#include "sim/Game.h"

#include <algorithm>
#include <cmath>

using namespace Balance;

namespace {

constexpr float TWO_PI = 6.2831853f;

bool isStationaryUnit(const Entity& u) {
  if (u.order == Order::None) return true;
  if (u.order == Order::Gather && u.gather.phase == GatherPhase::Harvesting) return true;
  if ((u.order == Order::Build || u.order == Order::Deconstruct || u.order == Order::Repair) &&
      u.move.pathIdx >= u.move.path.size()) return true;
  if (u.order == Order::Attack && u.move.pathIdx >= u.move.path.size()) return true;
  return false;
}

bool isWorkingLocked(const Entity& u) {
  return (u.order == Order::Gather && u.gather.phase == GatherPhase::Harvesting) ||
         ((u.order == Order::Build || u.order == Order::Deconstruct || u.order == Order::Repair) &&
          u.move.pathIdx >= u.move.path.size());
}

bool isEcoTransit(const Entity& u) {
  return u.kind == Kind::Worker &&
         (u.order == Order::Gather || u.order == Order::Build ||
          u.order == Order::Deconstruct || u.order == Order::Repair) &&
         !isStationaryUnit(u);
}

bool unitsCollide(const Entity& mover, const Entity& other) {
  if (mover.team != other.team) return true;
  if (mover.kind == Kind::Worker &&
      (mover.order == Order::Gather || mover.order == Order::Build ||
       mover.order == Order::Deconstruct || mover.order == Order::Repair)) {
    return false;
  }
  if (other.kind == Kind::Worker &&
      (other.order == Order::Gather || other.order == Order::Build ||
       other.order == Order::Deconstruct || other.order == Order::Repair) &&
      !isStationaryUnit(other)) {
    return false;
  }
  return true;
}

float wallPenetration(const World& w, Vec2 pos, float rad) {
  float worst = 0.f;
  const float mapW = static_cast<float>(MAP_W * TILE);
  const float mapH = static_cast<float>(MAP_H * TILE);
  worst = std::max(worst, rad - pos.x);
  worst = std::max(worst, rad - pos.y);
  worst = std::max(worst, pos.x - (mapW - rad));
  worst = std::max(worst, pos.y - (mapH - rad));

  int x0 = std::max(0, tileOf(pos.x - rad));
  int x1 = std::min(MAP_W - 1, tileOf(pos.x + rad));
  int y0 = std::max(0, tileOf(pos.y - rad));
  int y1 = std::min(MAP_H - 1, tileOf(pos.y + rad));
  for (int ty = y0; ty <= y1; ty++) {
    for (int tx = x0; tx <= x1; tx++) {
      if (!w.isBlocked(tx, ty)) continue;
      float rx0 = static_cast<float>(tx * TILE);
      float ry0 = static_cast<float>(ty * TILE);
      float cx = std::clamp(pos.x, rx0, rx0 + TILE);
      float cy = std::clamp(pos.y, ry0, ry0 + TILE);
      float dx = pos.x - cx;
      float dy = pos.y - cy;
      float d = std::sqrt(dx * dx + dy * dy);
      if (d < rad) worst = std::max(worst, rad - d);
    }
  }
  return worst;
}

bool isSpotTaken(const World& w, Vec2 pos, float radius, int ignoreId, float extraPad) {
  for (int id : w.unitIds) {
    if (id == ignoreId) continue;
    const Entity* o = w.get(id);
    if (!o || !o->alive) continue;
    float minD = radius + unitRadius(o->kind) + extraPad;
    float minD2 = minD * minD;

    if (isStationaryUnit(*o)) {
      Vec2 d = pos - o->pos;
      if (d.x * d.x + d.y * d.y < minD2) return true;
    }

    if (o->order == Order::Move ||
        o->order == Order::AttackMove ||
        (o->order == Order::Gather && o->gather.phase == GatherPhase::GoingToNode) ||
        ((o->order == Order::Build || o->order == Order::Deconstruct || o->order == Order::Repair) &&
         o->move.pathIdx < o->move.path.size())) {
      Vec2 reserved = !o->move.path.empty() ? o->move.path.back() : o->move.dest;
      Vec2 d = pos - reserved;
      if (d.x * d.x + d.y * d.y < minD2) return true;
    }
  }
  return false;
}

bool findFreeSpotWithPad(const World& w, Vec2 base, Vec2 center, float unitRad,
                         int ignoreId, float extraPad, Vec2& out) {
  const float mapW = static_cast<float>(MAP_W * TILE);
  const float mapH = static_cast<float>(MAP_H * TILE);
  const float wallPad = unitRad + WALL_CLEARANCE_PAD;

  if (!w.isCircleBlocked(base, wallPad) && !isSpotTaken(w, base, unitRad, ignoreId, extraPad)) {
    out = base;
    return true;
  }

  const float step = std::max(14.f, unitRad * 2.f + extraPad);
  for (int ring = 1; ring <= 12; ring++) {
    float rad = step * static_cast<float>(ring);
    int samples = std::max(10, static_cast<int>(std::ceil(TWO_PI * rad / (step * 0.85f))));
    float bestDist = 1e9f;
    bool found = false;
    for (int i = 0; i < samples; i++) {
      float ang = TWO_PI * static_cast<float>(i) / static_cast<float>(samples);
      Vec2 cand{base.x + std::cos(ang) * rad, base.y + std::sin(ang) * rad};
      if (cand.x < wallPad || cand.y < wallPad ||
          cand.x > mapW - wallPad || cand.y > mapH - wallPad) {
        continue;
      }
      if (w.isCircleBlocked(cand, wallPad)) continue;
      if (isSpotTaken(w, cand, unitRad, ignoreId, extraPad)) continue;
      float d = dist(center, cand);
      if (d < bestDist) {
        bestDist = d;
        out = cand;
        found = true;
      }
    }
    if (found) return true;
  }
  return false;
}

}  // namespace

bool World::isCircleBlocked(Vec2 pos, float rad) const {
  const float mapW = static_cast<float>(MAP_W * TILE);
  const float mapH = static_cast<float>(MAP_H * TILE);
  if (pos.x < rad || pos.y < rad || pos.x > mapW - rad || pos.y > mapH - rad) {
    return true;
  }
  int x0 = tileOf(pos.x - rad);
  int x1 = tileOf(pos.x + rad);
  int y0 = tileOf(pos.y - rad);
  int y1 = tileOf(pos.y + rad);
  float r2 = rad * rad;
  for (int ty = y0; ty <= y1; ty++) {
    for (int tx = x0; tx <= x1; tx++) {
      if (!isBlocked(tx, ty)) continue;
      float rx0 = static_cast<float>(tx * TILE);
      float ry0 = static_cast<float>(ty * TILE);
      float cx = std::clamp(pos.x, rx0, rx0 + TILE);
      float cy = std::clamp(pos.y, ry0, ry0 + TILE);
      float dx = pos.x - cx;
      float dy = pos.y - cy;
      if (dx * dx + dy * dy < r2) return true;
    }
  }
  return false;
}

void World::resolveWallOverlap(Entity& e) const {
  float rad = unitRadius(e.kind);
  const float mapW = static_cast<float>(MAP_W * TILE);
  const float mapH = static_cast<float>(MAP_H * TILE);
  e.pos.x = std::clamp(e.pos.x, rad, mapW - rad);
  e.pos.y = std::clamp(e.pos.y, rad, mapH - rad);

  for (int pass = 0; pass < 2; pass++) {
    int x0 = std::max(0, tileOf(e.pos.x - rad));
    int x1 = std::min(MAP_W - 1, tileOf(e.pos.x + rad));
    int y0 = std::max(0, tileOf(e.pos.y - rad));
    int y1 = std::min(MAP_H - 1, tileOf(e.pos.y + rad));
    for (int ty = y0; ty <= y1; ty++) {
      for (int tx = x0; tx <= x1; tx++) {
        if (!isBlocked(tx, ty)) continue;
        float rx0 = static_cast<float>(tx * TILE);
        float ry0 = static_cast<float>(ty * TILE);
        float rx1 = rx0 + TILE;
        float ry1 = ry0 + TILE;
        float cx = std::clamp(e.pos.x, rx0, rx1);
        float cy = std::clamp(e.pos.y, ry0, ry1);
        float dx = e.pos.x - cx;
        float dy = e.pos.y - cy;
        float d2 = dx * dx + dy * dy;
        if (d2 >= rad * rad) continue;
        if (d2 > 0.0001f) {
          float d = std::sqrt(d2);
          float push = (rad - d) + 0.05f;
          e.pos.x += (dx / d) * push;
          e.pos.y += (dy / d) * push;
        } else {
          float dl = e.pos.x - rx0;
          float dr = rx1 - e.pos.x;
          float dt = e.pos.y - ry0;
          float db = ry1 - e.pos.y;
          float m = std::min({dl, dr, dt, db});
          if (m == dl) e.pos.x = rx0 - rad - 0.1f;
          else if (m == dr) e.pos.x = rx1 + rad + 0.1f;
          else if (m == dt) e.pos.y = ry0 - rad - 0.1f;
          else e.pos.y = ry1 + rad + 0.1f;
        }
      }
    }
    e.pos.x = std::clamp(e.pos.x, rad, mapW - rad);
    e.pos.y = std::clamp(e.pos.y, rad, mapH - rad);
  }
}

void World::resolveUnitOverlaps(float dt) {
  const size_t n = unitIds.size();
  if (n < 2) return;
  const float maxStepPerPass = 120.f * std::max(dt, 0.001f);

  for (int pass = 0; pass < 3; pass++) {
    bool anyMoved = false;
    for (size_t i = 0; i < n; i++) {
      Entity* a = get(unitIds[i]);
      if (!a || !a->alive) continue;
      float ra = unitRadius(a->kind);

      for (size_t j = i + 1; j < n; j++) {
        Entity* b = get(unitIds[j]);
        if (!b || !b->alive) continue;

        if (a->team == b->team && (isEcoTransit(*a) || isEcoTransit(*b))) continue;

        float rb = unitRadius(b->kind);
        bool aStat = isStationaryUnit(*a);
        bool bStat = isStationaryUnit(*b);
        bool aLock = isWorkingLocked(*a);
        bool bLock = isWorkingLocked(*b);

        float pad = 0.f;
        if (a->team == b->team) {
          if (aStat && bStat) {
            pad = (aLock && bLock) ? 0.5f : IDLE_SEPARATION_PAD;
          } else {
            pad = 1.5f;
          }
        }
        float minD = ra + rb + pad;

        Vec2 diff = b->pos - a->pos;
        float d2 = diff.x * diff.x + diff.y * diff.y;
        if (d2 >= minD * minD - 0.01f) continue;

        float d = std::sqrt(d2);
        Vec2 nrm;
        if (d > 0.001f) {
          nrm = diff * (1.f / d);
        } else {
          float ang = static_cast<float>((a->id * 73 + b->id * 37) % 360) * (TWO_PI / 360.f);
          nrm = {std::cos(ang), std::sin(ang)};
          d = 0.f;
        }

        float pen = minD - d;
        float wa = 0.5f, wb = 0.5f;
        if (aLock && !bLock) { wa = 0.f; wb = 1.f; }
        else if (bLock && !aLock) { wa = 1.f; wb = 0.f; }
        else if (aStat && !bStat) { wa = 0.25f; wb = 0.75f; }
        else if (bStat && !aStat) { wa = 0.75f; wb = 0.25f; }

        float pushA = std::min(pen * wa, maxStepPerPass);
        float pushB = std::min(pen * wb, maxStepPerPass);

        if (pushA > 0.01f) {
          Vec2 prev = a->pos;
          a->pos = a->pos - nrm * pushA;
          resolveWallOverlap(*a);
          if (isBlocked(tileOf(a->pos.x), tileOf(a->pos.y))) a->pos = prev;
          else anyMoved = true;
        }
        if (pushB > 0.01f) {
          Vec2 prev = b->pos;
          b->pos = b->pos + nrm * pushB;
          resolveWallOverlap(*b);
          if (isBlocked(tileOf(b->pos.x), tileOf(b->pos.y))) b->pos = prev;
          else anyMoved = true;
        }
      }
    }
    if (!anyMoved) break;
  }
}

bool World::isUnitOverlapping(Vec2 pos, float radius, int ignoreId) const {
  for (int id : unitIds) {
    if (id == ignoreId) continue;
    const Entity* o = get(id);
    if (!o || !o->alive) continue;
    float minD = radius + unitRadius(o->kind);
    Vec2 d = pos - o->pos;
    if (d.x * d.x + d.y * d.y < minD * minD - 0.05f) return true;
  }
  return false;
}

bool World::isOverlappingStationaryUnit(Vec2 pos, float radius, int ignoreId) const {
  for (int id : unitIds) {
    if (id == ignoreId) continue;
    const Entity* o = get(id);
    if (!o || !o->alive || !isStationaryUnit(*o)) continue;
    float minD = radius + unitRadius(o->kind);
    Vec2 d = pos - o->pos;
    if (d.x * d.x + d.y * d.y < minD * minD - 0.05f) return true;
  }
  return false;
}

bool World::isSpotReservedOrOccupied(Vec2 pos, float radius, int ignoreId) const {
  return isSpotTaken(*this, pos, radius, ignoreId, 2.0f);
}

float World::worstOverlap(const Entity& mover, Vec2 pos) const {
  float myRad = unitRadius(mover.kind);
  float worst = 0.f;
  for (int id : unitIds) {
    if (id == mover.id) continue;
    const Entity* o = get(id);
    if (!o || !o->alive || !unitsCollide(mover, *o)) continue;
    float minD = myRad + unitRadius(o->kind);
    float d = dist(pos, o->pos);
    if (d < minD) worst = std::max(worst, minD - d);
  }
  return worst;
}

bool World::moveUnitWithCollision(Entity& e, Vec2 delta) {
  float stepLen = len(delta);
  if (stepLen < 0.0001f) return true;

  float myRad = unitRadius(e.kind);
  float curWall = wallPenetration(*this, e.pos, myRad);
  float curUnit = worstOverlap(e, e.pos);

  auto wallOk = [&](Vec2 p) -> bool {
    float wp = wallPenetration(*this, p, myRad);
    if (wp <= 0.02f) return true;
    return curWall > 0.02f && wp < curWall - 0.005f;
  };

  auto validStrict = [&](Vec2 p) -> bool {
    if (!wallOk(p)) return false;
    float ov = worstOverlap(e, p);
    if (ov <= 0.05f) return true;
    return curUnit > 0.05f && ov < curUnit - 0.01f;
  };

  Vec2 direct = e.pos + delta;
  if (validStrict(direct)) {
    e.pos = direct;
    return true;
  }

  // Glissement le long des murs / bâtiments
  if (!wallOk(direct)) {
    Vec2 sx{e.pos.x + delta.x, e.pos.y};
    Vec2 sy{e.pos.x, e.pos.y + delta.y};
    if (std::abs(delta.x) >= std::abs(delta.y)) {
      if (std::abs(delta.x) > 0.01f && validStrict(sx)) { e.pos = sx; return true; }
      if (std::abs(delta.y) > 0.01f && validStrict(sy)) { e.pos = sy; return true; }
    } else {
      if (std::abs(delta.y) > 0.01f && validStrict(sy)) { e.pos = sy; return true; }
      if (std::abs(delta.x) > 0.01f && validStrict(sx)) { e.pos = sx; return true; }
    }
    if (std::abs(delta.x) > 0.01f && wallOk(sx) && worstOverlap(e, sx) <= 3.5f) {
      e.pos = sx;
      return true;
    }
    if (std::abs(delta.y) > 0.01f && wallOk(sy) && worstOverlap(e, sy) <= 3.5f) {
      e.pos = sy;
      return true;
    }
  }

  // Glissement tangentiel autour de l'unité qui bloque (avec côté persistant)
  const Entity* blocker = nullptr;
  float bestPen = 0.f;
  for (int id : unitIds) {
    if (id == e.id) continue;
    const Entity* o = get(id);
    if (!o || !o->alive || !unitsCollide(e, *o)) continue;
    float minD = myRad + unitRadius(o->kind);
    float d = dist(direct, o->pos);
    if (d < minD && (minD - d) > bestPen) {
      bestPen = minD - d;
      blocker = o;
    }
  }

  if (blocker) {
    Vec2 dir = delta * (1.f / stepLen);
    Vec2 diff = e.pos - blocker->pos;
    float dl = len(diff);
    Vec2 n = (dl > 0.001f) ? (diff * (1.f / dl)) : Vec2{-dir.x, -dir.y};

    int side = e.move.avoidSide;
    if (side == 0) {
      Vec2 tLeft{-n.y, n.x};
      Vec2 tRight{n.y, -n.x};
      Vec2 worldRight{-dir.y, dir.x};
      side = (tRight.x * worldRight.x + tRight.y * worldRight.y >
              tLeft.x * worldRight.x + tLeft.y * worldRight.y)
                 ? -1
                 : 1;
      e.move.avoidSide = static_cast<int8_t>(side);
      e.move.avoidTimer = 0.45f;
    }

    Vec2 tPref = (side > 0) ? Vec2{-n.y, n.x} : Vec2{n.y, -n.x};
    Vec2 tOther = {-tPref.x, -tPref.y};

    const Vec2 candidates[4] = {
        e.pos + tPref * stepLen,
        e.pos + (tPref * 0.85f + n * 0.25f) * stepLen,
        e.pos + tOther * stepLen,
        e.pos + (tOther * 0.85f + n * 0.25f) * stepLen,
    };
    for (int i = 0; i < 4; i++) {
      if (validStrict(candidates[i])) {
        if (i >= 2) {
          e.move.avoidSide = static_cast<int8_t>(-side);
          e.move.avoidTimer = 0.45f;
        }
        e.pos = candidates[i];
        return true;
      }
    }

    // Tolérance souple contre les alliés pour éviter le blocage complet dans un goulet
    if (blocker->team == e.team && !isWorkingLocked(*blocker) && wallOk(direct) &&
        worstOverlap(e, direct) <= 3.5f) {
      e.pos = direct;
      return true;
    }
  }

  Vec2 half = e.pos + delta * 0.5f;
  if (validStrict(half)) {
    e.pos = half;
    return true;
  }

  return false;
}

bool World::findSpawnPos(const Entity& b, Vec2 prefer, Vec2& out, float unitRad) const {
  int n = stats(b.kind).tiles;
  const Vec2 offsets[5] = {{0.f, 0.f}, {-7.f, -7.f}, {7.f, -7.f}, {-7.f, 7.f}, {7.f, 7.f}};
  for (int r = 1; r <= 12; r++) {
    float best = 1e9f;
    bool found = false;
    for (int y = b.bld.ty - r; y < b.bld.ty + n + r; y++) {
      for (int x = b.bld.tx - r; x < b.bld.tx + n + r; x++) {
        bool inner = x >= b.bld.tx - r + 1 && x < b.bld.tx + n + r - 1 &&
                     y >= b.bld.ty - r + 1 && y < b.bld.ty + n + r - 1;
        if (inner || isBlocked(x, y)) continue;
        Vec2 tc = tileCenter(x, y);
        for (const Vec2& off : offsets) {
          Vec2 cand = tc + off;
          if (isCircleBlocked(cand, unitRad)) continue;
          if (isUnitOverlapping(cand, unitRad + 1.5f, -1)) continue;
          float d = dist(prefer, cand);
          if (d < best) {
            best = d;
            out = cand;
            found = true;
          }
        }
      }
    }
    if (found) return true;
  }
  return nearestFreeAround(b, prefer, out);
}

bool World::findUnoccupiedNear(Vec2 near, float unitRad, int ignoreId, Vec2& out) const {
  int cx = std::clamp(tileOf(near.x), 0, MAP_W - 1);
  int cy = std::clamp(tileOf(near.y), 0, MAP_H - 1);
  const Vec2 offsets[5] = {{0.f, 0.f}, {-7.f, -7.f}, {7.f, -7.f}, {-7.f, 7.f}, {7.f, 7.f}};
  for (int r = 0; r <= 10; r++) {
    float best = 1e9f;
    bool found = false;
    for (int y = cy - r; y <= cy + r; y++) {
      for (int x = cx - r; x <= cx + r; x++) {
        if (std::max(std::abs(x - cx), std::abs(y - cy)) != r || isBlocked(x, y)) continue;
        Vec2 tc = tileCenter(x, y);
        for (const Vec2& off : offsets) {
          Vec2 cand = tc + off;
          if (isCircleBlocked(cand, unitRad)) continue;
          if (isUnitOverlapping(cand, unitRad + 1.5f, ignoreId)) continue;
          float d = dist(near, cand);
          if (d < best) {
            best = d;
            out = cand;
            found = true;
          }
        }
      }
    }
    if (found) return true;
  }
  return false;
}

bool World::findFreeSpotNear(Vec2 center, float unitRad, int ignoreId, Vec2& out) const {
  const float wallPad = unitRad + WALL_CLEARANCE_PAD;
  Vec2 base{std::clamp(center.x, wallPad, static_cast<float>(MAP_W * TILE) - wallPad),
            std::clamp(center.y, wallPad, static_cast<float>(MAP_H * TILE) - wallPad)};
  if (isBlocked(tileOf(base.x), tileOf(base.y))) {
    int fx = 0, fy = 0;
    if (!nearestFree(tileOf(base.x), tileOf(base.y), base, fx, fy)) return false;
    base = tileCenter(fx, fy);
  }

  // 1er essai : espacement confortable (ex. 24 px entre archers autour d'un drapeau de ralliement)
  if (findFreeSpotWithPad(*this, base, center, unitRad, ignoreId, RALLY_SPACING_PAD, out)) {
    return true;
  }
  // 2e essai : zone serrée, repli vers espacement compact
  if (findFreeSpotWithPad(*this, base, center, unitRad, ignoreId, 3.0f, out)) {
    return true;
  }
  return findUnoccupiedNear(base, unitRad, ignoreId, out);
}

bool World::hasAdjacentFreeTile(const Entity& t) const {
  int n = stats(t.kind).tiles;
  for (int y = t.bld.ty - 1; y <= t.bld.ty + n; y++) {
    for (int x = t.bld.tx - 1; x <= t.bld.tx + n; x++) {
      if (x >= t.bld.tx && x < t.bld.tx + n && y >= t.bld.ty && y < t.bld.ty + n) continue;
      if (!isBlocked(x, y)) return true;
    }
  }
  return false;
}

bool World::findWorkSpotAround(const Entity& t, const Entity& worker, Vec2& out) const {
  int n = stats(t.kind).tiles;
  float bx0 = static_cast<float>(t.bld.tx * TILE);
  float by0 = static_cast<float>(t.bld.ty * TILE);
  float bx1 = static_cast<float>((t.bld.tx + n) * TILE);
  float by1 = static_cast<float>((t.bld.ty + n) * TILE);
  float wRad = unitRadius(worker.kind);

  const Vec2 offsets[5] = {{-8.f, -8.f}, {8.f, -8.f}, {-8.f, 8.f}, {8.f, 8.f}, {0.f, 0.f}};
  float bestScore = 1e9f;
  bool found = false;

  for (int y = t.bld.ty - 1; y <= t.bld.ty + n; y++) {
    for (int x = t.bld.tx - 1; x <= t.bld.tx + n; x++) {
      if (x >= t.bld.tx && x < t.bld.tx + n && y >= t.bld.ty && y < t.bld.ty + n) continue;
      if (isBlocked(x, y)) continue;
      Vec2 tc = tileCenter(x, y);
      for (const Vec2& off : offsets) {
        Vec2 cand = tc + off;
        if (isBlocked(tileOf(cand.x), tileOf(cand.y))) continue;
        float cx = std::clamp(cand.x, bx0, bx1);
        float cy = std::clamp(cand.y, by0, by1);
        float edgeDist = dist(cand, {cx, cy});
        if (edgeDist > TILE * 1.12f) continue;

        float penalty = 0.f;
        if (isOverlappingStationaryUnit(cand, wRad + 1.f, worker.id)) penalty += 600.f;
        else if (isSpotTaken(*this, cand, wRad, worker.id, 1.5f)) penalty += 350.f;

        float sc = dist(worker.pos, cand) + edgeDist * 0.35f + penalty;
        if (sc < bestScore) {
          bestScore = sc;
          out = cand;
          found = true;
        }
      }
    }
  }
  return found;
}

bool World::followPath(Entity& e, float dt) {
  float move = stats(e.kind).speed * dt;
  float wantedDist = move;
  float movedDist = 0.f;
  float myRad = unitRadius(e.kind);

  while (move > 0.f && e.move.pathIdx < e.move.path.size()) {
    Vec2 targetPt = e.move.path[e.move.pathIdx];
    Vec2 d = targetPt - e.pos;
    float l = len(d);
    bool isLast = (e.move.pathIdx + 1 == e.move.path.size());
    float arriveEps = isLast ? 2.5f : 7.5f;
    if (l <= arriveEps) {
      e.move.pathIdx++;
      continue;
    }

    Vec2 seekDir = d * (1.f / l);
    Vec2 steerDir = seekDir;

    // Évitement local lissé (désactivé pour les ouvriers en trajet éco pour préserver la fluidité)
    if (!isEcoTransit(e)) {
      Vec2 avoid{0.f, 0.f};
      for (int id : unitIds) {
        if (id == e.id) continue;
        const Entity* o = get(id);
        if (!o || !o->alive || !unitsCollide(e, *o)) continue;
        Vec2 diff = e.pos - o->pos;
        float od = len(diff);
        float sep = myRad + unitRadius(o->kind) + 4.0f;
        float sense = sep + 12.0f;
        if (od >= sense || od < 0.001f) continue;

        Vec2 n = diff * (1.f / od);
        float proximity = 1.f - (od / sense);
        if (od < sep) {
          avoid = avoid + n * (1.1f * (1.f - od / sep));
        }

        float inFront = -(n.x * seekDir.x + n.y * seekDir.y);
        if (inFront > 0.25f && (!isLast || l > sep + 6.f)) {
          int side = e.move.avoidSide;
          if (side == 0) {
            Vec2 tLeft{-n.y, n.x};
            Vec2 tRight{n.y, -n.x};
            Vec2 worldRight{-seekDir.y, seekDir.x};
            float scoreL = tLeft.x * worldRight.x + tLeft.y * worldRight.y;
            float scoreR = tRight.x * worldRight.x + tRight.y * worldRight.y;
            side = (scoreR > scoreL) ? -1 : 1;
            Vec2 probeT = (side > 0) ? tLeft : tRight;
            if (isCircleBlocked(e.pos + probeT * 10.f, myRad)) side = -side;
            e.move.avoidSide = static_cast<int8_t>(side);
            e.move.avoidTimer = 0.55f;
          }
          Vec2 t = (side > 0) ? Vec2{-n.y, n.x} : Vec2{n.y, -n.x};
          avoid = avoid + t * (0.95f * proximity * (0.4f + inFront));
        }
      }

      float aLen = len(avoid);
      if (aLen > 0.001f) {
        if (aLen > 1.25f) avoid = avoid * (1.25f / aLen);
        Vec2 comb = seekDir + avoid;
        float cLen = len(comb);
        if (cLen > 0.05f) steerDir = comb * (1.f / cLen);
      }
    }

    float step = std::min(move, l);
    Vec2 before = e.pos;
    bool ok = moveUnitWithCollision(e, steerDir * step);
    float actual = dist(before, e.pos);
    movedDist += actual;

    if (!ok || actual < step * 0.15f) {
      e.move.stuckTimer += dt;
      return false;
    }
    if (dist(e.pos, targetPt) <= arriveEps) {
      e.move.pathIdx++;
    }
    move -= step;
  }

  if (wantedDist > 0.f && movedDist >= wantedDist * 0.45f) {
    e.move.stuckTimer = std::max(0.f, e.move.stuckTimer - dt * 2.f);
  }
  return e.move.pathIdx >= e.move.path.size();
}

void World::pathToEntity(Entity& e, const Entity& t) {
  Vec2 goal = t.pos;
  if (e.kind == Kind::Worker &&
      (e.order == Order::Build || e.order == Order::Deconstruct || e.order == Order::Repair || isResourceNode(t))) {
    if (!findWorkSpotAround(t, e, goal)) {
      if (isBlockingStructure(t)) {
        e.move.dest = t.pos;
        e.move.path.clear();
        e.move.pathIdx = 0;
        return;
      }
      goal = t.pos;
    }
  } else if (isBlockingStructure(t)) {
    if (!nearestFreeAround(t, e.pos, goal)) {
      e.move.dest = t.pos;
      e.move.path.clear();
      e.move.pathIdx = 0;
      return;
    }
  }
  e.move.dest = goal;
  e.move.path = findPathEx(e.pos, goal, true);
  e.move.pathIdx = 0;
}

void World::moveToward(Entity& e, const Entity& t, float dt) {
  if (e.move.pathIdx >= e.move.path.size()) {
    if (e.move.repath <= 0.f) {
      e.move.repath = 0.45f;
      pathToEntity(e, t);
    }
  } else if (e.move.repath <= 0.f && !isStructure(t)) {
    e.move.repath = 0.45f;
    pathToEntity(e, t);
    
  } else if (e.move.stuckTimer > 0.6f) {
    e.move.stuckTimer = 0.f;
    e.move.repath = 0.45f;
    e.move.avoidSide = (e.move.avoidSide >= 0) ? -1 : 1;
    e.move.avoidTimer = 0.7f;
    pathToEntity(e, t);
  }
  followPath(e, dt);
}

float World::reachDist(const Entity& u, const Entity& t) const {
  if (isStructure(u) && isStructure(t)) {
    int un = stats(u.kind).tiles;
    int tn = stats(t.kind).tiles;
    float ux0 = static_cast<float>(u.bld.tx * TILE);
    float uy0 = static_cast<float>(u.bld.ty * TILE);
    float ux1 = static_cast<float>((u.bld.tx + un) * TILE);
    float uy1 = static_cast<float>((u.bld.ty + un) * TILE);
    float tx0 = static_cast<float>(t.bld.tx * TILE);
    float ty0 = static_cast<float>(t.bld.ty * TILE);
    float tx1 = static_cast<float>((t.bld.tx + tn) * TILE);
    float ty1 = static_cast<float>((t.bld.ty + tn) * TILE);
    float dx = std::max({0.f, tx0 - ux1, ux0 - tx1});
    float dy = std::max({0.f, ty0 - uy1, uy0 - ty1});
    return std::sqrt(dx * dx + dy * dy);
  }
  if (isStructure(t)) {
    int n = stats(t.kind).tiles;
    float x0 = static_cast<float>(t.bld.tx * TILE);
    float y0 = static_cast<float>(t.bld.ty * TILE);
    float cx = std::clamp(u.pos.x, x0, x0 + n * TILE);
    float cy = std::clamp(u.pos.y, y0, y0 + n * TILE);
    return dist(u.pos, {cx, cy});
  }
  return std::max(0.f, dist(u.pos, t.pos) - 8.f);
}