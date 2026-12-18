#include "sim/Game.h"

#include <algorithm>
#include <cmath>

using namespace Balance;

namespace {

float distToSegment(Vec2 p, Vec2 a, Vec2 b) {
  Vec2 ab = b - a;
  float ab2 = ab.x * ab.x + ab.y * ab.y;
  if (ab2 < 0.0001f) return dist(p, a);
  float t = ((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / ab2;
  t = std::clamp(t, 0.f, 1.f);
  return dist(p, a + ab * t);
}

}  // namespace

bool World::inMap(int x, int y) const {
  return x >= 0 && y >= 0 && x < MAP_W && y < MAP_H;
}

bool World::isBlocked(int x, int y) const {
  return !inMap(x, y) || blocked[y * MAP_W + x] != 0;
}

void World::stamp(const Entity& e, bool on) {
  int n = stats(e.kind).tiles;
  bool blocksWalk = isBlockingStructure(e);
  for (int y = 0; y < n; y++) {
    for (int x = 0; x < n; x++) {
      int i = (e.bld.ty + y) * MAP_W + e.bld.tx + x;
      occupied[i] = on ? 1 : terrain[i];
      if (blocksWalk) blocked[i] = on ? 1 : terrain[i];
    }
  }
}

Entity& World::addStructure(Kind k, int team, int tx, int ty, bool complete) {
  int n = stats(k).tiles;
  Entity& e = add(k, team, {(tx + n * 0.5f) * TILE, (ty + n * 0.5f) * TILE});
  e.bld.tx = tx;
  e.bld.ty = ty;
  if (k == Kind::Farm) {
    e.bld.farmSlots.assign(MAX_FARMERS, -1);
  }
  e.bld.built = complete;
  if (!complete) {
    e.bld.progress = 0.f;
    e.hp = stats(k).hp * 0.1f;
  } else {
    e.bld.progress = 1.f;
    e.bld.timeSinceDamaged = 999.f;
  }
  stamp(e, true);
  return e;
}

void World::init() {
  terrain.assign(MAP_W * MAP_H, 0);
  visible.assign(MAP_W * MAP_H, 0);
  explored.assign(MAP_W * MAP_H, 0);
  const Vec2 baseP{6.5f, 6.5f};
  const Vec2 baseA{57.5f, 57.5f};

  const int mines[][2] = {{13, 4},  {4, 13},  {49, 58}, {58, 49}, {31, 31},
                          {18, 42}, {44, 20}, {30, 10}, {12, 30}, {50, 38}};

  // 1) Affleurements rocheux
  for (int i = 0; i < 12; i++) {
    int cx = rng() % MAP_W;
    int cy = rng() % MAP_H;
    int r = 1 + rng() % 2;
    Vec2 c{static_cast<float>(cx), static_cast<float>(cy)};
    if (dist(c, baseP) < 13 + r || dist(c, baseA) < 13 + r) continue;
    bool nearMine = false;
    for (const auto& m : mines) {
      if (dist(c, {m[0] + 1.f, m[1] + 1.f}) < 4.5f + r) { nearMine = true; break; }
    }
    if (nearMine) continue;
    for (int y = cy - r; y <= cy + r; y++) {
      for (int x = cx - r; x <= cx + r; x++) {
        if (inMap(x, y) && (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) {
          terrain[y * MAP_W + x] = 1;
        }
      }
    }
  }

  // 2) Forêts générées par automate cellulaire
  std::vector<uint8_t> forest(MAP_W * MAP_H, 0);
  for (int i = 0; i < MAP_W * MAP_H; i++) {
    forest[i] = (rng() % 100) < 49 ? 1 : 0;
  }
  for (int pass = 0; pass < 4; pass++) {
    std::vector<uint8_t> next(MAP_W * MAP_H, 0);
    for (int y = 0; y < MAP_H; y++) {
      for (int x = 0; x < MAP_W; x++) {
        int neighbors = 0;
        for (int dy = -1; dy <= 1; dy++) {
          for (int dx = -1; dx <= 1; dx++) {
            int nx = x + dx, ny = y + dy;
            if (!inMap(nx, ny) || forest[ny * MAP_W + nx]) neighbors++;
          }
        }
        next[y * MAP_W + x] = (neighbors >= 5) ? 1 : 0;
      }
    }
    forest.swap(next);
  }

  // Bosquets garantis près de chaque QG
  auto ensureWoodline = [&](Vec2 base, Vec2 dir) {
    Vec2 center = base + dir * 6.8f;
    for (int y = 0; y < MAP_H; y++) {
      for (int x = 0; x < MAP_W; x++) {
        if (dist({x + 0.5f, y + 0.5f}, center) <= 3.0f) {
          forest[y * MAP_W + x] = 1;
          terrain[y * MAP_W + x] = 0;
        }
      }
    }
  };
  ensureWoodline(baseP, {0.20f, 0.98f});
  ensureWoodline(baseP, {0.98f, 0.20f});
  ensureWoodline(baseA, {-0.20f, -0.98f});
  ensureWoodline(baseA, {-0.98f, -0.20f});

  // 3) Dégager bases, mines et 3 couloirs praticables
  for (int y = 0; y < MAP_H; y++) {
    for (int x = 0; x < MAP_W; x++) {
      Vec2 p{x + 0.5f, y + 0.5f};
      bool clear = dist(p, baseP) < 5.8f || dist(p, baseA) < 5.8f;

      if (!clear) {
        for (const auto& m : mines) {
          if (dist(p, {m[0] + 1.f, m[1] + 1.f}) < 3.2f) {
            clear = true;
            break;
          }
        }
      }

      if (!clear) {
        float dCenter = distToSegment(p, baseP, baseA);
        float dNorth = std::min(distToSegment(p, baseP, {34.f, 11.f}),
                                distToSegment(p, {34.f, 11.f}, baseA));
        float dSouth = std::min(distToSegment(p, baseP, {11.f, 34.f}),
                                distToSegment(p, {11.f, 34.f}, baseA));
        if (dCenter < 2.4f || dNorth < 2.2f || dSouth < 2.2f) clear = true;
      }

      if (clear) {
        forest[y * MAP_W + x] = 0;
        terrain[y * MAP_W + x] = 0;
      }
    }
  }

  blocked = terrain;
  occupied = terrain;

  // 4) Poser mines, QG et arbres
  for (const auto& m : mines) {
    addStructure(Kind::Mine, -1, m[0], m[1], true).bld.resAmount = MINE_GOLD;
  }

  Entity& hp = addStructure(Kind::Hall, 0, 5, 5, true);
  Entity& ha = addStructure(Kind::Hall, 1, 56, 56, true);

  for (int y = 0; y < MAP_H; y++) {
    for (int x = 0; x < MAP_W; x++) {
      if (forest[y * MAP_W + x] && !occupied[y * MAP_W + x]) {
        addStructure(Kind::Tree, -1, x, y, true).bld.resAmount = TREE_WOOD;
      }
    }
  }

  for (int i = 0; i < 4; i++) {
    spawnWorker(hp);
    spawnWorker(ha);
  }

  updateFog();
}

bool World::canPlace(Kind k, int tx, int ty, int team) const {
  int n = stats(k).tiles;
  for (int y = ty; y < ty + n; y++) {
    for (int x = tx; x < tx + n; x++) {
      if (!inMap(x, y) || occupied[y * MAP_W + x] != 0) return false;
      if (team == 0 && !explored[y * MAP_W + x]) return false;
    }
  }
  return true;
}

Entity* World::tryPlace(int team, Kind k, int tx, int ty) {
  const Cost& c = stats(k).cost;
  if (!canAfford(team, c) || !canPlace(k, tx, ty, team)) return nullptr;
  spend(team, c);
  return &addStructure(k, team, tx, ty, false);
}

void World::updateFog() {
  std::fill(visible.begin(), visible.end(), 0);
  auto reveal = [&](const std::vector<int>& ids) {
    for (int id : ids) {
      const Entity* e = get(id);
      if (!e || !e->alive || e->team != 0) continue;
      float r = effectiveStats(*e, teamTech[0]).sight;
      int cx = tileOf(e->pos.x);
      int cy = tileOf(e->pos.y);
      int ri = static_cast<int>(std::ceil(r));
      for (int dy = -ri; dy <= ri; dy++) {
        for (int dx = -ri; dx <= ri; dx++) {
          int x = cx + dx;
          int y = cy + dy;
          if (!inMap(x, y) || dx * dx + dy * dy > r * r) continue;
          visible[y * MAP_W + x] = 1;
          explored[y * MAP_W + x] = 1;
        }
      }
    }
  };
  reveal(unitIds);
  reveal(buildingIds);
  reveal(farmIds);
}

bool World::seen(const Entity& e) const {
  if (e.team == 0) return true;
  int i = std::clamp(tileOf(e.pos.y), 0, MAP_H - 1) * MAP_W +
          std::clamp(tileOf(e.pos.x), 0, MAP_W - 1);
  return isStructure(e) ? explored[i] != 0 : visible[i] != 0;
}