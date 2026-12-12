// The light and the clock's light: the lamp as LightSound reaches it (Outputs) and its effects, what the night-light
// button's own light is, everything off, and the clock held at a favourite's level or following the night light.
// The thin layer over ESPHome's lights; must not know schedules.
#include "hatch_plus.h"
#include "esphome/core/log.h"
#include "esphome/core/hal.h"
#include <cmath>
#include <cstdio>

#ifdef USE_HATCH_PLUS_NIGHT_LIGHT
#include "esphome/components/hatch_night_light/hatch_night_light.h"
#endif

namespace esphome::hatch_plus {
static const char *const TAG = "hatch_plus";
#ifdef USE_HATCH_PLUS_NIGHT_LIGHT
// The effect goes to the light and comes from it as its number: the two lists are one list.
static_assert(static_cast<uint8_t>(hatch_night_light::effects::NONE) == EFFECT_NONE &&
              static_cast<uint8_t>(hatch_night_light::effects::RAINBOW) == EFFECT_RAINBOW &&
              static_cast<uint8_t>(hatch_night_light::effects::CANDLE) == EFFECT_CANDLE &&
              static_cast<uint8_t>(hatch_night_light::effects::OCEAN) == EFFECT_OCEAN &&
              static_cast<uint8_t>(hatch_night_light::effects::BREATHING) == EFFECT_BREATHING &&
              static_cast<uint8_t>(hatch_night_light::effects::SOUND) == EFFECT_SOUND &&
              static_cast<uint8_t>(hatch_night_light::effects::AURORA) == EFFECT_AURORA &&
              static_cast<uint8_t>(hatch_night_light::effects::SUNSET) == EFFECT_SUNSET &&
              static_cast<uint8_t>(hatch_night_light::effects::TWINKLE) == EFFECT_TWINKLE &&
              static_cast<uint8_t>(hatch_night_light::effects::SKIN_TO_SKIN) == EFFECT_SKIN_TO_SKIN &&
              static_cast<uint8_t>(hatch_night_light::effects::SILENT_DRIFT) == EFFECT_SILENT_DRIFT &&
              static_cast<uint8_t>(hatch_night_light::effects::COASTAL_MIST) == EFFECT_COASTAL_MIST &&
              static_cast<uint8_t>(hatch_night_light::effects::INFANT_MASSAGE) == EFFECT_INFANT_MASSAGE &&
              static_cast<uint8_t>(hatch_night_light::effects::MORNING_DEW) == EFFECT_MORNING_DEW &&
              static_cast<uint8_t>(hatch_night_light::effects::MORNING_GLORY) == EFFECT_MORNING_GLORY &&
              static_cast<uint8_t>(hatch_night_light::effects::AMETHYST) == EFFECT_AMETHYST &&
              static_cast<uint8_t>(hatch_night_light::effects::CHERRY_BLOSSOM) == EFFECT_CHERRY_BLOSSOM &&
              hatch_night_light::effects::KIND_COUNT == LIGHT_EFFECT_COUNT,
              "hatch_plus and hatch_night_light number the light's effects differently");
#endif
void HatchPlus::snapshot_light_(Favorite &f) const {
  const auto &v = light_->remote_values;
  f.light_on = v.is_on();
  LightSnapshot::of(v).to_record(f);
  f.volume = player_->volume;
  f.flags |= FLAG_STOCK_SCALE;  // The light's brightness is on the original firmware's scale.
  // Without the light's effects or the switch a record keeps what it had: a build without them does not forget it.
  if (night_light_ != nullptr)
    f.flags = flags_with_effect(f.flags, f.light_on ? light_effect() : EFFECT_NONE);
  else if (rainbow_ != nullptr)
    f.flags = static_cast<uint8_t>((f.flags & ~FLAG_RAINBOW) | (f.light_on && rainbow_->state ? FLAG_RAINBOW : 0));
}
uint8_t HatchPlus::light_effect() const {
#ifdef USE_HATCH_PLUS_NIGHT_LIGHT
  if (night_light_ != nullptr) {
    const auto effect = static_cast<uint8_t>(night_light_->effect());
    return effect < LIGHT_EFFECT_COUNT ? effect : EFFECT_NONE;
  }
#endif
  return rainbow_ != nullptr && rainbow_->state ? EFFECT_RAINBOW : EFFECT_NONE;
}
// With only the rainbow switch (a light from before the other effects), the others are no effect.
void HatchPlus::set_light_effect(uint8_t effect) {
#ifdef USE_HATCH_PLUS_NIGHT_LIGHT
  if (night_light_ != nullptr) {
    if (effect >= LIGHT_EFFECT_COUNT) effect = EFFECT_NONE;
    // An effect is asked for again even when it plays (the light keeps its place in it); "none" only ends one.
    if (effect != EFFECT_NONE || light_effect() != EFFECT_NONE)
      night_light_->set_effect(static_cast<hatch_night_light::effects::Kind>(effect));
    return;
  }
#endif
  if (rainbow_ == nullptr) return;
  if (effect == EFFECT_RAINBOW) rainbow_->turn_on();
  else if (rainbow_->state) rainbow_->turn_off();
}
void HatchPlus::out_light_to(bool on, const LightSnapshot &to, uint32_t ms, bool end_effect) {
  auto call = light_->make_call();
  call.set_color_mode_if_supported(light::ColorMode::RGB_WHITE);
  if (end_effect) call.set_effect(static_cast<uint32_t>(0));
  call.set_state(on);
  to.put(call);
  call.set_transition_length(ms).perform();
}
void HatchPlus::out_light_off() { light_->turn_off().perform(); }
void HatchPlus::out_brightness(float brightness, uint32_t ms) {
  light_->make_call().set_brightness(brightness).set_transition_length(ms).perform();
}
void HatchPlus::out_light_level(bool on, float brightness) {
  light_->make_call().set_state(on).set_brightness(brightness).set_transition_length(0).perform();
}
bool HatchPlus::capture_night_light() {
  const auto &v = light_->remote_values;
  if (!v.is_on() || !(v.get_brightness() > 0.0f)) return false;
  NightLightStore s{};
  LightSnapshot::of(v).to_record(s);
  if (!valid_night_light(s)) return false;
  stores_.set_night_light(s);
  night_dirty_ = false;
  return stores_.write_night_light();
}
bool HatchPlus::set_night_light(float red, float green, float blue, float white, float brightness) {
  NightLightStore s{};
  const bool colour = red > 0.0f || green > 0.0f || blue > 0.0f;
  if (colour) { s.red = red; s.green = green; s.blue = blue; s.color_brightness = 1.0f; s.white = white; }
  else { s.red = s.green = s.blue = 1.0f; s.color_brightness = 0.0f; s.white = white > 0.0f ? white : 1.0f; }
  s.brightness = brightness;
  if (!valid_night_light(s)) return false;
  stores_.set_night_light(s);
  night_dirty_ = false;
  if (light_sound_.night_active() && light_->remote_values.is_on()) light_sound_.send_light(LightSnapshot::of_record(s), LIGHT_FADE_MS);
  return stores_.write_night_light();
}
std::string HatchPlus::night_light_text() const {
  const auto byte = [](float v) { return static_cast<int>(v * 255.0f + 0.5f); };
  char text[40];
  snprintf(text, sizeof(text), "%d,%d,%d,%d,%d", byte(night_.color_brightness * night_.red),
           byte(night_.color_brightness * night_.green), byte(night_.color_brightness * night_.blue), byte(night_.white),
           static_cast<int>(night_.brightness * 100.0f + 0.5f));
  return text;
}
void HatchPlus::stop() {
  touched_ = true;
  if (routine_on_() || scheduler_.end_set()) note_(who_now_(), "Turned off");
  light_sound_.end_slow_sound();
  handed_over_ = false;
  cancel_routine_();
  scheduler_.forget_run();
  light_sound_.night_over();
  input_.cancel_taps();
  release_clock_();
  scheduler_.everything_off();
  light_->turn_off().perform();  // Fades with the light's default transition.
  light_sound_.fade_out_and_stop();
}
// A favourite's light or any sound is on (the night-light button's own light does not count).
bool HatchPlus::routine_on_() const {
  return runner_.slot() >= 0 || light_sound_.favourite_light_on() || scheduler_.winding_down() || playing_() || !light_sound_.fade_idle();
}
// ---- A clock level of a favourite's own -----------------------------------------------------------
// By default the clock is the Hatch's: as bright as the night light (follow_clock_), or as set by hand. A favourite
// can hold it at a level of its own while it is on (FLAG_CLOCK), and a routine that Home Assistant runs asks for the
// same with hold_clock(). The hold ends when a favourite without one is applied, when everything is turned off, a
// few seconds after nothing is on any more (turned off from an app, which the controller does not hear of), and
// when someone sets the clock by hand: it is theirs then, at what they chose.
void HatchPlus::hold_clock(float brightness) {
  if (std::isfinite(brightness) && brightness > 0.0f) hold_clock_(brightness);
  else release_clock_();
}
void HatchPlus::hold_clock_(float brightness) {
  if (clock_light_ == nullptr) return;
  // What the clock was set to, for a Hatch that does not follow the light: it goes back to that afterwards.
  if (!clock_held_) clock_own_ = clock_light_->remote_values.get_brightness();
  clock_held_ = true;
  clock_held_step_ = static_cast<uint8_t>(clock_step(brightness));
  clock_idle_since_ = millis();
  clock_light_->make_call().set_brightness(setting_of_step(clock_held_step_)).set_transition_length(0).perform();
}
void HatchPlus::release_clock_() {
  if (!clock_held_) return;
  clock_held_ = false;
  // Following: follow_clock_() puts the clock right in this same loop. Not following: back to what it was set to.
  const bool follows = clock_follow_ != nullptr && clock_follow_->state;
  if (!follows && clock_light_ != nullptr && clock_own_ > 0.0f)
    clock_light_->make_call().set_brightness(clock_own_).set_transition_length(0).perform();
}
void HatchPlus::apply_clock_(const Favorite &f) {
  if (f.flags & FLAG_CLOCK) hold_clock_(f.clock_brightness);
  else release_clock_();
}
// The clock as bright as the night light, so a dim room has a dim clock (see clock_level). Left alone while the
// display is switched off, and while a light effect runs: the sound pulse moves the brightness thirty times a second.
void HatchPlus::follow_clock_() {
  if (clock_held_) {
    if (clock_light_ != nullptr && clock_light_->remote_values.is_on() &&
        clock_step(clock_light_->remote_values.get_brightness()) != clock_held_step_) {
      clock_held_ = false;  // set by hand since
    } else if (routine_on_() || input_.taps_pending()) {
      clock_idle_since_ = millis();
    } else if (static_cast<uint32_t>(millis() - clock_idle_since_) >= CLOCK_RELEASE_MS) {
      release_clock_();  // nothing is on any more
    }
    if (clock_held_) return;
  }
  if (clock_follow_ == nullptr || !clock_follow_->state || clock_light_ == nullptr || light_ == nullptr) return;
  if (!clock_light_->remote_values.is_on() || light_->get_current_effect_index() != 0) return;
  const int want = follow_step(light_->remote_values.is_on(), light_->remote_values.get_brightness());
  if (want == clock_step(clock_light_->remote_values.get_brightness())) return;
  clock_light_->make_call().set_brightness(setting_of_step(want)).set_transition_length(0).perform();
}
}  // namespace esphome::hatch_plus
