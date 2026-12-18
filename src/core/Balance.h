#pragma once

#include "core/Types.h"

namespace Balance {

// ───────────────────────────── Carte & écran ─────────────────────────────
constexpr int MAP_W = 64;
constexpr int MAP_H = 64;
constexpr int TILE = 32;
constexpr int SCREEN_W = 1280;
constexpr int SCREEN_H = 720;
constexpr int MINI = 2;  // pixels par tuile sur la minimap
constexpr float CAMERA_SPEED = 520.f;

// ───────────────────────────── Limites & départ ─────────────────────────────
constexpr int MAX_UNITS = 60;
constexpr int MAX_TRAIN_QUEUE = 5;
constexpr int START_FOOD = 200;
constexpr int START_WOOD = 225;
constexpr int START_GOLD = 40;

// ───────────────────────────── Construction & démontage ─────────────────────────────
constexpr float DECONSTRUCT_REFUND_RATE = 0.60f;  // 75 % remboursé au démontage terminé
constexpr float DECONSTRUCT_TIME_MULT = 0.5f;     // démontage 2x plus rapide que la construction
constexpr float SELF_DESTRUCT_DELAY = 4.0f;

// ───────────────────────────── Récolte & ressources ─────────────────────────────
// 5 ressources * 2.05s = 10.25s + ~1.75s aller-retour ≈ 12s -> ~25 res/min
constexpr int CARRY_CAP = 5;
constexpr float GATHER_UNIT_TIME = 1.75f;
constexpr int MAX_FARMERS = 2;
constexpr int TREE_WOOD = 120;
constexpr int MINE_GOLD = 1500;

// ───────────────────────────── Collisions physiques & espacement ─────────────────────────────
constexpr float WORKER_RADIUS = 6.0f;
constexpr float ARCHER_RADIUS = 7.0f;
constexpr float SCOUT_RADIUS = 7.5f;
constexpr float WARRIOR_RADIUS = 7.5f;
constexpr float MAX_UNIT_RADIUS = SCOUT_RADIUS;
constexpr float WALL_CLEARANCE_PAD = 1.0f;   // marge lors du lissage A* autour des angles
constexpr float IDLE_SEPARATION_PAD = 3.0f;  // espacement entre unités immobiles (évite les chevauchements)
constexpr float RALLY_SPACING_PAD = 10.0f;   // 24 px entre deux archers au ralliement (cercle de sélec = 24 px)

// ───────────────────────────── Paramètres IA ─────────────────────────────
constexpr float AI_MICRO_INTERVAL = 0.15f;
constexpr float AI_MACRO_INTERVAL = 0.85f;
constexpr float AI_THINK_INTERVAL = AI_MICRO_INTERVAL;
constexpr int AI_INITIAL_WAVE = 6;
constexpr int AI_MAX_WAVE = 20;
constexpr int AI_WAVE_STEP = 2;

// ───────────────────────────── Helpers grille ─────────────────────────────
inline int tileOf(float v) { return static_cast<int>(std::floor(v / TILE)); }
inline Vec2 tileCenter(int x, int y) { return {(x + 0.5f) * TILE, (y + 0.5f) * TILE}; }

// ───────────────────────────── Statistiques ─────────────────────────────
inline const Stats& stats(Kind k) {
  static const Stats T[static_cast<int>(Kind::Count)] = {
      // hp spd rng dmg cd sight splash tiles cost time armor tags multipliers
      {40,64,0,0,1.00f,5.0f,0.f,0,{60,0,0},5.0f,0.f,uint32_t(UnitTag::Eco),{}},
      {65,60,100,9,1.05f,6.5f,0.f,0,{40,45,0},5.5f,0.f,uint32_t(UnitTag::LightInfantry),{1.25f,1.f,1.f,1.3f,1.f,1.f}},
      {40,115,24,4,1.25f,8.5f,0.f,0,{45,0,0},4.5f,0.f,uint32_t(UnitTag::LightCavalry),{}},
      {150,74,24,13,0.95f,6.0f,0.f,0,{75,0,45},7.0f,2.f,uint32_t(UnitTag::HeavyInfantry),{1.f,1.25f,1.f,1.f,1.f,1.f}},
      {85,68,24,7,1.00f,5.5f,0.f,0,{60,0,0},4.5f,0.f,uint32_t(UnitTag::HeavyInfantry),{}},
      {90,66,26,8,1.05f,5.5f,0.f,0,{45,30,0},5.0f,0.f,uint32_t(UnitTag::HeavyInfantry),{1.f,1.f,2.5f,1.f,1.f,1.6f}},
      {120,62,90,12,1.15f,6.5f,0.f,0,{65,0,35},6.5f,1.f,uint32_t(UnitTag::HeavyInfantry),{1.f,1.f,1.6f,1.f,1.f,1.f}},
      {85,62,130,12,1.10f,7.5f,0.f,0,{45,40,25},6.5f,0.f,uint32_t(UnitTag::LightInfantry),{1.75f,1.f,1.f,1.4f,1.f,1.f}},
      {190,98,26,15,1.05f,7.0f,0.f,0,{90,0,65},8.0f,1.f,uint32_t(UnitTag::HeavyCavalry),{1.f,1.5f,1.f,1.f,2.0f,1.f}},
      {130,102,95,10,1.15f,7.5f,0.f,0,{70,0,65},7.5f,1.f,uint32_t(UnitTag::LightCavalry),{1.f,1.f,2.2f,1.f,1.6f,1.f}},
      {145,56,85,12,1.50f,6.5f,24.f,0,{65,0,55},8.0f,2.f,uint32_t(UnitTag::HeavyInfantry)|uint32_t(UnitTag::Siege),{1.f,1.f,1.f,1.f,1.f,2.5f}},
      {110,44,210,24,3.20f,8.0f,34.f,0,{0,120,110},12.0f,0.f,uint32_t(UnitTag::Artillery)|uint32_t(UnitTag::Siege),{1.8f,1.f,1.f,1.f,1.f,2.6f}},
      {900,0,220,16,1.5f,8.0f,36.f,3,{0,350,175},25.0f,2.f,uint32_t(UnitTag::Building),{}},
      {500,0,0,0,1.0f,6.0f,0.f,3,{0,150,0},12.0f,2.f,uint32_t(UnitTag::Building),{}},
      {300,0,0,0,1.0f,4.5f,0.f,2,{0,75,0},5.0f,2.f,uint32_t(UnitTag::Building),{}},
      {250,0,0,0,1.0f,3.0f,0.f,2,{0,60,0},6.0f,1.f,uint32_t(UnitTag::Building),{}},
      {1,0,0,0,1.0f,0.0f,0.f,2,{0,0,0},0.0f,0.f,0,{}},
      {1,0,0,0,1.0f,0.0f,0.f,1,{0,0,0},0.0f,0.f,0,{}},
      {350,0,155,10,1.20f,7.5f,0.f,2,{0,100,25},15.0f,2.f,uint32_t(UnitTag::Building),{}},
      {650,0,190,15,1.05f,8.5f,0.f,2,{0,180,95},14.0f,3.f,uint32_t(UnitTag::Building),{}},
      {550,0,0,0,1.0f,6.0f,0.f,3,{0,175,50},14.0f,2.f,uint32_t(UnitTag::Building),{}},
      {600,0,0,0,1.0f,6.0f,0.f,3,{0,200,75},16.0f,3.f,uint32_t(UnitTag::Building),{}},
  };
  static_assert(sizeof(T) / sizeof(T[0]) == static_cast<size_t>(Kind::Count),
                "Balance::stats() desynchronise avec enum class Kind");
  return T[static_cast<int>(k)];
}

inline Stats effectiveStats(const Entity& e, int teamTech) {
  Stats s = stats(e.kind);
  if (teamTech >= 2) {
    if (e.kind == Kind::Hall) { s.hp = 1200.f; s.armor = 3.f; s.damage = 20.f; s.sight = 9.f; }
    if (e.kind == Kind::Farm) { s.hp = 350.f; s.armor = 2.f; }
    if (e.kind == Kind::Depot) { s.hp = 420.f; s.armor = 3.f; s.sight = 5.5f; }
  }
  if (e.bld.tier >= 2) {
    if (e.kind == Kind::Barracks) { s.hp = 750.f; s.armor = 3.f; }
    if (e.kind == Kind::GuardTower) { s.hp = 650.f; s.armor = 3.f; s.range = 190.f; s.damage = 15.f; s.cooldown = 1.05f; s.sight = 8.5f; }
  }
  return s;
}

inline float unitRadius(Kind k) {
  if (k == Kind::Worker) return WORKER_RADIUS;
  if (k == Kind::Scout) return SCOUT_RADIUS;
  if (k == Kind::Warrior || k == Kind::Hussar || k == Kind::Dragoon) return SCOUT_RADIUS;
  return ARCHER_RADIUS;
}

// ───────────────────────────── Prédicats d'entités ─────────────────────────────
inline bool isStructure(const Entity& e) { return stats(e.kind).tiles > 0; }
inline bool isBlockingStructure(const Entity& e) { return isStructure(e) && e.kind != Kind::Farm; }
inline bool isProducer(const Entity& e) { return e.kind == Kind::Hall || e.kind == Kind::Barracks || e.kind == Kind::Stable || e.kind == Kind::Foundry; }
inline bool isDropOff(const Entity& e) {
  return (e.kind == Kind::Hall || e.kind == Kind::Depot) &&
         e.bld.progress >= 1.f && !e.bld.deconstructing;
}
inline bool isResourceNode(const Entity& e) { return e.kind == Kind::Mine || e.kind == Kind::Tree; }
inline bool isOwnedStructure(const Entity& e) { return isStructure(e) && e.team >= 0; }

inline Res resourceOf(Kind k) {
  if (k == Kind::Farm) return Res::Food;
  if (k == Kind::Tree) return Res::Wood;
  return Res::Gold;
}

inline bool isGatherableFor(const Entity& e, int team) {
  if (e.kind == Kind::Tree && e.bld.resAmount > 0) return true;
  if (e.kind == Kind::Mine && e.bld.resAmount > 0) return true;
  if (e.kind == Kind::Farm && e.team == team && e.bld.progress >= 1.f && !e.bld.deconstructing) return true;
  return false;
}

}  // namespace Balance