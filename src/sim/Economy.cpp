#include "sim/Game.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

using namespace Balance;

// ───────────────────────────── Emplacements de fermes ─────────────────────────────
void World::syncFarmSlots() {
  for (int fid : farmIds) {
    Entity* f = get(fid);
    if (!f || !f->alive) continue;
    if (f->bld.progress < 1.f || f->bld.deconstructing || f->bld.selfDestructing) {
      std::fill(f->bld.farmSlots.begin(), f->bld.farmSlots.end(), -1);
      continue;
    }
    for (int& wid : f->bld.farmSlots) {
      if (wid < 0) continue;
      Entity* w = get(wid);
      if (!w || !w->alive || w->kind != Kind::Worker ||
          w->order != Order::Gather || w->target != f->id) {
        wid = -1;
      }
    }
  }
}

void World::releaseFarmSlot(const Entity& worker) {
  if (worker.kind != Kind::Worker) return;
  for (int fid : farmIds) {
    Entity* f = get(fid);
    if (!f || !f->alive) continue;
    for (int& wid : f->bld.farmSlots) {
      if (wid == worker.id) wid = -1;
    }
  }
}

int World::getFarmSlot(const Entity& farm, int workerId) const {
  for (size_t s = 0; s < farm.bld.farmSlots.size(); s++) {
    if (farm.bld.farmSlots[s] == workerId) return static_cast<int>(s);
  }
  return -1;
}

int World::claimFarmSlot(Entity& farm, int workerId) {
  if (farm.kind != Kind::Farm || farm.bld.progress < 1.f ||
      farm.bld.deconstructing || farm.bld.selfDestructing) return -1;
  int existing = getFarmSlot(farm, workerId);
  if (existing >= 0) return existing;
  for (size_t s = 0; s < farm.bld.farmSlots.size(); s++) {
    if (farm.bld.farmSlots[s] < 0) {
      farm.bld.farmSlots[s] = workerId;
      return static_cast<int>(s);
    }
  }
  return -1;
}

Vec2 World::farmSlotPos(const Entity& farm, int slot) const {
  if (MAX_FARMERS <= 2) {
    if (slot == 0) return {(farm.bld.tx + 0.55f) * TILE, (farm.bld.ty + 0.55f) * TILE};
    return {(farm.bld.tx + 1.45f) * TILE, (farm.bld.ty + 1.45f) * TILE};
  }
  int n = stats(farm.kind).tiles;
  int cols = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(MAX_FARMERS))));
  int rows = (MAX_FARMERS + cols - 1) / cols;
  float fx = static_cast<float>(slot % cols + 1) / static_cast<float>(cols + 1);
  float fy = static_cast<float>(slot / cols + 1) / static_cast<float>(rows + 1);
  return {(farm.bld.tx + fx * n) * TILE, (farm.bld.ty + fy * n) * TILE};
}

bool World::isOnFarm(const Entity& u, const Entity& farm) const {
  int n = stats(farm.kind).tiles;
  float x0 = farm.bld.tx * TILE + 2.f;
  float y0 = farm.bld.ty * TILE + 2.f;
  float x1 = (farm.bld.tx + n) * TILE - 2.f;
  float y1 = (farm.bld.ty + n) * TILE - 2.f;
  return u.pos.x >= x0 && u.pos.x <= x1 && u.pos.y >= y0 && u.pos.y <= y1;
}

// ───────────────────────────── Ordres économiques & ralliement ─────────────────────────────
bool World::orderGather(Entity& e, int nodeId) {
  Entity* node = get(nodeId);
  if (!node || !node->alive || !isGatherableFor(*node, e.team)) return false;

  if (node->kind == Kind::Tree && !hasAdjacentFreeTile(*node)) {
    int alt = nearestReachableTree(e.pos, node->pos, e.id, node->id);
    if (alt < 0) return false;
    nodeId = alt;
    node = get(nodeId);
  }

  int farmSlot = -1;
  if (node->kind == Kind::Farm) {
    if (node->bld.progress < 1.f) return false;
    farmSlot = getFarmSlot(*node, e.id);
    if (farmSlot < 0) {
      bool hasFree = false;
      for (int wid : node->bld.farmSlots) {
        if (wid < 0) { hasFree = true; break; }
      }
      if (!hasFree) return false;
      releaseFarmSlot(e);
      farmSlot = claimFarmSlot(*node, e.id);
      if (farmSlot < 0) return false;
    }
  } else {
    releaseFarmSlot(e);
  }

  Res newRes = resourceOf(node->kind);
  if (e.gather.carried > 0 && e.gather.carriedType != newRes) {
    e.gather.carried = 0;
  }
  e.gather.carriedType = newRes;
  e.order = Order::Gather;
  e.target = nodeId;
  e.move.attackMove = false;
  e.move.queue.clear();
  e.gather.phase = e.gather.carried >= CARRY_CAP ? GatherPhase::Returning : GatherPhase::GoingToNode;
  e.move.repath = 0.35f;
  e.move.stuckTimer = 0.f;
  e.move.path.clear();
  e.move.pathIdx = 0;

  if (e.gather.phase == GatherPhase::GoingToNode) {
    if (node->kind == Kind::Farm) {
      e.move.dest = farmSlotPos(*node, farmSlot);
      e.move.path = findPath(e.pos, e.move.dest);
    } else {
      pathToEntity(e, *node);
    }
  }
  return true;
}

void World::orderBuild(Entity& e, int buildingId) {
  releaseFarmSlot(e);
  e.move.attackMove = false;
  e.move.queue.clear();

  Entity* b = get(buildingId);
  if (!b || !b->alive || b->team != e.team || !isOwnedStructure(*b)) {
    e.order = Order::None;
    e.target = -1;
    return;
  }
  if (b->bld.deconstructing) {
    orderDeconstruct(e, buildingId);
    return;
  }
  if (b->bld.progress >= 1.f) {
    if (b->kind == Kind::Farm && !b->bld.selfDestructing) orderGather(e, b->id);
    else { e.order = Order::None; e.target = -1; }
    return;
  }

  e.order = Order::Build;
  e.target = buildingId;
  e.gather.timer = 0.f;
  e.move.repath = 0.35f;
  e.move.stuckTimer = 0.f;
  e.move.path.clear();
  e.move.pathIdx = 0;
  pathToEntity(e, *b);
}

void World::orderDeconstruct(Entity& e, int buildingId) {
  releaseFarmSlot(e);
  e.move.attackMove = false;
  e.move.queue.clear();

  Entity* b = get(buildingId);
  if (!b || !b->alive || b->team != e.team || !isOwnedStructure(*b) ||
      b->bld.progress < 1.f || !b->bld.deconstructing) {
    e.order = Order::None;
    e.target = -1;
    return;
  }

  e.order = Order::Deconstruct;
  e.target = buildingId;
  e.gather.timer = 0.f;
  e.move.repath = 0.35f;
  e.move.stuckTimer = 0.f;
  e.move.path.clear();
  e.move.pathIdx = 0;
  pathToEntity(e, *b);
}

bool World::startDeconstruct(Entity& b) {
  if (!b.alive || !isOwnedStructure(b) || b.bld.progress < 1.f || b.bld.deconstructing) {
    return false;
  }
  if (b.bld.upgrading) cancelBuildingUpgrade(b);
  b.bld.deconstructing = true;
  b.bld.selfDestructing = false;
  b.bld.selfDestructTimer = 0.f;

  // Rembourse à 100 % la file de production en cours
  if (!b.bld.queue.empty()) {
    for (Kind k : b.bld.queue) {
      const Cost& uc = stats(k).cost;
      addRes(b.team, Res::Food, uc.food);
      addRes(b.team, Res::Wood, uc.wood);
      addRes(b.team, Res::Gold, uc.gold);
    }
    b.bld.queue.clear();
    b.bld.trainTimer = 0.f;
  }
  b.rally.active = false;
  b.rally.targetId = -1;
  std::fill(b.bld.farmSlots.begin(), b.bld.farmSlots.end(), -1);
  if (b.team == 0) emitSfx(SfxType::OrderBuild, b.pos, 0, true);

  // Envoie automatiquement l'ouvrier le plus proche (inactif en priorité, sinon récolteur)
  int bestIdle = -1;
  float bdIdle = 1e9f;
  int bestGather = -1;
  float bdGather = 1e9f;
  for (int uid : unitIds) {
    Entity* u = get(uid);
    if (!u || !u->alive || u->team != b.team || u->kind != Kind::Worker) continue;
    float d = dist(u->pos, b.pos);
    if (u->order == Order::None && d < bdIdle) {
      bdIdle = d;
      bestIdle = uid;
    } else if (u->order == Order::Gather && d < bdGather) {
      bdGather = d;
      bestGather = uid;
    }
  }
  int pick = (bestIdle >= 0) ? bestIdle : bestGather;
  if (pick >= 0) {
    if (Entity* u = get(pick)) orderDeconstruct(*u, b.id);
  }
  return true;
}

bool World::cancelDeconstruct(Entity& b) {
  if (!b.alive || !isOwnedStructure(b) || !b.bld.deconstructing) return false;
  b.bld.deconstructing = false;
  b.bld.deconstructors = 0;
  b.bld.displayDeconstructors = 0;
  if (b.team == 0) emitSfx(SfxType::TrainCancel, b.pos, 0, false);
  return true;
}

bool World::startSelfDestruct(Entity& b) {
  if (!b.alive || !isOwnedStructure(b) || b.bld.selfDestructing) return false;
  b.bld.selfDestructing = true;
  b.bld.selfDestructTimer = SELF_DESTRUCT_DELAY;
  if (b.team == 0) emitSfx(SfxType::UnderAttack, b.pos, 0, false);
  return true;
}

bool World::cancelSelfDestruct(Entity& b) {
  if (!b.alive || !isOwnedStructure(b) || !b.bld.selfDestructing) return false;
  b.bld.selfDestructing = false;
  b.bld.selfDestructTimer = 0.f;
  if (b.team == 0) emitSfx(SfxType::TrainCancel, b.pos, 0, false);
  return true;
}

void World::setRallyPoint(Entity& b, Vec2 worldPos, const Entity* clickedTarget) {
  if (clickedTarget && clickedTarget->id == b.id) {
    b.rally.active = false;
    b.rally.targetId = -1;
    return;
  }
  b.rally.active = true;
  if (clickedTarget && clickedTarget->alive &&
      (isGatherableFor(*clickedTarget, b.team) ||
       (clickedTarget->team >= 0 && clickedTarget->team != b.team) ||
       (clickedTarget->team == b.team && isOwnedStructure(*clickedTarget) &&
        (clickedTarget->bld.progress < 1.f || clickedTarget->bld.deconstructing)))) {
    b.rally.targetId = clickedTarget->id;
    b.rally.pos = clickedTarget->pos;
  } else {
    b.rally.targetId = -1;
    b.rally.pos = worldPos;
  }
}

void World::applyRallyToUnit(Entity& u, const Entity& b) {
  auto moveToFreeRally = [&](Vec2 targetPos) {
    Vec2 dst;
    if (!findFreeSpotNear(targetPos, unitRadius(u.kind), u.id, dst)) dst = targetPos;
    orderMove(u, dst);
  };

  if (!b.rally.active) {
    if (u.kind == Kind::Worker) {
      int f = nearestFreeFarm(u.team, u.pos, u.id, TILE * 10.f);
      if (f >= 0 && orderGather(u, f)) return;
      int t = nearestReachableTree(u.pos, u.pos, u.id);
      if (t >= 0) orderGather(u, t);
    }
    return;
  }

  Entity* rt = (b.rally.targetId >= 0) ? get(b.rally.targetId) : nullptr;
  if (rt && rt->alive) {
    if (u.kind == Kind::Worker && isGatherableFor(*rt, u.team)) {
      int targetId = rt->id;
      if (rt->kind == Kind::Tree && countWorkersOnTarget(rt->id, u.id) >= 2) {
        int alt = nearestReachableTree(u.pos, rt->pos, u.id);
        if (alt >= 0) {
          const Entity* altTree = get(alt);
          if (altTree && dist(altTree->pos, rt->pos) <= TILE * 6.f) {
            targetId = alt;
          }
        }
      }
      if (orderGather(u, targetId)) return;
      if (rt->kind == Kind::Farm) {
        int alt = nearestFreeFarm(u.team, rt->pos, u.id, TILE * 12.f);
        if (alt >= 0 && orderGather(u, alt)) return;
      }
    }
    if (u.kind == Kind::Worker && rt->team == u.team && isOwnedStructure(*rt)) {
      if (rt->bld.progress < 1.f) {
        orderBuild(u, rt->id);
        return;
      }
      if (rt->bld.deconstructing) {
        orderDeconstruct(u, rt->id);
        return;
      }
    }
    if (stats(u.kind).damage > 0.f && rt->team >= 0 && rt->team != u.team) {
      orderAttack(u, rt->id, false);
      return;
    }
    moveToFreeRally(rt->pos);
    return;
  }

  if (u.kind == Kind::Worker && b.rally.targetId >= 0) {
    int nearTree = nearestReachableTree(u.pos, b.rally.pos, u.id);
    if (nearTree >= 0) {
      const Entity* nt = get(nearTree);
      if (nt && dist(nt->pos, b.rally.pos) <= TILE * 5.f && orderGather(u, nearTree)) {
        return;
      }
    }
  }

  moveToFreeRally(b.rally.pos);
}

// ───────────────────────────── Recherches de ressources / chantiers ─────────────────────────────
int World::countWorkersOnTarget(int targetId, int excludeWorkerId) const {
  int c = 0;
  for (int id : unitIds) {
    if (id == excludeWorkerId) continue;
    const Entity* e = get(id);
    if (e && e->alive && e->kind == Kind::Worker &&
        e->order == Order::Gather && e->target == targetId) {
      c++;
    }
  }
  return c;
}

int World::nearestMine(Vec2 p) const {
  int best = -1;
  float bd = 1e9f;
  for (int id : mineIds) {
    const Entity* e = get(id);
    if (!e || !e->alive || e->bld.resAmount <= 0 || !hasAdjacentFreeTile(*e)) continue;
    float d = dist(p, e->pos);
    if (d < bd) {
      bd = d;
      best = e->id;
    }
  }
  return best;
}

int World::nearestTree(Vec2 p, int excludeWorkerId, int ignoreTreeId) const {
  int best = -1;
  float bestScore = 1e9f;
  for (int id : treeIds) {
    if (id == ignoreTreeId) continue;
    const Entity* e = get(id);
    if (!e || !e->alive || e->bld.resAmount <= 0 || !hasAdjacentFreeTile(*e)) continue;
    int busy = countWorkersOnTarget(e->id, excludeWorkerId);
    float sc = dist(p, e->pos) + static_cast<float>(busy) * 85.f;
    if (sc < bestScore) {
      bestScore = sc;
      best = e->id;
    }
  }
  return best;
}

int World::nearestReachableTree(Vec2 from, Vec2 preferNear, int excludeWorkerId, int ignoreTreeId) const {
  struct Cand {
    int id;
    float score;
  };
  std::vector<Cand> cands;
  cands.reserve(64);

  for (int id : treeIds) {
    if (id == ignoreTreeId) continue;
    const Entity* e = get(id);
    if (!e || !e->alive || e->bld.resAmount <= 0 || !hasAdjacentFreeTile(*e)) continue;
    int busy = countWorkersOnTarget(e->id, excludeWorkerId);
    float sc = dist(preferNear, e->pos) + static_cast<float>(busy) * 85.f;
    cands.push_back({e->id, sc});
  }
  if (cands.empty()) return -1;

  size_t checkCount = std::min<size_t>(cands.size(), 16);
  std::partial_sort(cands.begin(), cands.begin() + checkCount, cands.end(),
                    [](const Cand& a, const Cand& b) { return a.score < b.score; });

  for (size_t i = 0; i < checkCount; i++) {
    const Entity* tree = get(cands[i].id);
    if (!tree) continue;
    float cx = std::clamp(from.x, static_cast<float>(tree->bld.tx * TILE),
                          static_cast<float>((tree->bld.tx + 1) * TILE));
    float cy = std::clamp(from.y, static_cast<float>(tree->bld.ty * TILE),
                          static_cast<float>((tree->bld.ty + 1) * TILE));
    if (dist(from, {cx, cy}) <= TILE * 1.15f) return tree->id;

    Vec2 goal;
    if (!nearestFreeAround(*tree, from, goal, 1)) continue;
    if (!findPath(from, goal).empty() || dist(from, goal) <= 2.f) return tree->id;
  }
  return -1;
}

int World::countAssignedFarmers(int farmId, int excludeWorkerId) const {
  const Entity* farm = get(farmId);
  if (!farm || !farm->alive || farm->kind != Kind::Farm || farm->bld.progress < 1.f ||
      farm->bld.deconstructing || farm->bld.selfDestructing) {
    return MAX_FARMERS;
  }
  int c = 0;
  for (int wid : farm->bld.farmSlots) {
    if (wid >= 0 && wid != excludeWorkerId) c++;
  }
  return c;
}

int World::nearestFreeFarm(int team, Vec2 p, int excludeWorkerId, float maxDist) const {
  int best = -1;
  float bd = maxDist;
  for (int id : farmIds) {
    const Entity* e = get(id);
    if (!e || !e->alive || e->team != team || e->bld.progress < 1.f ||
        e->bld.deconstructing || e->bld.selfDestructing) continue;
    if (countAssignedFarmers(e->id, excludeWorkerId) >= MAX_FARMERS) continue;
    float d = dist(p, e->pos);
    if (d < bd) {
      bd = d;
      best = e->id;
    }
  }
  return best;
}

Entity* World::nearestDropOff(int team, Vec2 p) {
  Entity* best = nullptr;
  float bd = 1e9f;
  for (int id : buildingIds) {
    Entity* e = get(id);
    if (!e || !e->alive || e->team != team || !isDropOff(*e)) continue;
    float d = dist(p, e->pos);
    if (d < bd) {
      bd = d;
      best = e;
    }
  }
  return best;
}

int World::findNearbyBuildSite(Vec2 p, int team, float radius) const {
  int best = -1;
  float bd = radius;
  auto scan = [&](const std::vector<int>& ids) {
    for (int id : ids) {
      const Entity* e = get(id);
      if (!e || !e->alive || e->team != team || e->bld.progress >= 1.f ||
          e->bld.selfDestructing) continue;
      float d = dist(p, e->pos);
      if (d < bd) {
        bd = d;
        best = e->id;
      }
    }
  };
  scan(buildingIds);
  scan(farmIds);
  return best;
}

// ───────────────────────────── Mise à jour récolte / chantier / production ─────────────────────────────
void World::updateGather(Entity& e, float dt) {
  auto seekSameResource = [&](int ignoreId = -1) {
    int nextId = -1;
    if (e.gather.carriedType == Res::Wood) nextId = nearestReachableTree(e.pos, e.pos, e.id, ignoreId);
    else if (e.gather.carriedType == Res::Gold) nextId = nearestMine(e.pos);
    else if (e.gather.carriedType == Res::Food) nextId = nearestFreeFarm(e.team, e.pos, e.id);
    if (nextId >= 0 && orderGather(e, nextId)) return;
    releaseFarmSlot(e);
    if (!popNextQueuedOrder(e)) {
      e.order = Order::None;
      e.target = -1;
    }
  };

  Entity* node = get(e.target);
  if (e.gather.phase != GatherPhase::Returning &&
      (!node || !node->alive || !isGatherableFor(*node, e.team))) {
    if (e.gather.carried > 0) {
      e.gather.phase = GatherPhase::Returning;
      e.move.path.clear();
      e.move.pathIdx = 0;
      e.move.repath = 0.f;
    } else {
      seekSameResource();
    }
    return;
  }

  if (e.gather.phase == GatherPhase::GoingToNode) {
    if (node->kind == Kind::Farm) {
      if (node->bld.progress < 1.f || node->bld.deconstructing || node->bld.selfDestructing) {
        releaseFarmSlot(e);
        e.order = Order::None;
        e.target = -1;
        return;
      }
      int slot = claimFarmSlot(*node, e.id);
      if (slot < 0) {
        seekSameResource();
        return;
      }
      Vec2 slotPos = farmSlotPos(*node, slot);
      e.move.dest = slotPos;
      if (isOnFarm(e, *node) && (dist(e.pos, slotPos) <= 8.f || e.move.stuckTimer > 0.25f)) {
        e.gather.phase = GatherPhase::Harvesting;
        e.gather.timer = GATHER_UNIT_TIME;
        e.gather.carriedType = Res::Food;
        e.move.path.clear();
        e.move.pathIdx = 0;
        e.move.stuckTimer = 0.f;
      } else {
        if (e.move.pathIdx >= e.move.path.size() || e.move.stuckTimer > 0.5f) {
          if (e.move.repath <= 0.f || e.move.stuckTimer > 0.5f) {
            e.move.repath = 0.35f;
            e.move.stuckTimer = 0.f;
            e.move.path = findPath(e.pos, slotPos);
            e.move.pathIdx = 0;
          }
        }
        bool arrived = followPath(e, dt);
        if (isOnFarm(e, *node) && (arrived || dist(e.pos, slotPos) <= 8.f)) {
          e.gather.phase = GatherPhase::Harvesting;
          e.gather.timer = GATHER_UNIT_TIME;
          e.gather.carriedType = Res::Food;
          e.move.path.clear();
          e.move.pathIdx = 0;
          e.move.stuckTimer = 0.f;
        }
      }
      return;
    }

    if (e.move.pathIdx >= e.move.path.size() && e.move.repath <= 0.f && dist(e.pos, e.move.dest) > 4.f) {
      e.move.repath = 0.4f;
      pathToEntity(e, *node);
      if (e.move.path.empty() && reachDist(e, *node) > TILE * 1.15f) {
        if (node->kind == Kind::Tree) {
          int alt = nearestReachableTree(e.pos, node->pos, e.id, node->id);
          if (alt >= 0) orderGather(e, alt);
          else { e.order = Order::None; e.target = -1; }
        } else {
          e.order = Order::None;
          e.target = -1;
        }
        return;
      }
    }

    bool arrived = followPath(e, dt);
    bool inReach = reachDist(e, *node) <= TILE * 1.15f;
    bool atGoal = arrived || dist(e.pos, e.move.dest) <= 4.f;
    if (inReach && atGoal) {
      if (!isOverlappingStationaryUnit(e.pos, unitRadius(e.kind), e.id)) {
        e.gather.phase = GatherPhase::Harvesting;
        e.gather.timer = GATHER_UNIT_TIME;
        e.gather.carriedType = resourceOf(node->kind);
        e.move.path.clear();
        e.move.pathIdx = 0;
        e.move.stuckTimer = 0.f;
      } else {
        e.move.stuckTimer += dt;
        if (e.move.repath <= 0.f) {
          e.move.repath = 0.25f;
          pathToEntity(e, *node);
        }
        if (e.move.stuckTimer > 0.75f) {
          e.move.stuckTimer = 0.f;
          if (node->kind == Kind::Tree) {
            int alt = nearestReachableTree(e.pos, node->pos, e.id, node->id);
            if (alt >= 0 && alt != node->id) {
              orderGather(e, alt);
              return;
            }
          }
          e.gather.phase = GatherPhase::Harvesting;
          e.gather.timer = GATHER_UNIT_TIME;
          e.gather.carriedType = resourceOf(node->kind);
          e.move.path.clear();
          e.move.pathIdx = 0;
        }
      }
    }
    return;
  }

  if (e.gather.phase == GatherPhase::Harvesting) {
    if (node->kind != Kind::Farm && reachDist(e, *node) > TILE * 1.4f) {
      e.gather.phase = GatherPhase::GoingToNode;
      e.move.path.clear();
      e.move.pathIdx = 0;
      e.move.repath = 0.f;
      return;
    }
    if (node->kind == Kind::Farm) {
      if (node->bld.progress < 1.f || node->bld.deconstructing || node->bld.selfDestructing) {
        releaseFarmSlot(e);
        e.order = Order::None;
        e.target = -1;
        return;
      }
      if (!isOnFarm(e, *node)) {
        e.gather.phase = GatherPhase::GoingToNode;
        e.move.path.clear();
        e.move.pathIdx = 0;
        e.move.repath = 0.f;
        return;
      }
      node->bld.farmers++;
    }
    e.actionAnim += dt;
    e.gather.timer -= dt;
    if (e.gather.timer <= 0.f) {
      e.gather.timer += GATHER_UNIT_TIME;
      if (e.team == 0 && (node->kind == Kind::Tree || node->kind == Kind::Mine)) {
        emitSfx(SfxType::GatherTick, node->pos, 0, true);
      }
      if (node->kind == Kind::Farm) {
        e.gather.carried++;
      } else {
        if (node->bld.resAmount > 0) {
          node->bld.resAmount--;
          e.gather.carried++;
        }
        if (node->bld.resAmount <= 0) {
          node->alive = false;
          dirtyDead = true;
        }
      }
      if (e.gather.carried >= CARRY_CAP || !node->alive) {
        e.gather.phase = GatherPhase::Returning;
        e.move.path.clear();
        e.move.pathIdx = 0;
        e.move.repath = 0.f;
        e.move.stuckTimer = 0.f;
      }
    }
    return;
  }

  // GatherPhase::Returning
  Entity* drop = nearestDropOff(e.team, e.pos);
  if (!drop) {
    releaseFarmSlot(e);
    e.order = Order::None;
    e.target = -1;
    return;
  }
  if (reachDist(e, *drop) <= TILE * 1.15f) {
    addRes(e.team, e.gather.carriedType, e.gather.carried);
    e.gather.carried = 0;
    e.gather.phase = GatherPhase::GoingToNode;
    e.move.path.clear();
    e.move.pathIdx = 0;
    e.move.repath = 0.35f;
    e.move.stuckTimer = 0.f;
    Entity* stillThere = get(e.target);
    if (!stillThere || !stillThere->alive || !isGatherableFor(*stillThere, e.team)) {
      seekSameResource();
    } else if (stillThere->kind == Kind::Farm) {
      int slot = claimFarmSlot(*stillThere, e.id);
      if (slot >= 0) {
        e.move.dest = farmSlotPos(*stillThere, slot);
        e.move.path = findPath(e.pos, e.move.dest);
      } else {
        seekSameResource();
      }
    } else {
      pathToEntity(e, *stillThere);
    }
  } else {
    moveToward(e, *drop, dt);
  }
}

void World::updateBuild(Entity& e, float dt) {
  Entity* b = get(e.target);
  if (!b || !b->alive || b->team != e.team || !isOwnedStructure(*b)) {
    if (!popNextQueuedOrder(e)) {
      e.order = Order::None;
      e.target = -1;
    }
    return;
  }
  if (b->bld.deconstructing) {
    orderDeconstruct(e, b->id);
    return;
  }
  if (b->bld.progress >= 1.f) {
    if (popNextQueuedOrder(e)) return;
    if (b->kind == Kind::Farm && !b->bld.selfDestructing && orderGather(e, b->id)) return;

    int nextSite = findNearbyBuildSite(e.pos, e.team, TILE * 8.f);
    if (nextSite >= 0) {
      orderBuild(e, nextSite);
      return;
    }
    if (b->kind == Kind::Depot) {
      int t = nearestReachableTree(e.pos, b->pos, e.id);
      int m = nearestMine(b->pos);
      float dtTree = (t >= 0) ? dist(b->pos, get(t)->pos) : 1e9f;
      float dtMine = (m >= 0) ? dist(b->pos, get(m)->pos) : 1e9f;
      int pickRes = (dtMine < dtTree) ? m : t;
      if (pickRes >= 0 && std::min(dtTree, dtMine) < TILE * 8.f && orderGather(e, pickRes)) {
        return;
      }
    }
    e.order = Order::None;
    e.target = -1;
    return;
  }

  if (e.move.pathIdx >= e.move.path.size() && e.move.repath <= 0.f && dist(e.pos, e.move.dest) > 4.f) {
    e.move.repath = 0.4f;
    pathToEntity(e, *b);
  }
  bool arrived = followPath(e, dt);
  bool inReach = reachDist(e, *b) <= TILE * 1.2f;
  bool outsideFarm = (b->kind != Kind::Farm) || !isOnFarm(e, *b) || !hasAdjacentFreeTile(*b);
  bool atGoal = arrived || dist(e.pos, e.move.dest) <= 4.f;

  if (inReach && outsideFarm && atGoal) {
    if (!isOverlappingStationaryUnit(e.pos, unitRadius(e.kind), e.id) || e.move.stuckTimer > 0.6f) {
      e.move.path.clear();
      e.move.pathIdx = 0;
      e.move.stuckTimer = 0.f;
      b->bld.builders++;
      e.actionAnim += dt;
    } else {
      e.move.stuckTimer += dt;
      if (e.move.repath <= 0.f) {
        e.move.repath = 0.25f;
        pathToEntity(e, *b);
      }
    }
  }
}

void World::updateDeconstruct(Entity& e, float dt) {
  Entity* b = get(e.target);
  if (!b || !b->alive || b->team != e.team || !isOwnedStructure(*b) || !b->bld.deconstructing) {
    if (!popNextQueuedOrder(e)) {
      e.order = Order::None;
      e.target = -1;
    }
    return;
  }

  if (e.move.pathIdx >= e.move.path.size() && e.move.repath <= 0.f && dist(e.pos, e.move.dest) > 4.f) {
    e.move.repath = 0.4f;
    pathToEntity(e, *b);
  }
  bool arrived = followPath(e, dt);
  bool inReach = reachDist(e, *b) <= TILE * 1.2f;
  bool outsideFarm = (b->kind != Kind::Farm) || !isOnFarm(e, *b) || !hasAdjacentFreeTile(*b);
  bool atGoal = arrived || dist(e.pos, e.move.dest) <= 4.f;

  if (inReach && outsideFarm && atGoal) {
    if (!isOverlappingStationaryUnit(e.pos, unitRadius(e.kind), e.id) || e.move.stuckTimer > 0.6f) {
      e.move.path.clear();
      e.move.pathIdx = 0;
      e.move.stuckTimer = 0.f;
      b->bld.deconstructors++;
      e.actionAnim += dt;
    } else {
      e.move.stuckTimer += dt;
      if (e.move.repath <= 0.f) {
        e.move.repath = 0.25f;
        pathToEntity(e, *b);
      }
    }
  }
}

bool World::startTech2(int team) {
  if (teamTech[team] >= 2 || teamTechResearching[team]) return false;
  bool hall=false, barracks=false;
  for (int id : buildingIds) {
    Entity* h=get(id);
    if(h&&h->alive&&h->team==team&&h->kind==Kind::Hall&&h->bld.progress>=1.f&&!h->bld.deconstructing&&!h->bld.selfDestructing){hall=true;break;}
  }
  if(!hall)return false;
  for (int id : buildingIds) {
    Entity* b = get(id);
    if (b && b->alive && b->team == team && b->kind == Kind::Barracks && b->bld.progress >= 1.f && !b->bld.deconstructing && !b->bld.selfDestructing) { barracks = true; break; }
  }
  if (!barracks) return false;
  Cost c{200,0,150};
  if (!canAfford(team,c)) return false;
  spend(team,c); teamTechResearching[team]=true; teamTechProgress[team]=0.f; teamTechTimer[team]=30.f;
  emitSfx(SfxType::UpgradeStart, {0.f,0.f}, team, false); return true;
}

bool World::cancelTech2(int team) {
  if (!teamTechResearching[team]) return false;
  teamTechResearching[team]=false; teamTechProgress[team]=0.f; teamTechTimer[team]=0.f;
  addRes(team,Res::Food,200); addRes(team,Res::Gold,150); return true;
}

bool World::startBarracksUpgrade(Entity& b) {
  if (!b.alive || b.team<0 || b.team>1 || teamTech[b.team] < 2 || b.kind != Kind::Barracks || b.bld.progress<1.f || b.bld.deconstructing || b.bld.selfDestructing || b.bld.tier >= 2 || b.bld.upgrading) return false;
  Cost c{0,100,80}; if (!canAfford(b.team,c)) return false;
  spend(b.team,c); b.bld.upgrading=true; b.bld.upgradeTimer=15.f; b.bld.upgradeDuration=15.f; b.bld.upgradeCost=c;
  for(Kind k:b.bld.queue){const Cost& uc=stats(k).cost;addRes(b.team,Res::Food,uc.food);addRes(b.team,Res::Wood,uc.wood);addRes(b.team,Res::Gold,uc.gold);}
  b.bld.queue.clear(); b.bld.trainTimer=0.f; emitSfx(SfxType::UpgradeStart,b.pos,b.team,true); return true;
}

bool World::startTowerUpgrade(Entity& b) {
  if (!b.alive || b.team<0 || b.team>1 || teamTech[b.team] < 2 || b.kind != Kind::WatchTower || b.bld.progress<1.f || b.bld.deconstructing || b.bld.selfDestructing || b.bld.upgrading) return false;
  Cost c{0,80,70}; if (!canAfford(b.team,c)) return false;
  spend(b.team,c); b.bld.upgrading=true; b.bld.upgradeTimer=14.f; b.bld.upgradeDuration=14.f; b.bld.upgradeCost=c;
  emitSfx(SfxType::UpgradeStart,b.pos,b.team,true); return true;
}

bool World::cancelBuildingUpgrade(Entity& b) {
  if (!b.bld.upgrading) return false;
  addRes(b.team,Res::Wood,b.bld.upgradeCost.wood); addRes(b.team,Res::Gold,b.bld.upgradeCost.gold);
  b.bld.upgrading=false; b.bld.upgradeTimer=0.f; b.bld.upgradeDuration=0.f; b.bld.upgradeCost={}; return true;
}

bool World::orderRepair(Entity& e, int buildingId) {
  if (e.kind != Kind::Worker) return false;
  Entity* b=get(buildingId); if (!b || !b->alive || b->team!=e.team || !isStructure(*b) || b->bld.progress<1.f) return false;
  if (b->hp >= effectiveStats(*b, teamTech[b->team]).hp) return false;
  if (b->bld.timeSinceDamaged<8.f) { emitSfx(SfxType::Error,b->pos,e.team,true); return false; }
  if (e.hp<=0.f) return false;
  releaseFarmSlot(e); e.move.attackMove=false; e.move.queue.clear(); e.order=Order::Repair; e.target=buildingId;
  e.move.path.clear(); e.move.pathIdx=0; pathToEntity(e,*b);
  return true;
}

void World::updateRepair(Entity& e,float dt) {
  Entity* b=get(e.target); if (!b || !b->alive || b->team!=e.team || b->bld.progress<1.f) { e.order=Order::None;e.target=-1;return; }
  float maxHp=effectiveStats(*b,teamTech[b->team]).hp;
  if (b->hp>=maxHp || b->bld.timeSinceDamaged<8.f) { e.order=Order::None;e.target=-1;e.move.path.clear();e.move.pathIdx=0;b->bld.repairing=false;return; }

  if (reachDist(e,*b)>TILE*1.2f) {
    if (e.move.path.empty() || e.move.pathIdx>=e.move.path.size()) pathToEntity(e,*b);
    followPath(e,dt);
    return;
  }

  e.move.path.clear();
  e.move.pathIdx=0;
  e.move.dest=e.pos;
  b->bld.repairing=true;

  int activeWorkers=0;
  int ownerId=-1;
  for(int uid:unitIds){
    Entity* u=get(uid);
    if(!u||!u->alive||u->order!=Order::Repair||u->target!=b->id)continue;
    if(reachDist(*u,*b)<=TILE*1.2f){activeWorkers++;if(ownerId<0||u->id<ownerId)ownerId=u->id;}
  }
  if(activeWorkers<=0){e.order=Order::None;e.target=-1;b->bld.repairing=false;return;}

  e.actionAnim=std::fmod(e.actionAnim+dt*8.f,6.2831853f);
  if(e.id!=ownerId)return;

  float rate=25.f;
  if(activeWorkers>=2)rate+=15.f;
  if(activeWorkers>=3)rate+=10.f*float(activeWorkers-2);
  float amount=std::min(maxHp-b->hp,rate*dt);

  Cost invested=stats(b->kind).cost;
  if(b->bld.tier>=2 && b->kind==Kind::Barracks){invested.wood+=100;invested.gold+=80;}
  if(b->kind==Kind::GuardTower){invested=stats(Kind::GuardTower).cost;}

  int deduct[3]={0,0,0};
  float nextFrac[3];
  for(int r=0;r<3;r++){
    int total=(r==0?invested.food:r==1?invested.wood:invested.gold);
    nextFrac[r]=b->bld.repairCostFrac[r]+0.60f*float(total)*(amount/maxHp);
    deduct[r]=static_cast<int>(std::floor(nextFrac[r]));
  }
  if(res[e.team][0]<deduct[0]||res[e.team][1]<deduct[1]||res[e.team][2]<deduct[2]){
    e.order=Order::None;e.target=-1;e.move.path.clear();e.move.pathIdx=0;b->bld.repairing=false;return;
  }
  for(int r=0;r<3;r++) b->bld.repairCostFrac[r]=nextFrac[r]-static_cast<float>(deduct[r]);
  res[e.team][0]-=deduct[0];res[e.team][1]-=deduct[1];res[e.team][2]-=deduct[2];
  b->hp=std::min(maxHp,b->hp+amount);
}

bool World::train(Entity& b, Kind k) {
  if (!b.alive || b.bld.progress < 1.f || b.bld.deconstructing || b.bld.selfDestructing || b.bld.upgrading) {
    return false;
  }
  bool allowed = (b.kind == Kind::Hall && (k == Kind::Worker || k == Kind::Scout)) ||
                 (b.kind == Kind::Barracks && (k == Kind::Militia || k == Kind::Pikeman || k == Kind::Archer ||
                   (teamTech[b.team] >= 2 && (k == Kind::Warrior || k == Kind::Musketeer || k == Kind::Skirmisher)))) ||
                 (b.kind == Kind::Stable && teamTech[b.team] >= 2 && (k == Kind::Hussar || k == Kind::Dragoon)) ||
                 (b.kind == Kind::Foundry && teamTech[b.team] >= 2 && (k == Kind::Grenadier || k == Kind::Falconet));
  if (!allowed) return false;

  const Stats& s = stats(k);
  if (static_cast<int>(b.bld.queue.size()) >= MAX_TRAIN_QUEUE || !canAfford(b.team, s.cost)) {
    return false;
  }
  if (countUnits(b.team) + countQueuedUnits(b.team) >= MAX_UNITS) {
    return false;
  }

  spend(b.team, s.cost);
  b.bld.queue.push_back(k);
  return true;
}

int World::countQueuedUnits(int team) const {
  int count = 0;
  for (const Entity& e : ents) {
    if (!e.alive || e.team != team || !isStructure(e)) continue;
    count += static_cast<int>(e.bld.queue.size());
  }
  return count;
}

bool World::train(Entity& b) {
  if (b.kind == Kind::Hall) return train(b, Kind::Worker);
  if (b.kind == Kind::Barracks) return train(b, Kind::Archer);
  return false;
}

bool World::cancelTrain(Entity& b, size_t queueIndex) {
  if (!b.alive || !isProducer(b) || queueIndex >= b.bld.queue.size()) return false;
  Kind k = b.bld.queue[queueIndex];
  const Cost& c = stats(k).cost;
  addRes(b.team, Res::Food, c.food);
  addRes(b.team, Res::Wood, c.wood);
  addRes(b.team, Res::Gold, c.gold);
  b.bld.queue.erase(b.bld.queue.begin() + static_cast<std::ptrdiff_t>(queueIndex));
  if (queueIndex == 0) {
    b.bld.trainTimer = 0.f;
  }
  if (b.team == 0) emitSfx(SfxType::TrainCancel, b.pos, 0, false);
  return true;
}

bool World::cancelBuild(Entity& b) {
  if (!b.alive || !isOwnedStructure(b) || b.bld.progress >= 1.f || b.bld.deconstructing) {
    return false;
  }
  const Cost& c = stats(b.kind).cost;
  addRes(b.team, Res::Food, c.food);
  addRes(b.team, Res::Wood, c.wood);
  addRes(b.team, Res::Gold, c.gold);
  b.bld.selfDestructing = false;
  b.bld.selfDestructTimer = 0.f;
  b.alive = false;
  dirtyDead = true;
  stamp(b, false);
  if (b.team == 0) emitSfx(SfxType::TrainCancel, b.pos, 0, false);
  return true;
}

bool World::updateStructureEconomy(Entity& e, float dt) {
  if (isResourceNode(e)) return false;
  const Stats& s = stats(e.kind);

  if (e.bld.selfDestructing) {
    e.bld.selfDestructTimer -= dt;
    if (e.bld.selfDestructTimer <= 0.f) {
      e.bld.selfDestructing = false;
      e.bld.selfDestructTimer = 0.f;
      e.bld.queue.clear();
      e.bld.trainTimer = 0.f;
      e.alive = false;
      dirtyDead = true;
      stamp(e, false);
      addPing(e.pos, 255, 70, 40);
      if (e.team == 0) emitSfx(SfxType::HallCannon, e.pos, 0, true);
      return false;
    }
    if (!e.bld.deconstructing) {
      e.bld.displayBuilders = 0;
      e.bld.displayFarmers = 0;
      e.bld.displayDeconstructors = 0;
      return false;  // met en pause production, construction et défense pendant les 4 s
    }
  }

  if (e.bld.deconstructing) {
    e.bld.displayBuilders = 0;
    e.bld.displayFarmers = 0;
    e.bld.displayDeconstructors = e.bld.deconstructors;
    if (e.bld.deconstructors > 0) {
      float dismantleTime = std::max(0.5f, s.time * DECONSTRUCT_TIME_MULT);
      float delta = (dt / dismantleTime) * static_cast<float>(e.bld.deconstructors);
      e.bld.deconstructProgress = std::min(1.f, e.bld.deconstructProgress + delta);
      if (e.bld.deconstructProgress >= 1.f) {
        float hpRatio = std::clamp(e.hp / std::max(1.f, effectiveStats(e, teamTech[e.team]).hp), 0.f, 1.f);
        Cost invested = s.cost;
        if (e.bld.tier >= 2 && e.kind == Kind::Barracks) { invested.wood += 100; invested.gold += 80; }
        if (e.kind == Kind::GuardTower) { invested = stats(Kind::GuardTower).cost; }
        addRes(e.team, Res::Food, static_cast<int>(invested.food * DECONSTRUCT_REFUND_RATE * hpRatio));
        addRes(e.team, Res::Wood, static_cast<int>(invested.wood * DECONSTRUCT_REFUND_RATE * hpRatio));
        addRes(e.team, Res::Gold, static_cast<int>(invested.gold * DECONSTRUCT_REFUND_RATE * hpRatio));
        e.bld.selfDestructing = false;
        e.alive = false;
        dirtyDead = true;
        stamp(e, false);
        addPing(e.pos, 255, 200, 80);
        if (e.team == 0) emitSfx(SfxType::TrainCancel, e.pos, 0, true);
      }
    }
    return false;
  }
  e.bld.displayDeconstructors = 0;

  if (e.bld.progress < 1.f) {
    e.bld.displayBuilders = e.bld.builders;
    e.bld.displayFarmers = 0;
    if (e.bld.builders > 0) {
      float delta = (dt / s.time) * static_cast<float>(e.bld.builders);
      float applied = std::min(1.f - e.bld.progress, delta);
      e.bld.progress += applied;
      e.hp = std::min(s.hp, e.hp + s.hp * 0.9f * applied);
      if (e.bld.progress >= 1.f) {
        e.bld.progress = 1.f;
        e.bld.built = true;
        e.hp = effectiveStats(e, teamTech[e.team]).hp;
        if (e.team == 0) emitSfx(SfxType::BuildComplete, e.pos, 0, true);
      }
    }
    return false;
  }

  e.bld.displayBuilders = 0;
  if (e.kind == Kind::Farm) {
    int assigned = 0;
    for (int wid : e.bld.farmSlots) {
      if (wid >= 0) assigned++;
    }
    e.bld.displayFarmers = assigned;
  } else {
    e.bld.displayFarmers = e.bld.farmers;
  }

  if (e.bld.upgrading) {
    e.bld.upgradeTimer -= dt;
    if (e.bld.upgradeTimer <= 0.f) {
      e.bld.upgrading=false; e.bld.upgradeTimer=0.f;
      if (e.kind == Kind::Barracks) {
        e.bld.tier=2;
        float oldMax=stats(e.kind).hp;
        float ratio=std::clamp(e.hp/std::max(1.f,oldMax),0.f,1.f);
        e.hp=std::max(1.f,effectiveStats(e,teamTech[e.team]).hp*ratio);
      } else if (e.kind == Kind::WatchTower) {
        float ratio=std::clamp(e.hp/std::max(1.f,stats(Kind::WatchTower).hp),0.f,1.f);
        e.kind=Kind::GuardTower; e.bld.tier=2;
        e.hp=std::max(1.f,effectiveStats(e,teamTech[e.team]).hp*ratio);
      }
      emitSfx(SfxType::TechComplete,e.pos,e.team,true);
    }
    e.bld.displayBuilders=0; e.bld.displayFarmers=0;
    return false;
  }

  if (!e.bld.queue.empty()) {
    e.bld.trainTimer += dt;
    float trainTime = stats(e.bld.queue[0]).time;
    if (e.kind == Kind::Barracks && e.bld.tier >= 2) trainTime *= 0.8f;
    if (e.bld.trainTimer >= trainTime) {
      e.bld.trainTimer = 0.f;
      Kind k = e.bld.queue[0];
      e.bld.queue.erase(e.bld.queue.begin());
      Vec2 spawnFrom = e.rally.active ? e.rally.pos : e.pos;
      Vec2 p;
      if (!findSpawnPos(e, spawnFrom, p, unitRadius(k))) p = e.pos;
      Entity& u = add(k, e.team, p);
      applyRallyToUnit(u, e);
      if (e.team == 0) {
        SfxType readySfx = (k == Kind::Worker)    ? SfxType::UnitReadyWorker
                           : (k == Kind::Scout)   ? SfxType::UnitReadyScout
                           : (k == Kind::Warrior) ? SfxType::UnitReadyWarrior
                                                  : SfxType::UnitReadyArcher;
        emitSfx(readySfx, p, 0, true);
      }
    }
  }
  return true;
}