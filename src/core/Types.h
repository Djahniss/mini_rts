#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

// ───────────────────────────── Maths ─────────────────────────────
struct Vec2 {
  float x = 0.f;
  float y = 0.f;
};

inline Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
inline Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
inline Vec2 operator*(Vec2 a, float s) { return {a.x * s, a.y * s}; }
inline float len(Vec2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }
inline float dist(Vec2 a, Vec2 b) { return len(a - b); }

// ───────────────────────────── Énumérations ─────────────────────────────
enum class Res { Food = 0, Wood = 1, Gold = 2, Count = 3 };
enum class Kind {
  Worker, Archer, Scout, Warrior, Militia, Pikeman, Musketeer, Skirmisher,
  Hussar, Dragoon, Grenadier, Falconet,
  Hall, Barracks, Depot, Farm, Mine, Tree, WatchTower, GuardTower, Stable, Foundry, Count
};
enum class Order { None, Move, AttackMove, Attack, Gather, Build, Deconstruct, Repair };
enum class GatherPhase { GoingToNode, Harvesting, Returning };
enum class ScreenState { MainMenu, Playing, Paused };

struct Cost {
  int food = 0;
  int wood = 0;
  int gold = 0;
};

enum class UnitTag : uint32_t {
  Eco = 1u << 0, HeavyInfantry = 1u << 1, LightInfantry = 1u << 2,
  HeavyCavalry = 1u << 3, LightCavalry = 1u << 4, Artillery = 1u << 5,
  Siege = 1u << 6, Building = 1u << 7
};

struct TagMultipliers {
  float vsHeavyInf = 1.f, vsLightInf = 1.f, vsHeavyCav = 1.f;
  float vsLightCav = 1.f, vsArtillery = 1.f, vsBuilding = 1.f;
};

struct Stats {
  float hp, speed, range, damage, cooldown, sight;  // sight en tuiles, le reste en px / s
  float splashRadius;                               // > 0 : dégâts de zone
  int tiles;                                        // empreinte (0 = unité)
  Cost cost;
  float time;  // entraînement (unité) ou construction pour 1 constructeur
  float armor = 0.f;
  uint32_t tags = 0;
  TagMultipliers multipliers;
};

struct QueuedOrder {
  Order type = Order::Move;  // Order::Move ou Order::AttackMove
  Vec2 dest;
};

// ───────────────────────────── Sous-états d'entité ─────────────────────────────
struct MoveState {
  Vec2 dest;
  std::vector<Vec2> path;
  size_t pathIdx = 0;
  float repath = 0.f;
  float stuckTimer = 0.f;
  int8_t avoidSide = 0;            // côté persistant de contournement (-1 gauche, +1 droite, 0 aucun)
  float avoidTimer = 0.f;          // durée de maintien du côté choisi
  bool attackMove = false;         // vrai si l'unité doit reprendre sa marche après combat
  Vec2 attackMoveDest;             // cible finale du Fight-Déplacement en cours
  std::vector<QueuedOrder> queue;  // ordres Shift+clic en attente
};

struct GatherState {
  Res carriedType = Res::Wood;
  int carried = 0;
  GatherPhase phase = GatherPhase::GoingToNode;
  float timer = 0.f;
};

struct CombatState {
  float cooldown = 0.f;
  float scanTimer = 0.f;
  bool autoTarget = false;
};

struct BuildingState {
  int tx = 0;
  int ty = 0;
  float progress = 1.f;  // 1 = terminé
  int builders = 0;
  int displayBuilders = 0;
  int farmers = 0;
  int displayFarmers = 0;
  std::vector<int> farmSlots;  // alloué à Balance::MAX_FARMERS pour les fermes
  std::vector<Kind> queue;
  float trainTimer = 0.f;
  int resAmount = 0;  // bois (Tree) ou or (Mine)

  // Démantèlement (ouvriers, 75 %) et autodestruction (Ctrl+D, 0 %)
  bool built = true;
  float timeSinceDamaged = 999.f;
  bool repairing = false;
  float repairTimer = 0.f;
  float repairCostFrac[3] = {0.f, 0.f, 0.f};
  bool deconstructing = false;
  float deconstructProgress = 0.f;  // 0 = intact, 1 = démonté
  int deconstructors = 0;
  int displayDeconstructors = 0;
  bool selfDestructing = false;
  float selfDestructTimer = 0.f;

  // Amélioration de bâtiment T1 -> T2
  int tier = 1;
  bool upgrading = false;
  float upgradeTimer = 0.f;
  float upgradeDuration = 0.f;
  Cost upgradeCost;
};

struct RallyState {
  bool active = false;
  Vec2 pos;
  int targetId = -1;
};

struct Entity {
  int id = 0;
  Kind kind = Kind::Worker;
  int team = 0;  // 0 = joueur, 1 = IA, -1 = neutre
  Vec2 pos;
  float hp = 1.f;
  bool alive = true;

  Order order = Order::None;
  int target = -1;
  float actionAnim = 0.f;

  MoveState move;
  GatherState gather;
  CombatState combat;
  BuildingState bld;
  RallyState rally;
};

// ───────────────────────────── Effets visuels ─────────────────────────────
struct ClickPing {
  Vec2 pos;
  float timer = 0.f;
  float duration = 0.45f;
  int r = 80, g = 255, b = 80;
};

struct ProjectileFX {
  Vec2 from, to;
  float timer = 0.f;
  float duration = 0.22f;
  float splashRadius = 0.f;
  int r = 255, g = 240, b = 180;
};

// ───────────────────────────── Événements audio ─────────────────────────────
enum class SfxType {
  UIButton,
  Select,
  PauseToggle,
  GroupAssign,
  GroupClear,
  IdleWorker,
  Error,
  OrderMove,
  OrderAttackMove,
  OrderAttack,
  OrderGather,
  OrderBuild,
  OrderRally,
  PlaceBuilding,
  BuildComplete,
  TrainStart,
  TrainCancel,
  UnitReadyWorker,
  UnitReadyArcher,
  UnitReadyScout,
  UnitReadyWarrior,
  UnitReadyMilitia,
  GatherTick,
  ArrowShot,
  MeleeHit,
  TowerShot,
  HallCannon,
  UpgradeStart,
  TechComplete,
  UnderAttack,
  Victory,
  Defeat,
  Count,
};

struct SfxEvent {
  SfxType type = SfxType::UIButton;
  Vec2 pos;
  int team = -1;
  bool worldSpace = true;
};