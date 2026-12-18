#include "sim/Game.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <unordered_map>
#include <vector>

using namespace Balance;

namespace {

constexpr int AI_TEAM = 1;
constexpr int PLAYER_TEAM = 0;

bool isCombatUnit(const Entity& e) {
  if(e.kind==Kind::Scout||e.kind==Kind::Worker||isStructure(e))return false;
  return stats(e.kind).damage>0.f;
}

float unitPower(const Entity& e) {
  if(isStructure(e)||stats(e.kind).damage<=0.f)return 0.f;
  float maxHp=stats(e.kind).hp;
  float ratio=maxHp>0.f?e.hp/maxHp:0.f;
  ratio=std::clamp(ratio,0.f,1.f);
  float hpPart=0.45f+0.55f*ratio;
  if(e.kind==Kind::Falconet)return 1.80f*hpPart;
  if(e.kind==Kind::Grenadier)return 1.35f*hpPart;
  if(e.kind==Kind::Hussar||e.kind==Kind::Dragoon)return 1.30f*hpPart;
  if(e.kind==Kind::Warrior||e.kind==Kind::Musketeer)return 1.45f*hpPart;
  if(e.kind==Kind::Skirmisher)return 1.25f*hpPart;
  if(e.kind==Kind::Pikeman||e.kind==Kind::Militia)return 1.05f*hpPart;
  if(e.kind==Kind::Archer)return 1.20f*hpPart;
  if(e.kind==Kind::Scout)return 0.20f;
  return 0.9f*hpPart;
}

Vec2 normalizeOr(Vec2 v, Vec2 fallback) {
  float l = len(v);
  if (l < 0.001f) return fallback;
  return v * (1.f / l);
}

Vec2 clampToMap(Vec2 p) {
  const float pad = TILE * 1.5f;
  return {
      std::clamp(p.x, pad, static_cast<float>(MAP_W * TILE) - pad),
      std::clamp(p.y, pad, static_cast<float>(MAP_H * TILE) - pad),
  };
}

Vec2 pickSafePoint(const World& w, Vec2 from, Vec2 dir, float step, Vec2 fallback) {
  Vec2 d = normalizeOr(dir, {-0.707f, -0.707f});
  const float angles[7] = {0.f, 0.785f, -0.785f, 1.57f, -1.57f, 2.356f, -2.356f};
  for (float ang : angles) {
    float cs = std::cos(ang);
    float sn = std::sin(ang);
    Vec2 rd{d.x * cs - d.y * sn, d.x * sn + d.y * cs};
    Vec2 cand = clampToMap(from + rd * step);
    if (!w.isBlocked(tileOf(cand.x), tileOf(cand.y))) return cand;
  }
  return clampToMap(fallback);
}

void issueMoveSmart(World& w, Entity& e, Vec2 dst) {
  if (e.order == Order::Move && dist(e.move.dest, dst) <= 22.f) return;
  w.orderMove(e, dst);
}

void issueAttackSmart(World& w, Entity& e, int targetId, bool aut) {
  if (e.order == Order::Attack && e.target == targetId) return;
  w.orderAttack(e, targetId, aut);
}

void issueAttackMoveSmart(World& w, Entity& e, Vec2 dst) {
  if (e.order == Order::AttackMove && dist(e.move.dest, dst) <= 32.f) return;
  w.orderAttackMove(e, dst);
}

// Vérifie si une position est visible par une unité ou un bâtiment IA (sans maphack).
bool isVisibleToAI(const World& w, const std::vector<const Entity*>& aiEntities, Vec2 pos) {
  for (const Entity* f : aiEntities) {
    float r = effectiveStats(*f, w.teamTech[f->team >= 0 && f->team < 2 ? f->team : 0]).sight * TILE;
    if (dist(f->pos, pos) <= r) return true;
  }
  if (w.ai.alertTimer > 0.f && dist(pos, w.ai.lastAlertPos) <= TILE * 5.0f) return true;
  return false;
}

bool isInsideHallDefense(const World& w, Vec2 pos, float extraPad = 0.f) {
  float hallRange = stats(Kind::Hall).range + stats(Kind::Hall).tiles * TILE * 0.5f + extraPad;
  for (int id : w.buildingIds) {
    const Entity* b = w.get(id);
    if (b && b->alive && b->team == AI_TEAM && b->kind == Kind::Hall && b->bld.progress >= 1.f) {
      if (dist(pos, b->pos) <= hallRange) return true;
    }
  }
  return false;
}

bool isNearEnemyHallCannon(const std::vector<const Entity*>& visibleEnemyBlds, Vec2 pos, float extraPad = 0.f) {
  float hallRange = stats(Kind::Hall).range + stats(Kind::Hall).tiles * TILE * 0.5f + extraPad;
  for (const Entity* eb : visibleEnemyBlds) {
    if (eb->kind == Kind::Hall && dist(pos, eb->pos) <= hallRange) return true;
  }
  return false;
}

struct IntelSnapshot {
  std::vector<const Entity*> myUnits;
  std::vector<const Entity*> myCombat;
  std::vector<const Entity*> myWorkers;
  std::vector<const Entity*> myScouts;
  std::vector<const Entity*> myBuildings;
  std::vector<const Entity*> myHalls;
  std::vector<const Entity*> myBarracks;
  std::vector<const Entity*> myFarms;
  std::vector<const Entity*> myDepots;
  std::vector<const Entity*> unfinished;
  std::vector<const Entity*> allFriendly;

  std::vector<const Entity*> visEnemyUnits;
  std::vector<const Entity*> visEnemyCombat;
  std::vector<const Entity*> visEnemyWorkers;
  std::vector<const Entity*> visEnemyBlds;
  std::vector<const Entity*> homeThreats;

  float myPower = 0.f;
  float visEnemyPower = 0.f;
  float homeThreatPower = 0.f;
  Entity* primaryHall = nullptr;
};

void initScoutWaypoints(World& w) {
  if (!w.ai.scoutWaypoints.empty()) return;
  // Base probable du joueur en premier, puis couloirs et mines centrales/expos.
  w.ai.scoutWaypoints.push_back(tileCenter(7, 7));
  w.ai.scoutWaypoints.push_back(tileCenter(31, 31));
  w.ai.scoutWaypoints.push_back(tileCenter(34, 11));
  w.ai.scoutWaypoints.push_back(tileCenter(11, 34));
  for (int id : w.mineIds) {
    if (const Entity* m = w.get(id)) {
      if (m->alive && dist(m->pos, w.ai.homePos) > TILE * 14.f) {
        w.ai.scoutWaypoints.push_back(m->pos);
      }
    }
  }
}

IntelSnapshot gatherIntel(World& w) {
  IntelSnapshot s;
  initScoutWaypoints(w);

  for (int id : w.unitIds) {
    const Entity* e = w.get(id);
    if (!e || !e->alive || e->team != AI_TEAM) continue;
    s.myUnits.push_back(e);
    s.allFriendly.push_back(e);
    if (e->kind == Kind::Worker) s.myWorkers.push_back(e);
    else if (e->kind == Kind::Scout) s.myScouts.push_back(e);
    else if (isCombatUnit(*e)) {
      s.myCombat.push_back(e);
      s.myPower += unitPower(*e);
    }
  }

  for (int id : w.buildingIds) {
    const Entity* e = w.get(id);
    if (!e || !e->alive || e->team != AI_TEAM) continue;
    s.myBuildings.push_back(e);
    s.allFriendly.push_back(e);
    if (e->kind == Kind::Hall) {
      s.myHalls.push_back(e);
      if (!s.primaryHall && e->bld.progress >= 1.f) s.primaryHall = w.get(id);
    } else if (e->kind == Kind::Barracks) {
      s.myBarracks.push_back(e);
    } else if (e->kind == Kind::Depot) {
      s.myDepots.push_back(e);
    }
    if (e->bld.progress < 1.f) s.unfinished.push_back(e);
  }
  if (!s.primaryHall && !s.myHalls.empty()) {
    s.primaryHall = w.get(s.myHalls.front()->id);
  }

  for (int id : w.farmIds) {
    const Entity* e = w.get(id);
    if (!e || !e->alive || e->team != AI_TEAM) continue;
    s.myFarms.push_back(e);
    s.allFriendly.push_back(e);
    if (e->bld.progress < 1.f) s.unfinished.push_back(e);
  }

  if (s.primaryHall) w.ai.homePos = s.primaryHall->pos;

  // Direction du ralliement face à la base ennemie connue, dans la portée du canon du QG.
  Vec2 toEnemy = normalizeOr(w.ai.knownEnemyBase - w.ai.homePos, {-0.707f, -0.707f});
  w.ai.rallyPos = clampToMap(w.ai.homePos + toEnemy * (TILE * 5.2f));

  // Vision équitable sur les unités ennemies
  int workers = 0, archers = 0, warriors = 0, scouts = 0;
  for (int id : w.unitIds) {
    const Entity* e = w.get(id);
    if (!e || !e->alive || e->team != PLAYER_TEAM) continue;
    if (!isVisibleToAI(w, s.allFriendly, e->pos)) continue;

    s.visEnemyUnits.push_back(e);
    if (e->kind == Kind::Worker) { s.visEnemyWorkers.push_back(e); workers++; }
    else if (e->kind == Kind::Scout) { scouts++; }
    else if (isCombatUnit(*e)) {
      s.visEnemyCombat.push_back(e);
      s.visEnemyPower += unitPower(*e);
      if (e->kind == Kind::Archer) archers++;
      else if (e->kind == Kind::Warrior) warriors++;
    }

    // Menace autour de la base ou des structures IA
    bool nearBase = dist(e->pos, w.ai.homePos) <= TILE * 18.f;
    if (!nearBase) {
      for (const Entity* fb : s.myBuildings) {
        if (dist(e->pos, fb->pos) <= TILE * 13.f) { nearBase = true; break; }
      }
    }
    if (!nearBase) {
      for (const Entity* ff : s.myFarms) {
        if (dist(e->pos, ff->pos) <= TILE * 10.f) { nearBase = true; break; }
      }
    }
    if (nearBase && isCombatUnit(*e)) {
      s.homeThreats.push_back(e);
      s.homeThreatPower += unitPower(*e);
    }
  }

  // Lissage des estimations de composition ennemie (ne tombe pas à 0 dès qu'on perd la vue)
  w.ai.seenEnemyWorkers = std::max(workers, w.ai.seenEnemyWorkers);
  if (archers > 0) w.ai.seenEnemyArchers = archers;
  if (warriors > 0) w.ai.seenEnemyWarriors = warriors;
  w.ai.seenEnemyScouts = scouts;

  // Bâtiments ennemis visibles & mémoire des emplacements découverts
  auto scanEnemyBlds = [&](const std::vector<int>& ids) {
    for (int id : ids) {
      const Entity* e = w.get(id);
      if (!e || !e->alive || e->team != PLAYER_TEAM) continue;
      if (!isVisibleToAI(w, s.allFriendly, e->pos)) continue;
      s.visEnemyBlds.push_back(e);
      if (e->kind == Kind::Hall) {
        w.ai.knownEnemyBase = e->pos;
        w.ai.enemyBaseFound = true;
      }
      bool known = false;
      for (Vec2& p : w.ai.lastKnownEnemyBlds) {
        if (dist(p, e->pos) <= TILE * 1.8f) {
          p = e->pos;
          known = true;
          break;
        }
      }
      if (!known) w.ai.lastKnownEnemyBlds.push_back(e->pos);
    }
  };
  scanEnemyBlds(w.buildingIds);
  scanEnemyBlds(w.farmIds);

  // Nettoyer les bâtiments mémorisés que l'on voit maintenant détruits
  w.ai.lastKnownEnemyBlds.erase(
      std::remove_if(w.ai.lastKnownEnemyBlds.begin(), w.ai.lastKnownEnemyBlds.end(),
                     [&](Vec2 p) {
                       bool seenSpot = false;
                       for (const Entity* f : s.allFriendly) {
                         if (dist(f->pos, p) <= stats(f->kind).sight * TILE * 0.85f) {
                           seenSpot = true;
                           break;
                         }
                       }
                       if (!seenSpot) return false;
                       for (const Entity* eb : s.visEnemyBlds) {
                         if (dist(eb->pos, p) <= TILE * 2.2f) return false;
                       }
                       return true;
                     }),
      w.ai.lastKnownEnemyBlds.end());

  if (!s.homeThreats.empty() && w.ai.gameTime < 120.f) {
    w.ai.rushDetected = true;
  }
  return s;
}

bool isEnemyNearPoint(const IntelSnapshot& intel, Vec2 p, float radius) {
  for (const Entity* e : intel.visEnemyCombat) {
    if (dist(e->pos, p) <= radius) return true;
  }
  return false;
}

const Entity* closestEntity(const std::vector<const Entity*>& list, Vec2 p, float maxDist = 1e9f) {
  const Entity* best = nullptr;
  float bd = maxDist;
  for (const Entity* e : list) {
    float d = dist(e->pos, p);
    if (d < bd) { bd = d; best = e; }
  }
  return best;
}

// ───────────────────────────── Placement & Construction ─────────────────────────────
Entity* placeNearDir(World& w, Kind k, int cx, int cy, Vec2 biasDir, int rMin, int rMax,
                     bool requireHallCover = false) {
  int bestX = -1, bestY = -1;
  float bestScore = 1e9f;
  Vec2 bDir = normalizeOr(biasDir, {0.f, 0.f});
  int n = stats(k).tiles;
  float hallRange = stats(Kind::Hall).range + stats(Kind::Hall).tiles * TILE * 0.5f - TILE * 0.5f;

  for (int r = rMin; r <= rMax; r++) {
    for (int dy = -r; dy <= r; dy++) {
      for (int dx = -r; dx <= r; dx++) {
        if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
        int tx = cx + dx;
        int ty = cy + dy;
        if (!w.canPlace(k, tx, ty, AI_TEAM)) continue;
        Vec2 center{(tx + n * 0.5f) * TILE, (ty + n * 0.5f) * TILE};
        if (requireHallCover && dist(center, w.ai.homePos) > hallRange) continue;
        Vec2 off = normalizeOr(center - tileCenter(cx, cy), {0.f, 0.f});
        float align = off.x * bDir.x + off.y * bDir.y;
        float score = static_cast<float>(r) * 1.4f - align * 2.2f;
        if (score < bestScore) {
          bestScore = score;
          bestX = tx;
          bestY = ty;
        }
      }
    }
  }
  if (bestX >= 0) return w.tryPlace(AI_TEAM, k, bestX, bestY);
  return nullptr;
}

void assignBuildersSafe(World& w, const IntelSnapshot& intel, Entity* b, int targetCount) {
  if (!b || !b->alive || b->bld.progress >= 1.f) return;
  if (isEnemyNearPoint(intel, b->pos, TILE * 6.5f) && !isInsideHallDefense(w, b->pos)) return;

  int assigned = 0;
  for (const Entity* cw : intel.myWorkers) {
    if (cw->order == Order::Build && cw->target == b->id) assigned++;
  }
  if (assigned >= targetCount) return;

  // Priorité : ouvriers inactifs, puis bûcherons, puis mineurs/fermiers non évacués
  struct Cand { int id; int prio; float d; };
  std::vector<Cand> cands;
  for (const Entity* cw : intel.myWorkers) {
    if (cw->order == Order::Build) continue;
    auto it = w.ai.workerSafeTimer.find(cw->id);
    if (it != w.ai.workerSafeTimer.end() && it->second > 0.f) continue;
    int prio = 3;
    if (cw->order == Order::None) prio = 0;
    else if (cw->order == Order::Gather && cw->gather.carriedType == Res::Wood) prio = 1;
    else if (cw->order == Order::Gather && cw->gather.carriedType == Res::Gold) prio = 2;
    cands.push_back({cw->id, prio, dist(cw->pos, b->pos)});
  }
  std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& c) {
    if (a.prio != c.prio) return a.prio < c.prio;
    return a.d < c.d;
  });

  for (const Cand& c : cands) {
    if (assigned >= targetCount) break;
    if (Entity* u = w.get(c.id)) {
      w.orderBuild(*u, b->id);
      assigned++;
    }
  }
}

void updateRallyPoints(World& w, const IntelSnapshot& intel) {
  Vec2 rally = w.ai.rallyPos;
  if (!intel.homeThreats.empty() && intel.primaryHall) {
    // Se regrouper entre le QG et la menace (ou côté opposé si trop faible)
    const Entity* th = closestEntity(intel.homeThreats, intel.primaryHall->pos);
    Vec2 dir = normalizeOr(th->pos - intel.primaryHall->pos, {-0.707f, -0.707f});
    if (intel.myPower < intel.homeThreatPower * 0.9f) {
      rally = clampToMap(intel.primaryHall->pos - dir * (TILE * 2.8f));
    } else {
      rally = clampToMap(intel.primaryHall->pos + dir * (TILE * 3.8f));
    }
  }

  for (const Entity* cb : intel.myBarracks) {
    if (cb->bld.progress < 1.f) continue;
    if (Entity* b = w.get(cb->id)) {
      if (!b->rally.active || dist(b->rally.pos, rally) > TILE * 1.2f) w.setRallyPoint(*b, rally, nullptr);
    }
  }
  for(int id:w.buildingIds){
    Entity* b=w.get(id);
    if(!b||!b->alive||b->team!=AI_TEAM||b->bld.progress<1.f)continue;
    if(b->kind==Kind::Stable||b->kind==Kind::Foundry){
      if(!b->rally.active||dist(b->rally.pos,rally)>TILE*1.2f)w.setRallyPoint(*b,rally,nullptr);
    }
  }
}

// ───────────────────────────── Macro (Économie & Production) ─────────────────────────────
void runMacro(World& w, const IntelSnapshot& intel) {
  const int workers = static_cast<int>(intel.myWorkers.size());
  const int archers = [&]() {
    int c = 0;
    for (const Entity* u : intel.myCombat) if (u->kind == Kind::Archer) c++;
    return c;
  }();
  const int warriors = static_cast<int>(intel.myCombat.size()) - archers;
  const int scouts = static_cast<int>(intel.myScouts.size());
  const int halls = static_cast<int>(intel.myHalls.size());
  const int barracks = static_cast<int>(intel.myBarracks.size());
  const int farms = static_cast<int>(intel.myFarms.size());
  int depots = static_cast<int>(intel.myDepots.size());
  const int unfinishedFarms = [&]() {
    int c = 0;
    for (const Entity* f : intel.myFarms) if (f->bld.progress < 1.f) c++;
    return c;
  }();
  const int completedFarms = farms - unfinishedFarms;

  int onFood = 0, onWood = 0, onGold = 0;
  for (const Entity* cw : intel.myWorkers) {
    if (cw->order == Order::Gather) {
      if (cw->gather.carriedType == Res::Food) onFood++;
      else if (cw->gather.carriedType == Res::Wood) onWood++;
      else if (cw->gather.carriedType == Res::Gold) onGold++;
    }
  }

  // Compter les unités en file d'attente pour ne pas sur-produire
  int queuedWorkers = 0, queuedArchers = 0, queuedWarriors = 0, queuedScouts = 0;
  for (const Entity* hb : intel.myHalls) {
    for (Kind k : hb->bld.queue) {
      if (k == Kind::Worker) queuedWorkers++;
      else if (k == Kind::Scout) queuedScouts++;
    }
  }
  for (const Entity* bb : intel.myBarracks) {
    for (Kind k : bb->bld.queue) {
      if (k == Kind::Archer) queuedArchers++;
      else if (k == Kind::Warrior || k == Kind::Militia || k == Kind::Pikeman ||
               k == Kind::Musketeer || k == Kind::Skirmisher) queuedWarriors++;
    }
  }
  for(int id:w.buildingIds){
    Entity* pb=w.get(id);
    if(!pb||!pb->alive||pb->team!=AI_TEAM)continue;
    for(Kind k:pb->bld.queue){if(k==Kind::Hussar||k==Kind::Dragoon||k==Kind::Grenadier||k==Kind::Falconet)queuedWarriors++;}
  }

  const bool underAttack = !intel.homeThreats.empty() || w.ai.alertTimer > 0.f;
  const bool severeThreat = !intel.homeThreats.empty() &&
                            intel.myPower < intel.homeThreatPower * 1.25f;

  // 1) Annuler les chantiers condamnés sous le feu pour récupérer 100 % des ressources
  for (const Entity* ub : intel.unfinished) {
    float expectedHp = stats(ub->kind).hp * (0.1f + 0.9f * ub->bld.progress);
    if (ub->hp < expectedHp * 0.30f && ub->bld.progress < 0.72f &&
        isEnemyNearPoint(intel, ub->pos, TILE * 5.5f)) {
      if (Entity* b = w.get(ub->id)) {
        w.cancelBuild(*b);
      }
    }
  }

  // 2) Assigner des constructeurs sûrs (priorité absolue : casernes!)
  for (const Entity* ub : intel.unfinished) {
    if (!ub->alive) continue;
    int maxB = (ub->kind == Kind::Barracks || ub->kind == Kind::Hall) ? 2 : 1;
    if (ub->kind == Kind::Barracks && barracks == 1 && workers >= 4) maxB = 2;
    assignBuildersSafe(w, intel, w.get(ub->id), maxB);
  }

  // 3) Ouverture anti-rush & construction adaptative
  if (Entity* hall = intel.primaryHall; hall && workers > 0) {
    Vec2 toEnemy = normalizeOr(w.ai.knownEnemyBase - hall->pos, {-0.707f, -0.707f});

    // Priorité #1 : Première Caserne dès t=0, placée vers le front à portée du canon QG !
    if (barracks == 0 && w.canAfford(AI_TEAM, stats(Kind::Barracks).cost)) {
      Entity* b = placeNearDir(w, Kind::Barracks, hall->bld.tx, hall->bld.ty, toEnemy, 3, 6, true);
      if (!b) b = placeNearDir(w, Kind::Barracks, hall->bld.tx, hall->bld.ty, toEnemy, 3, 9, false);
      assignBuildersSafe(w, intel, b, 2);
    }

    if(w.teamTech[AI_TEAM]>=2){
      bool hasStable=false,hasFoundry=false;
      for(int id:w.buildingIds){Entity* eb=w.get(id);if(eb&&eb->alive&&eb->team==AI_TEAM){hasStable|=eb->kind==Kind::Stable;hasFoundry|=eb->kind==Kind::Foundry;}}
      if(!hasStable&&w.canAfford(AI_TEAM,stats(Kind::Stable).cost)){Entity* s=placeNearDir(w,Kind::Stable,hall->bld.tx,hall->bld.ty,toEnemy,4,8,true);assignBuildersSafe(w,intel,s,2);}
      if(!hasFoundry&&w.canAfford(AI_TEAM,stats(Kind::Foundry).cost)){Entity* f=placeNearDir(w,Kind::Foundry,hall->bld.tx,hall->bld.ty,toEnemy,4,9,true);assignBuildersSafe(w,intel,f,2);}
    }

    // Priorité #2 : Fermes dimensionnées sur le NOMBRE RÉEL d'ouvriers (zéro gaspillage de bois!)
    int currentWantFarmers = std::clamp((workers + 1) / 2, 2, 10);
    int desiredFarms = std::min(6, std::max(1, (currentWantFarmers + MAX_FARMERS - 1) / MAX_FARMERS));
    bool needFarmSlot = (farms == 0) ||
                        (farms < desiredFarms && completedFarms * MAX_FARMERS <= onFood &&
                         unfinishedFarms == 0 && !severeThreat && barracks >= 1 &&
                         w.wood(AI_TEAM) >= 100);
    if (needFarmSlot && w.canAfford(AI_TEAM, stats(Kind::Farm).cost)) {
      // Placer les fermes DERRIÈRE le QG (opposé à l'ennemi) pour protéger les fermiers du rush!
      Vec2 safeDir = toEnemy * -1.f;
      Entity* f = placeNearDir(w, Kind::Farm, hall->bld.tx, hall->bld.ty, safeDir, 2, 6, true);
      if (!f) f = placeNearDir(w, Kind::Farm, hall->bld.tx, hall->bld.ty, safeDir, 2, 9, false);
      assignBuildersSafe(w, intel, f, 1);
    }

    // Priorité #3 : Dépôt proche de la mine d'or (et un dépôt bois si éloigné)
    if (!underAttack && workers >= 7 && barracks >= 1 && farms >= 1 &&
        depots < 2 && w.wood(AI_TEAM) >= 115 && w.canAfford(AI_TEAM, stats(Kind::Depot).cost)) {
      int targetMine = w.nearestMine(hall->pos);
      bool depotPlaced = false;
      if (targetMine >= 0) {
        const Entity* mine = w.get(targetMine);
        Entity* drop = w.nearestDropOff(AI_TEAM, mine->pos);
        bool depotNearby = false;
        for (const Entity* depot : intel.myDepots) {
          if (depot->alive && dist(mine->pos, depot->pos) <= TILE * 4.5f) {
            depotNearby = true;
            break;
          }
        }
        if (!depotNearby && drop && dist(mine->pos, drop->pos) > TILE * 4.5f &&
            !isEnemyNearPoint(intel, mine->pos, TILE * 8.f)) {
          Entity* d = placeNearDir(w, Kind::Depot, mine->bld.tx, mine->bld.ty,
                                   hall->pos - mine->pos, 2, 4, false);
          assignBuildersSafe(w, intel, d, 1);
          if (d) {
            depots++;
            depotPlaced = true;
          }
        }
      }
      if (!depotPlaced && depots == 1 && workers >= 10 && w.wood(AI_TEAM) >= 135) {
        int treeId = w.nearestReachableTree(hall->pos, hall->pos);
        if (treeId >= 0) {
          const Entity* tree = w.get(treeId);
          Entity* drop = w.nearestDropOff(AI_TEAM, tree->pos);
          if (drop && dist(tree->pos, drop->pos) > TILE * 6.0f &&
              !isEnemyNearPoint(intel, tree->pos, TILE * 8.f)) {
            Entity* d = placeNearDir(w, Kind::Depot, tree->bld.tx, tree->bld.ty,
                                     hall->pos - tree->pos, 2, 4, false);
            assignBuildersSafe(w, intel, d, 1);
            if (d) depots++;
          }
        }
      }
    }

    // Priorité #4 : 2e et 3e Caserne pour produire vite en milieu/fin de partie
    bool wantMoreBarracks =
        (barracks == 1 && workers >= 8 && w.wood(AI_TEAM) >= 175 && !severeThreat) ||
        (barracks == 2 && workers >= 12 && w.wood(AI_TEAM) >= 240 && !underAttack);
    if (wantMoreBarracks && w.canAfford(AI_TEAM, stats(Kind::Barracks).cost)) {
      Entity* b = placeNearDir(w, Kind::Barracks, hall->bld.tx, hall->bld.ty, toEnemy, 4, 11, false);
      assignBuildersSafe(w, intel, b, 2);
    }

    // Priorité #5 : Expansion (2e QG près d'une mine sûre)
    if (halls < 2 && workers >= 12 && !underAttack &&
        w.canAfford(AI_TEAM, stats(Kind::Hall).cost)) {
      const Entity* bestMine = nullptr;
      float bestDist = 1e9f;
      for (int mid : w.mineIds) {
        const Entity* m = w.get(mid);
        if (!m || !m->alive || m->bld.resAmount < 400) continue;
        float dHome = dist(m->pos, hall->pos);
        if (dHome < TILE * 8.f) continue;  // trop proche du QG principal
        if (isEnemyNearPoint(intel, m->pos, TILE * 10.f)) continue;
        if (dHome < bestDist) { bestDist = dHome; bestMine = m; }
      }
      if (bestMine) {
        Entity* exp = placeNearDir(w, Kind::Hall, bestMine->bld.tx, bestMine->bld.ty,
                                   hall->pos - bestMine->pos, 2, 5, false);
        assignBuildersSafe(w, intel, exp, 2);
      }
    }
  }

  // 4) Équilibrage dynamique des ouvriers (Nourriture / Bois / Or)
  // Toujours garder au moins 2 bûcherons dès 5 ouvriers pour ne jamais bloquer bois/fermes/archers!
  int totalFarmSlots = completedFarms * MAX_FARMERS;
  int minWood = (workers >= 5) ? 2 : 1;
  int wantFood = std::min(totalFarmSlots, std::max(2, (workers - minWood)));
  wantFood = std::min(wantFood, std::max(2, (workers * 9) / 20));
  if (w.food(AI_TEAM) < 130 && totalFarmSlots > wantFood && (workers - wantFood) > minWood) {
    wantFood++;
  }
  int wantGold = 0;
  if (barracks >= 1) {
    if (w.gold(AI_TEAM) < 120) wantGold = std::max(1, std::min(3, (workers - minWood) / 3));
    else if (w.gold(AI_TEAM) < 250) wantGold = std::max(1, std::min(2, (workers - minWood) / 4));
    else wantGold = 1;
  }

  auto assignWorkerToNeed = [&](Entity& u) -> bool {
    // 1. Nourriture prioritaire si ferme libre et sous-équipée
    if (onFood < wantFood) {
      int f = w.nearestFreeFarm(AI_TEAM, u.pos, u.id);
      if (f >= 0 && w.orderGather(u, f)) { onFood++; return true; }
    }
    // 2. Or prioritaire dès qu'une caserne existe et qu'on manque d'or pour les guerriers
    if (onGold < wantGold) {
      int m = w.nearestMine(u.pos);
      if (m >= 0 && !isEnemyNearPoint(intel, w.get(m)->pos, TILE * 6.5f) &&
          w.orderGather(u, m)) {
        onGold++;
        return true;
      }
    }
    // 3. Bois (en évitant les arbres inaccessibles ou campés par des ennemis)
    int t = w.nearestReachableTree(u.pos, w.ai.homePos, u.id);
    if (t >= 0 && w.orderGather(u, t)) { onWood++; return true; }
    // 4. Repli : ferme libre ou mine
    int f = w.nearestFreeFarm(AI_TEAM, u.pos, u.id);
    if (f >= 0 && w.orderGather(u, f)) { onFood++; return true; }
    int m = w.nearestMine(u.pos);
    if (m >= 0 && w.orderGather(u, m)) { onGold++; return true; }
    return false;
  };

  for (const Entity* cw : intel.myWorkers) {
    if (cw->order != Order::None) continue;
    auto it = w.ai.workerSafeTimer.find(cw->id);
    if (it != w.ai.workerSafeTimer.end() && it->second > 0.f) continue;
    if (Entity* u = w.get(cw->id)) assignWorkerToNeed(*u);
  }

  // Rééquilibrage doux (1 ouvrier max par tick macro pour éviter les allers-retours)
  if (onFood < wantFood && onWood >= 2 && totalFarmSlots > onFood) {
    for (const Entity* cw : intel.myWorkers) {
      if (cw->order == Order::Gather && cw->gather.carriedType == Res::Wood &&
          cw->gather.carried == 0) {
        auto it = w.ai.workerSafeTimer.find(cw->id);
        if (it != w.ai.workerSafeTimer.end() && it->second > 0.f) continue;
        int f = w.nearestFreeFarm(AI_TEAM, cw->pos, cw->id);
        if (f >= 0 && w.orderGather(*w.get(cw->id), f)) {
          onFood++; onWood--;
          break;
        }
      }
    }
  } else if (onGold < wantGold && onWood >= 3) {
    for (const Entity* cw : intel.myWorkers) {
      if (cw->order == Order::Gather && cw->gather.carriedType == Res::Wood &&
          cw->gather.carried == 0) {
        auto it = w.ai.workerSafeTimer.find(cw->id);
        if (it != w.ai.workerSafeTimer.end() && it->second > 0.f) continue;
        int m = w.nearestMine(cw->pos);
        if (m >= 0 && !isEnemyNearPoint(intel, w.get(m)->pos, TILE * 6.5f) &&
            w.orderGather(*w.get(cw->id), m)) {
          onGold++; onWood--;
          break;
        }
      }
    }
  }

  // 5) Entraînement économe : ouverture 1 Ouvrier + 2 Guerriers, puis alternance Éco / Armée
  int totalWorkers = workers + queuedWorkers;
  int totalW = warriors + queuedWarriors;
  int totalA = archers + queuedArchers;
  int totalCombat = totalW + totalA;
  int maxWorkers = (halls >= 2) ? 16 : 12;

  bool pauseWorkersForDefense = severeThreat && totalWorkers >= 5 && totalCombat < 5;

  // Priorité en début de partie : avoir au moins 2 combattants avant de réinvestir toute la nourriture en ouvriers!
  bool needOpeningArmy = (barracks >= 1 && totalCombat < 2);
  bool wantWorkerNow = false;
  if (!pauseWorkersForDefense && !needOpeningArmy && totalWorkers < maxWorkers) {
    // Alterner : après les 2 premiers combattants, pousser vers 7 puis 10 ouvriers (16 avec 2 QG)
    if (totalWorkers < 7) wantWorkerNow = true;
    else if (totalCombat >= (totalWorkers - 4)) wantWorkerNow = true;
  }
  // Avant la fin de la première caserne, lancer un 5e ouvrier immédiatement (il reste 200N pour 2 guerriers!)
  if (!pauseWorkersForDefense && totalWorkers < maxWorkers &&
      (barracks == 0 || (totalWorkers < 5 && !severeThreat))) {
    wantWorkerNow = true;
  }

  for (const Entity* ch : intel.myHalls) {
    if (ch->bld.progress < 1.f) continue;
    Entity* h = w.get(ch->id);
    if (!h || h->bld.queue.size() >= 2) continue;

    // 1 seul éclaireur par partie, seulement une fois l'armée et l'éco solides
    bool wantScout = !w.ai.scoutBuilt && (scouts + queuedScouts == 0) &&
                     totalWorkers >= 8 && totalCombat >= 4 &&
                     !underAttack && w.food(AI_TEAM) >= 160 &&
                     w.canAfford(AI_TEAM, stats(Kind::Scout).cost);
    if (wantScout) {
      if (w.train(*h, Kind::Scout)) {
        w.ai.scoutBuilt = true;
        queuedScouts++;
        continue;
      }
    }

    if (wantWorkerNow && w.canAfford(AI_TEAM, stats(Kind::Worker).cost)) {
      if (w.train(*h, Kind::Worker)) {
        totalWorkers++;
        wantWorkerNow = false;
      }
    }
  }

  // Tech 2 savings and research
  if(w.teamTech[AI_TEAM]<2 && !w.teamTechResearching[AI_TEAM] && barracks>=1 &&
     workers>=7 && totalCombat>=3 && w.canAfford(AI_TEAM,Cost{200,0,150}) && !underAttack){
    w.startTech2(AI_TEAM);
  }

  // 6) Entraînement adaptatif Guerriers / Archers (contre-composition, sans snipe à 90N!)
  float targetWarriorRatio = 0.55f;
  if (w.ai.seenEnemyArchers > w.ai.seenEnemyWarriors + 1) {
    targetWarriorRatio = 0.72f;  // Beaucoup d'archers ennemis -> plonger en guerriers!
  } else if (w.ai.seenEnemyWarriors > w.ai.seenEnemyArchers + 1) {
    targetWarriorRatio = 0.38f;  // Beaucoup de guerriers ennemis -> écran + archers!
  }

  for (const Entity* cb : intel.myBarracks) {
    if (cb->bld.progress < 1.f) continue;
    Entity* b = w.get(cb->id);
    if (!b || b->bld.queue.size() >= 2) continue;

    // Ne pas voler la nourriture quand le QG attend 100N pour un ouvrier prioritaire
    if (wantWorkerNow && !severeThreat && totalCombat >= 2 && w.food(AI_TEAM) < 190) {
      continue;
    }

    bool preferWarrior = (totalCombat < 2) ||
                         (static_cast<float>(totalW) < static_cast<float>(totalCombat + 1) * targetWarriorRatio);

    if (preferWarrior) {
      Kind pick = w.teamTech[AI_TEAM]>=2 ? Kind::Warrior : Kind::Militia;
      if (w.canAfford(AI_TEAM, stats(pick).cost) && w.train(*b, pick)) {
        totalW++; totalCombat++;
      } else if (w.canAfford(AI_TEAM, stats(Kind::Archer).cost) && w.train(*b, Kind::Archer)) {
        totalA++; totalCombat++;
      }
    } else {
      if (w.canAfford(AI_TEAM, stats(Kind::Archer).cost) && w.train(*b, Kind::Archer)) {
        totalA++; totalCombat++;
      } else {
        Kind pick = w.teamTech[AI_TEAM]>=2 ? Kind::Warrior : Kind::Militia;
        if (w.canAfford(AI_TEAM, stats(pick).cost) && w.train(*b, pick)) {totalW++;totalCombat++;}
      }
    }
  }

  if(w.teamTech[AI_TEAM]>=2){
    for(int id:w.buildingIds){
      Entity* pb=w.get(id);if(!pb||!pb->alive||pb->team!=AI_TEAM||pb->bld.progress<1.f||pb->bld.queue.size()>=2)continue;
      if(pb->kind==Kind::Stable){
        Kind k=(totalCombat%2==0)?Kind::Hussar:Kind::Dragoon;
        w.train(*pb,k);
      }else if(pb->kind==Kind::Foundry){
        Kind k=(totalCombat%3==0)?Kind::Falconet:Kind::Grenadier;
        w.train(*pb,k);
      }
    }
  }
}

// ───────────────────────────── Micro : Ouvriers ─────────────────────────────
void microWorkers(World& w, const IntelSnapshot& intel, float dt) {
  for (auto it = w.ai.workerSafeTimer.begin(); it != w.ai.workerSafeTimer.end();) {
    const Entity* worker = w.get(it->first);
    if (!worker || !worker->alive || worker->kind != Kind::Worker || it->second <= dt) {
      it = w.ai.workerSafeTimer.erase(it);
    } else {
      it->second -= dt;
      ++it;
    }
  }

  for (const Entity* cw : intel.myWorkers) {
    const Entity* threat = closestEntity(intel.visEnemyCombat, cw->pos, TILE * 7.5f);
    if (!threat) continue;

    float dThreat = dist(cw->pos, threat->pos);
    float dangerDist = (threat->kind == Kind::Warrior) ? (TILE * 6.0f) : (TILE * 6.8f);
    if (dThreat > dangerDist) continue;

    // Chercher le QG allié le plus proche et TOURNER autour à l'opposé de la menace
    // pour que le canon du QG fasse un carnage sans que l'ouvrier ne se fasse coincer dans un coin!
    const Entity* hall = closestEntity(intel.myHalls, cw->pos);
    Entity* u = w.get(cw->id);
    if (!u) continue;

    Vec2 fleeDest;
    if (hall) {
      float dHall = dist(cw->pos, hall->pos);
      if (dHall <= TILE * 3.8f && dThreat > TILE * 3.8f) {
        continue;
      }
      Vec2 toThreat = normalizeOr(threat->pos - hall->pos, {-0.707f, -0.707f});
      Vec2 away = toThreat * -1.f;
      if (dHall <= TILE * 3.5f) {
        // Kiting en cercle autour du QG (choix du côté tangent qui s'éloigne de l'ennemi)
        Vec2 fromHall = normalizeOr(cw->pos - hall->pos, away);
        Vec2 tanA{-fromHall.y, fromHall.x};
        Vec2 tanB{fromHall.y, -fromHall.x};
        Vec2 pickTan = (tanA.x * away.x + tanA.y * away.y >= tanB.x * away.x + tanB.y * away.y)
                           ? tanA
                           : tanB;
        Vec2 orbDir = normalizeOr(pickTan * 0.78f + away * 0.35f, away);
        fleeDest = pickSafePoint(w, hall->pos, orbDir, TILE * 2.75f, hall->pos + away * (TILE * 2.6f));
      } else {
        fleeDest = pickSafePoint(w, hall->pos, away, TILE * 2.7f, hall->pos);
      }
    } else {
      Vec2 away = normalizeOr(cw->pos - threat->pos, {0.707f, 0.707f});
      fleeDest = pickSafePoint(w, cw->pos, away, TILE * 5.0f, w.ai.homePos);
    }

    w.ai.workerSafeTimer[cw->id] = 1.6f;
    issueMoveSmart(w, *u, fleeDest);
  }
}

// ───────────────────────────── Micro : Éclaireur ─────────────────────────────
void microScouts(World& w, const IntelSnapshot& intel) {
  for (const Entity* cs : intel.myScouts) {
    Entity* u = w.get(cs->id);
    if (!u) continue;

    // Fuir toute unité de combat ou le canon du QG ennemi
    if (!w.ai.scoutWaypoints.empty()) {
      Vec2 wp = w.ai.scoutWaypoints[w.ai.scoutIdx % w.ai.scoutWaypoints.size()];
      bool waypointThreatened = false;
      for (const Entity* eb : intel.visEnemyBlds) {
        if (eb->kind == Kind::Hall && dist(wp, eb->pos) < TILE * 10.2f) {
          waypointThreatened = true;
          break;
        }
      }
      if (waypointThreatened) {
        w.ai.scoutIdx = (w.ai.scoutIdx + 1) % w.ai.scoutWaypoints.size();
      }
    }

    Vec2 threatVec{0.f, 0.f};
    bool danger = false;
    for (const Entity* ec : intel.visEnemyCombat) {
      float d = dist(cs->pos, ec->pos);
      if (d < TILE * 6.8f) {
        threatVec = threatVec + normalizeOr(cs->pos - ec->pos, {1.f, 0.f}) * (1.f / std::max(d, 24.f));
        danger = true;
      }
    }
    for (const Entity* eb : intel.visEnemyBlds) {
      if (eb->kind == Kind::Hall) {
        float d = dist(cs->pos, eb->pos);
        if (d < TILE * 10.2f) {
          threatVec = threatVec + normalizeOr(cs->pos - eb->pos, {1.f, 0.f}) * (2.f / std::max(d, 32.f));
          danger = true;
        }
      }
    }

    if (danger) {
      Vec2 flee = pickSafePoint(w, cs->pos, threatVec, TILE * 5.5f, w.ai.homePos);
      issueMoveSmart(w, *u, flee);
      continue;
    }

    // Harcèlement opportuniste d'un ouvrier ennemi isolé
    const Entity* weakW = closestEntity(intel.visEnemyWorkers, cs->pos, TILE * 5.5f);
    if (weakW && !isNearEnemyHallCannon(intel.visEnemyBlds, weakW->pos, TILE * 1.5f)) {
      issueAttackSmart(w, *u, weakW->id, false);
      continue;
    }

    // Patrouille de reconnaissance
    if (!w.ai.scoutWaypoints.empty()) {
      Vec2 wp = w.ai.scoutWaypoints[w.ai.scoutIdx % w.ai.scoutWaypoints.size()];
      if (dist(cs->pos, wp) < TILE * 3.5f) {
        w.ai.scoutIdx = (w.ai.scoutIdx + 1) % w.ai.scoutWaypoints.size();
        wp = w.ai.scoutWaypoints[w.ai.scoutIdx];
      }
      issueMoveSmart(w, *u, wp);
    }
  }
}

// ───────────────────────────── Sélection de cible & Focus-Fire ─────────────────────────────
const Entity* chooseBestTarget(const World& w, const Entity& attacker,
                               const std::vector<const Entity*>& candidates,
                               const std::vector<const Entity*>& bldCandidates,
                               const std::vector<const Entity*>& friendlyArchers,
                               const std::unordered_map<int, float>& incomingDmg,
                               bool defending) {
  const Entity* best = nullptr;
  float bestScore = -1e9f;
  const float myRange = stats(attacker.kind).range;

  for (const Entity* t : candidates) {
    if (!t || !t->alive) continue;
    float d = w.reachDist(attacker, *t);
    float searchCap = defending ? (TILE * 16.f) : (TILE * 12.f);
    if (d > searchCap) continue;

    float maxHp = stats(t->kind).hp;
    float hpRatio = std::clamp(t->hp / std::max(maxHp, 1.f), 0.f, 1.f);
    auto it = incomingDmg.find(t->id);
    float inc = (it != incomingDmg.end()) ? it->second : 0.f;

    float score = 0.f;
    if (t->kind == Kind::Warrior) score += (attacker.kind == Kind::Archer) ? 38.f : 34.f;
    else if (t->kind == Kind::Archer) score += (attacker.kind == Kind::Warrior) ? 48.f : 42.f;
    else if (t->kind == Kind::Falconet) score += 58.f;
    else if (t->kind == Kind::Grenadier) score += 46.f;
    else if (t->kind == Kind::Musketeer) score += 44.f;
    else if (t->kind == Kind::Skirmisher) score += 40.f;
    else if (t->kind == Kind::Hussar) score += 50.f;
    else if (t->kind == Kind::Dragoon) score += 46.f;
    else if (t->kind == Kind::Pikeman) score += 36.f;
    else if (t->kind == Kind::Militia) score += 32.f;
    else if (t->kind == Kind::Worker) score += defending ? 14.f : 26.f;
    else if (t->kind == Kind::Scout) score += 12.f;

    // Bonus focus-fire sur les ennemis déjà blessés (réduit vite le DPS ennemi!)
    score += (1.f - hpRatio) * 30.f;

    // Les guerriers protègent les archers alliés menacés de près
    if (attacker.kind == Kind::Warrior && isCombatUnit(*t)) {
      for (const Entity* fa : friendlyArchers) {
        if (dist(t->pos, fa->pos) < TILE * 3.5f) {
          score += 24.f;
          break;
        }
      }
    }

    // Bonus si déjà à portée de tir / mêlée
    if (d <= myRange + 8.f) score += 20.f;
    score -= d * 0.08f;

    // Éviter le gaspillage (overkill) quand la cible est déjà condamnée
    if (inc >= t->hp + 4.f) score -= 55.f;

    if (score > bestScore) {
      bestScore = score;
      best = t;
    }
  }

  if (best) return best;

  // Sinon, choisir la structure ennemie la plus stratégique
  for (const Entity* b : bldCandidates) {
    if (!b || !b->alive) continue;
    float d = w.reachDist(attacker, *b);
    float score = 10.f - d * 0.025f;
    if (b->kind == Kind::Barracks) score += 30.f;
    else if (b->kind == Kind::Hall) score += 24.f;
    else if (b->kind == Kind::Farm) score += 12.f;
    else if (b->kind == Kind::Depot) score += 14.f;
    if (score > bestScore) {
      bestScore = score;
      best = b;
    }
  }
  return best;
}

// ───────────────────────────── Micro : Armée & Posture ─────────────────────────────
void microArmy(World& w, const IntelSnapshot& intel, float dt) {
  // Décrémenter les timers de kiting
  for (auto it = w.ai.kiteCooldown.begin(); it != w.ai.kiteCooldown.end(); ) {
    it->second -= dt;
    if (it->second <= 0.f || !w.get(it->first)) it = w.ai.kiteCooldown.erase(it);
    else ++it;
  }

  const int myCount = static_cast<int>(intel.myCombat.size());
  const bool needDefend = !intel.homeThreats.empty() ||
                          (w.ai.alertTimer > 0.f && dist(w.ai.lastAlertPos, w.ai.homePos) <= TILE * 18.f);

  // Calculer la puissance estimée du canon QG ennemi pour décider s'il faut pousser ou reculer
  bool enemyHasHall = false;
  for (const Entity* eb : intel.visEnemyBlds) if (eb->kind == Kind::Hall) enemyHasHall = true;

  if (needDefend) {
    w.ai.posture = AIState::Posture::Defend;
    w.ai.commitTimer = 0.f;
  } else if (w.ai.posture == AIState::Posture::Attack) {
    // Retraite tactique si on se fait submerger loin de la base
    float enemyDanger = intel.visEnemyPower + (enemyHasHall ? 3.8f : 0.f);
    if (!intel.visEnemyCombat.empty() && intel.myPower < enemyDanger * 0.68f && w.ai.commitTimer <= 0.f) {
      w.ai.posture = AIState::Posture::Opening;
      w.ai.waveCooldown = 8.0f;
      w.ai.lastWaveSize = myCount;
    } else if (myCount == 0) {
      w.ai.posture = AIState::Posture::Opening;
      w.ai.waveCooldown = 6.0f;
    }
  } else {
    // Décision de lancement d'une offensive coordonnée (fini les vagues suicide de 3 unités!)
    float minPowerNeeded = std::max(5.5f, intel.visEnemyPower * 1.15f + (enemyHasHall ? 3.2f : 1.5f));
    bool strongEnough = (myCount >= 6 && intel.myPower >= minPowerNeeded);
    bool latePush = (myCount >= 16) || (w.ai.gameTime > 150.f && myCount >= 10);
    bool mopUp = (!w.ai.lastKnownEnemyBlds.empty() && intel.visEnemyCombat.empty() && myCount >= 5);
    if (w.ai.waveCooldown <= 0.f && (strongEnough || latePush || mopUp)) {
      w.ai.posture = AIState::Posture::Attack;
      w.ai.commitTimer = 5.0f;
    } else {
      w.ai.posture = AIState::Posture::Opening;
    }
  }

  // Objectif principal quand l'IA attaque
  Vec2 attackGoal = w.ai.knownEnemyBase;
  if (!w.ai.lastKnownEnemyBlds.empty()) {
    float bd = 1e9f;
    for (Vec2 p : w.ai.lastKnownEnemyBlds) {
      float d = dist(p, w.ai.homePos);
      if (d < bd) { bd = d; attackGoal = p; }
    }
  } else if (!w.ai.scoutWaypoints.empty() && w.ai.posture == AIState::Posture::Attack) {
    attackGoal = w.ai.scoutWaypoints[w.ai.scoutIdx % w.ai.scoutWaypoints.size()];
  }

  std::vector<const Entity*> friendlyArchers;
  for (const Entity* u : intel.myCombat) {
    if (u->kind == Kind::Archer || u->kind == Kind::Musketeer || u->kind == Kind::Skirmisher ||
        u->kind == Kind::Dragoon || u->kind == Kind::Falconet) friendlyArchers.push_back(u);
  }

  std::unordered_map<int, float> incomingDmg;
  const std::vector<const Entity*>& primaryTargets =
      (w.ai.posture == AIState::Posture::Defend && !intel.homeThreats.empty())
          ? intel.homeThreats
          : intel.visEnemyUnits;

  for (const Entity* cu : intel.myCombat) {
    Entity* u = w.get(cu->id);
    if (!u) continue;
    const Stats& s = stats(u->kind);

    // 1) Micro de kiting pour les Archers (reculer pendant le rechargement si un guerrier approche!)
    if (u->kind == Kind::Archer || u->kind == Kind::Musketeer || u->kind == Kind::Skirmisher ||
        u->kind == Kind::Dragoon || u->kind == Kind::Falconet) {
      const Entity* closestMelee = nullptr;
      float bestMeleeD = 66.f;
      for (const Entity* ec : intel.visEnemyCombat) {
        if (ec->kind!=Kind::Warrior&&ec->kind!=Kind::Militia&&ec->kind!=Kind::Pikeman&&ec->kind!=Kind::Hussar&&ec->kind!=Kind::Grenadier&&ec->kind!=Kind::Scout) continue;
        float d = dist(u->pos, ec->pos);
        if (d < bestMeleeD) { bestMeleeD = d; closestMelee = ec; }
      }
      if (closestMelee && u->combat.cooldown > 0.22f) {
        if (w.ai.kiteCooldown[u->id] > 0.f && u->order == Order::Move) {
          continue;  // Laisser finir le pas de recul en cours avant de tirer
        }
        if (w.ai.kiteCooldown[u->id] <= 0.f) {
          // Reculer vers le QG allié si proche (pour attirer l'ennemi sous le canon!)
          Vec2 away = normalizeOr(u->pos - closestMelee->pos, {0.707f, 0.707f});
          if (w.ai.posture == AIState::Posture::Defend && intel.primaryHall) {
            Vec2 toHome = normalizeOr(intel.primaryHall->pos - u->pos, away);
            away = normalizeOr(away * 0.55f + toHome * 0.45f, away);
          }
          Vec2 kitePt = pickSafePoint(w, u->pos, away, 56.f, w.ai.homePos);
          w.ai.kiteCooldown[u->id] = 0.28f;
          issueMoveSmart(w, *u, kitePt);
          continue;
        }
      }

      // Archer très blessé avec des alliés proches : se replier brièvement en arrière
      if (u->hp < s.hp * 0.34f && myCount >= 2 && w.ai.posture == AIState::Posture::Defend &&
          intel.primaryHall && closestEntity(intel.visEnemyCombat, u->pos, 115.f)) {
        Vec2 back = normalizeOr(intel.primaryHall->pos - u->pos, {0.707f, 0.707f});
        Vec2 retreatPt = pickSafePoint(w, u->pos, back, 72.f, intel.primaryHall->pos);
        issueMoveSmart(w, *u, retreatPt);
        continue;
      }
    }

    // 2) Micro de survie pour les Guerriers très blessés à la limite du canon QG
    if (u->kind == Kind::Warrior && w.ai.posture == AIState::Posture::Defend &&
        intel.primaryHall && u->hp < s.hp * 0.22f && myCount >= 3 &&
        !isInsideHallDefense(w, u->pos, -TILE * 1.2f)) {
      issueMoveSmart(w, *u, intel.primaryHall->pos);
      continue;
    }

    // 3) Sélection de cible intelligente (focus-fire + évitement d'overkill)
    const bool defending = (w.ai.posture == AIState::Posture::Defend);

    // En infériorité numérique pendant un rush, ne pas sortir hors de portée du canon du QG!
    if (defending && intel.primaryHall && intel.myPower < intel.homeThreatPower * 0.95f) {
      float safeHallRange = stats(Kind::Hall).range + stats(Kind::Hall).tiles * TILE * 0.5f;
      const Entity* closestTh = closestEntity(intel.homeThreats, intel.primaryHall->pos);
      if (closestTh && dist(closestTh->pos, intel.primaryHall->pos) > safeHallRange - TILE * 0.6f) {
        issueMoveSmart(w, *u, w.ai.rallyPos);
        continue;
      }
    }

    const Entity* target = chooseBestTarget(w, *u, primaryTargets, intel.visEnemyBlds,
                                            friendlyArchers, incomingDmg, defending);
    if (target) {
      incomingDmg[target->id] += s.damage * 1.1f;
      issueAttackSmart(w, *u, target->id, false);
      continue;
    }

    // 4) Ordre de posture quand aucun ennemi n'est à portée immédiate
    if (w.ai.posture == AIState::Posture::Defend) {
      Vec2 defendPos = w.ai.alertTimer > 0.f ? w.ai.lastAlertPos : w.ai.rallyPos;
      issueAttackMoveSmart(w, *u, defendPos);
    } else if (w.ai.posture == AIState::Posture::Attack) {
      // Éviter de s'empaler seul sur le canon du QG ennemi sans le reste de l'armée
      issueAttackMoveSmart(w, *u, attackGoal);
    } else {
      // Rassemblement au point de ralliement (formation défensive en arc devant le QG)
      if (dist(u->pos, w.ai.rallyPos) > TILE * 4.5f) {
        issueAttackMoveSmart(w, *u, w.ai.rallyPos);
      }
    }
  }
}

}  // namespace

void World::aiOnDamaged(const Entity& t) {
  if (t.team != AI_TEAM || !t.alive) return;
  ai.lastAlertPos = t.pos;
  ai.alertTimer = 4.5f;
}

void World::aiThink() {
  const float dt = AI_MICRO_INTERVAL;
  ai.gameTime += dt;
  ai.macroTimer -= dt;
  ai.alertTimer = std::max(0.f, ai.alertTimer - dt);
  ai.waveCooldown = std::max(0.f, ai.waveCooldown - dt);
  ai.commitTimer = std::max(0.f, ai.commitTimer - dt);

  IntelSnapshot intel = gatherIntel(*this);
  updateRallyPoints(*this, intel);

  // Macro cadence (~0.85s) : économie, placement, construction et production
  if (ai.macroTimer <= 0.f) {
    ai.macroTimer = AI_MACRO_INTERVAL;
    runMacro(*this, intel);
  }

  // Micro cadence (0.15s) : défense anti-rush, fuite ouvriers, scouting et focus-fire
  microWorkers(*this, intel, dt);
  microScouts(*this, intel);
  microArmy(*this, intel, dt);
}
