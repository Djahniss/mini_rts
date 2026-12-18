#pragma once

#include "core/Balance.h"
#include "core/Types.h"

#include <deque>
#include <random>
#include <unordered_map>
#include <vector>

// État persistant de l'IA (économie adaptative, renseignement et micro-gestion).
struct AIState {
  enum class Posture { Opening, Defend, Attack };

  Posture posture = Posture::Opening;
  float gameTime = 0.f;
  float macroTimer = 0.f;
  float waveCooldown = 0.f;
  float commitTimer = 0.f;

  // Renseignement équitable (uniquement via la vision des unités/bâtiments et les dégâts subis)
  Vec2 homePos{57.5f * Balance::TILE, 57.5f * Balance::TILE};
  Vec2 rallyPos{51.5f * Balance::TILE, 51.5f * Balance::TILE};
  Vec2 knownEnemyBase{6.5f * Balance::TILE, 6.5f * Balance::TILE};
  bool enemyBaseFound = false;
  Vec2 lastAlertPos{};
  float alertTimer = 0.f;
  bool rushDetected = false;
  bool scoutBuilt = false;

  int seenEnemyWorkers = 0;
  int seenEnemyArchers = 0;
  int seenEnemyWarriors = 0;
  int seenEnemyScouts = 0;
  std::vector<Vec2> lastKnownEnemyBlds;
  std::vector<Vec2> scoutWaypoints;
  size_t scoutIdx = 0;
  int lastWaveSize = 0;

  // Timers anti-hésitation pour la micro (retraite ouvriers / kiting archers / scout)
  std::unordered_map<int, float> workerSafeTimer;
  std::unordered_map<int, float> kiteCooldown;
};

// Simulation pure (aucune dépendance UI / SDL).
struct World {
  // Carte & brouillard
  std::vector<uint8_t> terrain;   // 0 herbe, 1 roche
  std::vector<uint8_t> blocked;   // non marchable (roche + structures solides, SANS fermes)
  std::vector<uint8_t> occupied;  // placement bloqué (roche + TOUTES les structures)
  std::vector<uint8_t> visible;
  std::vector<uint8_t> explored;

  // Stockage stable & index disjoints par catégorie
  std::deque<Entity> ents;
  std::unordered_map<int, Entity*> byId;
  std::vector<int> unitIds;      // Worker, Archer, Scout, Warrior
  std::vector<int> buildingIds;  // Hall, Barracks, Depot
  std::vector<int> farmIds;      // Farm
  std::vector<int> mineIds;      // Mine
  std::vector<int> treeIds;      // Tree

  // Effets visuels éphémères
  std::vector<ClickPing> pings;
  std::vector<ProjectileFX> projectiles;
  std::vector<SfxEvent> sfx;

  // État global de la partie
  int nextId = 1;
  bool dirtyDead = false;
  int res[2][3] = {
      {Balance::START_FOOD, Balance::START_WOOD, Balance::START_GOLD},
      {Balance::START_FOOD, Balance::START_WOOD, Balance::START_GOLD},
  };
  int state = 0;  // 0 en cours, 1 victoire, 2 défaite
  float aiTimer = 0.f;
  int aiWave = Balance::AI_INITIAL_WAVE;
  AIState ai;
  unsigned int seedOffset = 0;
  int teamTech[2] = {1, 1};
  float teamTechTimer[2] = {0.f, 0.f};
  float teamTechProgress[2] = {0.f, 0.f};
  bool teamTechResearching[2] = {false, false};
  std::mt19937 rng{1234};

  // ── Ressources (Game.cpp) ──
  int food(int team) const { return res[team][static_cast<int>(Res::Food)]; }
  int wood(int team) const { return res[team][static_cast<int>(Res::Wood)]; }
  int gold(int team) const { return res[team][static_cast<int>(Res::Gold)]; }
  bool canAfford(int team, const Cost& c) const;
  void spend(int team, const Cost& c);
  void addRes(int team, Res r, int amount);

  // ── Cycle de vie & indexation (Game.cpp) ──
  void reset();
  void update(float dt);
  Entity* get(int id);
  const Entity* get(int id) const;
  Entity& add(Kind k, int team, Vec2 pos);
  void indexEntity(const Entity& e);
  void rebuildIndexes();
  void cleanupDead();
  void spawnWorker(Entity& hall);
  int countUnits(int team) const;
  int countQueuedUnits(int team) const;
  void addPing(Vec2 pos, int r, int g, int b);
  void addProjectile(Vec2 from, Vec2 to, float splashRadius, int r, int g, int b);
  void emitSfx(SfxType type, Vec2 pos = {0.f, 0.f}, int team = -1, bool worldSpace = true);
  void orderMove(Entity& e, Vec2 d, bool append = false);
  bool popNextQueuedOrder(Entity& e);
  void updateUnit(Entity& e, float dt);
  void updateStructure(Entity& e, float dt);

  // ── Carte, placement & brouillard (Map.cpp) ──
  void init();
  bool inMap(int x, int y) const;
  bool isBlocked(int x, int y) const;
  void stamp(const Entity& e, bool on);
  Entity& addStructure(Kind k, int team, int tx, int ty, bool complete);
  bool canPlace(Kind k, int tx, int ty, int team) const;
  Entity* tryPlace(int team, Kind k, int tx, int ty);
  void updateFog();
  bool seen(const Entity& e) const;

  // ── Pathfinding (Pathfinding.cpp) ──
  bool nearestFree(int cx, int cy, Vec2 from, int& ox, int& oy, int maxR = 14) const;
  bool nearestFreeAround(const Entity& t, Vec2 from, Vec2& out, int maxR = 12) const;
  bool hasClearLine(Vec2 a, Vec2 b, float clearance) const;
  std::vector<Vec2> findPath(Vec2 from, Vec2 to) const;
  std::vector<Vec2> findPathEx(Vec2 from, Vec2 to, bool allowPartial, bool* outReached = nullptr) const;

  // ── Collisions, steering & réservations (Collision.cpp) ──
  bool isCircleBlocked(Vec2 pos, float radius) const;
  void resolveWallOverlap(Entity& e) const;
  void resolveUnitOverlaps(float dt);
  bool isUnitOverlapping(Vec2 pos, float radius, int ignoreId = -1) const;
  bool isOverlappingStationaryUnit(Vec2 pos, float radius, int ignoreId = -1) const;
  bool isSpotReservedOrOccupied(Vec2 pos, float radius, int ignoreId = -1) const;
  float worstOverlap(const Entity& mover, Vec2 pos) const;
  bool moveUnitWithCollision(Entity& e, Vec2 delta);
  bool findSpawnPos(const Entity& b, Vec2 prefer, Vec2& out, float unitRad) const;
  bool findUnoccupiedNear(Vec2 near, float unitRad, int ignoreId, Vec2& out) const;
  bool findFreeSpotNear(Vec2 center, float unitRad, int ignoreId, Vec2& out) const;
  bool hasAdjacentFreeTile(const Entity& t) const;
  bool findWorkSpotAround(const Entity& t, const Entity& worker, Vec2& out) const;
  bool followPath(Entity& e, float dt);
  void pathToEntity(Entity& e, const Entity& t);
  void moveToward(Entity& e, const Entity& t, float dt);
  float reachDist(const Entity& u, const Entity& t) const;

  // ── Économie, fermes, construction & ralliement (Economy.cpp) ──
  void syncFarmSlots();
  void releaseFarmSlot(const Entity& worker);
  int getFarmSlot(const Entity& farm, int workerId) const;
  int claimFarmSlot(Entity& farm, int workerId);
  Vec2 farmSlotPos(const Entity& farm, int slot) const;
  bool isOnFarm(const Entity& u, const Entity& farm) const;

  bool orderGather(Entity& e, int nodeId);
  void orderBuild(Entity& e, int buildingId);
  void orderDeconstruct(Entity& e, int buildingId);
  bool startDeconstruct(Entity& b);
  bool cancelDeconstruct(Entity& b);
  bool startSelfDestruct(Entity& b);
  bool cancelSelfDestruct(Entity& b);
  void setRallyPoint(Entity& b, Vec2 worldPos, const Entity* clickedTarget);
  void applyRallyToUnit(Entity& u, const Entity& b);

  int countWorkersOnTarget(int targetId, int excludeWorkerId = -1) const;
  int nearestMine(Vec2 p) const;
  int nearestTree(Vec2 p, int excludeWorkerId = -1, int ignoreTreeId = -1) const;
  int nearestReachableTree(Vec2 from, Vec2 preferNear, int excludeWorkerId = -1, int ignoreTreeId = -1) const;
  int countAssignedFarmers(int farmId, int excludeWorkerId = -1) const;
  int nearestFreeFarm(int team, Vec2 p, int excludeWorkerId = -1, float maxDist = 1e9f) const;
  Entity* nearestDropOff(int team, Vec2 p);
  int findNearbyBuildSite(Vec2 p, int team, float radius) const;

  void updateGather(Entity& e, float dt);
  void updateBuild(Entity& e, float dt);
  void updateDeconstruct(Entity& e, float dt);
  void updateRepair(Entity& e, float dt);
  bool train(Entity& b);
  bool train(Entity& b, Kind k);
  bool startTech2(int team);
  bool cancelTech2(int team);
  bool startBarracksUpgrade(Entity& b);
  bool cancelBuildingUpgrade(Entity& b);
  bool startTowerUpgrade(Entity& b);
  bool orderRepair(Entity& e, int buildingId);
  bool cancelTrain(Entity& b, size_t queueIndex);
  bool cancelBuild(Entity& b);
  bool updateStructureEconomy(Entity& e, float dt);

  // ── Combat & défense QG (Combat.cpp) ──
  void orderAttack(Entity& e, int target, bool aut = false, bool keepAttackMove = false);
  void orderAttackMove(Entity& e, Vec2 d, bool append = false);
  int findEnemy(Vec2 p, int team, float radius, int mode) const;
  int findEnemyInRange(const Entity& attacker, float range) const;
  void hurt(Entity& t, float dmg);
  void updateIdleCombat(Entity& e, float dt);
  void updateAttackMove(Entity& e, float dt);
  void updateAttack(Entity& e, float dt);
  void updateStructureDefense(Entity& e, float dt);

  // ── IA (AI.cpp) ──
  void aiOnDamaged(const Entity& t);
  void aiThink();
};