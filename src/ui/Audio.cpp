#include "ui/Audio.h"
#include "core/Balance.h"
#include "sim/Game.h"

#include <SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

constexpr int SAMPLE_RATE = 44100;
constexpr float SR = static_cast<float>(SAMPLE_RATE);
constexpr float TWO_PI = 6.2831853f;
constexpr float HALF_PI = 1.5707963f;
constexpr size_t MAX_VOICES = 24;
constexpr size_t SFX_COUNT = static_cast<size_t>(SfxType::Count);

struct Voice {
  size_t sfx = 0;
  float pos = 0.f;
  float rate = 1.f;
  float gain = 1.f;
  float pan = 0.f;
  bool worldSpace = false;
};

struct AudioEngine {
  SDL_AudioDeviceID device = 0;
  bool ready = false;
  bool muted = false;
  bool paused = false;
  float masterVolume = 0.65f;
  uint32_t rng = 0xA53C9E21u;

  std::array<std::vector<float>, SFX_COUNT> banks;
  std::array<uint32_t, SFX_COUNT> lastPlay{};
  std::array<bool, SFX_COUNT> hasPlayed{};
  std::vector<Voice> voices;
};

AudioEngine g;

float nextNoise(uint32_t& state) {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return static_cast<float>(state & 0xFFFFu) / 32767.5f - 1.f;
}

float randRange(float lo, float hi) {
  float t = (nextNoise(g.rng) + 1.f) * 0.5f;
  return lo + (hi - lo) * t;
}

float waveSine(float phase) { return std::sin(TWO_PI * phase); }

float waveTri(float phase) {
  float f = phase - std::floor(phase);
  return 4.f * std::abs(f - 0.5f) - 1.f;
}

float waveSaw(float phase) {
  float f = phase - std::floor(phase);
  return 2.f * f - 1.f;
}

struct OnePoleLP {
  float y = 0.f;
  float process(float x, float cutoffHz) {
    float a = std::clamp(TWO_PI * cutoffHz / SR, 0.f, 1.f);
    y += a * (x - y);
    return y;
  }
};

struct OnePoleHP {
  float lp = 0.f;
  float process(float x, float cutoffHz) {
    float a = std::clamp(TWO_PI * cutoffHz / SR, 0.f, 1.f);
    lp += a * (x - lp);
    return x - lp;
  }
};

std::vector<float> makeBuf(float durationSec) {
  size_t n = std::max<size_t>(1, static_cast<size_t>(durationSec * SR));
  return std::vector<float>(n, 0.f);
}

void fadeEdges(std::vector<float>& buf, float attackMs = 2.f, float releaseMs = 6.f) {
  size_t att = std::min(buf.size(), static_cast<size_t>(attackMs * 0.001f * SR));
  size_t rel = std::min(buf.size(), static_cast<size_t>(releaseMs * 0.001f * SR));
  for (size_t i = 0; i < att; i++) {
    buf[i] *= static_cast<float>(i) / static_cast<float>(att);
  }
  for (size_t i = 0; i < rel; i++) {
    size_t idx = buf.size() - 1 - i;
    buf[idx] *= static_cast<float>(i) / static_cast<float>(rel);
  }
}

void addTone(std::vector<float>& buf, float startSec, float durSec,
             float f0, float f1, float amp, int waveType, float decay = 5.5f, float lpHz = 0.f) {
  size_t start = static_cast<size_t>(startSec * SR);
  size_t count = static_cast<size_t>(durSec * SR);
  float phase = 0.f;
  OnePoleLP lp;
  for (size_t i = 0; i < count && start + i < buf.size(); i++) {
    float t = static_cast<float>(i) / static_cast<float>(count);
    float freq = f0 + (f1 - f0) * t;
    phase += freq / SR;
    float s = 0.f;
    if (waveType == 0) s = waveSine(phase);
    else if (waveType == 1) s = waveTri(phase);
    else s = waveSaw(phase);
    if (lpHz > 0.f) s = lp.process(s, lpHz);
    float env = std::min(1.f, t * 40.f) * std::exp(-t * decay);
    buf[start + i] += s * env * amp;
  }
}

void addNoise(std::vector<float>& buf, float startSec, float durSec,
              float amp, float decay, float lpHz, float hpHz, uint32_t seed) {
  size_t start = static_cast<size_t>(startSec * SR);
  size_t count = static_cast<size_t>(durSec * SR);
  OnePoleLP lp;
  OnePoleHP hp;
  for (size_t i = 0; i < count && start + i < buf.size(); i++) {
    float t = static_cast<float>(i) / static_cast<float>(count);
    float s = nextNoise(seed);
    if (hpHz > 0.f) s = hp.process(s, hpHz);
    if (lpHz > 0.f) s = lp.process(s, lpHz);
    float env = std::min(1.f, t * 50.f) * std::exp(-t * decay);
    buf[start + i] += s * env * amp;
  }
}

void bakeAll() {
  auto slot = [](SfxType t) -> std::vector<float>& {
    return g.banks[static_cast<size_t>(t)];
  };

  // UI & Sélection
  {
    auto& b = slot(SfxType::UIButton);
    b = makeBuf(0.042f);
    addTone(b, 0.f, 0.042f, 700.f, 470.f, 0.28f, 0, 9.f);
    fadeEdges(b, 1.5f, 5.f);
  }
  {
    auto& b = slot(SfxType::Select);
    b = makeBuf(0.052f);
    addTone(b, 0.f, 0.050f, 820.f, 540.f, 0.26f, 0, 8.f);
    addNoise(b, 0.f, 0.015f, 0.08f, 12.f, 3500.f, 1200.f, 11u);
    fadeEdges(b, 1.f, 5.f);
  }
  {
    auto& b = slot(SfxType::PauseToggle);
    b = makeBuf(0.065f);
    addTone(b, 0.f, 0.065f, 520.f, 370.f, 0.24f, 0, 7.f);
    fadeEdges(b, 2.f, 8.f);
  }
  {
    auto& b = slot(SfxType::GroupAssign);
    b = makeBuf(0.11f);
    addTone(b, 0.f,   0.055f, 520.f, 580.f, 0.25f, 1, 6.f);
    addTone(b, 0.045f, 0.065f, 740.f, 780.f, 0.28f, 0, 6.f);
    fadeEdges(b);
  }
  {
    auto& b = slot(SfxType::GroupClear);
    b = makeBuf(0.09f);
    addTone(b, 0.f, 0.085f, 480.f, 250.f, 0.26f, 1, 7.f);
    fadeEdges(b);
  }
  {
    auto& b = slot(SfxType::IdleWorker);
    b = makeBuf(0.16f);
    addTone(b, 0.f, 0.15f, 880.f, 1046.f, 0.24f, 0, 6.5f);
    addTone(b, 0.02f, 0.13f, 1320.f, 1320.f, 0.10f, 0, 8.f);
    fadeEdges(b);
  }
  {
    auto& b = slot(SfxType::Error);
    b = makeBuf(0.18f);
    addTone(b, 0.f,    0.07f, 195.f, 175.f, 0.34f, 1, 5.f, 900.f);
    addTone(b, 0.085f, 0.09f, 150.f, 132.f, 0.36f, 1, 5.f, 850.f);
    fadeEdges(b, 2.f, 10.f);
  }

  // Ordres
  {
    auto& b = slot(SfxType::OrderMove);
    b = makeBuf(0.09f);
    addTone(b, 0.f,    0.05f, 420.f, 520.f, 0.22f, 0, 7.f);
    addTone(b, 0.032f, 0.055f, 560.f, 600.f, 0.18f, 1, 8.f);
    fadeEdges(b);
  }
  {
    auto& b = slot(SfxType::OrderAttackMove);
    b = makeBuf(0.12f);
    addTone(b, 0.f,    0.055f, 340.f, 250.f, 0.28f, 1, 6.f, 1600.f);
    addTone(b, 0.048f, 0.068f, 290.f, 185.f, 0.26f, 2, 7.f, 1100.f);
    fadeEdges(b);
  }
  {
    auto& b = slot(SfxType::OrderAttack);
    b = makeBuf(0.095f);
    addTone(b, 0.f, 0.09f, 300.f, 150.f, 0.30f, 1, 7.f, 1400.f);
    addNoise(b, 0.f, 0.035f, 0.14f, 10.f, 2600.f, 700.f, 29u);
    fadeEdges(b);
  }
  {
    auto& b = slot(SfxType::OrderGather);
    b = makeBuf(0.085f);
    addTone(b, 0.f, 0.08f, 360.f, 490.f, 0.23f, 1, 7.5f, 1800.f);
    fadeEdges(b);
  }
  {
    auto& b = slot(SfxType::OrderBuild);
    b = makeBuf(0.08f);
    addTone(b, 0.f, 0.065f, 620.f, 270.f, 0.25f, 1, 8.5f, 1800.f);
    addNoise(b, 0.f, 0.025f, 0.16f, 12.f, 2200.f, 500.f, 43u);
    fadeEdges(b);
  }
  {
    auto& b = slot(SfxType::OrderRally);
    b = makeBuf(0.13f);
    addTone(b, 0.f,    0.07f, 659.f, 659.f, 0.20f, 0, 6.f);
    addTone(b, 0.045f, 0.08f, 880.f, 920.f, 0.22f, 0, 6.f);
    fadeEdges(b);
  }

  // Économie & Production
  {
    auto& b = slot(SfxType::PlaceBuilding);
    b = makeBuf(0.14f);
    addTone(b, 0.f, 0.12f, 180.f, 68.f, 0.42f, 0, 7.f);
    addNoise(b, 0.f, 0.07f, 0.26f, 9.f, 950.f, 0.f, 71u);
    fadeEdges(b, 1.5f, 12.f);
  }
  {
    auto& b = slot(SfxType::BuildComplete);
    b = makeBuf(0.36f);
    addTone(b, 0.f,    0.16f, 523.f, 523.f, 0.22f, 1, 4.5f, 2200.f);
    addTone(b, 0.075f, 0.18f, 659.f, 659.f, 0.22f, 1, 4.5f, 2400.f);
    addTone(b, 0.15f,  0.21f, 784.f, 784.f, 0.26f, 0, 4.0f);
    fadeEdges(b, 2.f, 18.f);
  }
  {
    auto& b = slot(SfxType::TrainStart);
    b = makeBuf(0.09f);
    addTone(b, 0.f, 0.085f, 410.f, 650.f, 0.25f, 0, 6.5f);
    fadeEdges(b);
  }
  {
    auto& b = slot(SfxType::TrainCancel);
    b = makeBuf(0.10f);
    addTone(b, 0.f, 0.095f, 580.f, 330.f, 0.25f, 0, 6.5f);
    fadeEdges(b);
  }
  {
    auto& b = slot(SfxType::UnitReadyWorker);
    b = makeBuf(0.26f);
    addTone(b, 0.f,    0.13f, 659.f, 659.f, 0.22f, 0, 5.5f);
    addTone(b, 0.085f, 0.17f, 988.f, 988.f, 0.20f, 0, 5.5f);
    fadeEdges(b, 2.f, 14.f);
  }
  {
    auto& b = slot(SfxType::UnitReadyArcher);
    b = makeBuf(0.28f);
    addTone(b, 0.f,    0.13f, 587.f, 587.f, 0.20f, 2, 5.0f, 1500.f);
    addTone(b, 0.09f,  0.19f, 880.f, 880.f, 0.22f, 1, 4.5f, 1900.f);
    fadeEdges(b, 2.f, 16.f);
  }
  {
    auto& b = slot(SfxType::UnitReadyScout);
    b = makeBuf(0.24f);
    addTone(b, 0.f,    0.09f, 523.f, 659.f, 0.22f, 1, 6.0f, 2000.f);
    addTone(b, 0.065f, 0.14f, 784.f, 1046.f, 0.24f, 0, 5.5f);
    fadeEdges(b, 2.f, 14.f);
  }
  {
    auto& b = slot(SfxType::UnitReadyWarrior);
    b = makeBuf(0.30f);
    addTone(b, 0.f,    0.15f, 220.f, 220.f, 0.28f, 2, 4.2f, 950.f);
    addTone(b, 0.09f,  0.21f, 330.f, 330.f, 0.28f, 1, 3.8f, 1200.f);
    addNoise(b, 0.f,   0.04f, 0.12f, 14.f, 2800.f, 900.f, 157u);
    fadeEdges(b, 2.f, 18.f);
  }
  {
    auto& b=slot(SfxType::UnitReadyMilitia); b=makeBuf(0.25f);addTone(b,0.f,0.16f,330.f,330.f,0.20f,1,5.f);fadeEdges(b,2.f,16.f);
  }
  {
    auto& b=slot(SfxType::UpgradeStart); b=makeBuf(0.45f);addTone(b,0.f,0.22f,440.f,660.f,0.25f,0,5.f);addTone(b,0.18f,0.27f,660.f,880.f,0.22f,1,4.f);fadeEdges(b,3.f,20.f);
  }
  {
    auto& b=slot(SfxType::TechComplete); b=makeBuf(0.55f);addTone(b,0.f,0.18f,523.f,523.f,0.30f,0,5.f);addTone(b,0.16f,0.20f,659.f,659.f,0.28f,1,5.f);addTone(b,0.32f,0.23f,784.f,784.f,0.26f,0,5.f);fadeEdges(b,3.f,25.f);
  }
  {
    auto& b = slot(SfxType::GatherTick);
    b = makeBuf(0.06f);
    addTone(b, 0.f, 0.045f, 240.f, 115.f, 0.24f, 0, 10.f);
    addNoise(b, 0.f, 0.035f, 0.18f, 14.f, 1600.f, 300.f, 97u);
    fadeEdges(b, 1.f, 6.f);
  }

  // Combat & Alertes
  {
    auto& b = slot(SfxType::ArrowShot);
    b = makeBuf(0.09f);
    addTone(b, 0.f, 0.06f, 310.f, 125.f, 0.26f, 1, 9.f, 1900.f);
    addNoise(b, 0.f, 0.065f, 0.20f, 10.f, 3200.f, 1100.f, 131u);
    fadeEdges(b, 1.f, 8.f);
  }
  {
    auto& b = slot(SfxType::MeleeHit);
    b = makeBuf(0.085f);
    addTone(b, 0.f, 0.055f, 520.f, 160.f, 0.24f, 2, 11.f, 1600.f);
    addNoise(b, 0.f, 0.05f, 0.26f, 12.f, 3800.f, 1200.f, 149u);
    fadeEdges(b, 1.f, 8.f);
  }
  {
    auto& b = slot(SfxType::HallCannon);
    b = makeBuf(0.34f);
    addTone(b, 0.f, 0.26f, 155.f, 36.f, 0.56f, 0, 5.2f);
    addNoise(b, 0.f, 0.30f, 0.42f, 6.2f, 680.f, 0.f, 179u);
    addNoise(b, 0.f, 0.05f, 0.24f, 11.f, 2200.f, 400.f, 211u);
    fadeEdges(b, 1.5f, 25.f);
  }
  {
    auto& b=slot(SfxType::TowerShot); b=makeBuf(0.18f);addTone(b,0.f,0.11f,280.f,90.f,0.32f,1,8.f);addNoise(b,0.f,0.12f,0.20f,10.f,1800.f,500.f,187u);fadeEdges(b,1.f,12.f);
  }
  {
    auto& b = slot(SfxType::UnderAttack);
    b = makeBuf(0.46f);
    addTone(b, 0.f,    0.20f, 523.f, 500.f, 0.28f, 1, 3.5f, 1500.f);
    addTone(b, 0.19f,  0.25f, 415.f, 392.f, 0.30f, 1, 3.2f, 1400.f);
    fadeEdges(b, 3.f, 24.f);
  }

  // Fin de partie
  {
    auto& b = slot(SfxType::Victory);
    b = makeBuf(0.78f);
    addTone(b, 0.00f, 0.20f, 523.f, 523.f, 0.24f, 1, 3.5f, 2300.f);
    addTone(b, 0.12f, 0.22f, 659.f, 659.f, 0.24f, 1, 3.5f, 2400.f);
    addTone(b, 0.24f, 0.24f, 784.f, 784.f, 0.25f, 1, 3.2f, 2600.f);
    addTone(b, 0.36f, 0.42f, 1046.f, 1046.f, 0.28f, 0, 2.8f);
    addTone(b, 0.36f, 0.42f, 523.f, 523.f, 0.16f, 1, 2.8f, 1600.f);
    fadeEdges(b, 3.f, 45.f);
  }
  {
    auto& b = slot(SfxType::Defeat);
    b = makeBuf(0.80f);
    addTone(b, 0.00f, 0.22f, 311.f, 304.f, 0.26f, 1, 3.0f, 1300.f);
    addTone(b, 0.18f, 0.22f, 294.f, 286.f, 0.26f, 1, 3.0f, 1200.f);
    addTone(b, 0.36f, 0.22f, 262.f, 252.f, 0.26f, 1, 3.0f, 1100.f);
    addTone(b, 0.50f, 0.30f, 196.f, 185.f, 0.30f, 1, 2.5f, 900.f);
    fadeEdges(b, 3.f, 45.f);
  }
}

uint32_t cooldownMsFor(SfxType t) {
  switch (t) {
    case SfxType::Select:          return 45u;
    case SfxType::OrderMove:
    case SfxType::OrderAttackMove:
    case SfxType::OrderAttack:
    case SfxType::OrderGather:
    case SfxType::OrderBuild:
    case SfxType::OrderRally:      return 55u;
    case SfxType::Error:           return 180u;
    case SfxType::ArrowShot:
    case SfxType::MeleeHit:        return 65u;
    case SfxType::HallCannon:      return 140u;
    case SfxType::GatherTick:      return 240u;
    case SfxType::UnderAttack:     return 7000u;
    case SfxType::BuildComplete:
    case SfxType::UnitReadyWorker:
    case SfxType::UnitReadyArcher:
    case SfxType::UnitReadyScout:
    case SfxType::UnitReadyWarrior: return 180u;
    default:                       return 35u;
  }
}

float pitchJitterFor(SfxType t) {
  switch (t) {
    case SfxType::ArrowShot:
    case SfxType::MeleeHit:
    case SfxType::HallCannon:
    case SfxType::GatherTick:
      return randRange(0.95f, 1.05f);
    case SfxType::Select:
    case SfxType::OrderMove:
    case SfxType::OrderAttackMove:
    case SfxType::OrderAttack:
    case SfxType::OrderGather:
    case SfxType::OrderBuild:
      return randRange(0.98f, 1.02f);
    default:
      return 1.f;
  }
}

bool isWorldSpaceVoice(SfxType t) {
  return t == SfxType::ArrowShot || t == SfxType::MeleeHit ||
         t == SfxType::HallCannon || t == SfxType::GatherTick;
}

void audioCallback(void*, Uint8* stream, int len) {
  float* out = reinterpret_cast<float*>(stream);
  int frames = len / static_cast<int>(sizeof(float) * 2);
  std::fill(out, out + frames * 2, 0.f);

  const float master = g.muted ? 0.f : g.masterVolume;

  size_t write = 0;
  for (size_t vIdx = 0; vIdx < g.voices.size(); vIdx++) {
    Voice& v = g.voices[vIdx];
    const auto& buf = g.banks[v.sfx];
    if (buf.size() < 2) continue;

    float pauseDuck = (g.paused && v.worldSpace) ? 0.2f : 1.f;
    float p = std::clamp(v.pan, -1.f, 1.f);
    float ang = (p + 1.f) * 0.5f * HALF_PI;
    float gl = std::cos(ang) * v.gain * pauseDuck;
    float gr = std::sin(ang) * v.gain * pauseDuck;

    for (int i = 0; i < frames; i++) {
      size_t idx = static_cast<size_t>(v.pos);
      if (idx + 1 >= buf.size()) break;
      float frac = v.pos - static_cast<float>(idx);
      float s = buf[idx] + (buf[idx + 1] - buf[idx]) * frac;
      out[i * 2]     += s * gl;
      out[i * 2 + 1] += s * gr;
      v.pos += v.rate;
    }

    if (static_cast<size_t>(v.pos) + 1 < buf.size()) {
      g.voices[write++] = v;
    }
  }
  g.voices.resize(write);

  if (master <= 0.0001f) {
    std::fill(out, out + frames * 2, 0.f);
    return;
  }

  for (int i = 0; i < frames * 2; i++) {
    out[i] = std::tanh(out[i] * master * 1.15f);
  }
}

void pushVoice(SfxType type, float gain, float pitchMult, float pan) {
  if (!g.ready) return;
  size_t idx = static_cast<size_t>(type);
  if (idx >= SFX_COUNT || g.banks[idx].size() < 2) return;

  uint32_t now = SDL_GetTicks();
  if (g.hasPlayed[idx] && now - g.lastPlay[idx] < cooldownMsFor(type)) return;
  g.hasPlayed[idx] = true;
  g.lastPlay[idx] = now;

  Voice v;
  v.sfx = idx;
  v.pos = 0.f;
  v.rate = std::clamp(pitchMult * pitchJitterFor(type), 0.5f, 2.0f);
  v.gain = std::clamp(gain, 0.f, 1.5f);
  v.pan = std::clamp(pan, -1.f, 1.f);
  v.worldSpace = isWorldSpaceVoice(type);

  SDL_LockAudioDevice(g.device);
  if (g.voices.size() < MAX_VOICES) {
    g.voices.push_back(v);
  } else {
    size_t weakest = 0;
    float weakestEnergy = 1e9f;
    for (size_t i = 0; i < g.voices.size(); i++) {
      const Voice& cur = g.voices[i];
      float rem = 1.f - cur.pos / static_cast<float>(g.banks[cur.sfx].size());
      float e = std::max(0.f, rem) * cur.gain;
      if (e < weakestEnergy) {
        weakestEnergy = e;
        weakest = i;
      }
    }
    if (v.gain >= weakestEnergy) g.voices[weakest] = v;
  }
  SDL_UnlockAudioDevice(g.device);
}

}  // namespace

namespace Audio {

bool init() {
  if (g.ready) return true;
  if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return false;

  bakeAll();
  g.lastPlay.fill(0u);
  g.hasPlayed.fill(false);
  g.voices.clear();
  g.voices.reserve(MAX_VOICES);

  SDL_AudioSpec want{};
  want.freq = SAMPLE_RATE;
  want.format = AUDIO_F32SYS;
  want.channels = 2;
  want.samples = 512;
  want.callback = audioCallback;

  SDL_AudioSpec got{};
  g.device = SDL_OpenAudioDevice(nullptr, 0, &want, &got, 0);
  if (g.device == 0) return false;

  g.ready = true;
  SDL_PauseAudioDevice(g.device, 0);
  return true;
}

void shutdown() {
  if (!g.ready) return;
  SDL_CloseAudioDevice(g.device);
  g.device = 0;
  g.ready = false;
  g.voices.clear();
  SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void play(SfxType type, float gain, float pitchMult, float pan) {
  pushVoice(type, gain, pitchMult, pan);
}

void flushWorld(World& w, Vec2 cam, float zoom, bool paused) {
  if (g.ready) {
    SDL_LockAudioDevice(g.device);
    g.paused = paused;
    SDL_UnlockAudioDevice(g.device);
  }

  if (w.sfx.empty()) return;

  const float viewW = Balance::SCREEN_W / std::max(zoom, 0.1f);
  const float viewH = Balance::SCREEN_H / std::max(zoom, 0.1f);
  const Vec2 center{cam.x + viewW * 0.5f, cam.y + viewH * 0.5f};
  const float halfDiag = std::sqrt(viewW * viewW + viewH * viewH) * 0.5f;
  const float zoomGain = std::clamp(0.75f + 0.25f * zoom, 0.72f, 1.08f);

  for (const SfxEvent& ev : w.sfx) {
    if (!ev.worldSpace) {
      if (ev.team == 0 || ev.team == -1) pushVoice(ev.type, 1.f, 1.f, 0.f);
      continue;
    }

    float dx = ev.pos.x - center.x;
    float dy = ev.pos.y - center.y;
    float pan = std::clamp(dx / (viewW * 0.55f), -1.f, 1.f);
    float dNorm = std::sqrt(dx * dx + dy * dy) / std::max(halfDiag, 1.f);

    // Alertes/notifications alliées : toujours audibles même hors champ
    if (ev.type == SfxType::UnderAttack) {
      if (ev.team == 0) pushVoice(ev.type, 0.92f, 1.f, pan * 0.45f);
      continue;
    }
    if (ev.type == SfxType::BuildComplete ||
        ev.type == SfxType::UpgradeStart ||
        ev.type == SfxType::TechComplete ||
        ev.type == SfxType::UnitReadyWorker ||
        ev.type == SfxType::UnitReadyMilitia ||
        ev.type == SfxType::UnitReadyArcher ||
        ev.type == SfxType::UnitReadyScout ||
        ev.type == SfxType::UnitReadyWarrior ||
        ev.type == SfxType::PlaceBuilding) {
      if (ev.team == 0) {
        float gDist = std::clamp(1.f - dNorm * 0.25f, 0.65f, 1.f);
        pushVoice(ev.type, gDist, 1.f, pan * 0.5f);
      }
      continue;
    }

    // Sons du monde (combat / récolte) : filtrés par brouillard et distance
    int tx = std::clamp(Balance::tileOf(ev.pos.x), 0, Balance::MAP_W - 1);
    int ty = std::clamp(Balance::tileOf(ev.pos.y), 0, Balance::MAP_H - 1);
    if (!w.visible[ty * Balance::MAP_W + tx]) continue;

    if (ev.type == SfxType::GatherTick) {
      if (zoom < 0.7f || dNorm > 0.95f) continue;
      float gDist = (1.f - dNorm * 0.65f) * 0.16f * zoomGain;
      pushVoice(ev.type, gDist, 1.f, pan);
      continue;
    }

    if (dNorm > 1.85f) continue;
    float gDist = (dNorm <= 1.f)
                      ? (1.f - dNorm * 0.35f)
                      : std::max(0.f, 0.65f * (1.f - (dNorm - 1.f) / 0.85f));
    float baseGain = (ev.type == SfxType::HallCannon) ? 0.90f : 0.55f;
    pushVoice(ev.type, baseGain * gDist * zoomGain, 1.f, pan);
  }

  w.sfx.clear();
}

void setMuted(bool muted) {
  if (!g.ready) { g.muted = muted; return; }
  SDL_LockAudioDevice(g.device);
  g.muted = muted;
  SDL_UnlockAudioDevice(g.device);
}

bool isMuted() { return g.muted; }

void toggleMute() { setMuted(!g.muted); }

void setVolume(float v) {
  v = std::clamp(v, 0.f, 1.f);
  if (!g.ready) { g.masterVolume = v; return; }
  SDL_LockAudioDevice(g.device);
  g.masterVolume = v;
  SDL_UnlockAudioDevice(g.device);
}

float volume() { return g.masterVolume; }

void stepVolume(float delta) {
  float nv = std::clamp(g.masterVolume + delta, 0.f, 1.f);
  setVolume(nv);
  if (nv > 0.001f && g.muted) setMuted(false);
}

}  // namespace Audio