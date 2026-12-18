#pragma once

#include "core/Types.h"

struct World;

namespace Audio {
bool init();
void shutdown();

void play(SfxType type, float gain = 1.f, float pitchMult = 1.f, float pan = 0.f);
void flushWorld(World& w, Vec2 cam, float zoom, bool paused);

void setMuted(bool muted);
bool isMuted();
void toggleMute();

void setVolume(float v);
float volume();
void stepVolume(float delta);
}  // namespace Audio