// The Hatch's page, what it reads: the state, what stays until the next start, the touch ring and the schedules,
// what happened lately, and the card's sound files (web_api.h).
#include "web_api.h"
#if __has_include("esphome/components/hatch_plus_power/battery_display.h")
#include "esphome/components/hatch_plus_power/battery_display.h"
#define USE_HATCH_WEB_BATTERY_DISPLAY
#endif
#include "esphome/components/sd_cache/recordings.h"

namespace esphome::hatch_web {
// What does not change while the Hatch runs and costs something to put together or is better not sent every few
// seconds (the page asks once, not with every look at the state).
Reply Api::about_(const access::Where &where) {
  JsonDocument doc;
  doc["rev"] = revision();
  doc["name"] = dev_.name();
  doc["fw"] = dev_.firmware();
  { const std::string parts = dev_.partitions(); if (!parts.empty()) doc["partitions"] = parts; }
  doc["stock_identity"] = dev_.stock_identity();
  // This unit's update password installs any firmware over the network. It is told to Home Assistant's own
  // connection and never to the page, signed in or not (access.h: tells_update_password); the page at home is
  // told only where it is to be had.
  if (const auto pw = dev_.update_password(); !pw.empty()) {
    if (access::tells_update_password(where)) doc["update_password"] = pw;
    else if (!where.on_ap) doc["update_password_in_ha"] = true;
  }
  // What the Hatch will take, so the page can say so before it asks and keeps no numbers of its own (web_limits.h,
  // sd_cache/recordings.h).
  auto lim = doc["limits"].to<JsonObject>();
  auto password = lim["password"].to<JsonObject>();
  password["min"] = limits::PASSWORD_MIN;
  password["max"] = limits::PASSWORD_MAX;
  password["marks"] = limits::PASSWORD_MARKS;
  password["rule"] = limits::PASSWORD_RULE;
  lim["label"] = limits::LABEL_MAX;
  auto upload = lim["upload"].to<JsonObject>();
  upload["max_bytes"] = sd_cache::recordings::MAX_BYTES;
  upload["formats"] = sd_cache::recordings::FORMATS;
  auto types = upload["types"].to<JsonArray>();
  for (const auto kind : {sd_cache::audio_ext::Kind::MP3, sd_cache::audio_ext::Kind::WAV, sd_cache::audio_ext::Kind::FLAC})
    if (sd_cache::audio_ext::storable(kind)) types.add(sd_cache::audio_ext::ending(kind));
  return internal::json(doc);
}
Reply Api::state_(const access::Where &where) {
  using internal::pct;
  const bool setup = where.on_ap;
  JsonDocument doc;
  doc["name"] = dev_.name();
  doc["label"] = dev_.label();
  doc["fw"] = dev_.firmware();
  const bool ha = dev_.home_assistant();
  doc["ha"] = ha;
  doc["setup"] = setup;
  doc["browser_password"] = dev_.browser_password_enabled();
  doc["first_login"] = dev_.first_login_required();
  doc["has_password"] = dev_.has_browser_password();
  doc["has_wifi"] = where.has_wifi;
  // Over its own network a Hatch that has a home Wi-Fi shows what is on and takes nothing until its bottom button
  // has been pressed (access.h).
  if (access::gate(0, where) == access::Gate::PRESS_BUTTON) doc["needs_button"] = true;
  if (setup) {
    const std::string failed = dev_.join_failed();
    if (!failed.empty()) doc["join_failed"] = failed;
    auto seen = doc["networks"].to<JsonArray>();
    for (const auto &n : dev_.wifi_seen()) {
      auto o = seen.add<JsonObject>();
      o["ssid"] = n.ssid;
      o["rssi"] = n.rssi;
      o["secure"] = n.secure;
    }
  }
  if (doc["first_login"].as<bool>()) return internal::json(doc);
  doc["up"] = dev_.uptime_s();
  doc["rev"] = revision();
  const auto t = dev_.time();
  auto time = doc["time"].to<JsonObject>();
  time["valid"] = t.valid;
  time["h"] = t.hour;
  time["m"] = t.minute;
  time["dow"] = t.day_of_week;
  const auto z = dev_.zone_now();
  time["zone"] = z.name;
  time["zone_from"] = z.from;
  time["rule"] = z.rule;
  time["ha"] = z.ha;
  const auto n = dev_.net();
  auto net = doc["wifi"].to<JsonObject>();
  net["ssid"] = n.ssid;
  net["ip"] = n.ip;
  net["rssi"] = n.rssi;
  const auto p = dev_.power();
  auto power = doc["power"].to<JsonObject>();
  if (p.battery >= 0) power["battery"] = static_cast<int>(std::lround(p.battery));
  power["ext"] = p.external;
  power["wireless"] = p.wireless;
  if (p.battery >= 0 && (p.external || p.wireless)) {
    power["charging"] = p.charging;
#ifdef USE_HATCH_WEB_BATTERY_DISPLAY
    // How long until it reads full, by the rates the shown level rises with while charging (an estimate).
    if (p.charging) power["full_min"] = static_cast<int>(std::lround(hatch_plus_power::BatteryDisplay::minutes_to_full(p.battery)));
#endif
  }
  const auto l = dev_.light();
  auto light = doc["light"].to<JsonObject>();
  light["on"] = l.on;
  auto c = light["rgbw"].to<JsonArray>();
  for (int i = 0; i < 4; i++) c.add(l.rgbw[i]);
  light["b"] = pct(l.brightness);
  light["rainbow"] = l.rainbow;
  light["effect"] = hatch_plus::LIGHT_EFFECT_KEYS[l.effect < hatch_plus::LIGHT_EFFECT_COUNT ? l.effect : 0];
  // The effects this Hatch's light can play besides the rainbow (none on a build from before them).
  if (dev_.light_effects()) {
    auto effects = light["effects"].to<JsonArray>();
    for (int i = 1; i < hatch_plus::LIGHT_EFFECT_COUNT; i++) effects.add(hatch_plus::LIGHT_EFFECT_KEYS[i]);
  }
  if (dev_.sound_depth() >= 0) light["depth"] = dev_.sound_depth();
  const auto s = dev_.sound();
  auto sound = doc["sound"].to<JsonObject>();
  sound["state"] = s.state == Playing::PLAYING ? "playing" : s.state == Playing::PAUSED ? "paused" : "idle";
  sound["vol"] = pct(s.volume);
  sound["muted"] = s.muted;
  sound["loop"] = s.loop;
  sound["uri"] = s.uri;
  if (s.position >= 0) sound["pos"] = std::lround(s.position * 10.0f) / 10.0;
  if (s.duration > 0) sound["dur"] = std::lround(s.duration * 10.0f) / 10.0;
  const auto k = dev_.clock();
  auto clock = doc["clock"].to<JsonObject>();
  clock["show"] = k.show;
  clock["follow"] = k.follow;
  clock["held"] = k.held;
  clock["b"] = pct(k.brightness);
  if (k.has_text) clock["text"] = k.text;
  doc["lock"] = dev_.locked();
  const auto settings = dev_.local_settings();
  auto controls = doc["local_controls"].to<JsonObject>();
  controls["clock_24h"] = settings.clock_24h != 0;
  controls["alarms_enabled"] = settings.alarms_enabled != 0;
  controls["manual_lock"] = dev_.manual_lock();
  internal::write_local_rule(controls["clock"].to<JsonObject>(), settings.clock);
  internal::write_local_rule(controls["child_lock"].to<JsonObject>(), settings.lock);
  doc["fav"] = dev_.favorite();
  doc["step"] = dev_.routine_step();
  doc["snooze_minutes"] = dev_.snooze_minutes();
  doc["snoozed_minutes"] = dev_.snoozed_minutes();
  doc["off_in"] = (dev_.off_in_ms() + 999) / 1000;
  doc["loudest"] = dev_.loudest();
  const auto hl = dev_.health();
  auto health = doc["health"].to<JsonObject>();
  health["card"] = hl.card_problem;
  health["amp"] = hl.amp_problem;
  health["stuck"] = hl.sound_stuck;
  health["reconnecting"] = hl.reconnecting;
  health["restart"] = hl.restart_reason;
  if (hl.starts >= 0) health["starts"] = hl.starts;
  if (const auto up = dev_.update_now(); up.supported && !setup) {
    auto u = doc["update"].to<JsonObject>();
    u["current"] = up.current;
    u["latest"] = up.latest;
    u["state"] = up.state;
    if (up.progress >= 0) u["progress"] = up.progress;
    if (up.automatic >= 0) u["auto"] = up.automatic == 1;
    if (up.early >= 0) u["early"] = up.early == 1;
    if (up.has_address) u["address"] = up.address;
    if (up.trial) u["trial"] = true;
    if (up.unchecked) u["unchecked"] = true;
    if (up.older) u["older"] = true;
    if (!up.refused.empty()) u["refused"] = up.refused;
  }
  if (const auto tr = dev_.travel_now(); tr.supported) {
    auto t = doc["travel"].to<JsonObject>();
    t["on"] = tr.on;
    if (tr.page_s > 0) t["page_s"] = tr.page_s;
  }
  return internal::json(doc);
}
Reply Api::items_() {
  JsonDocument doc;
  const auto copy = copy_stores_();
  if (!copy) return internal::fail("The Hatch is busy", 503);
  const auto &st = *copy;
  const int r = ring::ring_size(st);
  doc["rev"] = revision();
  doc["room"] = ring::ring_room(st);
  auto items = doc["ring"].to<JsonArray>();
  for (int i = 0; i < r; i++) {
    auto o = items.add<JsonObject>();
    const auto &f = st.favorites.favorites[i];
    o["used"] = static_cast<bool>(f.used);
    if (f.used) item_json_(o, f);
  }
  auto scheds = doc["scheds"].to<JsonArray>();
  for (int i = 0; i < static_cast<int>(hatch_plus::SCHEDULE_COUNT); i++) {
    const auto &e = st.schedules.entries[i];
    if (!e.used) continue;
    auto o = scheds.add<JsonObject>();
    o["i"] = i;
    o["h"] = e.hour;
    o["m"] = e.minute;
    o["days"] = e.days;
    o["minutes"] = e.minutes;
    o["enabled"] = !e.paused;   // not "on": that is the step's light
    o["slot"] = e.slot;
    o["fade_in"] = e.fade_in;
    o["fade_out"] = e.fade_out;
    o["sound_in"] = e.sound_in;
    o["once"] = e.once != 0;
    o["sunrise"] = e.sunrise != 0;
    o["skip"] = e.skip;
    const auto &f = st.favorites.favorites[e.slot];
    if (f.used) item_json_(o, f);
  }
  doc["sched_room"] = ring::free_entry(st.schedules) >= 0 && ring::free_slot_above(st, r) >= 0;
  return internal::json(doc);
}
// The routines and the top ring's order that the original firmware kept on the card (its RDL_data.ini), byte for
// byte: a binary file, so its kind says so. 404 with the reason where there is none.
Reply Api::stock_() {
  Reply reply;
  const std::string why = dev_.stock_favorites(reply.body);
  if (!why.empty()) return internal::fail(why.c_str(), 404);
  reply.type = "application/octet-stream";
  return reply;
}
Reply Api::recent_() {
  JsonDocument doc;
  auto list = doc["recent"].to<JsonArray>();
  const auto events = dev_.recent();
  for (const auto &e : events) {
    auto o = list.add<JsonObject>();
    o["what"] = std::string(e.what);   // copied: the list is gone before the reply is written
    o["who"] = std::string(e.who);
    if (e.wall_s != 0) o["at"] = e.wall_s;
    o["up"] = e.up_s;
  }
  doc["up"] = dev_.uptime_s();
  return internal::json(doc);
}
void Api::item_json_(JsonObject o, const Favorite &favorite) {
  internal::step_json(o, favorite);
  hatch_plus::RoutinePlan plan{};
  if (!dev_.routine(favorite, plan)) {
    // A length of the favourite's own (given by Home Assistant's app) is shown as what it amounts to: one step
    // that ends after that time. Saved from the page it becomes a plan like any other.
    const int minutes = hatch_plus::length_minutes(favorite.reserved);
    if (minutes <= 0) return;
    plan = hatch_plus::RoutinePlan{};
    plan.first.end = hatch_plus::StepEnd::TIMER;
    plan.first.seconds = static_cast<uint32_t>(minutes) * 60u;
  }
  auto out = o["plan"].to<JsonObject>();
  out["child_lock"] = plan.child_lock != 0;
  out["wake_alarm"] = plan.wake_alarm != 0;
  out["wait_if_playing"] = plan.wait_if_playing != 0;
  out["snooze_minutes"] = plan.snooze_minutes;
  internal::timing_json(out["timing"].to<JsonObject>(), plan.first);
  auto extra = out["extra"].to<JsonArray>();
  for (size_t i = 0; i < plan.extra_count; i++) {
    Favorite f{};
    if (!hatch_plus::make_routine_favorite(plan.extra[i], f)) break;
    auto step = extra.add<JsonObject>();
    internal::step_json(step, f);
    internal::timing_json(step["timing"].to<JsonObject>(), plan.extra[i].timing);
  }
}
Reply Api::library_(const std::string &query) {
  const std::string dir = internal::query_value(query, "dir");
  const int offset = std::atoi(internal::query_value(query, "offset").c_str());
  const auto list = dev_.library(dir.empty() ? "/" : dir, offset, 48);
  JsonDocument doc;
  if (!list.error.empty()) {
    doc["ok"] = false;
    doc["error"] = list.error;
    return internal::json(doc, 404);
  }
  auto entries = doc["entries"].to<JsonArray>();
  for (const auto &e : list.entries) {
    auto o = entries.add<JsonObject>();
    o["n"] = e.name;
    o["u"] = e.uri;
    if (e.directory) o["d"] = true; else o["s"] = e.size;
  }
  doc["next"] = list.next;
  doc["more"] = list.more;
  return internal::json(doc);
}
}  // namespace esphome::hatch_web
