// A favourite, a routine step and the restart note remember which of the night light's effects was playing (the
// rainbow, a candle, the ocean, breathing) in the room the rainbow's yes/no had: records from before read as they did.
#include "hatch_plus.h"
#include "routine.h"
#include <cassert>
#include <cstring>
using namespace esphome;
using namespace esphome::hatch_plus;
static ResumeRecord note;
struct Rig {
  light::LightState light, clock;
  media_player::MediaPlayer player;
  select::Select stock;
  hatch_night_light::HatchNightLight effect;   // the night light: which effect plays
  switch_::Switch repeat, show_clock, rainbow;
  text::Text text;
  hatch_display::HatchDisplay display;
  HatchPlus controller;
  int effect_calls{0}, light_calls_at_effect{-1}, rainbow_calls{0};
  // with_effects false: a light from before the other effects, with the rainbow switch alone.
  explicit Rig(bool with_effects = true, bool with_resume = false) {
    controller.set_light(&light); controller.set_media_player(&player);
    controller.set_stock_sound(&stock); controller.set_loop_switch(&repeat);
    controller.set_clock_switch(&show_clock); controller.set_clock_light(&clock);
    controller.set_text(&text); controller.set_display(&display);
    controller.set_rainbow_switch(&rainbow);
    if (with_effects) controller.set_night_light(&effect);
    repeat.on_control = [&](bool value) { player.make_call().set_command(value ? media_player::MEDIA_PLAYER_COMMAND_REPEAT_ONE : media_player::MEDIA_PLAYER_COMMAND_REPEAT_OFF).perform(); };
    stock.on_control = [&](const std::string &value) {
      if(value=="None") { player.make_call().set_command(media_player::MEDIA_PLAYER_COMMAND_STOP).perform(); return; }
      player.make_call().set_media_url("hatch-library:///"+value+".wav").perform();
    };
    // As the night light does: the switch is on while the rainbow is the effect that plays.
    effect.on_set = [&](hatch_night_light::effects::Kind kind) { ++effect_calls; light_calls_at_effect = light.calls; rainbow.state = kind == hatch_night_light::effects::RAINBOW; };
    rainbow.on_control = [&](bool on) { ++rainbow_calls; if (on) effect.now = hatch_night_light::effects::RAINBOW; else if (effect.now == hatch_night_light::effects::RAINBOW) effect.now = hatch_night_light::effects::NONE; };
    if (with_resume) {
      controller.set_resume_store(&note);
      controller.set_resume_uri([this]() { return player.playing ? player.uri : std::string(); });
      controller.set_orderly_restart(true);
    }
    controller.set_night_light_brightness(0.58f);
    controller.add_button("night", "night_light", "none");
    controller.setup();
  }
  void run(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 20) { clock_ms += 20; if (!player.queue.empty()) { player.tick(); if (player.stopping) player.finish_stop(); } controller.loop(); } }
  void drain() { run(5000); assert(player.queue.empty()); }
  void tap(const std::string &name) { controller.button_event(name, true); run(60); controller.button_event(name, false); run(400); }
};
int main() {
  // ---- the flags byte: the rainbow keeps its bit, the others have two bits that were spare ----
  assert(effect_of_flags(0) == EFFECT_NONE && effect_of_flags(FLAG_RAINBOW) == EFFECT_RAINBOW);
  assert(effect_of_flags(FLAG_STOCK_SCALE | FLAG_RAINBOW) == EFFECT_RAINBOW && effect_of_flags(FLAG_STOCK_SCALE | FLAG_CLOCK | FLAG_ROUTINE) == EFFECT_NONE);
  assert(effect_of_flags(0x08) == EFFECT_CANDLE && effect_of_flags(0x10) == EFFECT_OCEAN && effect_of_flags(0x18) == EFFECT_BREATHING);
  assert(effect_of_flags(0x19) == EFFECT_RAINBOW);   // both (never written): the rainbow, as a build from before reads it
  // With the sound: the third bit, 0x20, which was spare too; a build that knew two bits sees none there.
  assert(flags_with_effect(FLAG_STOCK_SCALE, EFFECT_SOUND) == (FLAG_STOCK_SCALE | 0x20) && effect_of_flags(0x20) == EFFECT_SOUND);
  // Aurora, sunset and twinkle: the last three numbers the three bits hold.
  assert(effect_of_flags(0x28) == EFFECT_AURORA && effect_of_flags(0x30) == EFFECT_SUNSET && effect_of_flags(0x38) == EFFECT_TWINKLE);
  assert(flags_with_effect(FLAG_STOCK_SCALE, EFFECT_TWINKLE) == (FLAG_STOCK_SCALE | 0x38) && effect_of_name("Aurora") == EFFECT_AURORA && effect_of_name("sunset") == EFFECT_SUNSET);
  assert(effect_of_name("With the sound") == EFFECT_SOUND && effect_of_name("sound") == EFFECT_SOUND);
  for (uint8_t e = 0; e < LIGHT_EFFECT_COUNT; e++)
    for (int flags : {0, 0x80, 0x86, 0x01, 0x18, 0x9F, 0xFF}) {
      const uint8_t with = flags_with_effect(static_cast<uint8_t>(flags), e);
      assert(effect_of_flags(with) == e);
      assert((with & ~(FLAG_RAINBOW | FLAG_EFFECT_MASK)) == (flags & ~(FLAG_RAINBOW | FLAG_EFFECT_MASK)));   // the rest is kept
      assert(((with & FLAG_RAINBOW) != 0) == (e == EFFECT_RAINBOW));   // what a build from before looks at
    }
  assert(effect_of_flags(flags_with_effect(FLAG_RAINBOW, LIGHT_EFFECT_COUNT)) == EFFECT_NONE);
  assert(effect_of_name("Candle") == EFFECT_CANDLE && effect_of_name("breathing") == EFFECT_BREATHING && effect_of_name("None") == 0 && effect_of_name("rainbow") == 1 && effect_of_name("ocean") == 3);
  assert(effect_of_name("") == -1 && effect_of_name("Disco") == -1);

  // ---- a favourite written from values (the page): the old yes/no and the new field ----
  {
    Favorite f{};
    FavoriteSpec s; s.light_on = true; s.rgbw[0] = 255; s.rgbw[3] = 0; s.clock = 0.5f;
    s.rainbow = true;                                    // as a page from before sends it
    assert(favorite_from_spec(s, f) && f.flags == (FLAG_STOCK_SCALE | FLAG_CLOCK | FLAG_RAINBOW));
    assert(spec_of_favorite(f).rainbow && spec_of_favorite(f).effect == EFFECT_RAINBOW);
    s.rainbow = false; s.effect = EFFECT_OCEAN;
    assert(favorite_from_spec(s, f) && f.flags == (FLAG_STOCK_SCALE | FLAG_CLOCK | 0x10));
    assert(!spec_of_favorite(f).rainbow && spec_of_favorite(f).effect == EFFECT_OCEAN && spec_of_favorite(f).clock == 0.5f);
    s.rainbow = true; s.effect = EFFECT_CANDLE;          // both: the field that names one wins
    assert(favorite_from_spec(s, f) && effect_of_flags(f.flags) == EFFECT_CANDLE && !(f.flags & FLAG_RAINBOW));
    s.light_on = false; s.uri = "hatch-library:///a.wav";   // no light: no effect
    assert(favorite_from_spec(s, f) && effect_of_flags(f.flags) == EFFECT_NONE);
    s.light_on = true; s.effect = LIGHT_EFFECT_COUNT;
    assert(!favorite_from_spec(s, f));
    // A record as the first build with the rainbow wrote it (the byte holds 1 and nothing else).
    Favorite old{}; old.used = 1; old.light_on = 1; old.red = 1; old.brightness = 0.4f; old.color_brightness = 1; old.flags = 1;
    assert(valid_favorite(old) && spec_of_favorite(old).rainbow && spec_of_favorite(old).effect == EFFECT_RAINBOW);
  }
  // ---- a routine's later step: the byte that held the rainbow's 0 or 1 holds the effect ----
  {
    RoutineStep step{}; step.light_on = 1; step.rgbw[0] = 255; step.brightness = 30;
    Favorite f{};
    step.effect = 1; assert(make_routine_favorite(step, f) && f.flags & FLAG_RAINBOW);
    step.effect = 0; assert(make_routine_favorite(step, f) && effect_of_flags(f.flags) == EFFECT_NONE);
    step.effect = EFFECT_BREATHING; assert(make_routine_favorite(step, f) && effect_of_flags(f.flags) == EFFECT_BREATHING);
    step.effect = EFFECT_SOUND; assert(make_routine_favorite(step, f) && effect_of_flags(f.flags) == EFFECT_SOUND);
    step.effect = LIGHT_EFFECT_COUNT; assert(!make_routine_favorite(step, f));
  }

  preferences = Preferences{};
  {
    // A build from before: the rainbow switch alone. Slot 1 is saved while the rainbow plays: an old record.
    Rig r(false);
    r.stock.state = "Ocean"; r.text.state = "x"; r.player.volume = 0.3f;
    r.light.remote_values = {true, 1.0f, 0.0f, 0.0f, 0.0f, 0.4f, 1.0f};
    r.rainbow.state = true;
    assert(r.controller.store_preset(1, "Rainbow"));
    assert(r.controller.can_light_effect(EFFECT_RAINBOW) && !r.controller.can_light_effect(EFFECT_CANDLE) && r.controller.light_effect() == EFFECT_RAINBOW);
    r.rainbow.state = false;
  }
  {
    // This build, reading the same flash: the old record starts the rainbow, on the light itself.
    Rig r;
    assert(r.controller.can_light_effect(EFFECT_BREATHING) && r.controller.light_effect() == EFFECT_NONE);
    assert(r.controller.apply_preset(1)); r.drain();
    assert(r.effect.now == hatch_night_light::effects::RAINBOW && r.rainbow.state && r.effect_calls == 1 && r.light_calls_at_effect == 1);   // after the colour
    assert(r.rainbow_calls == 0);                         // the switch itself is the light's to move
    // Slots 2-4: a candle, the ocean (over blue), breathing in green; slot 5 a plain colour; slot 6 dark.
    r.light.remote_values = {true, 1.0f, 0.5f, 0.0f, 0.0f, 0.3f, 1.0f}; r.effect.now = hatch_night_light::effects::CANDLE; r.rainbow.state = false;
    assert(r.controller.store_preset(2, "Candle"));
    r.light.remote_values = {true, 0.0f, 0.0f, 1.0f, 0.0f, 0.6f, 1.0f}; r.effect.now = hatch_night_light::effects::OCEAN;
    assert(r.controller.store_preset(3, "Ocean"));
    r.light.remote_values = {true, 0.0f, 1.0f, 0.0f, 0.0f, 0.2f, 1.0f}; r.effect.now = hatch_night_light::effects::BREATHING;
    assert(r.controller.store_preset(4, "Breathing"));
    r.effect.now = hatch_night_light::effects::NONE;
    assert(r.controller.store_preset(5, "Green"));
    r.effect.now = hatch_night_light::effects::CANDLE; r.light.remote_values.on = false;
    assert(r.controller.store_preset(6, "Dark"));      // an effect left on with the light off is no effect
    r.effect.now = hatch_night_light::effects::NONE;
    assert(r.effect_calls == 1);                          // saving does not touch the light
  }
  {
    Rig r;
    for (int slot = 1; slot <= 4; slot++) {
      const int calls = r.effect_calls;
      assert(r.controller.apply_preset(slot)); r.drain();
      assert(r.effect.now == slot && r.effect_calls == calls + 1 && r.controller.light_effect() == slot);
      assert(r.light_calls_at_effect == r.light.calls);   // after the light was given its colour, not before
      assert(r.rainbow.state == (slot == 1));
    }
    assert(r.light.remote_values.green == 1.0f && r.light.remote_values.brightness == 0.2f);   // breathing keeps its colour
    // The same slot again: asked once more (the light keeps its place in it).
    assert(r.controller.apply_preset(4)); r.drain();
    assert(r.effect.now == hatch_night_light::effects::BREATHING);
    // A plain colour ends it; again, and the light is left alone.
    int calls = r.effect_calls;
    assert(r.controller.apply_preset(5)); r.drain();
    assert(r.effect.now == hatch_night_light::effects::NONE && r.effect_calls == calls + 1);
    assert(r.controller.apply_preset(5)); r.drain();
    assert(r.effect_calls == calls + 1);
    assert(r.controller.apply_preset(3)); r.drain();
    assert(r.controller.apply_preset(6)); r.drain();
    assert(r.effect.now == hatch_night_light::effects::NONE && !r.light.remote_values.on);
    // Saving over a slot from the Hatch's buttons keeps the effect as it is at that moment, or takes it away.
    assert(r.controller.apply_preset(5)); r.drain();
    r.effect.now = hatch_night_light::effects::OCEAN;
    assert(r.controller.capture(5));
    r.effect.now = hatch_night_light::effects::NONE;
    assert(r.controller.apply_preset(5)); r.drain();
    assert(r.effect.now == hatch_night_light::effects::OCEAN);
    r.effect.now = hatch_night_light::effects::NONE;
    assert(r.controller.capture(5));
    assert(r.controller.apply_preset(2)); r.drain();
    assert(r.controller.apply_preset(5)); r.drain();
    assert(r.effect.now == hatch_night_light::effects::NONE);

    // The night-light button covers an effect with its own plain light, and gives it back.
    assert(r.controller.apply_preset(2)); r.drain();
    assert(r.effect.now == hatch_night_light::effects::CANDLE);
    r.tap("night");
    assert(r.effect.now == hatch_night_light::effects::NONE && r.light.remote_values.white == 1.0f);
    r.tap("night");
    assert(r.effect.now == hatch_night_light::effects::CANDLE && r.light.remote_values.green == 0.5f && r.light_calls_at_effect == r.light.calls);
  }
  {
    // The build from before again: the records of the others play as their plain colour, the rainbow as ever, and
    // saving another slot leaves them in the flash.
    Rig r(false);
    assert(r.controller.apply_preset(2)); r.drain();
    assert(r.light.remote_values.on && r.light.remote_values.green == 0.5f && !r.rainbow.state && r.rainbow_calls == 0);
    assert(r.controller.apply_preset(1)); r.drain();
    assert(r.rainbow.state && r.rainbow_calls == 1);
    assert(r.controller.apply_preset(3)); r.drain();
    assert(!r.rainbow.state);
    assert(r.controller.store_preset(7, "Other"));
  }
  {
    Rig r;
    assert(r.controller.apply_preset(2)); r.drain();
    assert(r.effect.now == hatch_night_light::effects::CANDLE);
  }

  // ---- the note for a restart: the byte that held the rainbow's 0 or 1 holds the effect ----
  std::memset(&note, 0, sizeof(note));
  preferences = Preferences{}; clock_ms = 5000;
  {
    Rig r(true, true);
    r.run(7000);
    r.light.remote_values = {true, 0.0f, 0.0f, 1.0f, 0.0f, 0.3f, 1.0f};
    r.effect.now = hatch_night_light::effects::BREATHING;
    r.run(1500);
    assert(valid_resume(note) && note.light_on == 1 && note.effect == EFFECT_BREATHING);
    ResumeRecord bad = note; bad.effect = LIGHT_EFFECT_COUNT; bad.check = resume_check(bad);
    assert(!valid_resume(bad));
    ResumeRecord old = note; old.effect = 1; old.check = resume_check(old);   // as a build from before notes the rainbow
    assert(valid_resume(old));
  }
  {
    clock_ms += 20000;
    Rig r(true, true);
    r.light.remote_values = {true, 0.0f, 0.0f, 1.0f, 0.0f, 0.3f, 1.0f};   // ESPHome puts the light back by itself, without the effect
    r.run(6200);
    assert(r.effect.now == hatch_night_light::effects::BREATHING && r.effect_calls == 1 && r.light_calls_at_effect == 1);
  }
  {
    // A note from a build before this one, with the rainbow: the rainbow comes back.
    clock_ms += 20000;
    note.effect = 1; note.attempts = 0; note.check = resume_check(note);
    Rig r(true, true);
    r.light.remote_values = {true, 0.0f, 0.0f, 1.0f, 0.0f, 0.3f, 1.0f};
    r.run(6200);
    assert(r.effect.now == hatch_night_light::effects::RAINBOW && r.rainbow.state);
  }
  return 0;
}
