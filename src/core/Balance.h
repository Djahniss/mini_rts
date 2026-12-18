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
constexpr int START_FOOD = 300;
constexpr int START_WOOD = 350;
constexpr int START_GOLD = 100;

// ───────────────────────────── Construction & démontage ─────────────────────────────
constexpr float DECONSTRUCT_REFUND_RATE = 0.75f;  // 75 % remboursé au démontage terminé
constexpr float DECONSTRUCT_TIME_MULT = 0.5f;     // démontage 2x plus rapide que la construction
constexpr float SELF_DESTRUCT_DELAY = 4.0f;

// ───────────────────────────── Récolte & ressources ─────────────────────────────
// 5 ressources * 2.05s = 10.25s + ~1.75s aller-retour ≈ 12s -> ~25 res/min
constexpr int CARRY_CAP = 5;
constexpr float GATHER_UNIT_TIME = 2.05f;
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
      //  hp   spd  rng  dmg  cd    sight  splash tiles  {food, wood, gold}  time
      {40,   90,   0,   0, 1.0f, 5.0f,   0.f,    0,    {100,   0,   0},   4.5f},  // Worker
      {80,   80,  95,   9, 0.8f, 6.5f,   0.f,    0,    { 90,  40,   0},   6.0f},  // Archer
      {33,  165,  24,   2, 1.2f, 7.5f,   0.f,    0,    { 45,   0,   0},   4.5f},  // Scout
      {150, 105,  24,  14, 0.9f, 6.0f,   0.f,    0,    {100,   0,  25},   6.0f},  // Warrior
      {900,   0, 220,  16, 1.5f, 8.0f,  36.f,    3,    {  0, 500, 200},  25.0f},  // Hall (QG)
      {500,   0,   0,   0, 1.0f, 6.0f,   0.f,    3,    {  0, 200,   0},  12.0f},  // Barracks
      {300,   0,   0,   0, 1.0f, 4.5f,   0.f,    2,    {  0,  75,   0},   5.0f},  // Depot
      {250,   0,   0,   0, 1.0f, 3.0f,   0.f,    2,    {  0,  60,   0},   6.0f},  // Farm
      {1,     0,   0,   0, 1.0f, 0.0f,   0.f,    2,    {  0,   0,   0},   0.0f},  // Mine
      {1,     0,   0,   0, 1.0f, 0.0f,   0.f,    1,    {  0,   0,   0},   0.0f},  // Tree
  };
  static_assert(sizeof(T) / sizeof(T[0]) == static_cast<size_t>(Kind::Count),
                "Balance::stats() desynchronise avec enum class Kind");
  return T[static_cast<int>(k)];
}

inline float unitRadius(Kind k) {
  if (k == Kind::Worker) return WORKER_RADIUS;
  if (k == Kind::Scout) return SCOUT_RADIUS;
  if (k == Kind::Warrior) return WARRIOR_RADIUS;
  return ARCHER_RADIUS;
}

// ───────────────────────────── Prédicats d'entités ─────────────────────────────
inline bool isStructure(const Entity& e) { return stats(e.kind).tiles > 0; }
inline bool isBlockingStructure(const Entity& e) { return isStructure(e) && e.kind != Kind::Farm; }
inline bool isProducer(const Entity& e) { return e.kind == Kind::Hall || e.kind == Kind::Barracks; }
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