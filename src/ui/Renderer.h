#pragma once

#include "sim/Game.h"

#include <SDL.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

enum class UIAction {
  None,
  StartGame,
  QuitGame,
  ToggleLanguage,
  ToggleFullscreen,
  ResumeGame,
  RestartGame,
  MainMenu,
  OpenPause,
  PlaceFarm,
  PlaceDepot,
  PlaceBarracks,
  PlaceHall,
  RepairMode,
  AdvanceTech2,
  TrainUnit,
  TrainScout,
  TrainWarrior,
  AttackMoveMode,
  SelectIdleWorker,
  SelectControlGroup,
  CancelQueue,
  CancelBuild,
  ResetZoom,
  ToggleMute,
  VolumeDown,
  VolumeUp,
  DeconstructBuild,
  CancelDeconstruct,
  SelfDestructBuild,
  CancelSelfDestruct,
};

enum class Language { French, English };

struct UIButton {
  int x = 0, y = 0, w = 0, h = 0;
  std::string label;
  std::string sublabel;
  UIAction action = UIAction::None;
  bool enabled = true;
  int payload = -1;  // index de file ou index de groupe (0..2)
  int accent = 0;    // 0 normal, 1 ambre (inactifs), 2 rouge (fight/annuler), 3 bleu (groupe)

  bool hit(int mx, int my) const {
    return enabled && mx >= x && mx < x + w && my >= y && my < y + h;
  }

  bool contains(int mx, int my) const {
    return mx >= x && mx < x + w && my >= y && my < y + h;
  }
};

struct FormationSlotPreview {
  int unitId = -1;
  Vec2 start;
  Vec2 dest;
};

struct UIState {
  static constexpr float ZOOM_MIN = 0.35f;
  static constexpr float ZOOM_MAX = 2.5f;
  static constexpr float ZOOM_STEP = 1.15f;

  ScreenState screen = ScreenState::MainMenu;
  Language language = Language::French;
  bool fullscreen = false;
  bool windowedBoundsSaved = false;
  int windowedX = 0, windowedY = 0;
  int windowedW = 0, windowedH = 0;
  Vec2 cam;
  float zoom = 1.f;
  std::vector<int> sel;
  bool placing = false;
  Kind placeKind = Kind::Barracks;
  bool attackMoveMode = false;
  bool repairMode = false;
  bool dragging = false;
  int dragX = 0, dragY = 0;
  int mx = 0, my = 0;

  // Tracé de formation (clic droit glissé ou F + clic gauche glissé)
  bool rdragPending = false;
  bool rdragActive = false;
  bool rdragAttackMove = false;
  int rdragStartSX = 0, rdragStartSY = 0;
  std::vector<Vec2> rdragPoints;

  // Constructeur inactif (cycle Tab)
  int lastIdleWorkerId = -1;

  // Groupes de contrôle Ctrl+1..3 / 1..3 / Ctrl+²
  std::array<std::vector<int>, 3> groups;
  int lastGroupKey = -1;
  uint32_t lastGroupTime = 0;

  // Double-clic même type (vérifie la même entité cliquée)
  uint32_t lastClickTime = 0;
  int lastClickId = -1;
  int lastClickX = 0, lastClickY = 0;

  Vec2 s2w(int x, int y) const { return {x / zoom + cam.x, y / zoom + cam.y}; }
  Vec2 w2s(Vec2 p) const { return {(p.x - cam.x) * zoom, (p.y - cam.y) * zoom}; }
  void clampCam();
};

namespace Input {
Entity* pick(World& w, int screenX, int screenY, const UIState& ui);
Entity* pickWorld(World& w, Vec2 worldPos, float unitPickRadius = 14.f);
void selectRect(World& w, UIState& ui, int x0, int y0, int x1, int y1);
void command(World& w, const UIState& ui, Vec2 worldPos, bool append = false);
void commandAttackMove(World& w, const UIState& ui, Vec2 worldPos, bool append = false);
bool computeDrawLinePreview(const World& w, const UIState& ui,
                            std::vector<FormationSlotPreview>& out);
bool hasWorkerSelected(const World& w, const UIState& ui);
bool hasCombatSelected(const World& w, const UIState& ui);
bool hasProducerSelected(const World& w, const UIState& ui);
bool hasHallSelected(const World& w, const UIState& ui);
bool hasBarracksSelected(const World& w, const UIState& ui);
bool hasUnderConstructionSelected(const World& w, const UIState& ui);
void cancelSelectedBuildings(World& w, UIState& ui);
int countIdleWorkers(const World& w);
void selectNextIdleWorker(const World& w, UIState& ui);
void assignControlGroup(const World& w, UIState& ui, int groupIdx);
bool unassignControlGroups(UIState& ui);
int unitControlGroup(const UIState& ui, int entityId);
void selectControlGroup(const World& w, UIState& ui, int groupIdx);
void trainSelected(World& w, const UIState& ui);
void trainScoutSelected(World& w, const UIState& ui);
void trainWarriorSelected(World& w, const UIState& ui);
void placeAtMouse(World& w, UIState& ui);
void pruneSelection(const World& w, UIState& ui);
void zoomAt(UIState& ui, float factor, int anchorX, int anchorY);
void resetZoom(UIState& ui);
void centerCameraOn(UIState& ui, Vec2 worldPos);
void centerCameraOnHall(const World& w, UIState& ui, int team);
void resetForNewGame(const World& w, UIState& ui);
void updateCamera(UIState& ui, float dt);
void handleAction(UIAction action, int payload, World& w, UIState& ui,
                  SDL_Window* window, bool& running);
void handleKeyDown(const SDL_KeyboardEvent& kev, World& w, UIState& ui);
void handleMouseDown(const SDL_MouseButtonEvent& ev, World& w, UIState& ui,
                     SDL_Window* window, bool& running);
void handleMouseUp(const SDL_MouseButtonEvent& ev, World& w, UIState& ui);
void handleMouseMotion(int x, int y, UIState& ui);
void handleMouseWheel(const SDL_MouseWheelEvent& ev, UIState& ui);
bool hasDeconstructibleSelected(const World& w, const UIState& ui);
bool hasDeconstructingSelected(const World& w, const UIState& ui);
bool hasSelfDestructibleSelected(const World& w, const UIState& ui);
bool hasSelfDestructingSelected(const World& w, const UIState& ui);

}  // namespace Input

namespace Renderer {
SDL_Rect worldQueueRect(const Entity& b, size_t queueIdx, const UIState& ui);
std::vector<UIButton> activeButtons(const World& w, const UIState& ui);
bool hitTestButtons(const World& w, const UIState& ui, int mx, int my,
                    UIAction& outAction, int& outPayload, bool& outEnabled);
void render(SDL_Renderer* r, const World& w, const UIState& ui);
}  // namespace Renderer