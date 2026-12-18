#include "sim/Game.h"

#include <algorithm>

using namespace Balance;

namespace {

float tagMultiplier(const Stats& attacker, uint32_t targetTags) {
  if (targetTags & uint32_t(UnitTag::HeavyInfantry)) return attacker.multipliers.vsHeavyInf;
  if (targetTags & uint32_t(UnitTag::LightInfantry)) return attacker.multipliers.vsLightInf;
  if (targetTags & uint32_t(UnitTag::HeavyCavalry)) return attacker.multipliers.vsHeavyCav;
  if (targetTags & uint32_t(UnitTag::LightCavalry)) return attacker.multipliers.vsLightCav;
  if (targetTags & uint32_t(UnitTag::Artillery)) return attacker.multipliers.vsArtillery;
  if (targetTags & uint32_t(UnitTag::Building)) return attacker.multipliers.vsBuilding;
  return 1.f;
}

float effectiveDamage(const Entity& attacker, const Entity& target, int attackerTech, int targetTech) {
  const Stats as = effectiveStats(attacker, attackerTech);
  const Stats ts = effectiveStats(target, targetTech);
  float base = as.damage * tagMultiplier(as, ts.tags);
  return std::max(1.f, base - ts.armor);
}

void pathAttackMove(World& w, Entity& e) {
  bool reached = false;
  e.move.path = w.findPathEx(e.pos, e.move.dest, true, &reached);
  e.move.pathIdx = 0;
  if (!reached && !e.move.path.empty()) {
    e.move.dest = e.move.path.back();
    e.move.attackMoveDest = e.move.dest;
  }
}

}  // namespace

void World::orderAttack(Entity& e, int target, bool aut, bool keepAttackMove) {
  releaseFarmSlot(e);
  if (!keepAttackMove) {
    e.move.attackMove = false;
    e.move.queue.clear();
  }
  e.order = Order::Attack;
  e.target = target;
  e.combat.autoTarget = aut;
  e.move.repath = 0.f;
  e.move.stuckTimer = 0.f;
  e.move.path.clear();
  e.move.pathIdx = 0;
}

void World::orderAttackMove(Entity& e, Vec2 d, bool append) {
  if (stats(e.kind).damage <= 0.f) {
    orderMove(e, d, append);
    return;
  }
  if (append && e.order != Order::None) {
    e.move.queue.push_back({Order::AttackMove, d});
    return;
  }
  if (!append) e.move.queue.clear();
  releaseFarmSlot(e);
  e.order = Order::AttackMove;
  e.target = -1;
  e.move.attackMove = true;
  e.move.attackMoveDest = d;
  e.move.dest = d;
  e.move.repath = 0.f;
  e.move.stuckTimer = 0.f;
  pathAttackMove(*this, e);
  e.combat.scanTimer = 0.f;
}

int World::findEnemy(Vec2 p, int team, float radius, int mode) const {
  if (mode == 0) {
    int u = findEnemy(p, team, radius, 1);
    return u >= 0 ? u : findEnemy(p, team, radius, 2);
  }
  int best = -1;
  float bd = radius;
  auto scan = [&](const std::vector<int>& ids) {
    for (int id : ids) {
      const Entity* o = get(id);
      if (!o || !o->alive || o->team < 0 || o->team == team) continue;
      bool st = isStructure(*o);
      float d = dist(p, o->pos) - (st ? stats(o->kind).tiles * TILE * 0.5f : 0.f);
      if (d < bd) {
        bd = d;
        best = o->id;
      }
    }
  };
  if (mode == 1) {
    scan(unitIds);
  } else {
    scan(buildingIds);
    scan(farmIds);
  }
  return best;
}

int World::findEnemyInRange(const Entity& attacker, float range) const {
  int bestUnit = -1;
  float bestUnitDist = range + 0.001f;
  for (int id : unitIds) {
    const Entity* o = get(id);
    if (!o || !o->alive || o->team < 0 || o->team == attacker.team) continue;
    float d = isStructure(attacker) ? reachDist(*o, attacker) : reachDist(attacker, *o);
    if (d <= range && d < bestUnitDist) {
      bestUnitDist = d;
      bestUnit = o->id;
    }
  }
  if (bestUnit >= 0) return bestUnit;

  int bestStruct = -1;
  float bestStructDist = range + 0.001f;
  auto scanStruct = [&](const std::vector<int>& ids) {
    for (int id : ids) {
      const Entity* o = get(id);
      if (!o || !o->alive || o->team < 0 || o->team == attacker.team) continue;
      float d = isStructure(attacker) ? reachDist(*o, attacker) : reachDist(attacker, *o);
      if (d <= range && d < bestStructDist) {
        bestStructDist = d;
        bestStruct = o->id;
      }
    }
  };
  scanStruct(buildingIds);
  scanStruct(farmIds);
  return bestStruct;
}

void World::hurt(Entity& t, float dmg) {
  if (isStructure(t)) {
    t.bld.timeSinceDamaged = 0.f;
    t.bld.repairing = false;
  }
  t.hp -= dmg;
  if (dmg > 0.f) {
    if (t.team == 0) emitSfx(SfxType::UnderAttack, t.pos, 0, true);
    else if (t.team == 1) aiOnDamaged(t);
  }
  if (t.hp <= 0.f) {
    t.alive = false;
    dirtyDead = true;
  }
}

void World::updateIdleCombat(Entity& e, float dt) {
  if (stats(e.kind).damage <= 0.f) return;
  e.combat.scanTimer -= dt;
  if (e.combat.scanTimer <= 0.f) {
    e.combat.scanTimer = 0.3f;
    int t = findEnemy(e.pos, e.team, stats(e.kind).sight * TILE, 0);
    if (t >= 0) orderAttack(e, t, true, false);
  }
}

void World::updateAttackMove(Entity& e, float dt) {
  const Stats& s = stats(e.kind);
  if (s.damage > 0.f) {
    e.combat.scanTimer -= dt;
    if (e.combat.scanTimer <= 0.f) {
      e.combat.scanTimer = 0.2f;
      int enemy = findEnemy(e.pos, e.team, s.sight * TILE, 0);
      if (enemy >= 0) {
        orderAttack(e, enemy, true, true);
        return;
      }
    }
  }

  bool arrived = followPath(e, dt);
  bool closeAndStuck = (e.move.stuckTimer > 0.35f && dist(e.pos, e.move.dest) < TILE * 2.2f);
  if (arrived || closeAndStuck) {
    if (e.move.queue.empty() && isOverlappingStationaryUnit(e.pos, unitRadius(e.kind), e.id)) {
      Vec2 alt;
      if (findFreeSpotNear(e.move.dest, unitRadius(e.kind), e.id, alt) && dist(alt, e.pos) > 2.f) {
        e.move.dest = alt;
        e.move.attackMoveDest = alt;
        pathAttackMove(*this, e);
        e.move.stuckTimer = 0.f;
        return;
      }
    }
    e.move.attackMove = false;
    e.move.stuckTimer = 0.f;
    if (!popNextQueuedOrder(e)) {
      e.order = Order::None;
    }
  } else if (e.move.stuckTimer > 0.7f) {
    e.move.stuckTimer = 0.f;
    if (isSpotReservedOrOccupied(e.move.dest, unitRadius(e.kind), e.id)) {
      Vec2 alt;
      if (findFreeSpotNear(e.move.dest, unitRadius(e.kind), e.id, alt)) {
        e.move.dest = alt;
        e.move.attackMoveDest = alt;
      }
    }
    pathAttackMove(*this, e);
  }
}

void World::updateAttack(Entity& e, float dt) {
  const Stats& s = stats(e.kind);

  auto finishEngagement = [&]() {
    if (e.move.attackMove) {
      int nextEnemy = findEnemy(e.pos, e.team, s.sight * TILE, 0);
      if (nextEnemy >= 0) {
        orderAttack(e, nextEnemy, true, true);
        return;
      }
      e.order = Order::AttackMove;
      e.target = -1;
      e.move.dest = e.move.attackMoveDest;
      pathAttackMove(*this, e);
      e.move.repath = 0.f;
      e.move.stuckTimer = 0.f;
      e.combat.scanTimer = 0.15f;
      return;
    }
    if (!popNextQueuedOrder(e)) {
      e.order = Order::None;
      e.target = -1;
    }
  };

  Entity* t = get(e.target);
  if (!t || !t->alive || t->team < 0 || t->team == e.team || s.damage <= 0.f) {
    finishEngagement();
    return;
  }

  if (isStructure(*t) && e.combat.autoTarget) {
    e.combat.scanTimer -= dt;
    if (e.combat.scanTimer <= 0.f) {
      e.combat.scanTimer = 0.4f;
      int u = findEnemy(e.pos, e.team, s.sight * TILE, 1);
      if (u >= 0) {
        e.target = u;
        e.move.path.clear();
        e.move.pathIdx = 0;
        e.move.repath = 0.f;
        t = get(u);
      }
    }
  }

  float d = reachDist(e, *t);
  if (e.combat.autoTarget && d > s.sight * TILE * 1.8f) {
    finishEngagement();
    return;
  }

  if (d <= s.range) {
    e.move.path.clear();
    e.move.pathIdx = 0;
    e.move.stuckTimer = 0.f;
    if (e.combat.cooldown <= 0.f) {
      e.combat.cooldown = s.cooldown;
      hurt(*t, effectiveDamage(e, *t, teamTech[e.team >= 0 && e.team < 2 ? e.team : 0], teamTech[t->team >= 0 && t->team < 2 ? t->team : 0]));
      if (s.splashRadius > 0.f) {
        for (int id : unitIds) {
          Entity* other=get(id);
          if(!other||other->id==t->id||!other->alive||other->team<0||other->team==e.team)continue;
          if(dist(other->pos,t->pos)<=s.splashRadius) hurt(*other,effectiveDamage(e,*other,teamTech[e.team],teamTech[other->team])*0.5f);
        }
        for (int id : buildingIds) {
          Entity* other=get(id);
          if(!other||!other->alive||other->team<0||other->team==e.team)continue;
          if(reachDist(*t,*other)<=s.splashRadius) hurt(*other,effectiveDamage(e,*other,teamTech[e.team],teamTech[other->team])*0.5f);
        }
      }
      if (e.kind == Kind::Scout) {
        addProjectile(e.pos, t->pos, 0.f, 215, 225, 240);
      } else if (e.kind == Kind::Warrior || e.kind == Kind::Militia || e.kind == Kind::Pikeman || e.kind == Kind::Hussar) {
        addProjectile(e.pos, t->pos, 0.f, 255, 195, 115);
        emitSfx(SfxType::MeleeHit, e.pos, e.team, true);
      } else if (e.kind == Kind::Grenadier || e.kind == Kind::Falconet) {
        addProjectile(e.pos, t->pos, s.splashRadius, 255, e.kind == Kind::Falconet ? 185 : 150, 70);
        emitSfx(e.kind == Kind::Falconet ? SfxType::HallCannon : SfxType::MeleeHit, e.pos, e.team, true);
      } else if (e.kind == Kind::Musketeer || e.kind == Kind::Skirmisher || e.kind == Kind::Dragoon) {
        addProjectile(e.pos, t->pos, 0.f, 240, 230, 175);
        emitSfx(SfxType::ArrowShot, e.pos, e.team, true);
      } else {
        addProjectile(e.pos, t->pos, 0.f, 240, 230, 175);
        emitSfx(SfxType::ArrowShot, e.pos, e.team, true);
      }
    }
  } else {
    moveToward(e, *t, dt);
  }
}

void World::updateStructureDefense(Entity& e, float dt) {
  const Stats s = effectiveStats(e, teamTech[e.team >= 0 && e.team < 2 ? e.team : 0]);
  if (s.damage <= 0.f) return;

  e.combat.cooldown = std::max(0.f, e.combat.cooldown - dt);
  if (e.combat.cooldown > 0.f) return;

  int tid = findEnemyInRange(e, s.range);
  if (tid < 0) return;

  Entity* t = get(tid);
  if (!t || !t->alive) return;

  e.combat.cooldown = s.cooldown;
  Vec2 impact = t->pos;
  hurt(*t, effectiveDamage(e, *t, teamTech[e.team >= 0 && e.team < 2 ? e.team : 0], teamTech[t->team >= 0 && t->team < 2 ? t->team : 0]));

  if (s.splashRadius > 0.f) {
    for (int id : unitIds) {
      if (id == t->id) continue;
      Entity* other = get(id);
      if (!other || !other->alive || other->team < 0 || other->team == e.team) continue;
      if (dist(other->pos, impact) <= s.splashRadius) {
        hurt(*other, effectiveDamage(e, *other, teamTech[e.team >= 0 && e.team < 2 ? e.team : 0], teamTech[other->team >= 0 && other->team < 2 ? other->team : 0]) * 0.5f);
      }
    }
  }
  addProjectile(e.pos, impact, s.splashRadius, 255, 185, 60);
  emitSfx(e.kind == Kind::Hall ? SfxType::HallCannon : SfxType::TowerShot, e.pos, e.team, true);
}