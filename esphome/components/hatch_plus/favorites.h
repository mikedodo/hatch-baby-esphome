#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace esphome::hatch_plus {
constexpr size_t FAVORITE_COUNT = 10;
constexpr size_t LEGACY_FAVORITE_COUNT = 8;
constexpr size_t PRESET_NAME_SIZE = 33;
constexpr size_t PRESET_TEXT_SIZE = 129;
constexpr size_t STOCK_SOUND_SIZE = 33;
constexpr size_t URI_SIZE = 256;  // Includes the trailing NUL.
constexpr uint32_t LEGACY_STORAGE_KEY = 0x48504C31;  // HPL1; independent of entity names.
constexpr uint32_t STORAGE_KEY = 0x48504C32;  // HPL2; leave the original record readable for migration.
constexpr uint32_t STORAGE_VERSION = 2;
struct LegacyFavorite {
  uint8_t used{0};
  uint8_t light_on{0};
  uint8_t repeat{0};
  // The favourite's own length, as length_code() packs it (0: it stays on). The byte was spare, and 0, in the first
  // records, and was named for that: both names are the same byte.
  union {
    uint8_t timer_code{0};
    uint8_t reserved;
  };
  float red{0}, green{0}, blue{0}, white{0}, brightness{1}, color_brightness{1}, volume{0.5f};
  char uri[URI_SIZE]{};
};
struct LegacyFavoriteStore {
  uint32_t version{1};
  int32_t selected{-1};
  LegacyFavorite favorites[LEGACY_FAVORITE_COUNT]{};
};
// The clock display has 15 brightness steps above its dimmest. As bright as the night light, in those steps; with
// the light off or nearly so it is at the lowest step, never dark. The night light's brightness is on the original
// firmware's scale (its light is about 0.004 + brightness squared); the steps follow what the eye makes of that
// light (the 2.8 curve), which is the pairing of light and clock this had before the light changed scale: a light
// at 4 % has the clock at step 2, one at 40 % at step 8.
inline constexpr int CLOCK_LEVELS = 15;
inline int clock_level(bool light_on, float brightness) {
  if (!light_on || !(brightness > 0.0f)) return 1;
  const float b = brightness < 1.0f ? brightness : 1.0f, light = 0.004f + 0.996f * b * b;
  const int level = static_cast<int>(std::pow(light, 1.0f / 2.8f) * CLOCK_LEVELS + 0.5f);
  return level < 1 ? 1 : level > CLOCK_LEVELS ? CLOCK_LEVELS : level;
}

// The clock's own setting goes to the display as the original firmware does it: 21 steps, the setting (0-65535)
// times 21, cut down to 0-20. The six lowest are dimmer than the fifteen levels above.
inline constexpr int CLOCK_STEPS = 21;
inline int clock_step(float setting) {
  if (!(setting > 0.0f)) return 0;
  const uint32_t i = setting >= 1.0f ? 65535u : static_cast<uint32_t>(setting * 65535.0f + 0.5f);
  return static_cast<int>((i * CLOCK_STEPS) >> 16);
}
// Where "as bright as the night light" puts the clock, in those steps. With the light off: step 5, where the
// original's clock was set on the owner's units, so in the dark it looks like a unit on the original firmware next
// to it. With the light on: steps 6-20, the lit levels (2-15) spread over them, the brightest light at the top.
inline constexpr int CLOCK_FOLLOW_OFF_STEP = 5;
inline int follow_step(bool light_on, float brightness) {
  const int level = clock_level(light_on, brightness);
  if (level <= 1) return CLOCK_FOLLOW_OFF_STEP;
  const int span = CLOCK_STEPS - 2 - CLOCK_FOLLOW_OFF_STEP, lit = CLOCK_LEVELS - 2;
  return CLOCK_FOLLOW_OFF_STEP + 1 + ((level - 2) * span + lit / 2) / lit;
}
// A setting that the display takes as that step (the middle of the step).
inline float setting_of_step(int step) { return (static_cast<float>(step) + 0.5f) / CLOCK_STEPS; }

// Favorite::flags, a byte that was spare at first: an older record holds 0 there (or 1, from the first build with
// the rainbow).
inline constexpr uint8_t FLAG_RAINBOW = 0x01;      // the night light plays its rainbow instead of showing the colour
inline constexpr uint8_t FLAG_STOCK_SCALE = 0x80;  // the brightness is on the original firmware's scale
// The clock has a level of its own while this favourite is on (clock_brightness, the clock light's 0-1). Without
// it the clock is left to the Hatch: as bright as the night light, or as set by hand.
inline constexpr uint8_t FLAG_CLOCK = 0x02;
// (0x04 is FLAG_ROUTINE, routine.h.)
// The night light's other effects, in three bits that were spare and 0 in every record: 1 candle, 2 ocean,
// 3 breathing, 4 with the sound, 5 aurora, 6 sunset, 7 twinkle. The rainbow keeps its own bit, so a record from before reads as it always did, and
// a build from before shows one of these as the plain colour (one that knew the first two bits only sees 0 there for
// "with the sound").
inline constexpr uint8_t FLAG_EFFECT_MASK = 0x78;
inline constexpr int FLAG_EFFECT_SHIFT = 3;

// What the night light plays instead of standing still. The numbers are the places in the light's "Light Effect"
// select (components/hatch_night_light) and what a routine step and the restart note hold (1 was "rainbow" there
// when the rainbow was the only one).
inline constexpr uint8_t EFFECT_NONE = 0, EFFECT_RAINBOW = 1, EFFECT_CANDLE = 2, EFFECT_OCEAN = 3, EFFECT_BREATHING = 4,
                         EFFECT_SOUND = 5, EFFECT_AURORA = 6, EFFECT_SUNSET = 7, EFFECT_TWINKLE = 8,
                         EFFECT_SKIN_TO_SKIN = 9, EFFECT_SILENT_DRIFT = 10, EFFECT_COASTAL_MIST = 11,
                         EFFECT_INFANT_MASSAGE = 12, EFFECT_MORNING_DEW = 13, EFFECT_MORNING_GLORY = 14,
                         EFFECT_AMETHYST = 15, EFFECT_CHERRY_BLOSSOM = 16;
inline constexpr uint8_t LIGHT_EFFECT_COUNT = 17;   // (four bits hold 1..15 -> effects 2..16)
// As the select shows them, and (in small letters) as the page and its API name them.
inline constexpr const char *const LIGHT_EFFECT_OPTIONS[LIGHT_EFFECT_COUNT] = {
    "None",       "Rainbow",       "Candle",        "Ocean",         "Breathing",   "With the sound",
    "Aurora",     "Sunset",        "Twinkle",       "Skin to Skin",  "Silent Drift", "Coastal Mist",
    "Infant Massage", "Morning Dew", "Morning Glory", "Amethyst",      "Cherry Blossom",
};
inline constexpr const char *const LIGHT_EFFECT_KEYS[LIGHT_EFFECT_COUNT] = {
    "none",       "rainbow",       "candle",        "ocean",         "breathing",   "sound",
    "aurora",     "sunset",        "twinkle",       "skin_to_skin",  "silent_drift", "coastal_mist",
    "infant_massage", "morning_dew", "morning_glory", "amethyst",      "cherry_blossom",
};
inline uint8_t effect_of_flags(uint8_t flags) {
  if (flags & FLAG_RAINBOW) return EFFECT_RAINBOW;
  const uint8_t more = static_cast<uint8_t>((flags & FLAG_EFFECT_MASK) >> FLAG_EFFECT_SHIFT);
  return more && more + 1 < LIGHT_EFFECT_COUNT ? static_cast<uint8_t>(more + 1) : EFFECT_NONE;
}
// The flags with the effect put in; everything else in them is kept. An effect that does not exist is none.
inline uint8_t flags_with_effect(uint8_t flags, uint8_t effect) {
  flags = static_cast<uint8_t>(flags & ~(FLAG_RAINBOW | FLAG_EFFECT_MASK));
  if (effect == EFFECT_RAINBOW) return static_cast<uint8_t>(flags | FLAG_RAINBOW);
  if (effect > EFFECT_RAINBOW && effect < LIGHT_EFFECT_COUNT) return static_cast<uint8_t>(flags | ((effect - 1) << FLAG_EFFECT_SHIFT));
  return flags;
}
// -1 when the name is not one of them. Either spelling.
inline int effect_of_name(const std::string &name) {
  for (int i = 0; i < LIGHT_EFFECT_COUNT; i++) if (name == LIGHT_EFFECT_OPTIONS[i] || name == LIGHT_EFFECT_KEYS[i]) return i;
  return -1;
}

// A brightness on the scale this fork used at first (a channel's light = brightness^2.8) as the brightness that
// gives the same light on the original firmware's scale (light = floor + (1 - floor) x brightness^2), in whole
// percent and at least 1 %. Used once per stored favourite, when a record without FLAG_STOCK_SCALE is loaded.
// `floor` is the original's floor for the colour's brightest channel (stock_floor).
inline float to_stock_brightness(float old, float floor) {
  if (!(old > 0.0f)) return 0.0f;
  const float light = std::pow(old < 1.0f ? old : 1.0f, 2.8f);
  const float b = light > floor ? std::sqrt((light - floor) / (1.0f - floor)) : 0.0f;
  const float whole = std::round(b * 100.0f) / 100.0f;
  return whole < 0.01f ? 0.01f : whole > 1.0f ? 1.0f : whole;
}
// The original firmware's floor for the brightest channel of a colour (its table: the row is the channel, the
// column which channels the colour uses; see components/hatch_night_light/stock_curve.h).
inline float stock_floor(float red, float green, float blue, float white) {
  static constexpr float TABLE[3][4] = {{333, 273, 405, 355}, {203, 238, 405, 355}, {203, 203, 405, 355}};
  const float level[4] = {red, green, blue, white};
  int top = 0;
  for (int i = 1; i < 4; i++) if (level[i] > level[top]) top = i;
  return TABLE[blue > 0.0f ? 0 : red > 0.0f ? 1 : 2][top] / 65535.0f;
}

// A favourite's own length (LegacyFavorite::timer_code, a byte that was spare and 0 in every record): everything off
// so long after the favourite is started by hand (a tap, an app), as at the end of a schedule's length. To the
// minute up to two hours, in steps of ten minutes beyond that, up to a day. 0: it stays on.
inline uint8_t length_code(int minutes) {
  if (minutes <= 0) return 0;
  if (minutes <= 120) return static_cast<uint8_t>(minutes);
  const int steps = ((minutes < 1440 ? minutes : 1440) - 120 + 5) / 10;
  return static_cast<uint8_t>(120 + steps);
}
inline int length_minutes(uint8_t code) { return code <= 120 ? code : 120 + (code - 120) * 10; }

struct Favorite : LegacyFavorite {
  uint8_t snapshot{0};
  uint8_t clock_on{1};
  uint8_t clock_light_on{1};
  // FLAG_RAINBOW, FLAG_EFFECT_MASK, FLAG_CLOCK, FLAG_STOCK_SCALE. Not checked when a record is loaded, so records from before stay valid.
  uint8_t flags{0};
  float clock_brightness{1};
  char name[PRESET_NAME_SIZE]{};
  char text[PRESET_TEXT_SIZE]{};
  char stock_sound[STOCK_SOUND_SIZE]{};
};
struct FavoriteStore {
  uint32_t version{STORAGE_VERSION};
  int32_t selected{-1};
  Favorite favorites[FAVORITE_COUNT]{};
};
inline bool valid_index(int index) { return index >= 0 && index < static_cast<int>(FAVORITE_COUNT); }
inline bool valid_favorite(const Favorite &f);
inline bool valid_uri(const std::string &uri);

// A favourite as an editor sees it (the web page the Hatch serves): written from values, without first showing it
// on the Hatch. The colour is the lamp's four channels, 0-255, as Home Assistant shows them.
struct FavoriteSpec {
  // `rainbow` is how an editor from before the other effects says EFFECT_RAINBOW: it counts only while `effect` is
  // EFFECT_NONE, and spec_of_favorite() sets both.
  bool light_on{false}, rainbow{false}, repeat{true};
  uint8_t effect{EFFECT_NONE};  // EFFECT_...
  uint8_t rgbw[4]{0, 0, 0, 255};
  float brightness{0.3f};  // the light's own 0-1 (the original firmware's scale)
  float volume{0.3f};
  float clock{0.0f};       // 0: the clock is left to the Hatch; else the clock light's own 0-1 while this is on
  std::string uri;         // the sound: a card file or a web address; "" for none
  std::string stock;       // read only: the stock sound of a favourite saved as a preset ("" or "None": none)
  std::string name;
};
// False when the values cannot be a favourite (a light with no colour, an address that is not allowed, a name too
// long). `f` is then left as it was.
inline bool favorite_from_spec(const FavoriteSpec &s, Favorite &f) {
  const int top = s.rgbw[0] > s.rgbw[1] ? (s.rgbw[0] > s.rgbw[2] ? s.rgbw[0] : s.rgbw[2]) : (s.rgbw[1] > s.rgbw[2] ? s.rgbw[1] : s.rgbw[2]);
  if (s.light_on && top == 0 && s.rgbw[3] == 0) return false;
  if (!valid_uri(s.uri) || s.name.size() >= PRESET_NAME_SIZE || s.name.find('\0') != std::string::npos) return false;
  if (!std::isfinite(s.brightness) || !std::isfinite(s.volume) || !std::isfinite(s.clock)) return false;
  if (s.effect >= LIGHT_EFFECT_COUNT) return false;
  const uint8_t effect = !s.light_on ? EFFECT_NONE : s.effect != EFFECT_NONE ? s.effect : s.rainbow ? EFFECT_RAINBOW : EFFECT_NONE;
  Favorite n{};
  n.used = 1;
  n.light_on = s.light_on;
  n.repeat = s.repeat;
  // As the light itself holds a colour: the three colours scaled so the strongest is 1, their common strength beside
  // them, white on its own. White alone is "the colours at strength 0".
  n.color_brightness = top / 255.0f;
  n.red = top ? static_cast<float>(s.rgbw[0]) / top : 1.0f;
  n.green = top ? static_cast<float>(s.rgbw[1]) / top : 1.0f;
  n.blue = top ? static_cast<float>(s.rgbw[2]) / top : 1.0f;
  n.white = s.rgbw[3] / 255.0f;
  n.brightness = s.brightness < 0.01f ? 0.01f : s.brightness > 1.0f ? 1.0f : s.brightness;
  n.volume = s.volume < 0.0f ? 0.0f : s.volume > 1.0f ? 1.0f : s.volume;
  n.flags = flags_with_effect(static_cast<uint8_t>(FLAG_STOCK_SCALE | (s.clock > 0.0f ? FLAG_CLOCK : 0)), effect);
  n.clock_brightness = s.clock > 0.0f ? (s.clock > 1.0f ? 1.0f : s.clock) : 1.0f;
  std::memcpy(n.uri, s.uri.data(), s.uri.size());
  std::memcpy(n.name, s.name.data(), s.name.size());
  if (!valid_favorite(n)) return false;
  f = n;
  return true;
}
inline FavoriteSpec spec_of_favorite(const Favorite &f) {
  FavoriteSpec s;
  const auto level = [](float v) { return static_cast<uint8_t>(v <= 0.0f ? 0 : v >= 1.0f ? 255 : static_cast<int>(v * 255.0f + 0.5f)); };
  s.light_on = f.light_on;
  s.effect = effect_of_flags(f.flags);
  s.rainbow = s.effect == EFFECT_RAINBOW;
  s.repeat = f.repeat;
  s.rgbw[0] = level(f.red * f.color_brightness);
  s.rgbw[1] = level(f.green * f.color_brightness);
  s.rgbw[2] = level(f.blue * f.color_brightness);
  s.rgbw[3] = level(f.white);
  s.brightness = f.brightness;
  s.volume = f.volume;
  s.clock = (f.flags & FLAG_CLOCK) ? f.clock_brightness : 0.0f;
  if (f.snapshot) s.stock = f.stock_sound; else s.uri = f.uri;
  s.name = f.name;
  return s;
}
inline bool unit_value(float value) { return std::isfinite(value) && value >= 0 && value <= 1; }
inline bool valid_uri(const std::string &uri) {
  if (uri.empty()) return true;  // Explicitly light-only.
  if (uri.size() >= URI_SIZE) return false;
  const bool library = uri.compare(0, 17, "hatch-library:///") == 0;
  for (unsigned char c : uri) if (c < 32 || c == 127 || (c == 32 && !library)) return false;
  const char *schemes[] = {"https://", "http://", "hatch-library:///"};
  for (const char *scheme : schemes) {
    size_t n = std::strlen(scheme);
    if (uri.compare(0, n, scheme) == 0 && uri.size() > n) return true;
  }
  return false;
}
inline bool valid_legacy_favorite(const LegacyFavorite &f) {
  if (f.used > 1 || f.light_on > 1 || f.repeat > 1) return false;
  if (!unit_value(f.red) || !unit_value(f.green) || !unit_value(f.blue) ||
      !unit_value(f.white) || !unit_value(f.brightness) || !unit_value(f.color_brightness) || !unit_value(f.volume)) return false;
  if (std::memchr(f.uri, 0, URI_SIZE) == nullptr) return false;
  return valid_uri(f.uri);
}
inline bool valid_preset_string(const std::string &value, size_t capacity) {
  return value.size() < capacity && value.find('\0') == std::string::npos;
}
inline bool valid_favorite(const Favorite &f) {
  return valid_legacy_favorite(f) && f.snapshot <= 1 && f.clock_on <= 1 && f.clock_light_on <= 1 &&
      unit_value(f.clock_brightness) && std::memchr(f.name, 0, sizeof(f.name)) != nullptr &&
      std::memchr(f.text, 0, sizeof(f.text)) != nullptr &&
      std::memchr(f.stock_sound, 0, sizeof(f.stock_sound)) != nullptr &&
      (!f.snapshot || f.stock_sound[0] != 0);
}
inline bool valid_legacy_store(const LegacyFavoriteStore &s) {
  if (s.version != 1 || s.selected < -1 || s.selected >= static_cast<int>(LEGACY_FAVORITE_COUNT)) return false;
  for (const auto &f : s.favorites) if (!valid_legacy_favorite(f)) return false;
  return s.selected == -1 || s.favorites[s.selected].used;
}
inline void migrate_legacy_store(const LegacyFavoriteStore &legacy, FavoriteStore &result) {
  result.selected = legacy.selected;
  for (size_t i = 0; i < LEGACY_FAVORITE_COUNT; ++i)
    static_cast<LegacyFavorite &>(result.favorites[i]) = legacy.favorites[i];
}
inline bool valid_store(const FavoriteStore &s) {
  if (s.version != STORAGE_VERSION || (s.selected != -1 && !valid_index(s.selected))) return false;
  for (const auto &f : s.favorites) if (!valid_favorite(f)) return false;
  return s.selected == -1 || s.favorites[s.selected].used;
}
// What the night-light button turns on: a light of its own, apart from the favourites. The original firmware keeps
// a night-light colour and brightness of its own on the device too (white, a little over half, on the units this
// was written for).
constexpr uint32_t NIGHT_LIGHT_STORAGE_KEY = 0x48504E31;  // HPN1
// The values are a light's own (as ESPHome holds them): white alone is "the colours at brightness 0, white at 1".
struct NightLightStore {
  uint32_t version{1};
  float red{1}, green{1}, blue{1}, white{1}, brightness{0.55f}, color_brightness{0};
};
inline bool valid_night_light(const NightLightStore &s) {
  return s.version == 1 && unit_value(s.red) && unit_value(s.green) && unit_value(s.blue) && unit_value(s.white) &&
         unit_value(s.brightness) && unit_value(s.color_brightness) && s.brightness > 0.0f;
}

// What is on, noted where a restart does not erase it (memory the chip keeps through a restart, but not through a
// power cut), so that after a crash, an update or the Restart button the Hatch goes back to it. The original
// firmware does the same for a routine that was playing. Plain data, no initial values: the memory it lives in must
// not be written when the program starts.
constexpr uint32_t RESUME_MAGIC = 0x48505231;  // HPR1
struct ResumeRecord {
  uint32_t magic;       // RESUME_MAGIC when there is something to go back to
  uint32_t check;       // over everything after it
  uint8_t light_on;
  // The effect the light was playing (EFFECT_...). The byte held the rainbow's yes/no (0 or 1) when the rainbow was
  // the only one, and was named for that: both names are the same byte.
  union {
    uint8_t effect;
    uint8_t rainbow;
  };
  uint8_t playing, repeat;
  uint8_t attempts;     // restarts in a row that began by going back to this; after two it is given up
  int8_t slot;          // the selected favourite at the time (for information)
  uint8_t clock_held;   // 1: the clock was held at a favourite's own level (these two were spare, and 0, before)
  uint8_t clock_step;   // that level, as the display's step (0-20)
  float red, green, blue, white, brightness, color_brightness, volume;
  uint32_t off_in_ms;   // a schedule's "everything off" still to come, from the moment of the note (0: none)
  char uri[URI_SIZE];   // the card file that was playing
};
inline uint32_t resume_check(const ResumeRecord &r) {
  const auto *bytes = reinterpret_cast<const uint8_t *>(&r);
  uint32_t hash = 2166136261u;
  for (size_t i = offsetof(ResumeRecord, light_on); i < sizeof(ResumeRecord); i++) hash = (hash ^ bytes[i]) * 16777619u;
  return hash;
}
// Only sounds on the card are started again: they are sure to be there. A web address may not mean the same twice.
inline bool resumable_uri(const std::string &uri) {
  return uri.compare(0, 17, "hatch-library:///") == 0 && uri.size() > 17 && valid_uri(uri);
}
// The same question about an address that is already known to be a valid one (a stored favourite's, a routine
// step's), answered without making a string: asked on every pass of the main loop.
inline bool card_uri(const char *uri) { return std::strncmp(uri, "hatch-library:///", 17) == 0 && uri[17] != 0; }
inline bool valid_resume(const ResumeRecord &r) {
  if (r.magic != RESUME_MAGIC || r.check != resume_check(r)) return false;
  if (r.light_on > 1 || r.effect >= LIGHT_EFFECT_COUNT || r.playing > 1 || r.repeat > 1) return false;
  if (!unit_value(r.red) || !unit_value(r.green) || !unit_value(r.blue) || !unit_value(r.white) ||
      !unit_value(r.brightness) || !unit_value(r.color_brightness) || !unit_value(r.volume)) return false;
  if (std::memchr(r.uri, 0, URI_SIZE) == nullptr) return false;
  if (r.playing && !resumable_uri(r.uri)) return false;
  return r.light_on || r.playing;
}

// Schedules kept on the device, so bedtime and wake-up do not depend on Home Assistant or Wi-Fi at that moment.
// An entry applies one favourite slot at a time of day on chosen weekdays and can turn everything off again after
// a number of minutes. Stored under its own key; the favourite record above is unchanged.
//
// The records from here to ExtrasStamp are how builds before the one record for a schedule (schedules.h: Schedule,
// ScheduleBook) stored one. They are still written, as copies of the book, and read at a start to take over what
// such a build changed: their sizes and meanings stay as they are.
constexpr size_t SCHEDULE_COUNT = 8;
constexpr uint32_t SCHEDULE_STORAGE_KEY = 0x48505331;  // HPS1
constexpr uint32_t SCHEDULE_VERSION = 1;
constexpr int SCHEDULE_MAX_MINUTES = 1440;
struct ScheduleEntry {
  uint8_t used{0};
  uint8_t days{0};      // bit 0 = Sunday ... bit 6 = Saturday
  uint8_t hour{0}, minute{0};
  uint8_t slot{0};      // favourite slot to apply
  uint8_t paused{0};    // 1: kept, but not run (this byte was spare, and 0, before)
  uint16_t minutes{0};  // 0 = stays on
};
struct ScheduleStore {
  uint32_t version{SCHEDULE_VERSION};
  // Slots 0 .. ring_count-1 are the touch ring; the rest can hold favourites that only schedules use.
  // 0 = no limit (every used slot is on the ring, as before).
  int32_t ring_count{0};
  ScheduleEntry entries[SCHEDULE_COUNT]{};
};
inline bool valid_schedule_index(int index) { return index >= 0 && index < static_cast<int>(SCHEDULE_COUNT); }
inline bool valid_schedule_entry(const ScheduleEntry &e) {
  if (e.used > 1) return false;
  if (!e.used) return true;
  return e.days != 0 && e.days < 128 && e.hour < 24 && e.minute < 60 && valid_index(e.slot) && e.paused <= 1 &&
         e.minutes <= SCHEDULE_MAX_MINUTES;
}
inline bool valid_schedule_store(const ScheduleStore &s) {
  if (s.version != SCHEDULE_VERSION || s.ring_count < 0 || s.ring_count > static_cast<int>(FAVORITE_COUNT)) return false;
  for (const auto &e : s.entries) if (!valid_schedule_entry(e)) return false;
  return true;
}
// day_of_week: 1 = Sunday ... 7 = Saturday (ESPHome's ESPTime).
inline bool schedule_due(const ScheduleEntry &e, int day_of_week, int hour, int minute) {
  if (!e.used || e.paused || day_of_week < 1 || day_of_week > 7) return false;
  return (e.days & (1 << (day_of_week - 1))) != 0 && e.hour == hour && e.minute == minute;
}
// A slow light at the two ends of a schedule: at its start the light takes `in` minutes to come up (a sunrise
// before it is time to get up), and over its last `out` minutes the light goes down to nothing (the sound stays as
// it is until the end). Per schedule entry, kept under a key of its own: the schedule record is unchanged, and a
// Hatch that was never told has none.
constexpr uint32_t FADE_STORAGE_KEY = 0x48504631;  // HPF1
constexpr uint32_t FADE_VERSION = 1;
constexpr int FADE_MAX_MINUTES = 60;
struct ScheduleFades {
  uint32_t version{FADE_VERSION};
  uint8_t in[SCHEDULE_COUNT]{};
  uint8_t out[SCHEDULE_COUNT]{};
};
inline bool valid_schedule_fades(const ScheduleFades &f) {
  if (f.version != FADE_VERSION) return false;
  for (size_t i = 0; i < SCHEDULE_COUNT; i++) if (f.in[i] > FADE_MAX_MINUTES || f.out[i] > FADE_MAX_MINUTES) return false;
  return true;
}
// A few things a schedule can have besides its light fades, in a record of their own so that the schedule records
// keep their size:
// - sound_in: the sound comes up slowly over so many minutes after the start, from a tenth of its volume (0: as any
//   favourite, in two seconds). An option, not the default.
// - skip: so many of the coming starts are left out ("not tomorrow"; a week away: 7 for a daily one). Each start
//   that is left out takes one off.
// - once: the schedule runs one time, then pauses itself (it is kept, and can be switched on again).
// - sunrise: while the light comes up slowly at the start (ScheduleFades::in), its colour goes the way
//   of a sunrise too, from deep red through orange and amber to the schedule's own colour (sunrise.h). Without a
//   slow start it does nothing.
// The record grew by `sunrise`, and a stored record is only read at its exact size. As for the favourites (see
// LegacyFavoriteStore), the record of the new shape has a key and version of its own, and the one an earlier build
// wrote is read where there is no new one yet (the sunrise off everywhere).
//
// Both records are kept the same from then on: every save writes the earlier record too, so a Hatch put back to an
// earlier build finds the options as they are now. What that build then changes has to count after the next update,
// although it writes only its own record and knows nothing of this one. ExtrasStamp says how things stood when this
// build last wrote: the earlier record's bytes and, for each entry, which schedule its options were for. At a start
// the options of an entry that the earlier record holds differently are taken from there (extras_after_older_build),
// and the sunrise, which only this record holds, is taken off an entry whose schedule is no longer the one it was
// given for (an earlier build takes the options off a schedule it gives another time, but cannot take this one off).
constexpr uint32_t EXTRAS_STORAGE_KEY = 0x48505832;  // HPX2
constexpr uint32_t EXTRAS_VERSION = 2;
constexpr uint32_t LEGACY_EXTRAS_STORAGE_KEY = 0x48505831;  // HPX1
constexpr uint32_t LEGACY_EXTRAS_VERSION = 1;
constexpr int SOUND_IN_MAX_MINUTES = 60;
constexpr int SKIP_MAX = 60;
struct LegacyScheduleExtras {
  uint32_t version{LEGACY_EXTRAS_VERSION};
  uint8_t sound_in[SCHEDULE_COUNT]{};
  uint8_t skip[SCHEDULE_COUNT]{};
  uint8_t once[SCHEDULE_COUNT]{};
};
struct ScheduleExtras {
  uint32_t version{EXTRAS_VERSION};
  uint8_t sound_in[SCHEDULE_COUNT]{};
  uint8_t skip[SCHEDULE_COUNT]{};
  uint8_t once[SCHEDULE_COUNT]{};
  uint8_t sunrise[SCHEDULE_COUNT]{};
};
inline bool valid_legacy_schedule_extras(const LegacyScheduleExtras &x) {
  if (x.version != LEGACY_EXTRAS_VERSION) return false;
  for (size_t i = 0; i < SCHEDULE_COUNT; i++)
    if (x.sound_in[i] > SOUND_IN_MAX_MINUTES || x.skip[i] > SKIP_MAX || x.once[i] > 1) return false;
  return true;
}
inline bool valid_schedule_extras(const ScheduleExtras &x) {
  if (x.version != EXTRAS_VERSION) return false;
  for (size_t i = 0; i < SCHEDULE_COUNT; i++)
    if (x.sound_in[i] > SOUND_IN_MAX_MINUTES || x.skip[i] > SKIP_MAX || x.once[i] > 1 || x.sunrise[i] > 1) return false;
  return true;
}
inline void migrate_legacy_schedule_extras(const LegacyScheduleExtras &legacy, ScheduleExtras &result) {
  result = ScheduleExtras{};
  for (size_t i = 0; i < SCHEDULE_COUNT; i++) {
    result.sound_in[i] = legacy.sound_in[i];
    result.skip[i] = legacy.skip[i];
    result.once[i] = legacy.once[i];
  }
}
// The options as an earlier build keeps them (it has no sunrise).
inline LegacyScheduleExtras legacy_of_schedule_extras(const ScheduleExtras &x) {
  LegacyScheduleExtras legacy{};
  for (size_t i = 0; i < SCHEDULE_COUNT; i++) {
    legacy.sound_in[i] = x.sound_in[i];
    legacy.skip[i] = x.skip[i];
    legacy.once[i] = x.once[i];
  }
  return legacy;
}
constexpr uint32_t EXTRAS_STAMP_KEY = 0x48505853;  // HPXS
constexpr uint32_t EXTRAS_STAMP_VERSION = 1;
struct ExtrasStamp {
  uint32_t version{EXTRAS_STAMP_VERSION};
  uint32_t legacy_hash{0};             // of the earlier record as this build last wrote it
  uint32_t entry[SCHEDULE_COUNT]{};    // which schedule each entry held then (schedule_identity)
};
// Which schedule an entry holds: its days and its time ("another time is another schedule"; the favourite it
// starts and its length can change and it is still the same one). 0: none.
inline uint32_t schedule_identity(const ScheduleEntry &e) {
  return e.used ? 0x01000000u | (static_cast<uint32_t>(e.days) << 16) | (static_cast<uint32_t>(e.hour) << 8) | e.minute : 0;
}
inline uint32_t legacy_schedule_extras_hash(const LegacyScheduleExtras &x) {
  uint32_t hash = 2166136261u;
  const auto mix = [&hash](uint8_t byte) { hash = (hash ^ byte) * 16777619u; };
  for (size_t i = 0; i < SCHEDULE_COUNT; i++) {
    mix(x.sound_in[i]);
    mix(x.skip[i]);
    mix(x.once[i]);
  }
  return hash;
}
inline ExtrasStamp extras_stamp(const ScheduleExtras &x, const ScheduleStore &schedules) {
  ExtrasStamp stamp{};
  stamp.legacy_hash = legacy_schedule_extras_hash(legacy_of_schedule_extras(x));
  for (size_t i = 0; i < SCHEDULE_COUNT; i++) stamp.entry[i] = schedule_identity(schedules.entries[i]);
  return stamp;
}
inline bool same_extras_stamp(const ExtrasStamp &a, const ExtrasStamp &b) {
  if (a.version != b.version || a.legacy_hash != b.legacy_hash) return false;
  for (size_t i = 0; i < SCHEDULE_COUNT; i++) if (a.entry[i] != b.entry[i]) return false;
  return true;
}
// `x` as this build stored it, put right for what an earlier build did since `stamp` was written. `legacy`: the
// earlier record as it is now, or null when there is none to read. True when anything in `x` changed.
inline bool extras_after_older_build(ScheduleExtras &x, const LegacyScheduleExtras *legacy, const ExtrasStamp &stamp,
                                     const ScheduleStore &schedules) {
  bool changed = false;
  if (legacy != nullptr && legacy_schedule_extras_hash(*legacy) != stamp.legacy_hash) {
    for (size_t i = 0; i < SCHEDULE_COUNT; i++) {
      if (x.sound_in[i] == legacy->sound_in[i] && x.skip[i] == legacy->skip[i] && x.once[i] == legacy->once[i]) continue;
      x.sound_in[i] = legacy->sound_in[i];
      x.skip[i] = legacy->skip[i];
      x.once[i] = legacy->once[i];
      changed = true;
    }
  }
  for (size_t i = 0; i < SCHEDULE_COUNT; i++) {
    if (x.sunrise[i] != 0 && schedule_identity(schedules.entries[i]) != stamp.entry[i]) {
      x.sunrise[i] = 0;
      changed = true;
    }
  }
  return changed;
}
// Which favourite is the selected one, in a record of its own: a tap on the top changes it, and writing the whole
// favourites record for that (some 5 KB) holds the main loop for a tenth of a second. FavoriteStore::selected is
// still written whenever that record is written for another reason, so a build from before this record finds a
// selection there that is valid, if not always the latest; and where this record is missing (the first start after
// an update) or names a favourite that is gone, that one is used.
constexpr uint32_t SELECTION_STORAGE_KEY = 0x48504931;  // HPI1
constexpr uint32_t SELECTION_VERSION = 1;
struct SelectionRecord {
  uint32_t version{SELECTION_VERSION};
  int32_t selected{-1};
};
inline bool valid_selection(const SelectionRecord &r, const FavoriteStore &store) {
  return r.version == SELECTION_VERSION && (r.selected == -1 || (valid_index(r.selected) && store.favorites[r.selected].used));
}
// How many minutes ago this schedule last began (1 or more; its own minute is the schedule's to start, and counts
// as a week ago); -1 for an entry that is not used, is paused or has no day. The week is counted round, so a
// schedule from late Saturday is found on Sunday morning.
inline int schedule_began_ago(const ScheduleEntry &e, int day_of_week, int hour, int minute) {
  if (!e.used || e.paused || day_of_week < 1 || day_of_week > 7) return -1;
  const int week = 7 * 1440, now = (day_of_week - 1) * 1440 + hour * 60 + minute;
  int best = -1;
  for (int day = 0; day < 7; day++) {
    if (!(e.days & (1 << day))) continue;
    int since = (now - (day * 1440 + e.hour * 60 + e.minute) + week) % week;
    if (since == 0) since = week;
    if (best < 0 || since < best) best = since;
  }
  return best;
}
// The same, when the schedule has a length and has not yet reached its end (so: 1 to minutes - 1); -1 when it is
// not running by the clock. Used after a power cut, to pick up the night where it was.
inline int schedule_running_for(const ScheduleEntry &e, int day_of_week, int hour, int minute) {
  const int since = schedule_began_ago(e, day_of_week, hour, minute);
  return e.minutes != 0 && since >= 1 && since < static_cast<int>(e.minutes) ? since : -1;
}
// Stepping limited to the touch ring (slots below ring_count). A selection outside the ring, such as a slot a
// schedule applied, counts as no selection: next goes to the first ring item and previous to the last.
inline int adjacent_favorite(const FavoriteStore &s, int direction, int ring_count);
inline int adjacent_favorite(const FavoriteStore &s, int direction) {
  int start = s.selected;
  if (start < 0) start = direction > 0 ? -1 : 0;
  for (int n = 1; n <= static_cast<int>(FAVORITE_COUNT); n++) {
    int i = (start + direction * n + FAVORITE_COUNT * 2) % FAVORITE_COUNT;
    if (s.favorites[i].used) return i;
  }
  return -1;
}
// The same from any place on the ring (not the selection): -1 is "before the first".
inline int adjacent_favorite_from(const FavoriteStore &s, int from, int direction, int ring_count) {
  const int span = ring_count <= 0 || ring_count >= static_cast<int>(FAVORITE_COUNT) ? static_cast<int>(FAVORITE_COUNT) : ring_count;
  int start = from;
  if (start < 0 || start >= span) start = direction > 0 ? -1 : 0;
  for (int n = 1; n <= span; n++) {
    const int i = (start + direction * n + span * 2) % span;
    if (s.favorites[i].used) return i;
  }
  return -1;
}
inline int adjacent_favorite(const FavoriteStore &s, int direction, int ring_count) {
  if (ring_count <= 0 || ring_count >= static_cast<int>(FAVORITE_COUNT)) return adjacent_favorite(s, direction);
  int start = s.selected;
  if (start < 0 || start >= ring_count) start = direction > 0 ? -1 : 0;
  for (int n = 1; n <= ring_count; n++) {
    int i = (start + direction * n + ring_count * 2) % ring_count;
    if (s.favorites[i].used) return i;
  }
  return -1;
}
}  // namespace esphome::hatch_plus
