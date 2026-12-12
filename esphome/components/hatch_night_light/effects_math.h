#pragma once

// The night light's moving lights besides the rainbow: a candle, the ocean and breathing (and, by number only, the
// light that follows the sound: its arithmetic is in sound_follow.h, since it depends on more than the time). Arithmetic with no ESPHome
// dependencies: tested on the host (tests/host/hatch_night_light/effects_test.cpp).
//
// Each is a function of the time since it began: the same time and seed always give the same light. What comes out
// is a colour (each channel's share of its own light, 0..1) and a brightness, on the light's own scale (the
// original firmware's "intensity", which the curve squares): the brightness never goes above the one that is set.
// No trigonometry: the swells are eased triangles, the candle is two layers of smoothed noise.

#include <cstdint>

namespace esphome::hatch_night_light::effects {

enum Kind : uint8_t {
  NONE = 0,
  RAINBOW = 1,
  CANDLE = 2,
  OCEAN = 3,
  BREATHING = 4,
  SOUND = 5,
  AURORA = 6,
  SUNSET = 7,
  TWINKLE = 8,
  SKIN_TO_SKIN = 9,
  SILENT_DRIFT = 10,
  COASTAL_MIST = 11,
  INFANT_MASSAGE = 12,
  MORNING_DEW = 13,
  MORNING_GLORY = 14,
  AMETHYST = 15,
  CHERRY_BLOSSOM = 16,
};
inline constexpr uint8_t KIND_COUNT = 17;
// As the "Light Effect" select shows them, in the order of Kind.
inline constexpr const char *const NAMES[KIND_COUNT] = {
    "None",       "Rainbow",       "Candle",        "Ocean",         "Breathing",   "With the sound",
    "Aurora",     "Sunset",        "Twinkle",       "Skin to Skin",  "Silent Drift", "Coastal Mist",
    "Infant Massage", "Morning Dew", "Morning Glory", "Amethyst",      "Cherry Blossom",
};

struct Frame {
  float colour[4];  // red, green, blue, white: each channel's share of its own light
  float brightness;
};

// 0..1, the same for the same numbers.
inline float hash01(uint32_t seed, uint32_t n) {
  uint32_t h = seed ^ (n * 0x9E3779B9u);
  h ^= h >> 16;
  h *= 0x7FEB352Du;
  h ^= h >> 15;
  h *= 0x846CA68Bu;
  h ^= h >> 16;
  return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
}
// Eases in and out between 0 and 1.
inline float smooth(float x) { return x * x * (3.0f - 2.0f * x); }
// A random level at every `period`, with an eased way from each to the next.
inline float noise(uint32_t ms, uint32_t period, uint32_t seed) {
  const uint32_t knot = ms / period;
  const float a = hash01(seed, knot), b = hash01(seed, knot + 1);
  return a + (b - a) * smooth(static_cast<float>(ms % period) / static_cast<float>(period));
}
// 0 at the start of each `period`, up to 1 at its middle and down again, eased at both ends.
inline float swell(uint32_t ms, uint32_t period) {
  const uint32_t t = ms % period, half = period / 2;
  return smooth(static_cast<float>(t < half ? t : period - t) / static_cast<float>(half));
}

// ---- Candle: warm amber that dips, now and then, a little towards red ----
inline constexpr float CANDLE_DEPTH = 0.20f;                         // the deepest dip, as a share of the brightness
inline constexpr uint32_t CANDLE_SLOW_MS = 450, CANDLE_QUICK_MS = 220;
inline constexpr float CANDLE_COLOUR[4] = {1.0f, 0.40f, 0.0f, 0.06f};
inline Frame candle(uint32_t ms, float brightness, uint32_t seed) {
  const float n = 0.65f * noise(ms, CANDLE_SLOW_MS, seed) + 0.35f * noise(ms, CANDLE_QUICK_MS, seed ^ 0xA5A5A5A5u);
  const float dip = n * n;  // mostly near the top, a deeper dip now and then
  return {{CANDLE_COLOUR[0], CANDLE_COLOUR[1] * (1.0f - 0.30f * dip), 0.0f, CANDLE_COLOUR[3] * (1.0f - 0.50f * dip)},
          brightness * (1.0f - CANDLE_DEPTH * dip)};
}

// ---- Ocean: deep blue to teal to a soft green and back, with a slow swell ----
inline constexpr float OCEAN_PALETTE[3][4] = {{0.0f, 0.10f, 1.0f, 0.0f}, {0.0f, 0.75f, 0.70f, 0.0f}, {0.10f, 1.0f, 0.30f, 0.06f}};
inline constexpr uint32_t OCEAN_DRIFT_MS = 50000, OCEAN_SWELL_MS = 10000, OCEAN_LONG_SWELL_MS = 27000;
inline constexpr float OCEAN_DEPTH = 0.30f;
inline Frame ocean(uint32_t ms, float brightness, uint32_t seed) {
  // The seed says where on the way it begins.
  const uint32_t at = ms + seed % OCEAN_DRIFT_MS, long_at = ms + (seed >> 8) % OCEAN_LONG_SWELL_MS;
  const float place = 2.0f * swell(at, OCEAN_DRIFT_MS);  // 0 blue, 1 teal, 2 green
  const float *from = OCEAN_PALETTE[place < 1.0f ? 0 : 1], *to = OCEAN_PALETTE[place < 1.0f ? 1 : 2];
  const float share = place < 1.0f ? place : place - 1.0f;
  Frame f;
  for (int i = 0; i < 4; i++)
    f.colour[i] = from[i] + (to[i] - from[i]) * share;
  const float down = 0.75f * (1.0f - swell(ms + OCEAN_SWELL_MS / 2, OCEAN_SWELL_MS)) + 0.25f * (1.0f - swell(long_at, OCEAN_LONG_SWELL_MS));
  f.brightness = brightness * (1.0f - OCEAN_DEPTH * down);
  return f;
}

// ---- Breathing: the light's own colour, six breaths a minute. It begins at the top, on the way out. ----
inline constexpr uint32_t BREATH_FALL_MS = 6000, BREATH_RISE_MS = 4000, BREATH_MS = BREATH_FALL_MS + BREATH_RISE_MS;
inline constexpr float BREATH_FLOOR = 0.15f;  // of the brightness that is set
inline Frame breathing(uint32_t ms, const float base[4], float brightness) {
  const uint32_t t = ms % BREATH_MS;
  const float up = t < BREATH_FALL_MS ? 1.0f - smooth(static_cast<float>(t) / BREATH_FALL_MS)
                                      : smooth(static_cast<float>(t - BREATH_FALL_MS) / BREATH_RISE_MS);
  return {{base[0], base[1], base[2], base[3]}, brightness * (BREATH_FLOOR + (1.0f - BREATH_FLOOR) * up)};
}

// Along three colours and back, eased: 0 the first, 1 the second, 2 the third.
inline void drift(const float palette[3][4], float place, float out[4]) {
  const float *from = palette[place < 1.0f ? 0 : 1], *to = palette[place < 1.0f ? 1 : 2];
  const float share = place < 1.0f ? place : place - 1.0f;
  for (int i = 0; i < 4; i++)
    out[i] = from[i] + (to[i] - from[i]) * share;
}

// ---- Aurora: green to teal to violet and back, with a soft shimmer ----
inline constexpr float AURORA_PALETTE[3][4] = {{0.0f, 1.0f, 0.25f, 0.0f}, {0.0f, 0.70f, 0.85f, 0.0f}, {0.55f, 0.10f, 1.0f, 0.0f}};
inline constexpr uint32_t AURORA_DRIFT_MS = 36000, AURORA_SHIMMER_MS = 2600;
inline constexpr float AURORA_DEPTH = 0.25f;
inline Frame aurora(uint32_t ms, float brightness, uint32_t seed) {
  Frame f;
  drift(AURORA_PALETTE, 2.0f * swell(ms + seed % AURORA_DRIFT_MS, AURORA_DRIFT_MS), f.colour);
  f.brightness = brightness * (1.0f - AURORA_DEPTH * noise(ms, AURORA_SHIMMER_MS, seed));
  return f;
}

// ---- Sunset: orange to pink to purple and back, with a slow swell ----
inline constexpr float SUNSET_PALETTE[3][4] = {{1.0f, 0.35f, 0.0f, 0.05f}, {1.0f, 0.10f, 0.35f, 0.0f}, {0.55f, 0.0f, 0.85f, 0.0f}};
inline constexpr uint32_t SUNSET_DRIFT_MS = 44000, SUNSET_SWELL_MS = 14000;
inline constexpr float SUNSET_DEPTH = 0.20f;
inline Frame sunset(uint32_t ms, float brightness, uint32_t seed) {
  Frame f;
  drift(SUNSET_PALETTE, 2.0f * swell(ms + seed % SUNSET_DRIFT_MS, SUNSET_DRIFT_MS), f.colour);
  f.brightness = brightness * (1.0f - SUNSET_DEPTH * (1.0f - swell(ms + SUNSET_SWELL_MS / 2, SUNSET_SWELL_MS)));
  return f;
}

// ---- Twinkle: the light's own colour with a soft, uneven shimmer and a brighter glint now and then ----
inline constexpr uint32_t TWINKLE_SLOW_MS = 700, TWINKLE_QUICK_MS = 310, TWINKLE_GLINT_MS = 1900;
inline constexpr float TWINKLE_FLOOR = 0.55f;  // of the brightness that is set
inline Frame twinkle(uint32_t ms, const float base[4], float brightness, uint32_t seed) {
  const float shimmer = 0.6f * noise(ms, TWINKLE_SLOW_MS, seed) + 0.4f * noise(ms, TWINKLE_QUICK_MS, seed ^ 0xA5A5A5A5u);
  const float chance = noise(ms, TWINKLE_GLINT_MS, seed ^ 0x5BD1E995u);
  const float glint = chance > 0.75f ? smooth((chance - 0.75f) * 4.0f) : 0.0f;
  const float up = 0.85f * shimmer + 0.5f * glint;   // a glint on a bright moment reaches the brightness that is set
  return {{base[0], base[1], base[2], base[3]}, brightness * (TWINKLE_FLOOR + (1.0f - TWINKLE_FLOOR) * (up < 1.0f ? up : 1.0f))};
}

// Shared helper for 3-colour drifting presets with a slow brightness swell.
inline Frame palette_drift(uint32_t ms, float brightness, uint32_t seed, const float palette[3][4],
                           uint32_t drift_ms, uint32_t swell_ms, float depth) {
  Frame f;
  drift(palette, 2.0f * swell(ms + seed % drift_ms, drift_ms), f.colour);
  f.brightness = brightness * (1.0f - depth * (1.0f - swell(ms + swell_ms / 2, swell_ms)));
  return f;
}

inline constexpr float SKIN_TO_SKIN_PALETTE[3][4] = {{1.0f, 0.42f, 0.12f, 0.10f}, {1.0f, 0.55f, 0.22f, 0.16f}, {0.95f, 0.30f, 0.08f, 0.05f}};
inline constexpr float SILENT_DRIFT_PALETTE[3][4] = {{1.0f, 0.02f, 0.0f, 0.0f}, {0.90f, 0.10f, 0.0f, 0.0f}, {0.70f, 0.0f, 0.02f, 0.0f}};
inline constexpr float COASTAL_MIST_PALETTE[3][4] = {{0.15f, 0.85f, 0.90f, 0.15f}, {0.45f, 0.95f, 0.85f, 0.25f}, {0.10f, 0.65f, 0.95f, 0.10f}};
inline constexpr float INFANT_MASSAGE_PALETTE[3][4] = {{1.0f, 0.12f, 0.55f, 0.05f}, {0.95f, 0.25f, 0.70f, 0.10f}, {0.85f, 0.08f, 0.42f, 0.0f}};
inline constexpr float MORNING_DEW_PALETTE[3][4] = {{0.62f, 0.38f, 1.0f, 0.15f}, {0.78f, 0.58f, 1.0f, 0.25f}, {0.45f, 0.30f, 0.95f, 0.10f}};
inline constexpr float MORNING_GLORY_PALETTE[3][4] = {{1.0f, 0.50f, 0.22f, 0.12f}, {1.0f, 0.65f, 0.35f, 0.22f}, {1.0f, 0.38f, 0.18f, 0.06f}};
inline constexpr float AMETHYST_PALETTE[3][4] = {{0.50f, 0.08f, 1.0f, 0.0f}, {0.72f, 0.22f, 1.0f, 0.08f}, {0.35f, 0.04f, 0.85f, 0.0f}};
inline constexpr float CHERRY_BLOSSOM_PALETTE[3][4] = {{0.25f, 0.95f, 0.42f, 0.12f}, {0.55f, 1.0f, 0.65f, 0.22f}, {0.18f, 0.80f, 0.38f, 0.08f}};

// The light `ms` after the effect began. `base`: the light's own colour (shares, 0..1), which Breathing and Twinkle use;
// `brightness`: the one that is set, 0..1. NONE, RAINBOW (which has its own arithmetic, rainbow_math.h) and SOUND
// (sound_follow.h, applied by the light on top of this) give the base colour at the brightness.
inline Frame at(Kind kind, uint32_t ms, const float base[4], float brightness, uint32_t seed) {
  const float b = brightness > 0.0f ? (brightness < 1.0f ? brightness : 1.0f) : 0.0f;
  Frame f;
  switch (kind) {
    case CANDLE: f = candle(ms, b, seed); break;
    case OCEAN: f = ocean(ms, b, seed); break;
    case BREATHING: f = breathing(ms, base, b); break;
    case AURORA: f = aurora(ms, b, seed); break;
    case SUNSET: f = sunset(ms, b, seed); break;
    case TWINKLE: f = twinkle(ms, base, b, seed); break;
    case SKIN_TO_SKIN: f = palette_drift(ms, b, seed, SKIN_TO_SKIN_PALETTE, 38000, 14000, 0.18f); break;
    case SILENT_DRIFT: f = palette_drift(ms, b, seed, SILENT_DRIFT_PALETTE, 42000, 16000, 0.22f); break;
    case COASTAL_MIST: f = palette_drift(ms, b, seed, COASTAL_MIST_PALETTE, 40000, 12000, 0.20f); break;
    case INFANT_MASSAGE: f = palette_drift(ms, b, seed, INFANT_MASSAGE_PALETTE, 36000, 12000, 0.18f); break;
    case MORNING_DEW: f = palette_drift(ms, b, seed, MORNING_DEW_PALETTE, 40000, 14000, 0.18f); break;
    case MORNING_GLORY: f = palette_drift(ms, b, seed, MORNING_GLORY_PALETTE, 36000, 12000, 0.18f); break;
    case AMETHYST: f = palette_drift(ms, b, seed, AMETHYST_PALETTE, 42000, 14000, 0.22f); break;
    case CHERRY_BLOSSOM: f = palette_drift(ms, b, seed, CHERRY_BLOSSOM_PALETTE, 38000, 14000, 0.18f); break;
    default: f = {{base[0], base[1], base[2], base[3]}, b}; break;
  }
  for (float &c : f.colour)
    c = c > 0.0f ? (c < 1.0f ? c : 1.0f) : 0.0f;
  return f;
}

}  // namespace esphome::hatch_night_light::effects
