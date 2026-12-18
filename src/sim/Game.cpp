#include "sim/Game.h"

#include <algorithm>

using namespace Balance;

bool World::canAfford(int team, const Cost& c) const {
  return food(team) >= c.food && wood(team) >= c.wood && gold(team) >= c.gold;
}

void World::spend(int team, const Cost& c) {
  res[team][static_cast<int>(Res::Food)] -= c.food;
  res[team][static_cast<int>(Res::Wood)] -= c.wood;
  res[team][static_cast<int>(Res::Gold)] -= c.gold;
}

void World::addRes(int team, Res r, int amount) {
  if (team < 0 || team > 1 || amount <= 0) return;
  res[team][static_cast<int>(r)] += amount;
}

Entity* World::get(int id) {
  auto it = byId.find(id);
  return it == byId.end() ? nullptr : it->second;
}

const Entity* World::get(int id) const {
  auto it = byId.find(id);
  return it == byId.end() ? nullptr : it->second;
}

void World::indexEntity(const Entity& e) {
  if (!isStructure(e)) unitIds.push_back(e.id);
  else if (e.kind == Kind::Farm) farmIds.push_back(e.id);
  else if (e.kind == Kind::Mine) mineIds.push_back(e.id);
  else if (e.kind == Kind::Tree) treeIds.push_back(e.id);
  else buildingIds.push_back(e.id);
}

void World::rebuildIndexes() {
  byId.clear();
  unitIds.clear();
  buildingIds.clear();
  farmIds.clear();
  mineIds.clear();
  treeIds.clear();
  for (auto& e : ents) {
    byId[e.id] = &e;
    indexEntity(e);
  }
}

Entity& World::add(Kind k, int team, Vec2 pos) {
  ents.emplace_back();
  Entity& e = ents.back();
  e.id = nextId++;
  e.kind = k;
  e.team = team;
  e.pos = pos;
  e.move.dest = pos;
  e.hp = stats(k).hp;
  byId[e.id] = &e;
  indexEntity(e);
  return e;
}

void World::cleanupDead() {
  if (!dirtyDead) return;
  dirtyDead = false;
  ents.erase(std::remove_if(ents.begin(), ents.end(),
                            [](const Entity& e) { return !e.alive; }),
             ents.end());
  blocked = terrain;
  occupied = terrain;
  for (const auto& e : ents) {
    if (e.alive && isStructure(e)) stamp(e, true);
  }
  rebuildIndexes();
  syncFarmSlots();
}

void World::spawnWorker(Entity& hall) {
  Vec2 p;
  if (!findSpawnPos(hall, hall.pos, p, unitRadius(Kind::Worker))) p = hall.pos;
  Entity& u = add(Kind::Worker, hall.team, p);
  int t = nearestReachableTree(u.pos, u.pos, u.id);
  if (t >= 0) orderGather(u, t);
}

int World::countUnits(int team) const {
  int c = 0;
  for (int id : unitIds) {
    const Entity* e = get(id);
    if (e && e->alive && e->team == team) c++;
  }
  return c;
}

void World::addPing(Vec2 pos, int r, int g, int b) {
  pings.push_back({pos, 0.f, 0.45f, r, g, b});
}

void World::addProjectile(Vec2 from, Vec2 to, float splashRadius, int r, int g, int b) {
  projectiles.push_back({from, to, 0.f, splashRadius > 0.f ? 0.28f : 0.16f, splashRadius, r, g, b});
}

void World::reset() {
  ents.clear();
  byId.clear();
  unitIds.clear();
  buildingIds.clear();
  farmIds.clear();
  mineIds.clear();
  treeIds.clear();
  pings.clear();
  projectiles.clear();
  sfx.clear();

  nextId = 1;
  dirtyDead = false;
  res[0][0] = START_FOOD; res[0][1] = START_WOOD; res[0][2] = START_GOLD;
  res[1][0] = START_FOOD; res[1][1] = START_WOOD; res[1][2] = START_GOLD;
  state = 0;
  aiTimer = 0.f;
  aiWave = AI_INITIAL_WAVE;
  ai = AIState{};
  teamTech[0] = teamTech[1] = 1;
  teamTechTimer[0] = teamTechTimer[1] = 0.f;
  teamTechProgress[0] = teamTechProgress[1] = 0.f;
  teamTechResearching[0] = teamTechResearching[1] = false;
  rng.seed(1234 + seedOffset++);
  init();
}

void World::orderMove(Entity& e, Vec2 d, bool append) {
  if (append && e.order != Order::None) {
    e.move.queue.push_back({Order::Move, d});
    return;
  }
  if (!append) e.move.queue.clear();
  releaseFarmSlot(e);
  e.order = Order::Move;
  e.target = -1;
  e.move.attackMove = false;
  e.move.repath = 0.f;
  e.move.stuckTimer = 0.f;
  e.move.avoidSide = 0;
  e.move.avoidTimer = 0.f;
  e.move.path = findPathEx(e.pos, d, true);
  e.move.pathIdx = 0;
  // Si le clic visait une tuile bloquée, aligner dest sur le point d'arrivée réel
  if (isBlocked(tileOf(d.x), tileOf(d.y)) && !e.move.path.empty()) {
    e.move.dest = e.move.path.back();
  } else {
    e.move.dest = d;
  }
}

bool World::popNextQueuedOrder(Entity& e) {
  if (e.move.queue.empty()) return false;
  QueuedOrder next = e.move.queue.front();
  e.move.queue.erase(e.move.queue.begin());

  Vec2 dst = next.dest;
  if (isOverlappingStationaryUnit(dst, unitRadius(e.kind), e.id)) {
    Vec2 alt;
    if (findFreeSpotNear(dst, unitRadius(e.kind), e.id, alt)) dst = alt;
  }

  releaseFarmSlot(e);
  e.target = -1;
  e.move.repath = 0.f;
  e.move.stuckTimer = 0.f;
  e.move.avoidSide = 0;
  e.move.avoidTimer = 0.f;
  e.move.path = findPathEx(e.pos, dst, true);
  e.move.pathIdx = 0;
  Vec2 finalDst = (isBlocked(tileOf(dst.x), tileOf(dst.y)) && !e.move.path.empty())
                      ? e.move.path.back()
                      : dst;
  e.move.dest = finalDst;

  if (next.type == Order::AttackMove && stats(e.kind).damage > 0.f) {
    e.order = Order::AttackMove;
    e.move.attackMove = true;
    e.move.attackMoveDest = finalDst;
    e.combat.scanTimer = 0.f;
  } else {
    e.order = Order::Move;
    e.move.attackMove = false;
  }
  return true;
}

void World::updateUnit(Entity& e, float dt) {
  e.combat.cooldown = std::max(0.f, e.combat.cooldown - dt);
  e.move.repath -= dt;
  if (e.move.avoidTimer > 0.f) {
    e.move.avoidTimer = std::max(0.f, e.move.avoidTimer - dt);
    if (e.move.avoidTimer <= 0.f) e.move.avoidSide = 0;
  }

  // Si un bâtiment solide vient d'être posé sur le centre de l'unité, la sortir proprement
  int ux = tileOf(e.pos.x);
  int uy = tileOf(e.pos.y);
  if (isBlocked(ux, uy)) {
    Vec2 safe;
    if (findUnoccupiedNear(e.pos, unitRadius(e.kind), e.id, safe)) {
      e.pos = safe;
    } else {
      int ox = 0, oy = 0;
      if (nearestFree(ux, uy, e.pos, ox, oy)) e.pos = tileCenter(ox, oy);
    }
    e.move.path.clear();
    e.move.pathIdx = 0;
    e.move.repath = 0.f;
  } else {
    resolveWallOverlap(e);
  }

  switch (e.order) {
    case Order::None:
      if (!popNextQueuedOrder(e)) {
        updateIdleCombat(e, dt);
      }
      break;

    case Order::Move: {
      bool arrived = followPath(e, dt);
      float dGoal = dist(e.pos, e.move.dest);

      if (arrived) {
        if (e.move.queue.empty() &&
            isOverlappingStationaryUnit(e.pos, unitRadius(e.kind) + 1.f, e.id)) {
          Vec2 alt;
          if (findFreeSpotNear(e.move.dest, unitRadius(e.kind), e.id, alt) &&
              dist(alt, e.pos) > 2.f && dist(alt, e.move.dest) < TILE * 3.f) {
            e.move.dest = alt;
            e.move.path = findPathEx(e.pos, alt, true);
            e.move.pathIdx = 0;
            e.move.stuckTimer = 0.f;
            e.move.avoidSide = 0;
            e.move.avoidTimer = 0.f;
            break;
          }
        }
        e.move.stuckTimer = 0.f;
        if (!popNextQueuedOrder(e)) {
          e.order = Order::None;
        }
      } else if (e.move.stuckTimer > 0.55f && dGoal < TILE * 1.5f &&
                 isSpotReservedOrOccupied(e.move.dest, unitRadius(e.kind), e.id)) {
        // Un allié occupe déjà le slot d'arrivée : s'arrêter proprement sans dériver
        e.move.stuckTimer = 0.f;
        if (!popNextQueuedOrder(e)) {
          e.order = Order::None;
        }
      } else if (e.move.stuckTimer > 0.95f) {
        e.move.stuckTimer = 0.f;
        if (dGoal < TILE * 1.5f) {
          if (!popNextQueuedOrder(e)) {
            e.order = Order::None;
          }
        } else {
          // Garder le slot de formation : inverser le côté de contournement et recalculer le chemin
          e.move.avoidSide = (e.move.avoidSide >= 0) ? -1 : 1;
          e.move.avoidTimer = 0.85f;
          e.move.path = findPathEx(e.pos, e.move.dest, true);
          e.move.pathIdx = 0;
        }
      }
      break;
    }

    case Order::AttackMove:
      updateAttackMove(e, dt);
      break;

    case Order::Attack:
      updateAttack(e, dt);
      break;

    case Order::Gather:
      updateGather(e, dt);
      break;

    case Order::Build:
      updateBuild(e, dt);
      break;

    case Order::Deconstruct:
      updateDeconstruct(e, dt);
      break;
    case Order::Repair:
      updateRepair(e, dt);
      break;
  }
}

void World::updateStructure(Entity& e, float dt) {
  if (e.bld.progress >= 1.f && e.bld.built) {
    e.bld.timeSinceDamaged = std::min(999.f, e.bld.timeSinceDamaged + dt);
    if (e.hp < effectiveStats(e, teamTech[e.team >= 0 && e.team < 2 ? e.team : 0]).hp &&
        e.bld.timeSinceDamaged >= 12.f && !e.bld.deconstructing && !e.bld.upgrading) {
      float maxHp = effectiveStats(e, teamTech[e.team >= 0 && e.team < 2 ? e.team : 0]).hp;
      float rate = std::clamp(maxHp * 0.008f, 2.5f, 8.f);
      e.hp = std::min(maxHp, e.hp + rate * dt);
    }
  }
  if (updateStructureEconomy(e, dt)) {
    updateStructureDefense(e, dt);
  }
}

void World::emitSfx(SfxType type, Vec2 pos, int team, bool worldSpace) {
  if (sfx.size() < 128) {
    sfx.push_back({type, pos, team, worldSpace});
  }
}

void World::update(float dt) {
  for (auto& p : pings) p.timer += dt;
  pings.erase(std::remove_if(pings.begin(), pings.end(),
                             [](const ClickPing& p) { return p.timer >= p.duration; }),
              pings.end());

  for (auto& p : projectiles) p.timer += dt;
  projectiles.erase(std::remove_if(projectiles.begin(), projectiles.end(),
                                   [](const ProjectileFX& p) { return p.timer >= p.duration; }),
                    projectiles.end());

  if (state == 0) {
    for (int team=0;team<2;team++) {
      if (teamTechResearching[team]) {
        bool hasHall=false;
        for(int id:buildingIds){Entity* h=get(id);if(h&&h->alive&&h->team==team&&h->kind==Kind::Hall&&h->bld.progress>=1.f){hasHall=true;break;}}
        if(!hasHall){ teamTechResearching[team]=false; teamTechProgress[team]=0.f; teamTechTimer[team]=0.f; }
        else {
          teamTechTimer[team]-=dt; teamTechProgress[team]=std::clamp(1.f-teamTechTimer[team]/30.f,0.f,1.f);
          if(teamTechTimer[team]<=0.f){teamTechTimer[team]=0.f;teamTechProgress[team]=1.f;teamTechResearching[team]=false;teamTech[team]=2;
            for(int id:buildingIds){Entity* b=get(id);if(b&&b->alive&&b->team==team&&b->bld.progress>=1.f){float oldMax=effectiveStats(*b,1).hp;float ratio=std::clamp(b->hp/std::max(1.f,oldMax),0.f,1.f);b->hp=std::max(1.f,effectiveStats(*b,2).hp*ratio);}}
            for(int id:farmIds){Entity* f=get(id);if(f&&f->alive&&f->team==team&&f->bld.progress>=1.f){float oldMax=effectiveStats(*f,1).hp;float ratio=std::clamp(f->hp/std::max(1.f,oldMax),0.f,1.f);f->hp=std::max(1.f,effectiveStats(*f,2).hp*ratio);}}
            emitSfx(SfxType::TechComplete,{0.f,0.f},team,false);}
        }
      }
    }
    syncFarmSlots();

    aiTimer -= dt;
    if (aiTimer <= 0.f) {
      aiTimer = AI_THINK_INTERVAL;
      aiThink();
    }

    for (int id : buildingIds) {
      if (Entity* e = get(id)) {
        e->bld.builders = 0;
        e->bld.farmers = 0;
        e->bld.deconstructors = 0;
      }
    }
    for (int id : farmIds) {
      if (Entity* e = get(id)) {
        e->bld.builders = 0;
        e->bld.farmers = 0;
        e->bld.deconstructors = 0;
      }
    }

    size_t unitCount = unitIds.size();
    for (size_t i = 0; i < unitCount; i++) {
      Entity* e = get(unitIds[i]);
      if (e && e->alive) updateUnit(*e, dt);
    }

    size_t bldCount = buildingIds.size();
    for (size_t i = 0; i < bldCount; i++) {
      Entity* e = get(buildingIds[i]);
      if (e && e->alive) updateStructure(*e, dt);
    }
    size_t farmCount = farmIds.size();
    for (size_t i = 0; i < farmCount; i++) {
      Entity* e = get(farmIds[i]);
      if (e && e->alive) updateStructure(*e, dt);
    }

    cleanupDead();
    resolveUnitOverlaps(dt);

    int sp = 0, sa = 0;
    auto countOwned = [&](const std::vector<int>& ids) {
      for (int id : ids) {
        const Entity* e = get(id);
        if (e && e->alive && isOwnedStructure(*e)) (e->team == 0 ? sp : sa)++;
      }
    };
    countOwned(buildingIds);
    countOwned(farmIds);

    if (sa == 0) {
      state = 1;
      emitSfx(SfxType::Victory, {0.f, 0.f}, 0, false);
    } else if (sp == 0) {
      state = 2;
      emitSfx(SfxType::Defeat, {0.f, 0.f}, 0, false);
    }
  }
  updateFog();
}