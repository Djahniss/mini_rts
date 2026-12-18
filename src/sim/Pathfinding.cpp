#include "sim/Game.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <queue>
#include <vector>

using namespace Balance;

namespace {

struct AStarScratch {
  std::vector<float> g;
  std::vector<int> parent;
  std::vector<uint32_t> seenGen;
  std::vector<uint32_t> closedGen;
  uint32_t stamp = 1;

  void prepare(size_t n) {
    if (g.size() != n) {
      g.assign(n, 0.f);
      parent.assign(n, -1);
      seenGen.assign(n, 0);
      closedGen.assign(n, 0);
      stamp = 1;
    } else {
      stamp++;
      if (stamp == 0) {
        std::fill(seenGen.begin(), seenGen.end(), 0);
        std::fill(closedGen.begin(), closedGen.end(), 0);
        stamp = 1;
      }
    }
  }
};

std::vector<Vec2> smoothPath(const World& w, Vec2 startPos, const std::vector<Vec2>& raw,
                             float clearance) {
  if (raw.size() <= 1) return raw;

  std::vector<Vec2> out;
  out.reserve(raw.size());
  Vec2 cur = startPos;
  size_t idx = 0;

  while (idx < raw.size()) {
    size_t best = idx;
    for (size_t j = raw.size() - 1; j > idx; j--) {
      if (w.hasClearLine(cur, raw[j], clearance)) {
        best = j;
        break;
      }
    }
    out.push_back(raw[best]);
    cur = raw[best];
    idx = best + 1;
  }
  return out;
}

}  // namespace

bool World::nearestFree(int cx, int cy, Vec2 from, int& ox, int& oy, int maxR) const {
  for (int r = 0; r <= maxR; r++) {
    float best = 1e9f;
    bool found = false;
    int bx = 0, by = 0;
    for (int y = cy - r; y <= cy + r; y++) {
      for (int x = cx - r; x <= cx + r; x++) {
        if (std::max(std::abs(x - cx), std::abs(y - cy)) != r || isBlocked(x, y)) continue;
        float d = dist(from, tileCenter(x, y));
        if (d < best) {
          best = d;
          bx = x;
          by = y;
          found = true;
        }
      }
    }
    if (found) {
      ox = bx;
      oy = by;
      return true;
    }
  }
  return false;
}

bool World::nearestFreeAround(const Entity& t, Vec2 from, Vec2& out, int maxR) const {
  int n = stats(t.kind).tiles;
  for (int r = 1; r <= maxR; r++) {
    float best = 1e9f;
    bool found = false;
    for (int y = t.bld.ty - r; y < t.bld.ty + n + r; y++) {
      for (int x = t.bld.tx - r; x < t.bld.tx + n + r; x++) {
        bool inner = x >= t.bld.tx - r + 1 && x < t.bld.tx + n + r - 1 &&
                     y >= t.bld.ty - r + 1 && y < t.bld.ty + n + r - 1;
        if (inner || isBlocked(x, y)) continue;
        float d = dist(from, tileCenter(x, y));
        if (d < best) {
          best = d;
          out = tileCenter(x, y);
          found = true;
        }
      }
    }
    if (found) return true;
  }
  return false;
}

bool World::hasClearLine(Vec2 a, Vec2 b, float clearance) const {
  Vec2 d = b - a;
  float total = len(d);
  if (total < 0.001f) return !isCircleBlocked(a, clearance);

  constexpr float STEP = 4.0f;
  int steps = std::max(1, static_cast<int>(std::ceil(total / STEP)));
  for (int i = 0; i <= steps; i++) {
    float t = static_cast<float>(i) / static_cast<float>(steps);
    Vec2 p = a + d * t;
    if (isCircleBlocked(p, clearance)) return false;
  }
  return true;
}

std::vector<Vec2> World::findPathEx(Vec2 from, Vec2 to, bool allowPartial, bool* outReached) const {
  if (outReached) *outReached = false;

  int sx = std::clamp(tileOf(from.x), 0, MAP_W - 1);
  int sy = std::clamp(tileOf(from.y), 0, MAP_H - 1);
  int gx = std::clamp(tileOf(to.x), 0, MAP_W - 1);
  int gy = std::clamp(tileOf(to.y), 0, MAP_H - 1);

  if (isBlocked(sx, sy) && !nearestFree(sx, sy, from, sx, sy)) return {};
  bool exactGoal = !isBlocked(gx, gy);
  if (!exactGoal && !nearestFree(gx, gy, from, gx, gy)) return {};

  const float clearance = MAX_UNIT_RADIUS + WALL_CLEARANCE_PAD;

  // Déplacement intra-tuile (ex. rejoindre un emplacement de ferme)
  if (sx == gx && sy == gy) {
    Vec2 targetPt = exactGoal ? to : tileCenter(gx, gy);
    if (outReached) *outReached = exactGoal;
    if (dist(from, targetPt) > 1.f) return {targetPt};
    return {};
  }

  // Raccourci direct en ligne dégagée
  if (exactGoal && hasClearLine(from, to, clearance)) {
    if (outReached) *outReached = true;
    return {to};
  }

  static thread_local AStarScratch sc;
  sc.prepare(static_cast<size_t>(MAP_W * MAP_H));

  struct Node {
    float f;
    int i;
  };
  auto cmp = [](const Node& a, const Node& b) { return a.f > b.f; };
  std::priority_queue<Node, std::vector<Node>, decltype(cmp)> open(cmp);

  auto heur = [&](int x, int y) {
    float dx = static_cast<float>(std::abs(x - gx));
    float dy = static_cast<float>(std::abs(y - gy));
    constexpr float SQRT2 = 1.41421356f;
    return ((dx + dy) + (SQRT2 - 2.f) * std::min(dx, dy)) * 1.001f;
  };

  int start = sy * MAP_W + sx;
  int goal = gy * MAP_W + gx;
  sc.seenGen[start] = sc.stamp;
  sc.g[start] = 0.f;
  sc.parent[start] = -1;
  open.push({heur(sx, sy), start});

  int bestNode = start;
  float bestH = heur(sx, sy);

  constexpr float DIAG_COST = 1.41421356f;
  while (!open.empty()) {
    int cur = open.top().i;
    open.pop();
    if (sc.closedGen[cur] == sc.stamp) continue;
    sc.closedGen[cur] = sc.stamp;

    int cx = cur % MAP_W;
    int cy = cur / MAP_W;
    float ch = heur(cx, cy);
    if (ch < bestH) {
      bestH = ch;
      bestNode = cur;
    }

    if (cur == goal) break;

    for (int dy = -1; dy <= 1; dy++) {
      for (int dx = -1; dx <= 1; dx++) {
        if (!dx && !dy) continue;
        int nx = cx + dx;
        int ny = cy + dy;
        if (isBlocked(nx, ny)) continue;
        if (dx && dy && (isBlocked(cx + dx, cy) || isBlocked(cx, cy + dy))) continue;
        int ni = ny * MAP_W + nx;
        if (sc.closedGen[ni] == sc.stamp) continue;

        float ng = sc.g[cur] + ((dx && dy) ? DIAG_COST : 1.f);
        if (sc.seenGen[ni] != sc.stamp || ng < sc.g[ni]) {
          sc.seenGen[ni] = sc.stamp;
          sc.g[ni] = ng;
          sc.parent[ni] = cur;
          open.push({ng + heur(nx, ny), ni});
        }
      }
    }
  }

  bool reachedGoal = (sc.closedGen[goal] == sc.stamp);
  if (outReached) *outReached = reachedGoal && exactGoal;

  int endNode = reachedGoal ? goal : (allowPartial ? bestNode : -1);
  if (endNode < 0 || endNode == start) return {};

  std::vector<Vec2> raw;
  for (int c = endNode; c != start; c = sc.parent[c]) {
    raw.push_back(tileCenter(c % MAP_W, c / MAP_W));
  }
  std::reverse(raw.begin(), raw.end());
  if (reachedGoal && exactGoal && !raw.empty()) raw.back() = to;

  return smoothPath(*this, from, raw, clearance);
}

std::vector<Vec2> World::findPath(Vec2 from, Vec2 to) const {
  return findPathEx(from, to, false, nullptr);
}