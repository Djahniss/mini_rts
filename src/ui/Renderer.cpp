#include "ui/Audio.h"
#include "ui/Font.h"
#include "ui/Renderer.h"

#include <algorithm>
#include <cmath>
#include <string>

using namespace Balance;

namespace {

const char* tr(const UIState& ui, const char* french, const char* english) {
  return ui.language == Language::English ? english : french;
}

std::string costLabel(const UIState& ui, const Cost& cost) {
  std::string out;
  auto append = [&](int value, const char* french, const char* english) {
    if (value <= 0) return;
    if (!out.empty()) out += " / ";
    out += std::to_string(value) + " " + tr(ui, french, english);
  };
  append(cost.food, "NOURR.", "FOOD");
  append(cost.wood, "BOIS", "WOOD");
  append(cost.gold, "OR", "GOLD");
  return out.empty() ? "0" : out;
}

void teamColor(int team, int& R, int& G, int& B) {
  if (team == 0) { R = 70; G = 130; B = 255; }
  else if (team == 1) { R = 235; G = 70; B = 60; }
  else { R = 230; G = 200; B = 40; }
}

void drawButton(SDL_Renderer* r, const UIButton& b, int mx, int my) {
  bool hover = b.hit(mx, my);
  int bgR = 48, bgG = 58, bgB = 80;
  int brR = 110, brG = 130, brB = 165;

  if (!b.enabled) {
    bgR = 35; bgG = 35; bgB = 40;
    brR = 80; brG = 80; brB = 90;
  } else if (b.accent == 1) {  // ambre (constructeurs inactifs / démantèlement)
    bgR = hover ? 175 : 135; bgG = hover ? 115 : 85; bgB = hover ? 35 : 22;
    brR = 255; brG = 205; brB = 85;
  } else if (b.accent == 2) {  // rouge (fight-déplacement actif, annulation ou autodestruction)
    bgR = hover ? 180 : 125; bgG = hover ? 55 : 42; bgB = hover ? 50 : 42;
    brR = 255; brG = 110; brB = 95;
  } else if (b.accent == 3) {  // bleu actif (groupe occupé ou son actif)
    bgR = hover ? 75 : 50; bgG = hover ? 120 : 82; bgB = hover ? 185 : 135;
    brR = 125; brG = 190; brB = 255;
  } else if (hover) {
    bgR = 75; bgG = 105; bgB = 155;
    brR = 150; brG = 200; brB = 255;
  }

  int tx = b.enabled ? 245 : 130;

  Draw::rect(r, b.x, b.y, b.w, b.h, bgR, bgG, bgB, 235);
  Draw::frame(r, b.x, b.y, b.w, b.h, brR, brG, brB, 255);

  if (b.sublabel.empty()) {
    Draw::textCentered(r, b.x + b.w / 2, b.y + b.h / 2, b.label, 2, tx, tx, tx);
  } else {
    Draw::textCentered(r, b.x + b.w / 2, b.y + 14, b.label, 2, tx, tx, tx);
    int sub = b.enabled ? 210 : 110;
    Draw::textCentered(r, b.x + b.w / 2, b.y + b.h - 10, b.sublabel, 1, sub, sub, 165);
  }
}

void drawEntity(SDL_Renderer* r, const World& w, const UIState& ui, const Entity& e,
                int cx0, int cy0, float viewW, float viewH) {
  if (!e.alive || !w.seen(e)) return;

  int sx = static_cast<int>(e.pos.x) - cx0;
  int sy = static_cast<int>(e.pos.y) - cy0;
  if (sx < -120 || sy < -120 || sx > viewW + 120 || sy > viewH + 120) return;

  int R = 0, G = 0, B = 0;
  teamColor(e.team, R, G, B);
  bool selected = std::find(ui.sel.begin(), ui.sel.end(), e.id) != ui.sel.end();
  const Stats& s = stats(e.kind);

  if (isStructure(e)) {
    int n = s.tiles;
    int px = e.bld.tx * TILE - cx0 + 2;
    int py = e.bld.ty * TILE - cy0 + 2;
    int sz = n * TILE - 4;
    int A = e.bld.progress < 1.f ? 115 : 255;

    if (e.kind == Kind::Tree) {
      int v = ((e.bld.tx * 2654435761u) ^ (e.bld.ty * 2246822519u)) & 15;
      Draw::rect(r, sx - 3, sy + 2, 6, 11, 95, 62, 32);
      Draw::rect(r, sx - 12, sy - 11, 24, 18, 22 + v / 2, 74 + v, 28 + v / 2);
      Draw::rect(r, sx - 8,  sy - 14, 16, 12, 36 + v / 2, 102 + v, 40 + v / 2);
      if (e.bld.resAmount < TREE_WOOD) {
        Draw::rect(r, px, py + sz, sz * e.bld.resAmount / TREE_WOOD, 2, 175, 125, 60);
      }
    } else if (e.kind == Kind::Mine) {
      Draw::rect(r, px, py, sz, sz, 190, 160, 30, A);
      Draw::rect(r, px + 10, py + 10, sz - 20, sz - 20, 240, 210, 60, A);
      Draw::rect(r, px, py + sz + 1, sz * e.bld.resAmount / MINE_GOLD, 3, 255, 230, 80);
    } else if (e.kind == Kind::Farm) {
      Draw::rect(r, px, py, sz, sz, 108, 76, 40, A);
      for (int row = 0; row < 4; row++) {
        Draw::rect(r, px + 5, py + 7 + row * 13, sz - 10, 7, 195, 178, 62, A);
      }
      Draw::rect(r, px,          py,          6, 6, R, G, B, A);
      Draw::rect(r, px + sz - 6, py,          6, 6, R, G, B, A);
      Draw::rect(r, px,          py + sz - 6, 6, 6, R, G, B, A);
      Draw::rect(r, px + sz - 6, py + sz - 6, 6, 6, R, G, B, A);
      if (e.bld.progress >= 1.f && e.team == 0 && !e.bld.deconstructing && !e.bld.selfDestructing) {
        std::string fTxt = std::to_string(e.bld.displayFarmers) + "/" + std::to_string(MAX_FARMERS);
        Draw::text(r, px + 4, py + sz - 11, fTxt, 1, 255, 250, 210);
      }
    } else if (e.kind == Kind::Depot) {
      Draw::rect(r, px, py, sz, sz, 115, 78, 42, A);
      Draw::rect(r, px + 5, py + 5, sz - 10, sz - 10, 150, 105, 58, A);
      Draw::rect(r, px + 10, py + 10, sz - 20, 10, R, G, B, A);
      Draw::rect(r, px + sz / 2 - 7, py + sz - 18, 14, 13, 55, 38, 22, A);
    } else {
      Draw::rect(r, px, py, sz, sz, R * 2 / 3, G * 2 / 3, B * 2 / 3, A);
      Draw::rect(r, px + 6, py + 6, sz - 12, sz - 12, R, G, B, A);
      if (e.kind == Kind::Hall) {
        Draw::rect(r, px + sz / 2 - 12, py + sz / 2 - 12, 24, 24, 255, 245, 200, A);
        Draw::rect(r, px + sz / 2 - 5,  py + sz / 2 - 5,  10, 10, R, G, B, A);
      } else {
        for (int k = 0; k < 3; k++) {
          Draw::rect(r, px + 14, py + 16 + k * 22, sz - 28, 6, 30, 30, 30, A);
        }
      }
    }

    if (isOwnedStructure(e) && e.bld.progress < 1.f) {
      Draw::frame(r, px, py, sz, sz, 240, 200, 60, 220);
      Draw::rect(r, px, py + sz + 2, sz, 5, 30, 30, 30, 200);
      if (e.bld.displayBuilders > 0) {
        Draw::rect(r, px, py + sz + 2, static_cast<int>(sz * e.bld.progress), 5, 255, 210, 60);
        Draw::textCentered(r, sx, sy, "X" + std::to_string(e.bld.displayBuilders), 2, 255, 230, 90);
      } else {
        Draw::rect(r, px, py + sz + 2, static_cast<int>(sz * e.bld.progress), 5, 160, 90, 90);
        Draw::textCentered(r, sx, sy, "0", 2, 255, 120, 100);
      }
    }

    if (isOwnedStructure(e) && e.bld.deconstructing) {
      Draw::rect(r, px, py, sz, sz, 210, 120, 30, 65);
      Draw::frame(r, px, py, sz, sz, 255, 165, 50, 235);
      Draw::rect(r, px, py + sz + 2, sz, 5, 30, 30, 30, 220);
      int remW = static_cast<int>(sz * (1.f - e.bld.deconstructProgress));
      if (e.bld.displayDeconstructors > 0) {
        Draw::rect(r, px, py + sz + 2, remW, 5, 255, 165, 50);
        Draw::textCentered(r, sx, sy, "-" + std::to_string(e.bld.displayDeconstructors), 2, 255, 205, 95);
      } else {
        Draw::rect(r, px, py + sz + 2, remW, 5, 180, 95, 65);
        Draw::textCentered(r, sx, sy, "0", 2, 255, 120, 100);
      }
    }

    if (isOwnedStructure(e) && e.bld.selfDestructing) {
      bool flash = ((SDL_GetTicks() / 160) % 2) == 0;
      Draw::rect(r, px, py, sz, sz, 255, 45, 35, flash ? 135 : 55);
      Draw::frame(r, px - 1, py - 1, sz + 2, sz + 2, 255, flash ? 220 : 80, 70, 255);
      bool hasLowerBar = (e.bld.deconstructing || e.bld.progress < 1.f);
      int barY = hasLowerBar ? (py + sz + 8) : (py + sz + 2);
      Draw::rect(r, px, barY, sz, 5, 40, 10, 10, 230);
      float frac = std::clamp(e.bld.selfDestructTimer / SELF_DESTRUCT_DELAY, 0.f, 1.f);
      Draw::rect(r, px, barY, static_cast<int>(sz * frac), 5, 255, 65, 50);
      int secs = std::max(1, static_cast<int>(std::ceil(e.bld.selfDestructTimer)));
      Draw::textCentered(r, sx, sy - (hasLowerBar ? 14 : 0), std::to_string(secs) + "S", 2, 255, 245, 230);
    }

    if (e.team == 0 && !e.bld.queue.empty()) {
      Draw::rect(r, px, py + sz + 2,
                 static_cast<int>(sz * e.bld.trainTimer / stats(e.bld.queue[0]).time), 4, 80, 200, 255);
      const float qmx = ui.mx / ui.zoom;
      const float qmy = ui.my / ui.zoom;
      for (size_t q = 0; q < e.bld.queue.size(); q++) {
        SDL_Rect qr = Renderer::worldQueueRect(e, q, ui);
        bool hov = (e.team == 0 && ui.screen == ScreenState::Playing &&
                    !ui.placing && !ui.attackMoveMode &&
                    qmx >= qr.x && qmx < qr.x + qr.w &&
                    qmy >= qr.y && qmy < qr.y + qr.h);
        if (hov) {
          Draw::rect(r, qr.x, qr.y, qr.w, qr.h, 235, 65, 55, 245);
          Draw::frame(r, qr.x, qr.y, qr.w, qr.h, 255, 220, 220, 255);
          Draw::textCentered(r, qr.x + qr.w / 2, qr.y + qr.h / 2, "X", 1, 255, 255, 255);
        } else if (e.bld.queue[q] == Kind::Scout) {
          Draw::rect(r, qr.x, qr.y, qr.w, qr.h, q == 0 ? 90 : 155, q == 0 ? 235 : 245, 220, 235);
          Draw::frame(r, qr.x, qr.y, qr.w, qr.h, 25, 35, 55, 255);
        } else if (e.bld.queue[q] == Kind::Warrior) {
          Draw::rect(r, qr.x, qr.y, qr.w, qr.h, q == 0 ? 245 : 255, q == 0 ? 155 : 195, q == 0 ? 60 : 115, 235);
          Draw::frame(r, qr.x, qr.y, qr.w, qr.h, 25, 35, 55, 255);
        } else {
          Draw::rect(r, qr.x, qr.y, qr.w, qr.h, q == 0 ? 115 : 235, q == 0 ? 215 : 240, 255, 235);
          Draw::frame(r, qr.x, qr.y, qr.w, qr.h, 25, 35, 55, 255);
        }
      }
    }

    if (selected) {
      Draw::frame(r, px - 2, py - 2, sz + 4, sz + 4, 255, 255, 255);
      Draw::frame(r, px - 3, py - 3, sz + 6, sz + 6, 255, 255, 255);
      if (e.bld.progress >= 1.f && (e.kind == Kind::Hall || e.kind == Kind::WatchTower || e.kind == Kind::GuardTower)) {
        const Stats es=effectiveStats(e,w.teamTech[e.team>=0&&e.team<2?e.team:0]);
        SDL_SetRenderDrawColor(r, 255, 200, 80, 110);
        Draw::circle(r, sx, sy, static_cast<int>(es.range + es.tiles * TILE * 0.5f));
      }
    }
    const Stats es=effectiveStats(e,w.teamTech[e.team>=0&&e.team<2?e.team:0]);
    if (!isResourceNode(e) && e.hp < es.hp) {
      Draw::rect(r, px, py - 7, sz, 4, 60, 0, 0);
      Draw::rect(r, px, py - 7, static_cast<int>(sz * std::clamp(e.hp/es.hp,0.f,1.f)), 4, 60, 220, 60);
    }
    return;
  }

  // Unités
  if (e.kind == Kind::Worker) {
    Draw::rect(r, sx - 6, sy - 6, 12, 12, R, G, B);
    Draw::frame(r, sx - 6, sy - 6, 12, 12, 0, 0, 0);
    if (e.gather.carried > 0) {
      if (e.gather.carriedType == Res::Food) Draw::rect(r, sx - 2, sy - 2, 5, 5, 160, 235, 90);
      else if (e.gather.carriedType == Res::Wood) Draw::rect(r, sx - 2, sy - 2, 5, 5, 180, 120, 55);
      else Draw::rect(r, sx - 2, sy - 2, 5, 5, 255, 230, 60);
    }
    bool animating = (e.order == Order::Build) ||
                     (e.order == Order::Deconstruct) ||
                     (e.order == Order::Gather && e.gather.phase == GatherPhase::Harvesting);
    if (animating && static_cast<int>(e.actionAnim * 6.f) % 2 == 0) {
      int axR = 255, axG = 210, axB = 60;
      if (e.order == Order::Deconstruct) { axR = 255; axG = 125; axB = 55; }
      Draw::rect(r, sx + 4, sy - 9, 4, 4, axR, axG, axB);
    }
  } else if (e.kind == Kind::Scout) {
    // Éclaireur : silhouette fine et rapide (cape + viseur cyan/or)
    Draw::rect(r, sx - 5, sy - 6, 10, 12, R, G, B);
    Draw::frame(r, sx - 5, sy - 6, 10, 12, 0, 0, 0);
    Draw::rect(r, sx - 7, sy - 2, 14, 4, R * 3 / 4, G * 3 / 4, B * 3 / 4);
    Draw::rect(r, sx - 2, sy - 5, 4, 3, 120, 245, 255);
    Draw::rect(r, sx - 1, sy,     2, 4, 255, 230, 110);
  } else if (e.kind == Kind::Warrior) {
    // Guerrier : armure large, bouclier à gauche et épée à droite
    Draw::rect(r, sx - 8, sy - 8, 16, 16, R, G, B);
    Draw::frame(r, sx - 8, sy - 8, 16, 16, 0, 0, 0);
    Draw::rect(r, sx - 10, sy - 4, 4, 10, 175, 185, 200);
    Draw::frame(r, sx - 10, sy - 4, 4, 10, 35, 40, 50);
    Draw::rect(r, sx + 7, sy - 10, 3, 14, 220, 230, 245);
    Draw::rect(r, sx + 5, sy + 1,  7, 2,  210, 165, 70);
    Draw::rect(r, sx - 3, sy - 6,  6, 3,  255, 210, 95);
  } else {
    Draw::rect(r, sx - 7, sy - 7, 14, 14, R, G, B);
    Draw::frame(r, sx - 7, sy - 7, 14, 14, 0, 0, 0);
    Draw::rect(r, sx + 4, sy - 5, 3, 10, 220, 175, 100);
    Draw::rect(r, sx - 2, sy - 2, 4, 4, 255, 255, 255);
  }

  if (selected) {
    SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
    Draw::circle(r, sx, sy, 12);
  }
  if (e.hp < s.hp || selected) {
    Draw::rect(r, sx - 9, sy - 15, 18, 3, 60, 0, 0);
    Draw::rect(r, sx - 9, sy - 15, static_cast<int>(18 * e.hp / s.hp), 3, 60, 220, 60);
  }
  if (e.team == 0) {
    int grp = Input::unitControlGroup(ui, e.id);
    if (grp >= 0) {
      Draw::rect(r, sx + 5, sy + 2, 10, 11, 28, 52, 92, 235);
      Draw::frame(r, sx + 5, sy + 2, 10, 11, 130, 195, 255, 255);
      Draw::textCentered(r, sx + 10, sy + 7, std::to_string(grp + 1), 1, 240, 248, 255);
    }
  }
}

void drawWorld(SDL_Renderer* r, const World& w, const UIState& ui) {
  float outputScaleX = 1.f, outputScaleY = 1.f;
  SDL_RenderGetScale(r, &outputScaleX, &outputScaleY);
  SDL_RenderSetScale(r, outputScaleX * ui.zoom, outputScaleY * ui.zoom);

  const float viewW = SCREEN_W / ui.zoom;
  const float viewH = SCREEN_H / ui.zoom;
  const int cx0 = static_cast<int>(std::floor(ui.cam.x));
  const int cy0 = static_cast<int>(std::floor(ui.cam.y));

  int x0 = std::max(0, static_cast<int>(std::floor(ui.cam.x / TILE)) - 1);
  int y0 = std::max(0, static_cast<int>(std::floor(ui.cam.y / TILE)) - 1);
  int x1 = std::min(MAP_W - 1, static_cast<int>(std::floor((ui.cam.x + viewW) / TILE)) + 1);
  int y1 = std::min(MAP_H - 1, static_cast<int>(std::floor((ui.cam.y + viewH) / TILE)) + 1);

  // Terrain (légèrement agrandi de 1 px sur les tuiles intérieures pour éviter les fissures au zoom)
  for (int y = y0; y <= y1; y++) {
    int th = (y == MAP_H - 1) ? TILE : TILE + 1;
    for (int x = x0; x <= x1; x++) {
      int tw = (x == MAP_W - 1) ? TILE : TILE + 1;
      int v = ((x * 73856093) ^ (y * 19349663)) & 7;
      if (w.terrain[y * MAP_W + x]) {
        Draw::rect(r, x * TILE - cx0, y * TILE - cy0, tw, th, 105 + v, 105 + v, 112 + v);
      } else {
        Draw::rect(r, x * TILE - cx0, y * TILE - cy0, tw, th, 54 + v, 116 + v * 2, 58 + v);
      }
    }
  }

  // Entités par couches
  auto drawList = [&](const std::vector<int>& ids) {
    for (int id : ids) {
      if (const Entity* e = w.get(id)) drawEntity(r, w, ui, *e, cx0, cy0, viewW, viewH);
    }
  };
  drawList(w.farmIds);
  drawList(w.treeIds);
  drawList(w.mineIds);
  drawList(w.buildingIds);
  drawList(w.unitIds);

  // Trajets en cours et files d'ordres Shift+clic des unités sélectionnées
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (!e || !e->alive || e->team != 0 || isStructure(*e)) continue;
    bool hasCur = (e->order == Order::Move || e->order == Order::AttackMove ||
                   (e->order == Order::Attack && e->move.attackMove));
    if (!hasCur && e->move.queue.empty()) continue;

    Vec2 prev = e->pos;
    if (hasCur) {
      Vec2 curDest = e->move.attackMove ? e->move.attackMoveDest : e->move.dest;
      if (e->move.attackMove) SDL_SetRenderDrawColor(r, 255, 95, 75, 195);
      else SDL_SetRenderDrawColor(r, 90, 235, 130, 175);
      Draw::dashedLine(r,
                       static_cast<int>(prev.x) - cx0, static_cast<int>(prev.y) - cy0,
                       static_cast<int>(curDest.x) - cx0, static_cast<int>(curDest.y) - cy0, 6, 5);
      Draw::rect(r, static_cast<int>(curDest.x) - cx0 - 2, static_cast<int>(curDest.y) - cy0 - 2,
                 5, 5, e->move.attackMove ? 255 : 90, e->move.attackMove ? 95 : 235,
                 e->move.attackMove ? 75 : 130, 220);
      prev = curDest;
    }

    for (const QueuedOrder& qo : e->move.queue) {
      bool isAtk = (qo.type == Order::AttackMove);
      if (isAtk) SDL_SetRenderDrawColor(r, 255, 115, 80, 185);
      else SDL_SetRenderDrawColor(r, 100, 245, 195, 185);
      Draw::dashedLine(r,
                       static_cast<int>(prev.x) - cx0, static_cast<int>(prev.y) - cy0,
                       static_cast<int>(qo.dest.x) - cx0, static_cast<int>(qo.dest.y) - cy0, 5, 5);
      Draw::rect(r, static_cast<int>(qo.dest.x) - cx0 - 3, static_cast<int>(qo.dest.y) - cy0 - 3,
                 6, 6, isAtk ? 255 : 100, isAtk ? 115 : 245, isAtk ? 80 : 195, 230);
      prev = qo.dest;
    }
  }

  // Projectiles & zones d'impact
  for (const auto& p : w.projectiles) {
    int tx = std::clamp(tileOf(p.to.x), 0, MAP_W - 1);
    int ty = std::clamp(tileOf(p.to.y), 0, MAP_H - 1);
    int fx = std::clamp(tileOf(p.from.x), 0, MAP_W - 1);
    int fy = std::clamp(tileOf(p.from.y), 0, MAP_H - 1);
    if (!w.visible[ty * MAP_W + tx] && !w.visible[fy * MAP_W + fx]) continue;

    float t = p.timer / p.duration;
    int alpha = static_cast<int>(255 * (1.f - t));
    SDL_SetRenderDrawColor(r, p.r, p.g, p.b, alpha);
    SDL_RenderDrawLine(r,
                       static_cast<int>(p.from.x) - cx0, static_cast<int>(p.from.y) - cy0,
                       static_cast<int>(p.to.x) - cx0, static_cast<int>(p.to.y) - cy0);
    if (p.splashRadius > 0.f) {
      int rad = static_cast<int>(p.splashRadius * (0.35f + 0.65f * t));
      Draw::circle(r, static_cast<int>(p.to.x) - cx0, static_cast<int>(p.to.y) - cy0, rad);
    }
  }

  // Points de ralliement des bâtiments sélectionnés
  for (int id : ui.sel) {
    const Entity* e = w.get(id);
    if (!e || !e->alive || e->team != 0 || !isProducer(*e) || !e->rally.active) continue;
    Vec2 rp = e->rally.pos;
    if (e->rally.targetId >= 0) {
      if (const Entity* rt = w.get(e->rally.targetId)) {
        if (rt->alive) rp = rt->pos;
      }
    }
    int xA = static_cast<int>(e->pos.x) - cx0;
    int yA = static_cast<int>(e->pos.y) - cy0;
    int xB = static_cast<int>(rp.x) - cx0;
    int yB = static_cast<int>(rp.y) - cy0;
    SDL_SetRenderDrawColor(r, 70, 225, 255, 220);
    Draw::dashedLine(r, xA, yA, xB, yB, 8, 6);
    Draw::rect(r, xB - 1, yB - 18, 2, 18, 230, 245, 255, 255);
    Draw::rect(r, xB + 1, yB - 18, 12, 8, 70, 225, 255, 240);
    Draw::circle(r, xB, yB, 5);
  }

  // Anneaux de feedback clic droit / Fight-Déplacement
  for (const auto& p : w.pings) {
    float t = p.timer / p.duration;
    int rad = static_cast<int>(6 + 16 * (1.f - t));
    int alpha = static_cast<int>(255 * (1.f - t));
    SDL_SetRenderDrawColor(r, p.r, p.g, p.b, alpha);
    Draw::circle(r, static_cast<int>(p.pos.x) - cx0, static_cast<int>(p.pos.y) - cy0, rad);
  }

  // Brouillard de guerre
  for (int y = y0; y <= y1; y++) {
    int th = (y == MAP_H - 1) ? TILE : TILE + 1;
    for (int x = x0; x <= x1; x++) {
      int i = y * MAP_W + x;
      if (!w.explored[i]) {
        int tw = (x == MAP_W - 1) ? TILE : TILE + 1;
        Draw::rect(r, x * TILE - cx0, y * TILE - cy0, tw, th, 0, 0, 0, 255);
      } else if (!w.visible[i]) {
        Draw::rect(r, x * TILE - cx0, y * TILE - cy0, TILE, TILE, 0, 0, 0, 120);
      }
    }
  }

  // Bordure visible de la carte (utile quand la caméra sort des limites)
  Draw::frame(r, -cx0, -cy0, MAP_W * TILE, MAP_H * TILE, 95, 115, 145, 220);

  // Fantôme de placement (dans l'espace monde)
  if (ui.screen == ScreenState::Playing && ui.placing) {
    int n = stats(ui.placeKind).tiles;
    Vec2 wp = ui.s2w(ui.mx, ui.my);
    int tx = tileOf(wp.x) - n / 2;
    int ty = tileOf(wp.y) - n / 2;
    bool ok = w.canPlace(ui.placeKind, tx, ty, 0) && w.canAfford(0, stats(ui.placeKind).cost);
    Draw::rect(r, tx * TILE - cx0, ty * TILE - cy0, n * TILE, n * TILE,
               ok ? 80 : 255, ok ? 255 : 60, 80, 110);
    Draw::frame(r, tx * TILE - cx0, ty * TILE - cy0, n * TILE, n * TILE, 255, 255, 255, 180);
    if (ui.placeKind == Kind::Hall) {
      SDL_SetRenderDrawColor(r, 255, 210, 90, 120);
      Draw::circle(r, (tx + n / 2) * TILE + TILE / 2 - cx0, (ty + n / 2) * TILE + TILE / 2 - cy0,
                   static_cast<int>(stats(Kind::Hall).range + n * TILE * 0.5f));
    }
  }

  // Prévisualisation de la formation tracée (clic droit glissé ou F + clic gauche glissé)
  if (ui.screen == ScreenState::Playing && ui.rdragActive && ui.rdragPoints.size() >= 2) {
    bool queued = (SDL_GetModState() & KMOD_SHIFT) != 0;
    int R = ui.rdragAttackMove ? 255 : (queued ? 100 : 90);
    int G = ui.rdragAttackMove ? (queued ? 115 : 95) : 245;
    int B = ui.rdragAttackMove ? (queued ? 80 : 75) : (queued ? 195 : 130);
    int dotR = ui.rdragAttackMove ? 255 : 240;
    int dotG = ui.rdragAttackMove ? 235 : 255;
    int dotB = ui.rdragAttackMove ? 225 : 245;

    SDL_SetRenderDrawColor(r, R, G, B, 130);
    for (size_t i = 1; i < ui.rdragPoints.size(); i++) {
      const Vec2& a = ui.rdragPoints[i - 1];
      const Vec2& b = ui.rdragPoints[i];
      SDL_RenderDrawLine(r,
                         static_cast<int>(a.x) - cx0, static_cast<int>(a.y) - cy0,
                         static_cast<int>(b.x) - cx0, static_cast<int>(b.y) - cy0);
    }

    std::vector<FormationSlotPreview> preview;
    if (Input::computeDrawLinePreview(w, ui, preview)) {
      for (const auto& slot : preview) {
        int ux = static_cast<int>(slot.start.x) - cx0;
        int uy = static_cast<int>(slot.start.y) - cy0;
        int dx = static_cast<int>(slot.dest.x) - cx0;
        int dy = static_cast<int>(slot.dest.y) - cy0;

        SDL_SetRenderDrawColor(r, R, G, B, 150);
        Draw::dashedLine(r, ux, uy, dx, dy, 5, 5);

        Draw::rect(r, dx - 5, dy - 5, 10, 10, R, G, B, 75);
        SDL_SetRenderDrawColor(r, R, G, B, 240);
        Draw::circle(r, dx, dy, 8);
        Draw::rect(r, dx - 2, dy - 2, 4, 4, dotR, dotG, dotB, 255);
      }
    }
  }

  SDL_RenderSetScale(r, outputScaleX, outputScaleY);
}

void drawScreenOverlays(SDL_Renderer* r, const UIState& ui) {
  if (ui.attackMoveMode) {
    SDL_SetRenderDrawColor(r, 255, 80, 65, 240);
    Draw::circle(r, ui.mx, ui.my, 12);
    SDL_RenderDrawLine(r, ui.mx - 18, ui.my, ui.mx - 6, ui.my);
    SDL_RenderDrawLine(r, ui.mx + 6,  ui.my, ui.mx + 18, ui.my);
    SDL_RenderDrawLine(r, ui.mx, ui.my - 18, ui.mx, ui.my - 6);
    SDL_RenderDrawLine(r, ui.mx, ui.my + 6,  ui.mx, ui.my + 18);
  }

  if (ui.dragging) {
    Draw::frame(r, std::min(ui.dragX, ui.mx), std::min(ui.dragY, ui.my),
                std::abs(ui.mx - ui.dragX), std::abs(ui.my - ui.dragY), 80, 255, 80);
  }
}

void drawMinimapAndHud(SDL_Renderer* r, const World& w, const UIState& ui) {
  int mx0 = SCREEN_W - MAP_W * MINI - 8;
  int my0 = SCREEN_H - MAP_H * MINI - 8;
  Draw::rect(r, mx0 - 2, my0 - 2, MAP_W * MINI + 4, MAP_H * MINI + 4, 20, 20, 20);

  for (int y = 0; y < MAP_H; y++) {
    for (int x = 0; x < MAP_W; x++) {
      int i = y * MAP_W + x;
      if (!w.explored[i]) continue;
      int d = w.visible[i] ? 255 : 150;
      if (w.terrain[i]) {
        Draw::rect(r, mx0 + x * MINI, my0 + y * MINI, MINI, MINI,
                   105 * d / 255, 105 * d / 255, 112 * d / 255);
      } else {
        Draw::rect(r, mx0 + x * MINI, my0 + y * MINI, MINI, MINI,
                   50 * d / 255, 110 * d / 255, 55 * d / 255);
      }
    }
  }

  auto drawDots = [&](const std::vector<int>& ids) {
    for (int id : ids) {
      const Entity* e = w.get(id);
      if (!e || !e->alive || !w.seen(*e)) continue;
      int R = 0, G = 0, B = 0;
      if (e->kind == Kind::Tree) { R = 22; G = 78; B = 28; }
      else teamColor(e->team, R, G, B);
      int sz = isStructure(*e) ? stats(e->kind).tiles * MINI : MINI;
      Draw::rect(r,
                 mx0 + static_cast<int>(e->pos.x / TILE * MINI) - sz / 2,
                 my0 + static_cast<int>(e->pos.y / TILE * MINI) - sz / 2,
                 sz, sz, R, G, B);
    }
  };
  drawDots(w.treeIds);
  drawDots(w.mineIds);
  drawDots(w.farmIds);
  drawDots(w.buildingIds);
  drawDots(w.unitIds);

  SDL_Rect miniClip{mx0, my0, MAP_W * MINI, MAP_H * MINI};
  SDL_RenderSetClipRect(r, &miniClip);
  Draw::frame(r,
              mx0 + static_cast<int>(std::floor(ui.cam.x / TILE * MINI)),
              my0 + static_cast<int>(std::floor(ui.cam.y / TILE * MINI)),
              std::max(2, static_cast<int>(std::ceil((SCREEN_W / ui.zoom) / TILE * MINI))),
              std::max(2, static_cast<int>(std::ceil((SCREEN_H / ui.zoom) / TILE * MINI))),
              255, 255, 255);
  SDL_RenderSetClipRect(r, nullptr);

  // HUD haut : Nourriture, Bois, Or, Population
  Draw::rect(r, 8, 8, 675, 40, 15, 18, 26, 210);
  Draw::frame(r, 8, 8, 675, 40, 80, 95, 120, 220);

  Draw::rect(r, 18, 21, 14, 14, 150, 225, 80);
  Draw::text(r, 38, 21, std::string(tr(ui, "NOURR: ", "FOOD: ")) + std::to_string(w.food(0)), 2, 210, 250, 160);

  Draw::rect(r, 200, 21, 14, 14, 170, 115, 55);
  Draw::text(r, 220, 21, std::string(tr(ui, "BOIS: ", "WOOD: ")) + std::to_string(w.wood(0)), 2, 235, 195, 140);

  Draw::rect(r, 372, 21, 14, 14, 240, 210, 60);
  Draw::text(r, 392, 21, std::string(tr(ui, "OR: ", "GOLD: ")) + std::to_string(w.gold(0)), 2, 255, 240, 140);

  Draw::rect(r, 512, 21, 14, 14, 70, 130, 255);
  Draw::text(r, 532, 21, std::string(tr(ui, "POP: ", "POP: ")) +
             std::to_string(w.countUnits(0)) + "/" + std::to_string(MAX_UNITS),
             2, 230, 240, 255);

  // Bandeau d'état Fight-Déplacement
  if (ui.screen == ScreenState::Playing && ui.attackMoveMode) {
    Draw::rect(r, SCREEN_W / 2 - 260, 56, 520, 24, 110, 28, 24, 220);
    Draw::frame(r, SCREEN_W / 2 - 260, 56, 520, 24, 255, 110, 90, 255);
    Draw::textCentered(r, SCREEN_W / 2, 68,
                       tr(ui, "FIGHT-DEPLACEMENT: CLIC / GLISSER GAUCHE (SHIFT = FILE / ECHAP = ANNULER)",
                              "ATTACK-MOVE: LEFT CLICK / DRAG (SHIFT = QUEUE / ESC = CANCEL)"),
                       1, 255, 235, 225);
  }

  // Panneau d'action contextuel en bas à gauche
  if (!ui.sel.empty()) {
    Draw::rect(r, 8, SCREEN_H - 98, 646, 90, 15, 18, 26, 215);
    Draw::frame(r, 8, SCREEN_H - 98, 646, 90, 80, 95, 120, 220);

    std::string header;
    if (ui.sel.size() == 1) {
      if (const Entity* e = w.get(ui.sel[0])) {
        if (e->team == 0 && e->bld.selfDestructing) {
          int secs = std::max(1, static_cast<int>(std::ceil(e->bld.selfDestructTimer)));
          header = std::string(tr(ui, "DESTR. ", "SELF-DESTRUCT: ")) + std::to_string(secs) +
                   tr(ui, "S - [X] ANNULER (0%)", "S - [X] CANCEL (0%)");
        } else if (e->team == 0 && e->bld.deconstructing) {
          header = tr(ui, "DEMANT. (60%) - [X] STOP | [CTRL+D] 0%",
                          "DECONSTRUCTING (60%) - [X] STOP | [CTRL+D] 0%");
        } else {
          bool hasCompletedBarracks = false;
          if (e->kind == Kind::Hall) {
            for (int id : w.buildingIds) {
              if (const Entity* b = w.get(id)) {
                if (b->alive && b->team == 0 && b->kind == Kind::Barracks &&
                    b->bld.progress >= 1.f && !b->bld.deconstructing) {
                  hasCompletedBarracks = true;
                  break;
                }
              }
            }
          }
          switch (e->kind) {
            case Kind::Worker:   header = tr(ui, "CONSTRUCTEUR - SHIFT+CLIC: FILE DEPLACEMENT", "WORKER - SHIFT+CLICK: MOVE QUEUE"); break;
            case Kind::Archer:   header = tr(ui, "ARCHER - [F] FIGHT-DEPL. / SHIFT+CLIC: FILE", "ARCHER - [F] ATTACK-MOVE / SHIFT+CLICK: QUEUE"); break;
            case Kind::Scout:    header = tr(ui, "ECLAIREUR - VISION / SHIFT+CLIC: FILE", "SCOUT - WIDE VISION / SHIFT+CLICK: QUEUE"); break;
            case Kind::Warrior:  header = tr(ui, "GUERRIER - [F] FIGHT-DEPL. / SHIFT+CLIC: FILE", "WARRIOR - [F] ATTACK-MOVE / SHIFT+CLICK: QUEUE"); break;
            case Kind::Militia: header = tr(ui, "MILICE", "MILITIA"); break;
            case Kind::Pikeman: header = tr(ui, "PIQUIER", "PIKEMAN"); break;
            case Kind::Musketeer: header = tr(ui, "MOUSQUETTAIRE", "MUSKETEER"); break;
            case Kind::Skirmisher: header = tr(ui, "TIREUR", "SKIRMISHER"); break;
            case Kind::Hussar: header = tr(ui, "HUSSARD", "HUSSAR"); break;
            case Kind::Dragoon: header = tr(ui, "DRAGON", "DRAGOON"); break;
            case Kind::Grenadier: header = tr(ui, "GRENADE", "GRENADIER"); break;
            case Kind::Falconet: header = tr(ui, "FALCONET", "FALCONET"); break;
            case Kind::WatchTower: header = tr(ui, "TOUR DE Garde", "WATCH TOWER"); break;
            case Kind::GuardTower: header = tr(ui, "TOUR DE GARDE", "GUARD TOWER"); break;
            case Kind::Stable: header = tr(ui, "ÉCURIE", "STABLE"); break;
            case Kind::Foundry: header = tr(ui, "FOUNDERIE", "FOUNDRY"); break;
            case Kind::Hall:
              if (e->bld.progress < 1.f) {
                header = tr(ui, "QG (CHANTIER) - [X] 100% | [CTRL+D] 0%", "HALL (BUILDING) - [X] 100% | [CTRL+D] 0%");
              } else if (w.teamTech[0] >= 2) {
                header = tr(ui, "QG - TECH 2 TERMINÉE", "HALL - TECH 2 COMPLETE");
              } else if (w.teamTechResearching[0]) {
                header = tr(ui, "QG - [G] TECH 2 EN COURS", "HALL - [G] TECH 2 RESEARCHING");
              } else if (!hasCompletedBarracks) {
                header = tr(ui, "QG - [G] TECH 2: PRÉREQUIS CASERNE TERMINÉE", "HALL - [G] TECH 2: REQUIRES COMPLETED BARRACKS");
              } else {
                header = std::string(tr(ui, "QG - [G] TECH 2 (", "HALL - [G] TECH 2 (")) +
                         costLabel(ui, Cost{200, 0, 150}) + tr(ui, ")", ")");
              }
              break;
            case Kind::Barracks: header = e->bld.progress < 1.f ? tr(ui, "CASERNE (CHANTIER) - [X] 100% | [CTRL+D]", "BARRACKS (BUILDING) - [X] 100% | [CTRL+D]") : tr(ui, "CASERNE - [Q] ARCH. [E] GUER. | [R] DEM. [CTRL+D]", "BARRACKS - [Q] ARCH [E] WARR | [R] DEC. [CTRL+D]"); break;
            case Kind::Depot:    header = e->bld.progress < 1.f ? tr(ui, "DEPOT (CHANTIER) - [X] 100% | [CTRL+D]", "DEPOT (BUILDING) - [X] 100% | [CTRL+D]") : tr(ui, "DEPOT - [R] DEM. 60% | [CTRL+D] DETR.", "DEPOT - [R] DECON. 60% | [CTRL+D] DESTROY"); break;
            case Kind::Farm:     header = e->bld.progress < 1.f ? tr(ui, "FERME (CHANTIER) - [X] 100% | [CTRL+D]", "FARM (BUILDING) - [X] 100% | [CTRL+D]") : tr(ui, "FERME (MAX 2) - [R] DEM. | [CTRL+D] 0%", "FARM (MAX 2) - [R] DECON. | [CTRL+D] 0%"); break;
            case Kind::Mine:     header = tr(ui, "MINE D OR", "GOLD MINE"); break;
            case Kind::Tree:     header = tr(ui, "ARBRE", "TREE"); break;
          }
        }
        if (e->team == 0 && isProducer(*e) && !e->bld.queue.empty() &&
            !e->bld.deconstructing && !e->bld.selfDestructing) {
          int qLabelX = 264;
          Draw::text(r, qLabelX, SCREEN_H - 64, tr(ui, "FILE (CLIC = ANNULER):", "QUEUE (CLICK TO CANCEL):"), 1, 180, 215, 245);
        }
      }
    } else {
      header = std::to_string(ui.sel.size()) +
               tr(ui, " SELECTIONNES - [CTRL+1..3] / [R] / [CTRL+D]",
                      " SELECTED - [CTRL+1..3] / [R] / [CTRL+D]");
    }
    Draw::text(r, 18, SCREEN_H - 90, header, 2, 220, 235, 255);
  }
}

void drawMainMenu(SDL_Renderer* r, const UIState& ui) {
  Draw::rect(r, 0, 0, SCREEN_W, SCREEN_H, 10, 14, 24, 195);

  int px = SCREEN_W / 2 - 310;
  int py = 95;
  Draw::rect(r, px, py, 620, 520, 22, 28, 42, 235);
  Draw::frame(r, px, py, 620, 520, 95, 130, 190, 255);

  Draw::textCentered(r, SCREEN_W / 2, py + 58, "MINI RTS", 6, 110, 185, 255);
  Draw::textCentered(r, SCREEN_W / 2, py + 110,
                     tr(ui, "BOIS / NOURRITURE / OR", "WOOD / FOOD / GOLD"), 2, 175, 205, 165);

  int hy = py + 360;
  Draw::textCentered(r, SCREEN_W / 2, hy,
                     tr(ui, "CLIC GAUCHE: SELECTION  |  DOUBLE-CLIC: TOUT LE MEME TYPE",
                         "LEFT CLICK: SELECT  |  DOUBLE-CLICK: SELECT SAME TYPE"), 1, 185, 195, 210);
  Draw::textCentered(r, SCREEN_W / 2, hy + 20,
                     tr(ui, "CLIC DROIT: ORDRE / GLISSER: FORMATION  |  SHIFT+CLIC: FILE",
                         "RIGHT CLICK: ORDER / DRAG: FORMATION  |  SHIFT+CLICK: QUEUE"), 1, 185, 195, 210);
  Draw::textCentered(r, SCREEN_W / 2, hy + 40,
                     tr(ui, "[F]+CLIC/GLISSER (ARMEE): FIGHT-DEPL.  |  [TAB]: OUVRIER INACTIF",
                         "[F]+CLICK/DRAG (ARMY): ATTACK-MOVE  |  [TAB]: IDLE WORKER"), 1, 185, 195, 210);
  Draw::textCentered(r, SCREEN_W / 2, hy + 60,
                     tr(ui, "[CTRL+1..3] GROUPES  |  [CTRL+TOUCHE SOUS ECHAP] RETIRER GROUPE",
                         "[CTRL+1..3] GROUPS  |  [CTRL+KEY BELOW ESC] CLEAR GROUP"), 1, 185, 195, 210);
  Draw::textCentered(r, SCREEN_W / 2, hy + 80,
                     tr(ui, "[F] FERME  [E] DEPOT  [B] CASERNE  [H] QG  |  [Q]/[E] PRODUIRE",
                         "[F] FARM  [E] DEPOT  [B] BARRACKS  [H] HALL  |  [Q]/[E] TRAIN"), 1, 185, 195, 210);
  Draw::textCentered(r, SCREEN_W / 2, hy + 100,
                     tr(ui, "[R] DEMANTELER (60%)  |  [CTRL+D] DETRUIRE (0%, 4S)  |  [X] ANNULER",
                         "[R] DECONSTRUCT (60%)  |  [CTRL+D] DESTROY (0%, 4S)  |  [X] CANCEL"), 1, 185, 195, 210);
  Draw::textCentered(r, SCREEN_W / 2, hy + 120,
                     tr(ui, "[ECHAP] PAUSE  |  WASD/FLECHES: CAM  |  MOLETTE/+/-: ZOOM  |  [M]: SON",
                         "[ESC] PAUSE  |  WASD/ARROWS: CAMERA  |  WHEEL/+/-: ZOOM  |  [M]: SOUND"), 1, 185, 195, 210);
}

void drawPauseMenu(SDL_Renderer* r, const UIState& ui) {
  Draw::rect(r, 0, 0, SCREEN_W, SCREEN_H, 10, 14, 24, 165);
  int px = SCREEN_W / 2 - 190;
  int py = 148;
  Draw::rect(r, px, py, 380, 384, 22, 28, 42, 240);
  Draw::frame(r, px, py, 380, 384, 95, 130, 190, 255);
  Draw::textCentered(r, SCREEN_W / 2, py + 44, tr(ui, "PAUSE", "PAUSED"), 4, 240, 245, 255);
}

void drawEndOverlay(SDL_Renderer* r, const World& w, const UIState& ui) {
  Draw::rect(r, 0, SCREEN_H / 2 - 110, SCREEN_W, 220,
             w.state == 1 ? 25 : 110, w.state == 1 ? 95 : 25, 35, 215);
  Draw::textCentered(r, SCREEN_W / 2, SCREEN_H / 2 - 48,
                     w.state == 1 ? tr(ui, "VICTOIRE !", "VICTORY!") : tr(ui, "DEFAITE !", "DEFEAT!"),
                     5, 255, 255, 255);
}

}  // namespace

namespace Renderer {

SDL_Rect worldQueueRect(const Entity& b, size_t queueIdx, const UIState& ui) {
  int n = stats(b.kind).tiles;
  int cx0 = static_cast<int>(std::floor(ui.cam.x));
  int cy0 = static_cast<int>(std::floor(ui.cam.y));
  int px = b.bld.tx * TILE - cx0 + 2;
  int py = b.bld.ty * TILE - cy0 + 2;
  int sz = n * TILE - 4;
  return {px + static_cast<int>(queueIdx) * 13, py + sz + 8, 11, 11};
}

std::vector<UIButton> activeButtons(const World& w, const UIState& ui) {
  std::vector<UIButton> out;
  int cx = SCREEN_W / 2;

  if (ui.screen == ScreenState::MainMenu) {
    out.push_back({cx - 130, 224, 260, 42,
                   tr(ui, "LANGUE : FRANCAIS", "LANGUAGE: ENGLISH"), "", UIAction::ToggleLanguage, true});
    out.push_back({cx - 130, 276, 260, 42,
                   ui.fullscreen ? tr(ui, "MODE FENETRE", "WINDOWED")
                                 : tr(ui, "PLEIN ECRAN", "FULLSCREEN"),
                   "", UIAction::ToggleFullscreen, true});
    out.push_back({cx - 130, 334, 260, 46, tr(ui, "JOUER", "PLAY"), "", UIAction::StartGame, true});
    out.push_back({cx - 130, 398, 260, 46, tr(ui, "QUITTER", "QUIT"), "", UIAction::QuitGame, true});
    return out;
  }

  if (ui.screen == ScreenState::Paused) {
    int volPct = static_cast<int>(std::lround(Audio::volume() * 100.f));
    std::string volLbl = Audio::isMuted()
                             ? tr(ui, "MUET [M]", "MUTED [M]")
                             : (std::string(tr(ui, "SON ", "SOUND ")) + std::to_string(volPct) + "%");
    out.push_back({cx - 130, 224, 260, 46, tr(ui, "REPRENDRE", "RESUME"), "", UIAction::ResumeGame, true});
    out.push_back({cx - 130, 282, 48,  42, "-", "", UIAction::VolumeDown, true});
    out.push_back({cx - 76,  282, 152, 42, volLbl, "", UIAction::ToggleMute, true, -1, Audio::isMuted() ? 2 : 3});
    out.push_back({cx + 82,  282, 48,  42, "+", "", UIAction::VolumeUp, true});
    out.push_back({cx - 130, 336, 260, 46, tr(ui, "REJOUER", "RESTART"), "", UIAction::RestartGame, true});
    out.push_back({cx - 130, 394, 260, 46, tr(ui, "MENU", "MENU"), "", UIAction::MainMenu, true});
    out.push_back({cx - 130, 452, 260, 46, tr(ui, "QUITTER", "QUIT"), "", UIAction::QuitGame, true});
    return out;
  }

  if (w.state != 0) {
    out.push_back({cx - 210, SCREEN_H / 2 + 20, 190, 48, tr(ui, "REJOUER", "RESTART"), "", UIAction::RestartGame, true});
    out.push_back({cx + 20,  SCREEN_H / 2 + 20, 190, 48, tr(ui, "MENU", "MENU"), "", UIAction::MainMenu, true});
    return out;
  }

  // Barre du haut : Constructeurs inactifs, Groupes [1..3], Menu, Zoom, Son
  int idleCount = Input::countIdleWorkers(w);
  out.push_back({692, 8, 186, 40,
                 idleCount > 0 ? (std::string(tr(ui, "INACTIFS: ", "IDLE: ")) + std::to_string(idleCount))
                               : tr(ui, "OUVRIERS: OK", "WORKERS: OK"),
                 tr(ui, "[TAB] SUIVANT", "[TAB] NEXT"),
                 UIAction::SelectIdleWorker,
                 idleCount > 0,
                 -1,
                 idleCount > 0 ? 1 : 0});

  for (int g = 0; g < 3; g++) {
    int cnt = static_cast<int>(ui.groups[g].size());
    std::string lbl = "[" + std::to_string(g + 1) + "] " + (cnt > 0 ? std::to_string(cnt) : "-");
    out.push_back({888 + g * 90, 8, 84, 40, lbl, "CTRL+" + std::to_string(g + 1),
                   UIAction::SelectControlGroup, cnt > 0, g, cnt > 0 ? 3 : 0});
  }

  out.push_back({SCREEN_W - 108, 8, 100, 40, tr(ui, "MENU", "MENU"), "", UIAction::OpenPause, true});

  int zoomPct = static_cast<int>(std::lround(ui.zoom * 100.f));
  out.push_back({SCREEN_W - 108, 54, 100, 24, std::to_string(zoomPct) + "%", "", UIAction::ResetZoom, true});

  out.push_back({SCREEN_W - 108, 84, 100, 24,
                 Audio::isMuted() ? "[M] OFF" : "[M] ON", "",
                 UIAction::ToggleMute, true, -1, Audio::isMuted() ? 2 : 0});

  // Panneau bas gauche
  bool hasWorkers = Input::hasWorkerSelected(w, ui);
  bool hasCombat = Input::hasCombatSelected(w, ui);
  int y = SCREEN_H - 62;

  if (hasCombat && !hasWorkers) {
    out.push_back({18, y, 240, 46, tr(ui, "[F] FIGHT-DEPL.", "[F] ATTACK-MOVE"),
                   tr(ui, "ATTAQUE EN ROUTE", "ATTACK-MOVE"),
                   UIAction::AttackMoveMode, true, -1, ui.attackMoveMode ? 2 : 0});
  } else if (hasCombat && hasWorkers) {
    out.push_back({18,  y, 156, 46, tr(ui, "[F] FIGHT", "[F] FIGHT"), tr(ui, "ARMEE", "ARMY"), UIAction::AttackMoveMode, true, -1, ui.attackMoveMode ? 2 : 0});
    out.push_back({182, y, 108, 46, tr(ui, "FERME", "FARM"), costLabel(ui, stats(Kind::Farm).cost), UIAction::PlaceFarm, w.canAfford(0, stats(Kind::Farm).cost)});
    out.push_back({298, y, 108, 46, tr(ui, "[E] DEPOT", "[E] DEPOT"), costLabel(ui, stats(Kind::Depot).cost), UIAction::PlaceDepot, w.canAfford(0, stats(Kind::Depot).cost)});
    out.push_back({414, y, 114, 46, tr(ui, "[B] CAS.", "[B] BARR."), costLabel(ui, stats(Kind::Barracks).cost), UIAction::PlaceBarracks, w.canAfford(0, stats(Kind::Barracks).cost)});
    out.push_back({536, y, 108, 46, tr(ui, "[H] QG", "[H] HALL"), costLabel(ui, stats(Kind::Hall).cost), UIAction::PlaceHall, w.canAfford(0, stats(Kind::Hall).cost)});
  } else if (hasWorkers) {
    out.push_back({18, y, 142, 46, tr(ui, "[V] REPARER", "[V] REPAIR"), tr(ui, "OUVRIER", "WORKER"), UIAction::RepairMode, true, -1, ui.repairMode ? 2 : 0});
    out.push_back({170,  y, 142, 46, tr(ui, "[F] FERME", "[F] FARM"), costLabel(ui, stats(Kind::Farm).cost), UIAction::PlaceFarm, w.canAfford(0, stats(Kind::Farm).cost)});
    out.push_back({322, y, 142, 46, tr(ui, "[E] DEPOT", "[E] DEPOT"), costLabel(ui, stats(Kind::Depot).cost), UIAction::PlaceDepot, w.canAfford(0, stats(Kind::Depot).cost)});
    out.push_back({474, y, 162, 46, tr(ui, "[B] CASERNE", "[B] BARRACKS"), costLabel(ui, stats(Kind::Barracks).cost), UIAction::PlaceBarracks, w.canAfford(0, stats(Kind::Barracks).cost)});
    out.push_back({646, y, 150, 46, tr(ui, "[H] QG", "[H] HALL"), costLabel(ui, stats(Kind::Hall).cost), UIAction::PlaceHall, w.canAfford(0, stats(Kind::Hall).cost)});
  } else {
    bool hasProd = Input::hasProducerSelected(w, ui);
    bool hasSite = Input::hasUnderConstructionSelected(w, ui);
    bool hasDecon = Input::hasDeconstructibleSelected(w, ui);
    bool hasDeconning = Input::hasDeconstructingSelected(w, ui);
    bool hasSDActive = Input::hasSelfDestructingSelected(w, ui);
    bool hasSDReady = Input::hasSelfDestructibleSelected(w, ui);

    if (hasProd || hasSite || hasDecon || hasDeconning || hasSDActive || hasSDReady) {
      bool queueVisible = false;
      if (hasProd && ui.sel.size() == 1) {
        if (const Entity* b = w.get(ui.sel[0])) {
          if (b->alive && b->team == 0 && isProducer(*b) &&
              b->bld.progress >= 1.f && !b->bld.deconstructing &&
              !b->bld.selfDestructing && !b->bld.queue.empty()) {
            queueVisible = true;
          }
        }
      }

      if (queueVisible) {
        const Entity* b = w.get(ui.sel[0]);
        int qStartX = 248;
        int qStep = 40;
        int qWidth = 36;
        if (b->kind == Kind::Hall) {
          out.push_back({18, y, 116, 46,
                         tr(ui, "[Q] OUVR.", "[Q] WRK"),
                         costLabel(ui, stats(Kind::Worker).cost),
                         UIAction::TrainUnit,
                         w.canAfford(0, stats(Kind::Worker).cost)});
          out.push_back({140, y, 116, 46,
                         tr(ui, "[E] ECL.", "[E] SCOUT"),
                         costLabel(ui, stats(Kind::Scout).cost),
                         UIAction::TrainScout,
                         w.canAfford(0, stats(Kind::Scout).cost)});
          qStartX = 264;
          qStep = 36;
          qWidth = 34;
        } else {
          out.push_back({18, y, 116, 46,
                         tr(ui, "[Q] ARCH.", "[Q] ARCH"),
                         costLabel(ui, stats(Kind::Archer).cost),
                         UIAction::TrainUnit,
                         w.canAfford(0, stats(Kind::Archer).cost)});
          out.push_back({140, y, 116, 46,
                         tr(ui, "[E] GUER.", "[E] WARR"),
                         costLabel(ui, stats(Kind::Warrior).cost),
                         UIAction::TrainWarrior,
                         w.canAfford(0, stats(Kind::Warrior).cost)});
          qStartX = 264;
          qStep = 36;
          qWidth = 34;
        }
        for (size_t q = 0; q < b->bld.queue.size(); q++) {
          std::string unitTag = "A";
          if (b->bld.queue[q] == Kind::Worker) unitTag = tr(ui, "C", "W");
          else if (b->bld.queue[q] == Kind::Scout) unitTag = tr(ui, "E", "S");
          else if (b->bld.queue[q] == Kind::Warrior) unitTag = tr(ui, "G", "WR");
          else if (b->bld.queue[q] == Kind::Militia) unitTag="M";
          else if (b->bld.queue[q] == Kind::Pikeman) unitTag="P";
          else if (b->bld.queue[q] == Kind::Musketeer) unitTag="MK";
          else if (b->bld.queue[q] == Kind::Skirmisher) unitTag="SK";
          else if (b->bld.queue[q] == Kind::Hussar) unitTag="H";
          else if (b->bld.queue[q] == Kind::Dragoon) unitTag="D";
          else if (b->bld.queue[q] == Kind::Grenadier) unitTag="G";
          else if (b->bld.queue[q] == Kind::Falconet) unitTag="F";
          else if (b->bld.queue[q] == Kind::Archer) unitTag="A";
          out.push_back({qStartX + static_cast<int>(q) * qStep, SCREEN_H - 52, qWidth, 36,
                         unitTag, "X", UIAction::CancelQueue, true,
                         static_cast<int>(q), 2});
        }
        out.push_back({452, y, 96, 46, tr(ui, "[R] DEM", "[R] DECON"),         "60%",
                       UIAction::DeconstructBuild, true, -1, 1});
        out.push_back({556, y, 90, 46, "CTRL+D", "0% (4S)",
                       UIAction::SelfDestructBuild, true, -1, 2});
      } else {
        struct PendingBtn { int w; std::string l, s; UIAction act; bool en; int acc; };
        std::vector<PendingBtn> pbs;

        if (hasProd) {
          bool canAny = false;
          bool hasHall = false, hasBar = false;
          for (int id : ui.sel) {
            if (const Entity* e = w.get(id)) {
              if (e->alive && e->team == 0 && e->bld.progress >= 1.f &&
                  !e->bld.deconstructing && !e->bld.selfDestructing) {
                if (e->kind == Kind::Hall) { hasHall = true; canAny = canAny || w.canAfford(0, stats(Kind::Worker).cost); }
                if (e->kind == Kind::Barracks) { hasBar = true; canAny = canAny || w.canAfford(0, stats(Kind::Archer).cost); }
              }
            }
          }
          std::string lbl = tr(ui, "[Q] PRODUIRE", "[Q] TRAIN");
          std::string sub = tr(ui, "SEL. MIXTE", "MIXED SEL.");
          int bw = 172;
          if (hasHall && !hasBar) { lbl = tr(ui, "[Q] CONSTR.", "[Q] WORKER"); sub = costLabel(ui, stats(Kind::Worker).cost); bw = 152; }
          else if (hasBar && !hasHall) { lbl = "[Q] ARCHER"; sub = costLabel(ui, stats(Kind::Archer).cost); bw = 148; }
          pbs.push_back({bw, lbl, sub, UIAction::TrainUnit, canAny, 0});

          if (hasHall) {
            pbs.push_back({152, tr(ui, "[E] ECLAIR.", "[E] SCOUT"),
                           tr(ui, "45 NOURR.", "45 FOOD"),
                           UIAction::TrainScout,
                           w.canAfford(0, stats(Kind::Scout).cost), 0});

            bool hasCompletedBarracks = false;
            for (int id : w.buildingIds) {
              if (const Entity* b = w.get(id)) {
                if (b->alive && b->team == 0 && b->kind == Kind::Barracks &&
                    b->bld.progress >= 1.f && !b->bld.deconstructing) {
                  hasCompletedBarracks = true;
                  break;
                }
              }
            }
            Cost techCost{200, 0, 150};
            std::string techSub;
            if (w.teamTech[0] >= 2) {
              techSub = tr(ui, "TERMINE", "COMPLETE");
            } else if (w.teamTechResearching[0]) {
              techSub = tr(ui, "RECHERCHE...", "RESEARCHING...");
            } else if (!hasCompletedBarracks) {
              techSub = tr(ui, "REQUIS: CASERNE", "REQUIRES: BARRACKS");
            } else {
              techSub = costLabel(ui, techCost);
            }
            pbs.push_back({176, tr(ui, "[G] TECH 2", "[G] TECH 2"), techSub,
                           UIAction::AdvanceTech2,
                           w.teamTech[0] < 2 && !w.teamTechResearching[0] &&
                           hasCompletedBarracks && w.canAfford(0, techCost), 1});
          }
          if (hasBar) {
            pbs.push_back({148, tr(ui, "[E] GUER.", "[E] WARR"),
                           costLabel(ui, stats(Kind::Warrior).cost),
                           UIAction::TrainWarrior,
                           w.canAfford(0, stats(Kind::Warrior).cost), 0});
          }
        }
        if (hasSDActive) {
          pbs.push_back({198, tr(ui, "[X] STOP DESTR.", "[X] STOP DESTROY"), tr(ui, "ANNULER (4S)", "CANCEL (4S)"), UIAction::CancelSelfDestruct, true, 2});
        }
        if (hasDeconning) {
          pbs.push_back({168, tr(ui, "[X] STOP DEM.", "[X] STOP DECON"), tr(ui, "ARRETER", "STOP"), UIAction::CancelDeconstruct, true, 1});
        }
        if (hasSite) {
          pbs.push_back({156, tr(ui, "[X] ANNULER", "[X] CANCEL"), tr(ui, "REMB. 100%", "REFUND 100%"), UIAction::CancelBuild, true, 2});
        }
        if (hasDecon) {
          pbs.push_back({154, tr(ui, "[R] DEMANT.", "[R] DECON"), tr(ui, "REMB. 60%", "REFUND 60%"), UIAction::DeconstructBuild, true, 1});
        }
        if (hasSDReady && !hasSDActive) {
          pbs.push_back({116, "CTRL+D", "0% (4S)", UIAction::SelfDestructBuild, true, 2});
        }

        int totalW = 0;
        for (const auto& p : pbs) totalW += p.w;
        int gap = 8;
        int avail = 628 - gap * std::max(0, static_cast<int>(pbs.size()) - 1);
        int nextX = 18;
        for (const auto& p : pbs) {
          int bw = (totalW > avail && totalW > 0) ? (p.w * avail / totalW) : p.w;
          out.push_back({nextX, y, bw, 46, p.l, p.s, p.act, p.en, -1, p.acc});
          nextX += bw + gap;
        }
      }
    }
  }

  return out;
}

bool hitTestButtons(const World& w, const UIState& ui, int mx, int my,
                    UIAction& outAction, int& outPayload, bool& outEnabled) {
  for (const auto& b : activeButtons(w, ui)) {
    if (b.contains(mx, my)) {
      outAction = b.action;
      outPayload = b.payload;
      outEnabled = b.enabled;
      return true;
    }
  }
  outEnabled = false;
  return false;
}

void render(SDL_Renderer* r, const World& w, const UIState& ui) {
  SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(r, 12, 16, 24, 255);
  SDL_RenderClear(r);

  drawWorld(r, w, ui);

  if (ui.screen == ScreenState::MainMenu) {
    drawMainMenu(r, ui);
  } else {
    if (ui.screen == ScreenState::Playing) drawScreenOverlays(r, ui);
    drawMinimapAndHud(r, w, ui);
    if (w.state != 0) drawEndOverlay(r, w, ui);
    if (ui.screen == ScreenState::Paused) drawPauseMenu(r, ui);
  }

  auto btns = activeButtons(w, ui);
  for (const auto& b : btns) {
    drawButton(r, b, ui.mx, ui.my);
    if (b.action == UIAction::CancelQueue && b.payload == 0 && ui.sel.size() == 1) {
      if (const Entity* prod = w.get(ui.sel[0])) {
        if (!prod->bld.queue.empty()) {
          float trainTime=stats(prod->bld.queue[0]).time;
          if(prod->kind==Kind::Barracks&&prod->bld.tier>=2)trainTime*=0.8f;
          float ratio = std::clamp(prod->bld.trainTimer / trainTime, 0.f, 1.f);
          Draw::rect(r, b.x + 2, b.y + b.h - 4, static_cast<int>((b.w - 4) * ratio), 3, 95, 220, 255);
        }
      }
    }
  }
}

}  // namespace Renderer