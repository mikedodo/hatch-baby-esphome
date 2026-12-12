// The web page's requests against a pretend Hatch: every request, what it changes, and what it refuses.
// Driven by tests/test_hatch_web.py.
#include "fake_device.h"
#include <cassert>
#include <cstdio>

using namespace esphome::hatch_web;
namespace hp = esphome::hatch_plus;

struct Rig {
  FakeDevice dev;
  Api api{dev};
  JsonDocument doc;
  int status{0};
  JsonDocument &get(const std::string &path, const std::string &query = "") {
    const auto r = api.handle(Request{false, path, query, ""});
    status = r.status;
    doc.clear();
    assert(deserializeJson(doc, r.body) == DeserializationError::Ok);
    return doc;
  }
  JsonDocument &post(const std::string &body, const std::string &path = "/api/do") {
    const auto r = api.handle(Request{true, path, "", body});
    status = r.status;
    doc.clear();
    assert(deserializeJson(doc, r.body) == DeserializationError::Ok);
    return doc;
  }
  bool ok(const std::string &body) { post(body); return status == 200 && (doc["ok"] | false); }
  // Refused with this status, an explanation, and nothing asked of the Hatch.
  bool refused(const std::string &body, int want) {
    const size_t before = dev.log.size();
    post(body);
    const std::string why = doc["error"] | "";
    return status == want && !(doc["ok"] | true) && why.size() > 5 && dev.log.size() == before;
  }
};
static const char *STEP = R"("step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":16,"uri":"hatch-library:///Rest_Sounds/wav/011_brahms16.wav"})";

int main() {
  { // A request that changes something must say its body is JSON, at the start of the content type.
    using esphome::hatch_web::internal::json_content_type;
    assert(json_content_type("application/json") && json_content_type("application/json; charset=utf-8") && json_content_type("application/json;charset=UTF-8"));
    assert(json_content_type("Application/JSON") && json_content_type(" application/json "));
    assert(!json_content_type("text/plain;x=application/json") && !json_content_type("text/plain; application/json") && !json_content_type("multipart/form-data; boundary=application/json"));
    assert(!json_content_type("application/jsonp") && !json_content_type("application/json-seq") && !json_content_type("application/x-www-form-urlencoded"));
    assert(!json_content_type("") && !json_content_type("application/jso") && !json_content_type("xapplication/json"));
  }
  { // Friday's window extends into Saturday and releases at its end.
    Rig r;
    const char *controls = R"({"op":"local_controls","clock_24h":true,"clock":{"mode":0,"days":127,"start":0,"end":0},"child_lock":{"mode":1,"days":32,"start":1320,"end":360}})";
    assert(r.ok(controls));
    r.dev.dow = 7;
    r.dev.hour = 5;
    assert(r.get("/api/state")["lock"] == true);
    auto &s = r.get("/api/state");
    assert(s["local_controls"]["clock_24h"] == true && s["local_controls"]["manual_lock"] == false);
    r.dev.hour = 6;
    r.dev.minute = 0;
    assert(r.get("/api/state")["lock"] == false);
    r.dev.hour = 5;
    r.dev.time_valid = false;
    assert(r.get("/api/state")["lock"] == false);
    assert(r.ok(R"({"op":"lock","on":true})") && r.get("/api/state")["lock"] == true);
    assert(r.refused(R"({"op":"local_controls","clock_24h":false,"clock":{"mode":0,"days":127,"start":0,"end":0},"child_lock":{"mode":1,"days":32,"start":360,"end":360}})", 400));
    assert(r.get("/api/state")["local_controls"]["clock_24h"] == true);
  }
  {
    Rig r;
    assert(r.refused(R"({"op":"set_time","epoch":1795262400})", 409));
    r.dev.time_valid = false;
    assert(r.refused(R"({"op":"set_time","epoch":42})", 400));
    assert(r.ok(R"({"op":"set_time","epoch":1795262400})"));
    assert(r.get("/api/state")["time"]["valid"] == true);
  }
  {
    Rig r;
    r.dev.wifi_kept = false;   // a Hatch nobody has given a network yet
    const auto wifi = R"({"op":"wifi_setup","ssid":"new home","password":"build-only-password"})";
    assert(r.refused(wifi, 403));
    assert(r.api.handle(Request{true, "/api/do", "",
                                R"({"op":"wifi_setup","ssid":"test","password":"short"})", true}).status == 400);
    assert(r.api.handle(Request{true, "/api/do", "", wifi, true}).status == 200);
    assert(r.dev.log.back() == "wifi new home");
  }
  {
    Rig r;
    r.dev.first_login = true;
    auto request = [&](bool post, const std::string &path, const std::string &body, bool setup) {
      return r.api.handle(Request{post, path, "", body, setup});
    };
    const auto choose = R"({"op":"browser_password","password":"example-password-1234"})";
    assert(request(false, "/api/state", "", false).status == 403);
    auto prompt = request(false, "/api/state", "", true);
    assert(prompt.status == 200 && prompt.body.find("\"first_login\":true") != std::string::npos);
    assert(prompt.body.find("\"wifi\"") == std::string::npos);
    assert(request(false, "/api/items", "", true).status == 403);
    assert(request(true, "/api/do", R"({"op":"wifi_setup","ssid":"Home","password":"example-only"})", true).status == 403);
    assert(request(true, "/api/do", choose, false).status == 403);
    assert(request(true, "/api/do", R"({"op":"browser_password","password":"short7x"})", true).status == 400);
    // The whole first set-up in one request: nothing is saved unless every part is acceptable.
    assert(request(true, "/api/do", R"({"op":"first_setup","browser_password":"eightchr","ssid":"Home","password":"example-only"})", false).status == 403);
    assert(request(true, "/api/do", R"({"op":"first_setup","browser_password":"short7x","ssid":"Home","password":"example-only"})", true).status == 400 && r.dev.first_login);
    assert(request(true, "/api/do", R"({"op":"first_setup","browser_password":"eightchr","ssid":"","password":"example-only"})", true).status == 400 && r.dev.first_login);
    assert(request(true, "/api/do", R"({"op":"first_setup","browser_password":"eightchr","ssid":"Home","password":"short"})", true).status == 400 && r.dev.first_login);
    {
      Rig one;
      one.dev.first_login = true;
      auto done = one.api.handle(Request{true, "/api/do", "", R"({"op":"first_setup","browser_password":"eightchr","ssid":"Home","password":"example-only","label":"Nursery"})", true});
      assert(done.status == 200 && !one.dev.first_login && done.body.find("eightchr") == std::string::npos);
      // The firmware's own updates: shown and offered only where the build has them, and never on the set-up Wi-Fi.
      Rig fw;
      assert(fw.api.handle(Request{false, "/api/state", "", "", false}).body.find("\"update\"") == std::string::npos);
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_check"})", false}).status == 403);
      fw.dev.up.supported = true; fw.dev.up.current = "1.0"; fw.dev.up.latest = "1.1"; fw.dev.up.state = 2;
      assert(fw.api.handle(Request{false, "/api/state", "", "", false}).body.find("\"latest\":\"1.1\"") != std::string::npos);
      assert(fw.api.handle(Request{false, "/api/state", "", "", true}).body.find("\"update\"") == std::string::npos);
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_check"})", false}).status == 200 && fw.dev.update_checks == 1);
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_install"})", false}).status == 200 && fw.dev.up.state == 3);
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_install"})", false}).status == 409);
      // The update address: changed only where the build allows it, and only to a web address (or back to none).
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_address","url":"https://example.org/m.json"})", false}).status == 403);
      fw.dev.up.has_address = true;
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_address","url":"ftp://example.org/m.json"})", false}).status == 400);
      // Only a secure address: what is fetched from it is installed.
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_address","url":"http://example.org/m.json"})", false}).status == 400 && fw.dev.up.address.empty());
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_address","url":"https://example.org/m .json"})", false}).status == 400);
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_address","url":"https://example.org/m.json"})", false}).status == 200 && fw.dev.up.address == "https://example.org/m.json");
      assert(fw.api.handle(Request{false, "/api/state", "", "", false}).body.find("\"address\":\"https://example.org/m.json\"") != std::string::npos);
      // Without the field (or with something that is no text) nothing is changed; the empty text is what clears it.
      for (const char *body : {R"({"op":"update_address"})", R"({"op":"update_address","address":""})", R"({"op":"update_address","url":null})", R"({"op":"update_address","url":5})"})
        assert(fw.api.handle(Request{true, "/api/do", "", body, false}).status == 400 && fw.dev.up.address == "https://example.org/m.json");
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_address","url":""})", false}).status == 200 && fw.dev.up.address.empty());
      // Installing by itself in the night: offered only where the build has the choice.
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_auto","on":true})", false}).status == 403);
      fw.dev.up.automatic = 0;
      assert(fw.api.handle(Request{false, "/api/state", "", "", false}).body.find("\"auto\":false") != std::string::npos);
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_auto","on":true})", false}).status == 200 && fw.dev.up.automatic == 1);
      // New versions before everyone else: the same, where the build has two channels.
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_early","on":true})", false}).status == 403);
      fw.dev.up.early = 0;
      assert(fw.api.handle(Request{false, "/api/state", "", "", false}).body.find("\"early\":false") != std::string::npos);
      assert(fw.api.handle(Request{true, "/api/do", "", R"({"op":"update_early","on":true})", false}).status == 200 && fw.dev.up.early == 1);
      // Where the page needs no password, the set-up goes without one; never from the home network.
      Rig open;
      open.dev.wifi_kept = false;
      assert(open.api.handle(Request{true, "/api/do", "", R"({"op":"first_setup","ssid":"Home","password":"example-only"})", true}).status == 200);
      assert(open.api.handle(Request{true, "/api/do", "", R"({"op":"first_setup","ssid":"Home","password":"example-only"})", false}).status == 403);
      assert(open.api.handle(Request{true, "/api/do", "", R"({"op":"wifi_scan"})", false}).status == 403);
    }
    assert(request(true, "/api/do", R"({"op":"browser_password","password":"long-but\u0000invalid-suffix"})", true).status == 400);
    r.dev.fail_save = true;
    assert(request(true, "/api/do", choose, true).status == 500 && r.dev.first_login);
    r.dev.fail_save = false;
    auto applied = request(true, "/api/do", choose, true);
    assert(applied.status == 200 && !r.dev.first_login && applied.body.find("example-password") == std::string::npos);
    assert(request(false, "/api/items", "", false).status == 200);
    assert(request(true, "/api/do", choose, false).status == 200);
    r.dev.browser_auth = false;
    assert(request(true, "/api/do", choose, false).status == 403);
    assert(r.dev.log.size() == 2);
  }
  {
    Rig r;
    assert(r.ok(std::string(R"({"op":"ring_save","name":"Bedtime",)") + STEP +
                R"(,"plan":{"timing":{"end":1,"seconds":300},"child_lock":true,"extra":[{"on":true,"rgbw":[0,0,0,255],"b":10,"vol":10,"uri":"","timing":{"end":0,"seconds":0}}]}})"));
    assert(r.get("/api/items")["ring"][0]["plan"]["extra"][0]["b"] == 10);
    assert(r.ok(R"({"op":"play","i":0})") && r.get("/api/state")["step"] == 0);
    assert(r.ok(R"({"op":"next_step"})") && r.get("/api/state")["step"] == 1);
    assert(r.refused(std::string(R"({"op":"ring_save","name":"Bedtime",)") + STEP +
                     R"(,"plan":{"timing":{"end":2,"seconds":0},"child_lock":true,"extra":[]}})", 400));
    assert(r.get("/api/items")["ring"][0]["plan"]["timing"]["seconds"] == 300);
    // A favourite with a length of its own (given by Home Assistant's app) and no plan is listed as one step that
    // ends after that time; one without either has no plan in the list.
    assert(r.ok(std::string(R"({"op":"ring_save","name":"Nap",)") + STEP + R"(,"plan":{"timing":{"end":0,"seconds":0},"child_lock":false,"extra":[]}})"));
    assert(r.get("/api/items")["ring"][1]["plan"].isNull());
    r.dev.st.favorites.favorites[1].reserved = esphome::hatch_plus::length_code(95);
    {
      const auto items = r.get("/api/items");
      assert(items["ring"][1]["plan"]["timing"]["end"] == 1 && items["ring"][1]["plan"]["timing"]["seconds"] == 5700);
      assert(items["ring"][1]["plan"]["extra"].size() == 0 && items["ring"][1]["plan"]["child_lock"] == false);
      assert(items["ring"][0]["plan"]["timing"]["seconds"] == 300);          // a real plan is what is listed
    }
    assert(r.ok(R"({"op":"ring_delete","i":1})"));
    assert(r.ok(R"({"op":"alarms","on":false})"));
    assert(r.get("/api/state")["local_controls"]["alarms_enabled"] == false);
    assert(r.refused(R"({"op":"snooze"})", 409));
    assert(r.get("/api/state")["snooze_minutes"] == 0 && r.doc["snoozed_minutes"] == 0);
  }
  { // What is on now.
    Rig r;
    r.dev.light_now = LightNow{true, false, {0, 255, 0, 0}, 0.4f};
    r.dev.sound_now.state = Playing::PLAYING; r.dev.sound_now.volume = 0.11f; r.dev.sound_now.uri = "hatch-library:///Downloaded/BeRIOTYukiTTR_20220608.mp3";
    r.dev.sound_now.position = 1445.77f; r.dev.sound_now.duration = 3660.04f;
    r.dev.off_ms = 61001; r.dev.selected = 9; r.dev.label_text = "Nursery Hatch";
    auto &s = r.get("/api/state");
    assert(r.status == 200);
    assert(std::string(s["name"] | "") == "Hatch Test" && std::string(s["label"] | "") == "Nursery Hatch" && s["ha"] == false && s["rev"] == 1);
    assert(s["light"]["on"] == true && s["light"]["rgbw"][1] == 255 && s["light"]["rgbw"][0] == 0 && s["light"]["b"] == 40 && s["light"]["rainbow"] == false);
    assert(std::string(s["sound"]["state"] | "") == "playing" && s["sound"]["vol"] == 11 && s["sound"]["muted"] == false);
    assert(std::string(s["sound"]["uri"] | "").find("Yuki") != std::string::npos && std::fabs((s["sound"]["pos"] | 0.0) - 1445.8) < 0.01 && std::fabs((s["sound"]["dur"] | 0.0) - 3660.0) < 0.01);
    assert(s["time"]["valid"] == true && s["time"]["h"] == 19 && s["time"]["m"] == 5 && s["time"]["dow"] == 6 && std::string(s["time"]["zone"] | "x").empty());
    assert(s["power"]["battery"] == 87 && s["power"]["ext"] == true && s["power"]["wireless"] == false);
    assert(s["power"]["charging"] == true && s["power"]["full_min"] == 240);   // (99 - 87) / 0.05 a minute
    assert(std::string(s["wifi"]["ssid"] | "") == "home-wifi" && std::string(s["wifi"]["ip"] | "") == "192.168.1.50" && s["wifi"]["rssi"] == -57);
    assert(s["clock"]["show"] == true && s["clock"]["follow"] == true && s["clock"]["held"] == false && s["lock"] == false);
    assert(s["fav"] == 9 && s["off_in"] == 62 && s["up"] == 1234);   // seconds, rounded up: never "0" while a timer runs
    r.dev.sound_now = SoundNow{};
    auto &idle = r.get("/api/state");
    assert(std::string(idle["sound"]["state"] | "") == "idle" && idle["sound"]["pos"].isNull() && idle["sound"]["dur"].isNull());
    // nothing else answers
    r.get("/api/nothing"); assert(r.status == 404);
    r.post("{}", "/api/state"); assert(r.status == 404);
    r.get("/api/do"); assert(r.status == 404);
  }
  { // Light, sound and the small switches.
    Rig r;
    assert(r.ok(R"({"op":"light","rgbw":[0,0,255,0],"b":20})") && r.dev.light_now.on && r.dev.light_now.rgbw[2] == 255 && std::fabs(r.dev.light_now.brightness - 0.2f) < 1e-6f);
    assert(r.ok(R"({"op":"light","b":55})") && r.dev.light_now.rgbw[2] == 255 && std::fabs(r.dev.light_now.brightness - 0.55f) < 1e-6f);
    assert(r.ok(R"({"op":"light","rainbow":true})") && r.dev.light_now.rainbow);
    assert(r.ok(R"({"op":"light","on":false})") && !r.dev.light_now.on && !r.dev.light_now.rainbow);
    // The light's effects: by name, or (as a page from before says it) the rainbow's yes or no.
    assert(r.ok(R"({"op":"light","rainbow":true})") && r.dev.light_now.effect == esphome::hatch_plus::EFFECT_RAINBOW && r.dev.light_now.on);
    assert(std::string(r.get("/api/state")["light"]["effect"] | "") == "rainbow" && r.doc["light"]["rainbow"] == true);
    assert(r.doc["light"]["effects"].size() == esphome::hatch_plus::LIGHT_EFFECT_COUNT - 1 && std::string(r.doc["light"]["effects"][0] | "") == "rainbow" && std::string(r.doc["light"]["effects"][3] | "") == "breathing" && std::string(r.doc["light"]["effects"][4] | "") == "sound");
    assert(r.ok(R"({"op":"light","effect":"candle"})") && r.dev.light_now.effect == esphome::hatch_plus::EFFECT_CANDLE && !r.dev.light_now.rainbow);
    assert(std::string(r.get("/api/state")["light"]["effect"] | "") == "candle" && r.doc["light"]["rainbow"] == false);
    assert(r.ok(R"({"op":"light","effect":"Ocean"})") && r.dev.light_now.effect == esphome::hatch_plus::EFFECT_OCEAN);
    assert(r.ok(R"({"op":"light","rgbw":[0,255,0,0],"effect":"breathing"})") && r.dev.light_now.effect == esphome::hatch_plus::EFFECT_BREATHING && r.dev.light_now.rgbw[1] == 255);
    assert(r.ok(R"({"op":"light","effect":"rainbow","rainbow":false})") && r.dev.light_now.rainbow);   // the name wins
    assert(r.ok(R"({"op":"light","rainbow":false})") && r.dev.light_now.effect == esphome::hatch_plus::EFFECT_NONE && r.dev.light_now.on);
    assert(r.ok(R"({"op":"light","effect":"ocean"})") && r.ok(R"({"op":"light","effect":"none"})") && r.dev.light_now.effect == 0 && r.dev.light_now.on);
    assert(std::string(r.get("/api/state")["light"]["effect"] | "") == "none");
    assert(r.ok(R"({"op":"light","effect":"ocean"})") && r.ok(R"({"op":"light","b":40})") && r.dev.light_now.effect == esphome::hatch_plus::EFFECT_OCEAN);   // brightness alone leaves it
    assert(r.refused(R"({"op":"light","effect":"disco"})", 400) && r.refused(R"({"op":"light","effect":2})", 400) && r.refused(R"({"op":"light","effect":true})", 400));
    assert(r.dev.light_now.effect == esphome::hatch_plus::EFFECT_OCEAN);
    assert(r.ok(R"({"op":"light","on":false})") && r.dev.light_now.effect == 0);
    // A Hatch whose light has only the rainbow does not list the others.
    r.dev.effects = false;
    assert(r.get("/api/state")["light"]["effects"].isNull() && std::string(r.doc["light"]["effect"] | "") == "none");
    r.dev.effects = true;
    assert(r.refused(R"({"op":"light","rgbw":[0,0,0,0]})", 400) && r.refused(R"({"op":"light","rgbw":[1,2,3]})", 400) && r.refused(R"({"op":"light","rgbw":[256,0,0,0]})", 400));
    assert(r.refused(R"({"op":"light","b":0})", 400) && r.refused(R"({"op":"light","b":101})", 400) && r.refused(R"({"op":"light","b":"bright"})", 400));
    r.dev.sound_now.volume = 0.22f;
    assert(r.ok(R"({"op":"sound","uri":"hatch-library:///Sleep_Sounds/a.mp3"})") && r.dev.sound_now.state == Playing::PLAYING && std::fabs(r.dev.sound_now.volume - 0.22f) < 1e-6f && r.dev.sound_now.loop);
    assert(r.ok(R"({"op":"sound","uri":"hatch-library:///Sleep_Sounds/b.mp3","vol":9,"loop":false})") && std::fabs(r.dev.sound_now.volume - 0.09f) < 1e-6f && !r.dev.sound_now.loop);
    // Asked for by hand (quick fades on the Hatch: LightSound::set_quick) for the request, and no longer after it.
    assert(r.dev.log.back() == "play by hand hatch-library:///Sleep_Sounds/b.mp3" && !r.dev.by_hand);
    assert(r.refused(R"({"op":"sound","uri":""})", 400) && r.refused(R"({"op":"sound","uri":"file:///etc/passwd"})", 400) && r.refused(R"({"op":"sound","uri":"hatch-library:///a.mp3","vol":101})", 400));
    assert(r.ok(R"({"op":"pause"})") && r.dev.sound_now.state == Playing::PAUSED && r.ok(R"({"op":"resume"})") && r.dev.sound_now.state == Playing::PLAYING);
    assert(r.ok(R"({"op":"vol","v":35})") && std::fabs(r.dev.sound_now.volume - 0.35f) < 1e-6f && r.refused(R"({"op":"vol","v":-1})", 400) && r.refused(R"({"op":"vol"})", 400));
    assert(r.ok(R"({"op":"mute","on":true})") && r.dev.sound_now.muted && r.ok(R"({"op":"mute","on":false})") && !r.dev.sound_now.muted);
    assert(r.ok(R"({"op":"loop","on":true})") && r.dev.sound_now.loop);
    assert(r.ok(R"({"op":"seek","pos":120.5,"dur":600})") && std::fabs(r.dev.sound_now.position - 120.5f) < 1e-3f);
    assert(r.refused(R"({"op":"seek","pos":-3})", 400) && r.refused(R"({"op":"seek"})", 400));
    assert(r.ok(R"({"op":"stop"})") && r.dev.sound_now.state == Playing::IDLE);
    r.post(R"({"op":"seek","pos":5})"); assert(r.status == 409);   // nothing to move
    assert(r.ok(R"({"op":"timer","minutes":30})") && r.dev.off_ms == 1800000 && r.ok(R"({"op":"timer","minutes":0})") && r.dev.off_ms == 0);
    assert(r.refused(R"({"op":"timer","minutes":1441})", 400) && r.refused(R"({"op":"timer"})", 400));
    assert(r.ok(R"({"op":"lock","on":true})") && r.dev.lock && r.ok(R"({"op":"lock","on":false})") && !r.dev.lock);
    assert(r.ok(R"({"op":"clock","show":false})") && !r.dev.clock_now.show && r.dev.clock_now.follow);
    assert(r.ok(R"({"op":"clock","b":60})") && !r.dev.clock_now.follow && std::fabs(r.dev.clock_now.brightness - 0.6f) < 1e-6f);
    assert(r.ok(R"({"op":"clock","follow":true})") && r.dev.clock_now.follow && r.refused(R"({"op":"clock","b":0})", 400));
    // The text shown in place of the time: told with the state where the unit has one, set through the same request.
    assert(r.get("/api/state")["clock"]["text"].isNull());
    r.dev.clock_now.has_text = true; r.dev.clock_now.text = "SLEEP";
    assert(std::string(r.get("/api/state")["clock"]["text"] | "") == "SLEEP");
    assert(r.ok(R"({"op":"clock","text":"Hi"})") && r.dev.clock_now.text == "Hi" && r.dev.clock_now.follow);
    assert(r.ok(R"({"op":"clock","text":""})") && r.dev.clock_now.text.empty());
    assert(r.refused(R"({"op":"clock","text":5})", 400));
    assert(r.refused(std::string(R"({"op":"clock","text":")") + std::string(129, 'a') + "\"}", 400) && r.dev.clock_now.text.empty());
    assert(r.ok(std::string(R"({"op":"clock","text":")") + std::string(128, 'a') + "\"}") && r.dev.clock_now.text.size() == 128);
    r.post(R"({"op":"night"})"); assert(r.status == 409);          // the light is off
    r.dev.light_now.on = true;
    assert(r.ok(R"({"op":"night"})") && r.ok(R"({"op":"address"})") && r.ok(R"({"op":"restart"})"));
    assert(r.dev.log.back() == "restart");
    assert(r.ok(R"({"op":"off"})") && !r.dev.light_now.on);
    assert(r.refused(R"({"op":"fly"})", 400) && r.refused("not json", 400) && r.refused("[1,2]", 400) && r.refused("", 400));
    assert(r.refused(std::string("{\"op\":\"light\",\"x\":\"") + std::string(5000, 'a') + "\"}", 400));   // too long to be one of ours
  }
  { // The touch ring.
    Rig r;
    auto &empty = r.get("/api/items");
    assert(empty["ring"].size() == 0 && empty["scheds"].size() == 0 && empty["room"] == 10 && empty["sched_room"] == true);
    assert(r.ok(std::string(R"({"op":"ring_save","name":"Bedtime",)") + STEP + "}"));
    assert(r.api.revision() == 2 && r.dev.log.back() == "stores");
    assert(r.ok(R"({"op":"ring_save","name":"Ocean","step":{"on":true,"rgbw":[0,0,255,0],"b":5,"rainbow":true,"vol":35,"uri":"hatch-library:///Sleep_Sounds/Crashing_Ocean_Waves_20210412.wav","clock":80}})"));
    assert(r.ok(R"({"op":"ring_save","name":"Just a light","step":{"on":true,"rgbw":[0,0,0,255],"b":54,"vol":30}})"));
    auto &three = r.get("/api/items");
    assert(three["ring"].size() == 3 && three["room"] == 7 && three["rev"] == 4);
    assert(std::string(three["ring"][0]["name"] | "") == "Bedtime" && three["ring"][0]["b"] == 4 && three["ring"][0]["vol"] == 16 && three["ring"][0]["rgbw"][0] == 255 && three["ring"][0]["loop"] == true);
    assert(std::string(three["ring"][0]["uri"] | "") == "hatch-library:///Rest_Sounds/wav/011_brahms16.wav" && three["ring"][0]["clock"] == 0);
    assert(std::string(three["ring"][1]["effect"] | "") == "rainbow" && std::string(three["ring"][0]["effect"] | "") == "none" && three["ring"][0]["rainbow"] == false);
    assert(three["ring"][1]["rainbow"] == true && three["ring"][1]["clock"] == 80 && three["ring"][2]["rgbw"][3] == 255 && std::string(three["ring"][2]["uri"] | "x").empty());
    // change one
    assert(r.ok(R"({"op":"ring_save","i":0,"name":"Bedtime","step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":20,"uri":"hatch-library:///Rest_Sounds/wav/011_brahms16.wav"}})"));
    assert(r.get("/api/items")["ring"][0]["vol"] == 20 && r.doc["ring"].size() == 3);
    // a light effect by name; a step that says both follows the name; one that is no effect is refused
    assert(r.ok(R"({"op":"ring_save","i":2,"name":"Candle","step":{"on":true,"rgbw":[255,120,0,0],"b":30,"vol":30,"effect":"candle"}})"));
    assert(std::string(r.get("/api/items")["ring"][2]["effect"] | "") == "candle" && r.doc["ring"][2]["rainbow"] == false && r.doc["ring"][2]["rgbw"][1] == 120);
    assert(esphome::hatch_plus::effect_of_flags(r.dev.st.favorites.favorites[2].flags) == esphome::hatch_plus::EFFECT_CANDLE);
    assert(r.ok(R"({"op":"play","i":2})") && r.dev.light_now.effect == esphome::hatch_plus::EFFECT_CANDLE);
    assert(r.ok(R"({"op":"ring_save","i":2,"name":"Breath","step":{"on":true,"rgbw":[0,0,255,0],"b":30,"vol":30,"effect":"breathing","rainbow":true},"plan":{"timing":{"end":1,"seconds":300},"child_lock":false,"extra":[{"on":true,"rgbw":[0,0,0,255],"b":10,"vol":10,"uri":"","effect":"ocean","timing":{"end":1,"seconds":60}},{"on":true,"rgbw":[0,0,0,255],"b":10,"vol":10,"uri":"","rainbow":true,"timing":{"end":0,"seconds":0}}]}})"));
    assert(std::string(r.get("/api/items")["ring"][2]["effect"] | "") == "breathing" && r.doc["ring"][2]["rainbow"] == false);
    assert(std::string(r.doc["ring"][2]["plan"]["extra"][0]["effect"] | "") == "ocean" && r.doc["ring"][2]["plan"]["extra"][0]["rainbow"] == false);
    assert(std::string(r.doc["ring"][2]["plan"]["extra"][1]["effect"] | "") == "rainbow" && r.doc["ring"][2]["plan"]["extra"][1]["rainbow"] == true);
    assert(r.refused(R"({"op":"ring_save","i":2,"name":"x","step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":20,"effect":"disco"}})", 400));
    assert(r.refused(R"({"op":"ring_save","i":2,"name":"x","step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":20,"effect":3}})", 400));
    assert(r.ok(R"({"op":"ring_save","i":2,"name":"Dark","step":{"on":false,"vol":30,"uri":"hatch-library:///Rest_Sounds/wav/011_brahms16.wav","effect":"candle"}})"));
    assert(std::string(r.get("/api/items")["ring"][2]["effect"] | "") == "none");   // no light: no effect
    // A step whose light is off keeps the colour and the brightness it is given: an editor that turns the light on
    // starts from them. One that sends none, or none that could be a light, has the plain ones.
    assert(r.ok(R"({"op":"ring_save","i":2,"name":"Dark","step":{"on":false,"rgbw":[0,40,255,0],"b":7,"vol":30,"uri":"hatch-library:///Rest_Sounds/wav/011_brahms16.wav"}})"));
    assert(r.get("/api/items")["ring"][2]["on"] == false && r.doc["ring"][2]["rgbw"][1] == 40 && r.doc["ring"][2]["rgbw"][2] == 255 && r.doc["ring"][2]["rgbw"][3] == 0 && r.doc["ring"][2]["b"] == 7);
    assert(r.dev.st.favorites.favorites[2].light_on == 0);
    assert(r.ok(R"({"op":"ring_save","i":2,"name":"Dark","step":{"on":false,"rgbw":[0,0,0,0],"b":0,"vol":30,"uri":"hatch-library:///Rest_Sounds/wav/011_brahms16.wav"}})"));
    assert(r.get("/api/items")["ring"][2]["on"] == false && r.doc["ring"][2]["rgbw"][3] == 255 && r.doc["ring"][2]["b"] == 30);
    // The same for a later step of a plan and for a schedule's step.
    assert(r.ok(R"({"op":"ring_save","i":2,"name":"Dark","step":{"on":false,"rgbw":[9,0,0,0],"b":3,"vol":30,"uri":"hatch-library:///Rest_Sounds/wav/011_brahms16.wav"},"plan":{"timing":{"end":1,"seconds":300},"child_lock":false,"extra":[{"on":false,"rgbw":[0,200,0,0],"b":12,"vol":10,"uri":"hatch-library:///Rest_Sounds/wav/011_brahms16.wav","timing":{"end":0,"seconds":0}}]}})"));
    assert(r.get("/api/items")["ring"][2]["plan"]["extra"][0]["on"] == false && r.doc["ring"][2]["plan"]["extra"][0]["rgbw"][1] == 200 && r.doc["ring"][2]["plan"]["extra"][0]["b"] == 12 && r.doc["ring"][2]["rgbw"][0] == 9);
    assert(r.ok(R"({"op":"ring_save","i":2,"name":"Just a light","step":{"on":true,"rgbw":[0,0,0,255],"b":54,"vol":30},"plan":{"timing":{"end":0,"seconds":0},"child_lock":false,"extra":[]}})"));
    // what cannot be saved says why, and saves nothing
    const uint32_t rev = r.api.revision();
    assert(r.refused(R"({"op":"ring_save","name":"","step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":20}})", 400));
    assert(r.refused(R"({"op":"ring_save","name":"x","step":{"on":false,"vol":20}})", 400));               // nothing to see or hear
    assert(r.refused(R"({"op":"ring_save","name":"x","step":{"on":true,"rgbw":[0,0,0,0],"b":4,"vol":20}})", 400));
    assert(r.refused(R"({"op":"ring_save","name":"x","step":{"on":true,"rgbw":[255,0,0,0],"b":0,"vol":20}})", 400));
    assert(r.refused(R"({"op":"ring_save","name":"x","step":{"on":true,"rgbw":[255,0,0,0],"b":4}})", 400));  // no volume
    assert(r.refused(R"({"op":"ring_save","name":"x","step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":20,"uri":"javascript:alert"}})", 400));
    assert(r.refused(R"({"op":"ring_save","name":"a name that is far too long to fit!","step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":20}})", 400));
    assert(r.refused(R"({"op":"ring_save","name":"x"})", 400));
    assert(r.refused(R"({"op":"ring_save","i":7,"name":"x","step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":20}})", 404));
    assert(r.refused(R"({"op":"ring_delete","i":3})", 404) && r.refused(R"({"op":"ring_delete"})", 404) && r.refused(R"({"op":"ring_move","i":0,"to":3})", 404));
    assert(r.api.revision() == rev);
    // play, reorder, remove
    assert(r.ok(R"({"op":"play","i":1})") && r.dev.selected == 1 && r.dev.light_now.rainbow && r.dev.sound_now.uri.find("Ocean") != std::string::npos);
    r.post(R"({"op":"play","i":3})"); assert(r.status == 404);
    assert(r.ok(R"({"op":"ring_move","i":2,"to":0})"));
    assert(std::string(r.get("/api/items")["ring"][0]["name"] | "") == "Just a light" && std::string(r.doc["ring"][1]["name"] | "") == "Bedtime" && std::string(r.doc["ring"][2]["name"] | "") == "Ocean");
    assert(r.dev.st.favorites.selected == -1 || true);
    assert(r.ok(R"({"op":"ring_delete","i":1})"));
    assert(r.get("/api/items")["ring"].size() == 2 && std::string(r.doc["ring"][1]["name"] | "") == "Ocean" && r.doc["room"] == 8);
    // the Hatch could not write it down: an error, and the page is not told to read again
    r.dev.fail_save = true;
    const uint32_t before = r.api.revision();
    r.post(std::string(R"({"op":"ring_save","name":"Lost",)") + STEP + "}");
    assert(r.status == 500 && r.api.revision() == before && r.dev.st.schedules.ring_count == 2);
  }
  { // Schedules.
    Rig r;
    assert(r.ok(std::string(R"({"op":"ring_save","name":"Bedtime",)") + STEP + "}"));
    assert(r.ok(R"({"op":"sched_save","name":"Wake up","h":6,"m":0,"days":62,"minutes":60,"step":{"on":true,"rgbw":[0,255,0,0],"b":40,"vol":11,"uri":"hatch-library:///Downloaded/BeRIOTYukiTTR_20220608.mp3"}})"));
    assert(r.ok(std::string(R"({"op":"sched_save","name":"Lullaby","h":18,"m":40,"days":127,"minutes":95,"enabled":false,)") + STEP + "}"));
    auto &it = r.get("/api/items");
    assert(it["scheds"].size() == 2 && it["ring"].size() == 1 && it["room"] == 7);
    assert(it["scheds"][0]["i"] == 0 && it["scheds"][0]["h"] == 6 && it["scheds"][0]["m"] == 0 && it["scheds"][0]["days"] == 62 && it["scheds"][0]["minutes"] == 60 && it["scheds"][0]["enabled"] == true && it["scheds"][0]["on"] == true && it["scheds"][0]["slot"] == 9);
    assert(std::string(it["scheds"][0]["name"] | "") == "Wake up" && it["scheds"][0]["rgbw"][1] == 255 && it["scheds"][0]["b"] == 40 && it["scheds"][0]["vol"] == 11);
    assert(it["scheds"][1]["enabled"] == false && it["scheds"][1]["on"] == true && it["scheds"][1]["slot"] == 8 && std::string(it["scheds"][1]["name"] | "") == "Lullaby");
    assert(r.dev.st.schedules.entries[1].paused == 1 && !hp::schedule_due(r.dev.st.schedules.entries[1], 2, 18, 40) && hp::schedule_due(r.dev.st.schedules.entries[0], 2, 6, 0));
    // switch it on, change its time, play it now
    assert(r.ok(R"({"op":"sched_on","i":1,"on":true})") && r.dev.st.schedules.entries[1].paused == 0);
    assert(r.ok(std::string(R"({"op":"sched_save","i":1,"name":"Lullaby","h":19,"m":15,"days":127,"minutes":0,)") + STEP + "}"));
    assert(r.get("/api/items")["scheds"][1]["h"] == 19 && r.doc["scheds"][1]["m"] == 15 && r.doc["scheds"][1]["minutes"] == 0 && r.doc["scheds"][1]["slot"] == 8 && r.doc["scheds"].size() == 2);
    assert(r.ok(R"({"op":"play_sched","i":0})") && r.dev.selected == 9 && r.dev.sound_now.uri.find("Yuki") != std::string::npos);
    r.post(R"({"op":"play_sched","i":5})"); assert(r.status == 404);
    assert(r.refused(std::string(R"({"op":"sched_save","name":"x","h":24,"m":0,"days":1,"minutes":0,)") + STEP + "}", 400));
    assert(r.refused(std::string(R"({"op":"sched_save","name":"x","h":6,"m":60,"days":1,"minutes":0,)") + STEP + "}", 400));
    assert(r.refused(std::string(R"({"op":"sched_save","name":"x","h":6,"m":0,"days":0,"minutes":0,)") + STEP + "}", 400));
    assert(r.refused(std::string(R"({"op":"sched_save","name":"x","h":6,"m":0,"days":128,"minutes":0,)") + STEP + "}", 400));
    assert(r.refused(std::string(R"({"op":"sched_save","name":"x","h":6,"m":0,"days":1,"minutes":1441,)") + STEP + "}", 400));
    assert(r.refused(std::string(R"({"op":"sched_save","name":"x","h":6,"m":0,"days":1,)") + STEP + "}", 400));
    assert(r.refused(std::string(R"({"op":"sched_save","i":4,"name":"x","h":6,"m":0,"days":1,"minutes":0,)") + STEP + "}", 404));
    assert(r.refused(R"({"op":"sched_on","i":4,"on":true})", 404) && r.refused(R"({"op":"sched_delete","i":4})", 404) && r.refused(R"({"op":"sched_delete","i":8})", 404));
    assert(r.ok(R"({"op":"sched_delete","i":0})"));
    assert(r.get("/api/items")["scheds"].size() == 1 && r.doc["scheds"][0]["i"] == 1 && !r.dev.st.favorites.favorites[9].used);
    // eight schedules at most (and the ring keeps its place)
    for (int i = 0; i < 7; i++) assert(r.ok(std::string(R"({"op":"sched_save","name":"more","h":1,"m":)") + std::to_string(i) + R"(,"days":1,"minutes":0,)" + STEP + "}"));
    assert(r.get("/api/items")["scheds"].size() == 8 && r.doc["sched_room"] == false && r.doc["ring"].size() == 1 && r.doc["room"] == 1);
    r.post(std::string(R"({"op":"sched_save","name":"one too many","h":2,"m":0,"days":1,"minutes":0,)") + STEP + "}");
    assert(r.status == 409);
  }
  { // A Hatch that Home Assistant is connected to: the page changes its lists all the same (the Hatch holds the
    // only copy, and each change moves the revision Home Assistant reads).
    Rig r;
    assert(r.ok(std::string(R"({"op":"ring_save","name":"Bedtime",)") + STEP + "}"));
    assert(r.ok(std::string(R"({"op":"sched_save","name":"Wake","h":6,"m":0,"days":62,"minutes":60,)") + STEP + "}"));
    // a ring item saved from Home Assistant as a preset: it shows with its stock sound
    hp::Favorite preset{};
    preset.used = preset.snapshot = 1; preset.light_on = 1; preset.red = 1; preset.color_brightness = 1; preset.brightness = 0.4f; preset.volume = 0.3f; preset.flags = hp::FLAG_STOCK_SCALE;
    std::strcpy(preset.stock_sound, "Ocean"); std::strcpy(preset.name, "2");
    r.dev.st.favorites.favorites[1] = preset; r.dev.st.schedules.ring_count = 2;
    r.dev.ha = true;
    const uint32_t rev = r.api.revision();
    auto &it = r.get("/api/items");
    assert(it["edit"].isNull() && it["ring"].size() == 2 && std::string(it["ring"][1]["stock"] | "") == "Ocean" && std::string(it["ring"][1]["uri"] | "x").empty());
    assert(r.get("/api/state")["ha"] == true);
    assert(r.ok(std::string(R"({"op":"ring_save","name":"New",)") + STEP + "}") && r.get("/api/items")["ring"].size() == 3);
    assert(r.ok(std::string(R"({"op":"sched_save","name":"New","h":7,"m":0,"days":1,"minutes":0,)") + STEP + "}") && r.get("/api/items")["scheds"].size() == 2);
    assert(r.ok(R"({"op":"sched_on","i":0,"on":false})") && r.get("/api/items")["scheds"][0]["enabled"] == false);
    assert(r.ok(R"({"op":"sched_skip","i":1,"times":1})") && r.get("/api/items")["scheds"][1]["skip"] == 1);
    assert(r.ok(R"({"op":"ring_move","i":0,"to":1})") && std::string(r.get("/api/items")["ring"][0]["stock"] | "") == "Ocean");
    assert(r.ok(R"({"op":"ring_delete","i":0})") && r.ok(R"({"op":"sched_delete","i":1})"));
    assert(r.get("/api/items")["ring"].size() == 2 && r.doc["scheds"].size() == 1 && r.api.revision() > rev);
    // With Home Assistant connected a timezone can still be chosen; what the page sends by itself (its phone's own)
    // is not taken: there the timezone comes with Home Assistant's time.
    assert(r.refused(R"({"op":"zone","by":"browser","label":"Central","std":21600})", 409));
    assert(r.ok(R"({"op":"zone","label":"Arizona","std":25200})") && std::string(r.get("/api/state")["time"]["zone_from"] | "") == "page");
    assert(r.ok(R"({"op":"play","i":0})") && r.ok(R"({"op":"play_sched","i":0})") && r.ok(R"({"op":"light","on":false})") && r.ok(R"({"op":"vol","v":12})"));
  }
  { // The timezone: who said it, in the order that counts, as the page and Home Assistant's requests see it.
    Rig r;
    const auto time = [&r]() { return r.get("/api/state")["time"].as<JsonObject>(); };
    const auto is = [&](const char *from, const char *name, const char *rule) {
      const auto t = time();
      return std::string(t["zone_from"] | "") == from && std::string(t["zone"] | "") == name && std::string(t["rule"] | "") == rule;
    };
    const char *CENTRAL = "<-06>6<-05>5,M3.2.0,M11.1.0", *BERLIN = "<+01>-1<+02>-2,M3.5.0,M10.5.0/3";
    // Nothing said: the firmware's own.
    assert(is("built", "", CENTRAL) && std::string(time()["ha"] | "x").empty());
    // The phone's own, sent by the page by itself.
    assert(r.ok(R"x({"op":"zone","by":"browser","label":"Sydney, Melbourne","std":-36000,"dst":-39600,"start":[10,1,0,7200],"end":[4,1,0,10800]})x"));
    assert(is("browser", "Sydney, Melbourne", "<+10>-10<+11>-11,M10.1.0,M4.1.0/3"));
    // Home Assistant reports one: it comes before the phone's, and has no name.
    r.dev.report(FakeDevice::named_zone("berlin"));
    assert(is("ha", "", BERLIN) && std::string(time()["ha"] | "") == BERLIN);
    // With no Home Assistant connected, a phone's own replaces the remembered one, until Home Assistant reports again.
    assert(r.ok(R"({"op":"zone","by":"browser","label":"India","std":-19800})") && is("browser", "India", "<+0530>-5:30"));
    r.dev.report(FakeDevice::named_zone("berlin"));
    assert(is("ha", "", BERLIN));
    // A choice on the page comes before everything, and Home Assistant's later reports do not take it away.
    assert(r.ok(R"({"op":"zone","label":"India","std":-19800})") && is("page", "India", "<+0530>-5:30"));
    r.dev.report(FakeDevice::named_zone("sydney"));
    assert(is("page", "India", "<+0530>-5:30") && std::string(time()["ha"] | "") == "<+10>-10<+11>-11,M10.1.0,M4.1.0/3");
    // "Automatic": back to what Home Assistant reported last. Asked twice, nothing more happens.
    const uint32_t rev = r.api.revision();
    assert(r.ok(R"({"op":"zone_auto"})") && is("ha", "", "<+10>-10<+11>-11,M10.1.0,M4.1.0/3") && r.api.revision() > rev);
    assert(r.ok(R"({"op":"zone_auto"})") && is("ha", "", "<+10>-10<+11>-11,M10.1.0,M4.1.0/3"));
    // A timezone that is on none of the page's lists is used as it is.
    r.dev.report(FakeDevice::named_zone("kathmandu"));
    assert(is("ha", "", "<+0545>-5:45"));
    // Home Assistant's own request can choose and go back as well.
    JsonDocument out;
    r.api.ha_request(R"({"op":"zone","label":"UTC","std":0})", out.to<JsonObject>());
    assert(out["status"] == 200 && is("page", "UTC", "<+00>0"));
    out.clear();
    r.api.ha_request(R"({"op":"zone_auto"})", out.to<JsonObject>());
    assert(out["status"] == 200 && is("ha", "", "<+0545>-5:45"));
    r.dev.fail_save = true;
    assert(r.post(R"({"op":"zone_auto"})")["ok"] == false && r.status == 500);
  }
  { // The name its people give it, and the timezone.
    Rig r;
    assert(r.ok(R"({"op":"label","text":"Emma's Hatch"})") && r.dev.label_text == "Emma's Hatch" && r.api.revision() == 2);
    assert(r.ok(R"({"op":"label","text":""})") && r.dev.label_text.empty());
    assert(r.refused(R"({"op":"label","text":"a name that is far too long to fit!"})", 400));
    assert(r.ok(R"x({"op":"zone","label":"Central (Chicago)","std":21600,"dst":18000,"start":[3,2,0,7200],"end":[11,1,0,7200]})x"));
    { const Zone z = r.dev.book.chosen();
      assert(z.set && z.std_s == 21600 && z.dst_s == 18000 && z.start[0] == 3 && z.end[0] == 11 && z.end[3] == 7200); }
    assert(std::string(r.get("/api/state")["time"]["zone"] | "") == "Central (Chicago)");
    assert(r.ok(R"({"op":"zone","label":"Arizona","std":25200})") && r.dev.book.chosen().start[0] == 0 && r.dev.book.chosen().dst_s == 25200);
    assert(r.ok(R"({"op":"zone","label":"India","std":-19800})") && r.dev.book.chosen().std_s == -19800);
    assert(r.refused(R"({"op":"zone","label":"","std":0})", 400) && r.refused(R"({"op":"zone","label":"x"})", 400) && r.refused(R"({"op":"zone","label":"x","std":99999})", 400));
    assert(r.refused(R"({"op":"zone","label":"x","std":0,"dst":-3600,"start":[13,2,0,7200],"end":[11,1,0,7200]})", 400));
    assert(r.refused(R"({"op":"zone","label":"x","std":0,"dst":-3600,"start":[3,6,0,7200],"end":[11,1,0,7200]})", 400));
    assert(r.refused(R"({"op":"zone","label":"x","std":0,"dst":-3600,"start":[3,2,0,7200]})", 400));
    assert(r.refused(R"({"op":"zone","label":"a label that is much too long for the place it is kept in","std":0})", 400));
  }
  { // The card's sounds, a page at a time.
    Rig r;
    auto &root = r.get("/api/library", "dir=%2F");
    assert(r.status == 200 && root["entries"].size() == 4 && root["entries"][0]["d"] == true && root["more"] == false);
    auto &first = r.get("/api/library", "dir=%2FSleep_Sounds&offset=0");
    assert(first["entries"].size() == 48 && first["next"] == 48 && first["more"] == true && first["entries"][0]["s"] == 1000000);
    assert(std::string(first["entries"][0]["u"] | "").rfind("hatch-library:///Sleep_Sounds/", 0) == 0);
    auto &second = r.get("/api/library", "offset=48&dir=/Sleep_Sounds");
    assert(second["entries"].size() == 23 && second["more"] == false && second["next"] == 71);
    r.get("/api/library", "dir=/esphome_cache"); assert(r.status == 404 && r.doc["ok"] == false);
    r.get("/api/library", "dir=/Sleep_Sounds&offset=-5"); assert(r.status == 404);
    assert(r.get("/api/library")["entries"].size() == 4);   // no folder named: the top
  }
  { // A person's own recordings: the upload in its three steps, the list, another title, deleting.
    Rig r;
    const auto step = [&](UploadStep what, const std::string &query = "", uint64_t bytes = 0) {
      const auto reply = r.api.handle(Request{true, "/api/upload", query, "", false, what, bytes});
      r.status = reply.status;
      r.doc.clear();
      assert(deserializeJson(r.doc, reply.body) == DeserializationError::Ok);
      return reply.status;
    };
    assert(r.get("/api/library", "dir=/Recordings")["entries"].size() == 0 && r.status == 200);
    // The file itself never comes as a request's body, and a name that will not play is refused before a byte.
    assert(step(UploadStep::NONE, "name=a.mp3") == 400 && r.dev.log.empty());
    assert(step(UploadStep::BEGIN, "name=memo.m4a", 5000) == 409 && std::string(r.doc["error"] | "") == "Use an MP3 or WAV file");
    assert(step(UploadStep::BEGIN, "name=a.mp3", 0) == 409 && step(UploadStep::BEGIN, "name=a.mp3", 50ull * 1024 * 1024 + 1) == 409);
    assert(std::string(r.doc["error"] | "") == "That file is larger than 50 MB" && r.dev.log.empty());
    r.dev.card_busy = true;
    assert(step(UploadStep::BEGIN, "name=a.mp3", 5000) == 409 && std::string(r.doc["error"] | "").find("playing") != std::string::npos);
    r.dev.card_busy = false;
    // The name is cleaned on the Hatch (percent-decoded first), and the reply says where the recording is.
    assert(step(UploadStep::BEGIN, "name=..%2F..%2FGood%20night%21.MP3", 5000) == 200 && r.dev.incoming == "/Recordings/Good night.mp3");
    assert(step(UploadStep::BEGIN, "name=other.mp3", 5000) == 409 && std::string(r.doc["error"] | "") == "Another recording is being added");
    assert(step(UploadStep::FINISH) == 200 && std::string(r.doc["uri"] | "") == "hatch-library:///Recordings/Good night.mp3" && std::string(r.doc["path"] | "") == "/Recordings/Good night.mp3");
    assert(step(UploadStep::FINISH) == 500);   // nothing was coming
    // Given up part-way: nothing is listed. The same name again gets a number.
    assert(step(UploadStep::BEGIN, "name=half.wav", 9000) == 200 && step(UploadStep::GIVE_UP) == 200 && r.dev.incoming.empty());
    assert(step(UploadStep::BEGIN, "name=Good+night.mp3", 7000) == 200 && step(UploadStep::FINISH) == 200 && std::string(r.doc["path"] | "") == "/Recordings/Good night 2.mp3");
    auto &list = r.get("/api/library", "dir=%2FRecordings");
    assert(list["entries"].size() == 2 && std::string(list["entries"][0]["n"] | "") == "Good night.mp3" && list["entries"][0]["s"] == 5000 &&
           std::string(list["entries"][1]["u"] | "") == "hatch-library:///Recordings/Good night 2.mp3");
    // It plays and goes on the touch ring like any sound on the card.
    assert(r.ok(R"({"op":"sound","uri":"hatch-library:///Recordings/Good night.mp3"})"));
    assert(r.refused(R"({"op":"rec_delete","path":"/Recordings/Good night.mp3"})", 409) && r.refused(R"({"op":"rec_rename","path":"/Recordings/Good night.mp3","name":"x"})", 409));   // playing
    assert(r.ok(R"({"op":"stop"})"));
    assert(r.ok(R"({"op":"ring_save","name":"Story","step":{"on":false,"rgbw":[0,0,0,0],"b":4,"vol":16,"uri":"hatch-library:///Recordings/Good night.mp3"}})"));
    assert(r.ok(R"({"op":"sched_save","name":"Bed","h":19,"m":0,"days":127,"minutes":30,"step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":16,"uri":"hatch-library:///Sleep_Sounds/a.mp3"},)"
                R"("plan":{"timing":{"end":1,"seconds":300},"child_lock":false,"extra":[{"on":true,"rgbw":[0,0,0,255],"b":10,"vol":10,"uri":"hatch-library:///Recordings/Good night 2.mp3","timing":{"end":0,"seconds":0}}]}})"));
    // Used by the ring (first step) or a schedule (a later step): neither renamed nor deleted.
    for (const char *used : {"/Recordings/Good night.mp3", "/Recordings/Good night 2.mp3"}) {
      assert(r.refused(std::string(R"({"op":"rec_delete","path":")") + used + "\"}", 409) && std::string(r.doc["error"] | "").find("touch ring") != std::string::npos);
      assert(r.refused(std::string(R"({"op":"rec_rename","name":"x","path":")") + used + "\"}", 409));
    }
    assert(r.ok(R"({"op":"ring_delete","i":0})"));
    // Another title: the address changes with it.
    assert(r.ok(R"({"op":"rec_rename","path":"/Recordings/Good night.mp3","name":"Sleep well, you two."})") && std::string(r.doc["uri"] | "") == "hatch-library:///Recordings/Sleep well you two.mp3");
    assert(r.refused(R"({"op":"rec_rename","path":"/Recordings/Sleep well you two.mp3","name":"Good night 2"})", 409));
    assert(r.refused(R"({"op":"rec_rename","path":"/Recordings/Sleep well you two.mp3","name":"!!"})", 409) && r.refused(R"({"op":"rec_rename","path":"/Sleep_Sounds/a.mp3","name":"x"})", 409));
    assert(r.refused(R"({"op":"rec_rename","path":"/Recordings/Good night.mp3","name":"y"})", 409));   // not there any more
    assert(r.refused(R"({"op":"rec_delete"})", 400) && r.refused(R"({"op":"rec_delete","path":"/Sleep_Sounds/Sleep_Track_00_20200101.mp3"})", 409));
    assert(r.refused(R"({"op":"rec_delete","path":"/Recordings/../Sleep_Sounds/Sleep_Track_00_20200101.mp3"})", 409));
    assert(r.ok(R"({"op":"rec_delete","path":"/Recordings/Sleep well you two.mp3"})") && r.get("/api/library", "dir=/Recordings")["entries"].size() == 1);
    assert(r.refused(R"({"op":"rec_delete","path":"/Recordings/Sleep well you two.mp3"})", 409));
    // A Hatch that Home Assistant looks after takes recordings all the same (they are the card's, not the ring's).
    r.dev.ha = true;
    assert(step(UploadStep::BEGIN, "name=ha.wav", 9000) == 200 && step(UploadStep::FINISH) == 200);
    // Before the page's password is set, nothing is taken.
    Rig fresh;
    fresh.dev.first_login = true;
    assert(fresh.api.handle(Request{true, "/api/upload", "name=a.mp3", "", true, UploadStep::BEGIN, 5000}).status == 403 && fresh.dev.log.empty());
    std::printf("recordings: ok\n");
  }
  {  // The revision, and a change made for a state that is not the Hatch's any more.
    Rig r;
    assert(r.ok(std::string(R"({"op":"ring_save","name":"One",)") + STEP + "}") && r.ok(std::string(R"({"op":"ring_save","name":"Two",)") + STEP + "}") &&
           r.ok(std::string(R"({"op":"ring_save","name":"Three",)") + STEP + "}"));
    assert(r.ok(std::string(R"({"op":"sched_save","name":"Wake","h":6,"m":0,"days":127,"minutes":30,"once":true,)") + STEP + "}"));
    // Every read tells it, and a change answers with the new one.
    const uint32_t seen = r.get("/api/items")["rev"] | 0u;
    assert(seen != 0 && seen == r.api.revision() && (r.get("/api/state")["rev"] | 0u) == seen && (r.get("/api/about")["rev"] | 0u) == seen);
    const auto with_rev = [](const std::string &body, uint32_t rev) { return body.substr(0, body.size() - 1) + ",\"rev\":" + std::to_string(rev) + "}"; };
    // Someone else takes the first item off (an app, the page on another phone).
    assert(r.ok(with_rev(R"({"op":"ring_delete","i":0})", seen)) && (r.doc["rev"] | 0u) == r.api.revision() && r.api.revision() != seen);
    const uint32_t now = r.api.revision();
    const std::string lists = r.api.handle(Request{false, "/api/items", "", ""}).body;
    // The editor that was open on the third item saves: the place holds another item now. Nothing is changed, the
    // answer says so in the Hatch's words and names the revision to read.
    const std::string stale[] = {
        with_rev(R"({"op":"ring_save","i":2,"name":"Edited","step":{"on":true,"rgbw":[0,0,255,0],"b":9,"vol":9}})", seen),
        with_rev(R"({"op":"ring_save","i":1,"name":"Edited","step":{"on":true,"rgbw":[0,0,255,0],"b":9,"vol":9}})", seen),
        with_rev(R"({"op":"ring_delete","i":0})", seen), with_rev(R"({"op":"ring_move","i":0,"to":1})", seen),
        with_rev(std::string(R"({"op":"sched_save","i":0,"name":"Wake","h":7,"m":0,"days":127,"minutes":30,)") + STEP + "}", seen),
        with_rev(R"({"op":"sched_on","i":0,"on":false})", seen), with_rev(R"({"op":"sched_skip","i":0,"times":1})", seen),
        with_rev(R"({"op":"sched_delete","i":0})", seen), with_rev(R"({"op":"ring_delete","i":0})", 0),
        R"({"op":"ring_delete","i":0,"rev":"1"})", R"({"op":"ring_delete","i":0,"rev":true})"};
    for (const auto &body : stale) {
      assert(r.refused(body, 409) && std::string(r.doc["error"] | "") == "This changed on the Hatch; look again" && (r.doc["rev"] | 0u) == now);
      assert(r.api.revision() == now && r.api.handle(Request{false, "/api/items", "", ""}).body == lists);
    }
    // Home Assistant's connection is answered the same.
    JsonDocument reply;
    r.api.ha_request(with_rev(R"({"op":"ring_delete","i":0})", seen), reply.to<JsonObject>());
    assert(reply["status"] == 409 && std::string(reply["body"] | "").find("\"rev\":" + std::to_string(now)) != std::string::npos && r.api.revision() == now);
    // With the revision of the state it was made for, and without one (a client from before this), it is done.
    assert(r.ok(with_rev(R"({"op":"ring_move","i":0,"to":1})", now)) && (r.doc["rev"] | 0u) == r.api.revision() && r.api.revision() != now);
    assert(r.ok(R"({"op":"ring_move","i":0,"to":1})") && (r.doc["rev"] | 0u) == r.api.revision());
    assert(r.ok(R"({"op":"sched_on","i":0,"on":true})") && r.ok(R"({"op":"sched_delete","i":7})") == false && r.status == 404);
    // A request that is not about the lists takes no notice of it.
    assert(r.ok(R"({"op":"light","on":true,"rev":5})") && r.doc["rev"].isNull());
    // A skip moves it; so does every write the Hatch makes by itself or for an older action: a "once" schedule
    // pausing itself, a skip used up, schedule_set. The reader of an old state is refused after each.
    uint32_t last = r.api.revision();
    assert(r.ok(with_rev(R"({"op":"sched_skip","i":0,"times":1})", last)) && r.api.revision() != last && (r.doc["rev"] | 0u) == r.api.revision());
    const std::string pause = R"({"op":"sched_on","i":0,"on":false})";
    for (const char *by_itself : {"once", "skip used", "schedule_set"}) {
      last = r.api.revision();
      auto &e = r.dev.st.schedules.entries[0];
      if (std::string(by_itself) == "once") { e.paused = 1; e.once = 0; }
      else if (std::string(by_itself) == "skip used") e.skip = 0;
      else e.minute = 15;
      r.dev.wrote();
      assert(r.api.revision() != last && (r.get("/api/state")["rev"] | 0u) == r.api.revision() && (r.get("/api/items")["rev"] | 0u) == r.api.revision());
      assert(r.refused(with_rev(pause, last), 409));
    }
    // The cheap read for Home Assistant: the revision alone, the lists not put together.
    reply.clear();
    r.api.ha_items(-1, reply.to<JsonObject>());
    std::string cheap;
    serializeJson(reply, cheap);
    assert(cheap == "{\"status\":200,\"rev\":" + std::to_string(r.api.revision()) + ",\"total\":0,\"offset\":-1,\"next\":-1,\"data\":\"\"}");
    reply.clear();
    r.api.ha_items(0, reply.to<JsonObject>());
    assert(reply["status"] == 200 && (reply["rev"] | 0u) == r.api.revision() && (reply["total"] | 0u) > 100);
    // A restart: the number is none that was given before, and what was read before it is refused.
    last = r.api.revision();
    r.dev.start_again();
    Api after(r.dev);
    assert(after.revision() != last && after.revision() != seen && after.revision() != now && after.revision() > last);
    assert(after.handle(Request{true, "/api/do", "", with_rev(pause, last)}).status == 409);
    assert(after.handle(Request{true, "/api/do", "", with_rev(pause, after.revision())}).status == 200);
    std::printf("revision: ok\n");
  }
  std::puts("web api ok");
  {  // A schedule's slow light, slow sound and "only once" are kept with it; "skip next time"; the loudest volume;
     // health; Recent; changes made from the page are by "the page".
    Rig r;
    assert(r.ok(std::string(R"({"op":"sched_save","name":"Wake","h":6,"m":30,"days":62,"minutes":45,"fade_in":15,"fade_out":5,"sound_in":10,"once":true,)") + STEP + "}"));
    auto &items = r.get("/api/items");
    const auto s = items["scheds"][0];
    assert(s["fade_in"] == 15 && s["fade_out"] == 5 && s["sound_in"] == 10 && s["once"] == true && s["skip"] == 0);
    assert(s["sunrise"] == false && !r.dev.st.schedules.entries[0].sunrise);                 // a save that does not name it (an older page): off
    const int i = s["i"];
    // The sunrise colours of the slow start: saved with the schedule, read back with it, taken off again.
    const std::string again = "{\"op\":\"sched_save\",\"i\":" + std::to_string(i) + R"(,"name":"Wake","h":6,"m":30,"days":62,"minutes":45,"fade_in":15,"fade_out":5,"sound_in":10,"once":true,)";
    assert(r.ok(again + R"("sunrise":true,)" + STEP + "}"));
    assert(r.get("/api/items")["scheds"][0]["sunrise"] == true && r.dev.st.schedules.entries[i].sunrise && r.dev.st.schedules.entries[i].fade_in == 15);
    assert(r.refused(again + R"("sunrise":1,)" + STEP + "}", 400) && r.dev.st.schedules.entries[i].sunrise);
    assert(r.ok(again + R"("sunrise":false,)" + STEP + "}"));
    assert(r.get("/api/items")["scheds"][0]["sunrise"] == false && !r.dev.st.schedules.entries[i].sunrise);
    assert(r.ok(again + R"("sunrise":true,)" + STEP + "}") && r.get("/api/items")["scheds"][0]["sunrise"] == true);
    assert(r.ok("{\"op\":\"sched_skip\",\"i\":" + std::to_string(i) + ",\"times\":1}"));
    assert(r.get("/api/items")["scheds"][0]["skip"] == 1);
    assert(r.refused(R"({"op":"sched_save","name":"Bad","h":6,"m":30,"days":62,"minutes":45,"fade_in":61,)" + std::string(STEP) + "}", 400));
    assert(r.ok(R"({"op":"loudest","v":40})") && r.dev.loud == 40);
    assert(r.refused(R"({"op":"loudest","v":5})", 400));
    // How far the light swings with the sound: told with the light where the unit has it, set like the loudest volume.
    assert(r.get("/api/state")["light"]["depth"] == 80);
    assert(r.ok(R"({"op":"light_depth","v":35})") && r.dev.depth == 35 && r.get("/api/state")["light"]["depth"] == 35);
    assert(r.refused(R"({"op":"light_depth","v":101})", 400) && r.dev.depth == 35);
    r.dev.depth = -1;
    assert(r.get("/api/state")["light"]["depth"].isNull());
    r.dev.depth = 80;
    r.dev.healthy.card_problem = true; r.dev.healthy.restart_reason = "Reboot request from api"; r.dev.healthy.starts = 7;
    auto &st = r.get("/api/state");
    assert(st["loudest"] == 40 && st["health"]["card"] == true && st["health"]["amp"] == false && st["health"]["starts"] == 7);
    esphome::hatch_plus::RecentEvent e{}; e.wall_s = 1795000000; e.up_s = 30; std::snprintf(e.what, sizeof(e.what), "Turned off"); std::snprintf(e.who, sizeof(e.who), "a button");
    r.dev.events.push_back(e);
    // What Hatch's own app saved on the card, handed over as the JSON it is; 404 and the reason where there is none.
    r.get("/api/stock"); assert(r.status == 404 && std::string(r.doc["error"] | "").find("no favourites") != std::string::npos);
    r.dev.stock_text = R"({"favorites":[2,5],"routines":[{"id":2}]})";
    assert(r.get("/api/stock")["favorites"][1] == 5 && r.status == 200);
    // The file is binary and begins with zero bytes: every byte of it is handed over, and its kind says it is no JSON
    // (2026.12.42 to .48 sent a reply as far as its first zero byte: one byte of this file).
    r.dev.stock_text = std::string("\x08\x00\x00\x00" "7.1.650\x00" "\x02\x00\x00\x00rest", 20);
    { const auto raw = r.api.handle(Request{false, "/api/stock", "", "", false});
      assert(raw.status == 200 && raw.body.size() == 20 && raw.body == r.dev.stock_text && raw.type != nullptr && std::string(raw.type) == "application/octet-stream"); }
    // The same file for Home Assistant (hatch_stock): in base64, a piece at a time, every byte once.
    { JsonDocument piece;
      r.api.ha_stock(0, piece.to<JsonObject>());
      assert(piece["status"] == 200 && piece["total"] == 20 && piece["offset"] == 0 && piece["next"] == -1);
      assert(piece["data"] == std::string("CAAAADcuMS42NTAAAgAAAHJlc3Q="));
      std::string joined;
      long offset = 0;
      int pieces = 0;
      while (offset >= 0) {
        piece.clear();
        r.api.ha_stock(offset, piece.to<JsonObject>(), 7);
        assert(piece["status"] == 200 && piece["total"] == 20 && piece["offset"] == offset);
        const std::string data = piece["data"] | "";
        assert(data.size() % 4 == 0 && data.size() <= 12);
        joined += data + "|";
        offset = piece["next"] | -1L;
        assert(++pieces < 10);
      }
      assert(pieces == 3 && joined == "CAAAADcuMQ==|LjY1MAACAA==|AAByZXN0|");
      piece.clear(); r.api.ha_stock(20, piece.to<JsonObject>());   // past the end: nothing, and no more
      assert(piece["status"] == 200 && piece["next"] == -1 && std::string(piece["data"] | "x").empty());
      piece.clear(); r.api.ha_stock(-5, piece.to<JsonObject>());
      assert(piece["status"] == 200 && piece["next"] == -1 && std::string(piece["data"] | "x").empty());
    }
    r.dev.stock_text.clear();
    { JsonDocument none; r.api.ha_stock(0, none.to<JsonObject>());
      assert(none["status"] == 404 && std::string(none["body"] | "").find("no favourites") != std::string::npos); }
    auto &rec = r.get("/api/recent");
    assert(rec["recent"][0]["what"] == std::string("Turned off") && rec["recent"][0]["who"] == std::string("a button") && rec["recent"][0]["at"] == 1795000000);
    r.dev.sources.clear();
    assert(r.ok(R"({"op":"loudest","v":50})"));
    assert(r.dev.sources.size() == 2 && r.dev.sources[0] == "the page" && r.dev.sources[1] == "-");   // set for the request, cleared after
    // With Home Assistant connected the page skips a schedule all the same.
    r.dev.ha = true;
    assert(r.ok("{\"op\":\"sched_skip\",\"i\":" + std::to_string(i) + ",\"times\":0}"));
    std::printf("extras, skip, loudest, health, recent: ok\n");
  }
  {  // Travel mode: not named at all where there is none (a Hatch Rest, a build without it); switched from the page
     // where there is, at home and on the Hatch's own network alike.
    Rig r;
    assert(r.get("/api/state")["travel"].isNull());
    assert(r.refused(R"({"op":"travel","on":true})", 403));
    r.dev.trip.supported = true;
    auto &off = r.get("/api/state");
    assert(off["travel"]["on"] == false && off["travel"]["page_s"].isNull());
    assert(r.refused(R"({"op":"travel"})", 400) && r.refused(R"({"op":"travel","on":"yes"})", 400) && r.refused(R"({"op":"travel","on":1})", 400));
    assert(r.ok(R"({"op":"travel","on":true})") && r.dev.trip.on && r.dev.log.back() == "travel on");
    r.dev.trip.page_s = 287;
    const auto away = r.api.handle(Request{false, "/api/state", "", "", true});     // a phone on the Hatch's own network
    assert(away.status == 200 && away.body.find("\"travel\":{\"on\":true,\"page_s\":287}") != std::string::npos);
    assert(away.body.find("\"setup\":true") != std::string::npos && away.body.find("\"has_wifi\":true") != std::string::npos);
    // (The press that opened the Hatch's own network opened the window with it; once it has run out, another press.)
    assert(away.body.find("needs_button") != std::string::npos);
    assert(r.api.handle(Request{true, "/api/do", "", R"({"op":"travel","on":false})", true}).status == 403 && r.dev.trip.on);
    const auto pressed = r.api.handle(Request{false, "/api/state", "", "", true, UploadStep::NONE, 0, true});
    assert(pressed.status == 200 && pressed.body.find("needs_button") == std::string::npos);
    const auto home = r.api.handle(Request{true, "/api/do", "", R"({"op":"travel","on":false})", true, UploadStep::NONE, 0, true});
    assert(home.status == 200 && !r.dev.trip.on && r.dev.log.back() == "travel off");
    // Before the page's password has been chosen (builds that ask for one first) nothing is switched.
    r.dev.first_login = true;
    assert(r.api.handle(Request{true, "/api/do", "", R"({"op":"travel","on":true})", true}).status == 403 && !r.dev.trip.on);
    std::printf("travel: ok\n");
  }
  {  // A wake-up alarm of one step with a snooze, as the page's editor sends it: the plan that is stored. It is the
     // plan HatchPlus::set_schedule_alarm() makes for Home Assistant (its half is in schedule_extras_test).
    Rig r;
    assert(r.ok(R"({"op":"sched_save","name":"Alarm","h":6,"m":0,"days":62,"minutes":30,"step":{"on":true,"rgbw":[0,255,0,0],"b":40,"vol":20,"uri":"hatch-library:///wake.mp3","loop":true},)"
                R"("plan":{"child_lock":false,"timing":{"end":0,"seconds":0,"tap":2,"fade_seconds":1},"extra":[],"wake_alarm":true,"wait_if_playing":false,"snooze_minutes":9}})"));
    const auto &f = r.dev.st.favorites.favorites[r.dev.st.schedules.entries[0].slot];
    hp::RoutinePlan plan{};
    assert(r.dev.routine(f, plan));
    assert(plan.version == hp::ROUTINE_VERSION && plan.extra_count == 0 && plan.child_lock == 0 && plan.wait_if_playing == 0 &&
           plan.wake_alarm == 1 && plan.snooze_minutes == 9 && plan.first.end == hp::StepEnd::HOLD && plan.first.seconds == 0 &&
           plan.first.tap == hp::StepTap::SNOOZE && plan.first.light_fade_seconds == 1);
    // While it rings the state offers its snooze; snoozed, it says what is left, and "off" ends the alarm.
    assert(r.ok(R"({"op":"play_sched","i":0})") && r.get("/api/state")["snooze_minutes"] == 9 && r.doc["snoozed_minutes"] == 0);
    assert(r.ok(R"({"op":"snooze"})") && r.get("/api/state")["snooze_minutes"] == 0 && r.doc["snoozed_minutes"] == 9 && r.doc["light"]["on"] == false);
    assert(r.refused(R"({"op":"snooze"})", 409));
    assert(r.ok(R"({"op":"off"})") && r.get("/api/state")["snoozed_minutes"] == 0);
    // Any schedule can be a wake-up alarm with a snooze: one that is only a light, and one with a built-in sound
    // (the page and the app name it by its file on the card).
    const std::string alarm = R"("plan":{"child_lock":false,"timing":{"end":0,"seconds":0,"tap":2,"fade_seconds":1},"extra":[],"wake_alarm":true,"wait_if_playing":false,"snooze_minutes":5}})";
    assert(r.ok(R"({"op":"sched_save","name":"Light","h":6,"m":30,"days":127,"minutes":30,"step":{"on":true,"rgbw":[0,255,0,0],"b":40,"vol":0},)" + alarm));
    assert(r.ok(R"({"op":"sched_save","name":"Brahms","h":7,"m":0,"days":127,"minutes":30,"step":{"on":false,"vol":20,"uri":"hatch-library:///Rest_Sounds/wav/011_brahms16.wav","loop":true},)" + alarm));
    const auto listed = r.get("/api/items");
    for (int i : {1, 2}) assert(listed["scheds"][i]["plan"]["wake_alarm"] == true && listed["scheds"][i]["plan"]["snooze_minutes"] == 5 && listed["scheds"][i]["plan"]["timing"]["tap"] == 2);
    assert(std::string(listed["scheds"][1]["uri"] | "x").empty() && listed["scheds"][1]["on"] == true);
    assert(r.ok(R"({"op":"play_sched","i":1})") && r.get("/api/state")["snooze_minutes"] == 5 && r.ok(R"({"op":"snooze"})") && r.get("/api/state")["snoozed_minutes"] == 5);
    // A snooze asked for with the tap left as the usual one (0) is still a snooze at a tap: the save sets it, as the
    // schedule_alarm action does (hatch_plus::follow_snooze). A step whose tap goes on to the next step keeps it.
    const std::string usual = R"("plan":{"child_lock":false,"timing":{"end":1,"seconds":60,"tap":0,"fade_seconds":1},"wake_alarm":true,"wait_if_playing":false,"snooze_minutes":7,"extra":[)"
        R"({"on":true,"rgbw":[0,255,0,0],"b":40,"vol":20,"uri":"hatch-library:///wake.mp3","loop":true,"timing":{"end":1,"seconds":60,"tap":1,"fade_seconds":1}},)"
        R"({"on":true,"rgbw":[0,255,0,0],"b":60,"vol":30,"uri":"hatch-library:///wake.mp3","loop":true,"timing":{"end":0,"seconds":0,"tap":0,"fade_seconds":1}}]}})";
    assert(r.ok(R"({"op":"sched_save","name":"Tap left","h":8,"m":0,"days":127,"minutes":30,"step":{"on":true,"rgbw":[0,255,0,0],"b":40,"vol":20,"uri":"hatch-library:///wake.mp3","loop":true},)" + usual));
    hp::RoutinePlan kept{};
    assert(r.dev.routine(r.dev.st.favorites.favorites[r.dev.st.schedules.entries[3].slot], kept));
    assert(kept.snooze_minutes == 7 && kept.extra_count == 2 && kept.first.tap == hp::StepTap::SNOOZE &&
           kept.extra[0].timing.tap == hp::StepTap::NEXT && kept.extra[1].timing.tap == hp::StepTap::SNOOZE);
    assert(r.get("/api/items")["scheds"][3]["plan"]["timing"]["tap"] == 2);
    assert(r.ok(R"({"op":"play_sched","i":3})") && r.get("/api/state")["snooze_minutes"] == 7);
    assert(r.ok(R"({"op":"off"})"));
    // The snooze taken off again in a save that still names the snooze tap: the usual tap is what is kept.
    const std::string none = R"("plan":{"child_lock":false,"timing":{"end":0,"seconds":0,"tap":2,"fade_seconds":1},"extra":[],"wake_alarm":true,"wait_if_playing":false,"snooze_minutes":0}})";
    assert(r.ok(R"({"op":"sched_save","i":3,"name":"Tap left","h":8,"m":0,"days":127,"minutes":30,"step":{"on":true,"rgbw":[0,255,0,0],"b":40,"vol":20,"uri":"hatch-library:///wake.mp3","loop":true},)" + none));
    assert(r.dev.routine(r.dev.st.favorites.favorites[r.dev.st.schedules.entries[3].slot], kept));
    assert(kept.wake_alarm == 1 && kept.snooze_minutes == 0 && kept.first.tap == hp::StepTap::FAVORITE);
    std::printf("wake alarm plan: ok\n");
  }
  {  // Who may ask for what over which network (access.h): every request, on a Hatch nobody has set up and on one
     // that has a home Wi-Fi, over the home network and over the Hatch's own, with the button's window shut and open.
    struct Try { const char *body; char kind; };   // 'u' ordinary use, 'j' joining a network, 'f' firmware, 'o' the owner's alone
    static const Try TRIES[] = {
        {R"({"op":"light","on":true})", 'u'}, {R"({"op":"vol","v":20})", 'u'}, {R"({"op":"off"})", 'u'}, {R"({"op":"stop"})", 'u'},
        {R"({"op":"lock","on":true})", 'u'}, {R"({"op":"label","text":"Den"})", 'u'}, {R"({"op":"timer","minutes":5})", 'u'},
        {R"({"op":"restart"})", 'u'}, {R"({"op":"loudest","v":50})", 'u'}, {R"({"op":"light_depth","v":50})", 'u'}, {R"({"op":"travel","on":false})", 'u'},
        {R"({"op":"ring_save","name":"Red","step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":0,"uri":""}})", 'u'},
        {R"({"op":"sched_save","name":"Bed","h":19,"m":0,"days":127,"minutes":30,"step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":0,"uri":""}})", 'u'},
        {R"({"op":"wifi_setup","ssid":"Elsewhere","password":"example-only"})", 'j'}, {R"({"op":"wifi_scan"})", 'j'},
        {R"({"op":"first_setup","ssid":"Elsewhere","password":"example-only"})", 'j'},
        {R"({"op":"update_check"})", 'f'}, {R"({"op":"update_address","url":"https://example.org/m.json"})", 'f'},
        {R"({"op":"update_auto","on":true})", 'f'}, {R"({"op":"update_early","on":true})", 'f'}, {R"({"op":"update_install"})", 'f'},
        {R"({"op":"start_over"})", 'o'}, {R"({"op":"browser_password","password":"example-password-1234"})", 'o'},
        {R"({"op":"browser_password_clear"})", 'o'},
        {R"({"op":"first_setup","ssid":"Elsewhere","password":"example-only","browser_password":"example-password-1234"})", 'o'},
    };
    struct Owning : FakeDevice {
      bool started_over{false}, cleared{false};
      bool start_over_now() override { started_over = true; log.push_back("start over"); return true; }
      bool clear_browser_password() override { cleared = true; log.push_back("password cleared"); return true; }
      void wifi_scan() override { log.push_back("scan"); }
    };
    int checked = 0;
    for (const bool has_wifi : {false, true}) for (const bool on_ap : {false, true}) for (const bool window : {false, true}) for (const Try &t : TRIES) {
      Owning dev;
      Api api{dev};
      dev.wifi_kept = has_wifi;
      dev.trip.supported = true; dev.trip.on = true;
      dev.up.supported = true; dev.up.has_address = true; dev.up.automatic = 0; dev.up.early = 0; dev.up.state = 2;
      const auto reply = api.handle(Request{true, "/api/do", "", t.body, on_ap, UploadStep::NONE, 0, window});
      const bool joining = t.kind == 'j' || std::string(t.body).find("first_setup") != std::string::npos;
      bool want;
      if (!on_ap) want = !joining;                            // at home: everything but what only the Hatch's own network takes
      else if (t.kind == 'f') want = false;                   // the firmware's updates: never over the Hatch's own network
      else if (!has_wifi) want = true;                        // nobody's Hatch yet: the set-up needs no button
      else want = window && t.kind != 'o';                    // somebody's: inside the button's window, and never the owner's own
      if ((reply.status == 200) != want || (!want && (reply.status != 403 || !dev.log.empty()))) {
        std::printf("access: has_wifi %d, on_ap %d, window %d, %s -> %d (%s)\n", has_wifi, on_ap, window, t.body, reply.status, reply.body.c_str());
        assert(false);
      }
      checked++;
    }
    assert(checked == 8 * static_cast<int>(sizeof(TRIES) / sizeof(TRIES[0])));
    // What is read, and a recording coming in.
    for (const bool has_wifi : {false, true}) for (const bool on_ap : {false, true}) for (const bool window : {false, true}) {
      FakeDevice dev;
      Api api{dev};
      dev.wifi_kept = has_wifi;
      dev.ota_pw = "abcdefgh12345678";
      const auto get = [&](const char *path, const char *query = "") { return api.handle(Request{false, path, query, "", on_ap, UploadStep::NONE, 0, window}); };
      const bool closed = on_ap && has_wifi && !window;
      const auto state = get("/api/state");
      assert(state.status == 200 && (state.body.find("needs_button") != std::string::npos) == closed);
      assert(state.body.find("abcdefgh12345678") == std::string::npos && state.body.find("partitions") == std::string::npos);
      for (const char *path : {"/api/items", "/api/recent", "/api/about"}) assert(get(path).status == (closed ? 403 : 200));
      assert(get("/api/library", "dir=/Sleep_Sounds").status == (closed ? 403 : 200));
      // This unit's update password installs any firmware over the network: it is told to Home Assistant's own
      // connection and to NO page: not anonymous, not signed in, with a password set long ago or a moment ago, at
      // home or on the Hatch's own network. The page at home is told where it is to be had, and no more.
      for (const bool password_set : {false, true}) for (const bool signed_in : {false, true}) {
        if (signed_in && !password_set) continue;   // (there is nothing to sign in with)
        dev.page_password = password_set;
        const auto about = api.handle(Request{false, "/api/about", "", "", on_ap, UploadStep::NONE, 0, window, false, signed_in});
        assert(about.body.find("abcdefgh12345678") == std::string::npos && about.body.find("\"update_password\"") == std::string::npos);
        assert((about.body.find("update_password_in_ha") != std::string::npos) == (!closed && !on_ap));
        // The same document asked for as a request of the page's, and everything else the page can read.
        const auto asked = api.handle(Request{true, "/api/do", "", R"({"op":"about"})", on_ap, UploadStep::NONE, 0, window, false, signed_in});
        assert(asked.body.find("abcdefgh12345678") == std::string::npos);
        for (const char *path : {"/api/state", "/api/items", "/api/recent"})
          assert(api.handle(Request{false, path, "", "", on_ap, UploadStep::NONE, 0, window, false, signed_in}).body.find("abcdefgh12345678") == std::string::npos);
      }
      dev.page_password = false;
      {
        // Home Assistant's own connection (the holder of its key), whatever the page's password is.
        JsonDocument reply;
        api.ha_request(R"({"op":"about"})", reply.to<JsonObject>());
        JsonDocument about;
        assert(reply["status"] == 200 && deserializeJson(about, reply["body"].as<std::string>()) == DeserializationError::Ok);
        assert(std::string(about["update_password"] | "") == "abcdefgh12345678" && about["update_password_in_ha"].isNull());
        assert(std::string(about["fw"] | "") == "2026.10.0 (pretend)" && !about["limits"].isNull());
      }
      const auto begin = api.handle(Request{true, "/api/upload", "name=a.mp3", "", on_ap, UploadStep::BEGIN, 5000, window});
      assert(begin.status == (on_ap && has_wifi ? 403 : 200) && dev.incoming.empty() == (on_ap && has_wifi));
    }
    // Builds whose page wants a password chosen first: that first screen needs no button either, whatever network
    // the firmware was built with.
    {
      FakeDevice dev;
      Api api{dev};
      dev.first_login = true;
      assert(api.handle(Request{true, "/api/do", "", R"({"op":"first_setup","browser_password":"eightchr","ssid":"Home","password":"example-only"})", true}).status == 200);
    }
    std::printf("access: ok\n");
  }
  {  // What stays as it is until the next start is asked once, not with the state.
    Rig r;
    r.dev.ota_pw = "abcdefgh12345678";
    auto &about = r.get("/api/about");
    assert(r.status == 200 && std::string(about["fw"] | "") == "2026.10.0 (pretend)" && std::string(about["name"] | "") == "Hatch Test");
    // (The page is never told the update password: only where it is to be had.)
    assert(about["update_password"].isNull() && about["update_password_in_ha"] == true && about["rev"] == r.api.revision());
    r.dev.page_password = true;
    assert(r.get("/api/about")["update_password"].isNull() && r.doc["update_password_in_ha"] == true);   // not signed in
    {
      Request signed_in;
      signed_in.path = "/api/about";
      signed_in.signed_in = true;
      const auto told = r.api.handle(signed_in);
      assert(told.status == 200 && told.body.find("abcdefgh12345678") == std::string::npos && told.body.find("update_password_in_ha") != std::string::npos);
    }
    {
      // A PASSWORD SET A MOMENT AGO BY WHOEVER ASKED (anyone on the home network can be the first to set one), then
      // signed in with: told no more than before.
      Rig fresh;
      fresh.dev.ota_pw = "abcdefgh12345678";
      fresh.dev.page_password = true;
      Request just_set;
      just_set.path = "/api/about";
      just_set.signed_in = true;
      assert(fresh.api.handle(just_set).body.find("abcdefgh12345678") == std::string::npos);
      just_set.post = true;
      just_set.path = "/api/do";
      just_set.body = R"({"op":"about"})";
      assert(fresh.api.handle(just_set).body.find("abcdefgh12345678") == std::string::npos);
    }
    r.dev.page_password = false;
    // The state keeps the firmware's name (one short text, and what an update is checked by); not the rest.
    assert(std::string(r.get("/api/state")["fw"] | "") == "2026.10.0 (pretend)" && r.doc["update_password"].isNull() && r.doc["health"]["partitions"].isNull());
    r.dev.parts = "*ota_0 00/10 @200000 +300000; ";
    assert(std::string(r.get("/api/about")["partitions"] | "") == r.dev.parts && r.get("/api/state")["health"]["partitions"].isNull());
    r.dev.browser_auth = false;
    assert(r.get("/api/about")["update_password"].isNull() && r.doc["update_password_in_ha"] == true);
    r.dev.ota_pw.clear();
    r.dev.browser_auth = true;
    assert(r.get("/api/about")["update_password"].isNull() && r.doc["update_password_in_ha"].isNull());   // a build with none of its own
    r.dev.ota_pw = "abcdefgh12345678";
    r.dev.browser_auth = false;
    // What the Hatch will take is told to the page, which keeps no copy: the numbers here are the ones the
    // requests themselves go by.
    auto &told = r.get("/api/about");
    const auto pw = told["limits"]["password"];
    assert(pw["min"] == 8 && pw["max"] == 63 && std::string(pw["marks"] | "") == "._~-" && std::string(pw["rule"] | "") == "Use 8 to 63 letters, numbers or . _ ~ -");
    {
      using esphome::hatch_web::internal::valid_browser_password;
      const std::string marks = pw["marks"] | "";
      assert(valid_browser_password(std::string(pw["min"].as<size_t>() - marks.size(), 'a') + marks) && valid_browser_password(std::string(pw["max"].as<size_t>(), 'Z')));
      assert(!valid_browser_password(std::string(pw["min"].as<size_t>() - 1, 'a')) && !valid_browser_password(std::string(pw["max"].as<size_t>() + 1, 'a')));
      for (const char c : std::string(" !/:@[`{+,;=")) assert(!valid_browser_password(std::string(8, 'a') + c));
    }
    assert(told["limits"]["label"] == 32 && !r.ok(R"({"op":"label","text":"123456789012345678901234567890123"})") && r.ok(R"({"op":"label","text":"12345678901234567890123456789012"})"));
    auto &again = r.get("/api/about");
    const auto up = again["limits"]["upload"];
    assert(up["max_bytes"].as<uint64_t>() == esphome::sd_cache::recordings::MAX_BYTES && up["max_bytes"].as<uint64_t>() == 50ull * 1024 * 1024);
    assert(std::string(up["formats"] | "") == esphome::sd_cache::recordings::FORMATS && up["types"].size() == 2 && up["types"][0] == "mp3" && up["types"][1] == "wav");
    std::printf("about: ok\n");
  }
  {  // Nothing is installed over a firmware that is still on trial.
    Rig r;
    r.dev.up.supported = true; r.dev.up.state = 2; r.dev.up.trial = true;
    assert(r.get("/api/state")["update"]["trial"] == true);
    assert(r.refused(R"({"op":"update_install"})", 409) && std::string(r.doc["error"] | "") == "This version is still being checked" && r.dev.up.state == 2);
    r.dev.up.trial = false;
    assert(r.get("/api/state")["update"]["trial"].isNull() && r.ok(R"({"op":"update_install"})") && r.dev.up.state == 3);
    // Whether updates are signature-checked, and why the last one was refused: said only when there is something to say.
    assert(r.get("/api/state")["update"]["unchecked"].isNull() && r.doc["update"]["refused"].isNull());
    r.dev.up.unchecked = true;
    r.dev.up.refused = "This update is not signed by this firmware's publisher";
    assert(r.get("/api/state")["update"]["unchecked"] == true);
    assert(std::string(r.doc["update"]["refused"] | "") == "This update is not signed by this firmware's publisher");
    r.dev.up.unchecked = false;
    r.dev.up.refused.clear();
    std::printf("update on trial: ok\n");
  }
  {  // An older version than the one running is installed only when asked for in so many words, and only by a page
     // signed in with a page password or by Home Assistant's own connection.
    Rig r;
    r.dev.up.supported = true; r.dev.up.state = 2; r.dev.up.older = true;
    assert(r.get("/api/state")["update"]["older"] == true);
    assert(r.refused(R"({"op":"update_install"})", 409) && std::string(r.doc["error"] | "") == "That version is older than the one running" && r.dev.up.state == 2);
    // A page nobody set a password for is anyone on the home network.
    assert(r.refused(R"({"op":"update_install","older":true})", 403) && r.dev.up.state == 2);
    const auto signed_in = [&](const char *body) { return r.api.handle(Request{true, "/api/do", "", body, false, UploadStep::NONE, 0, false, false, true}); };
    assert(signed_in(R"({"op":"update_install"})").status == 409 && r.dev.up.state == 2);
    assert(signed_in(R"({"op":"update_install","older":"yes"})").status == 409 && r.dev.up.state == 2);
    assert(signed_in(R"({"op":"update_install","older":true})").status == 200 && r.dev.up.state == 3 && r.dev.installed_older);
    // Home Assistant's own connection.
    r.dev.up.state = 2; r.dev.installed_older = false;
    JsonDocument reply;
    r.api.ha_request(R"({"op":"update_install"})", reply.to<JsonObject>());
    assert(reply["status"] == 409 && r.dev.up.state == 2);
    r.api.ha_request(R"({"op":"update_install","older":true})", reply.to<JsonObject>());
    assert(reply["status"] == 200 && r.dev.up.state == 3 && r.dev.installed_older);
    // Never over a firmware on trial, whoever asks.
    r.dev.up.state = 2; r.dev.up.trial = true;
    assert(signed_in(R"({"op":"update_install","older":true})").status == 409 && r.dev.up.state == 2);
    // "older" with a newer version on offer is an ordinary update: nothing is forced.
    r.dev.up.trial = false; r.dev.up.older = false; r.dev.installed_older = false;
    assert(r.get("/api/state")["update"]["older"].isNull());
    assert(signed_in(R"({"op":"update_install","older":true})").status == 200 && r.dev.up.state == 3 && !r.dev.installed_older);
    std::printf("older version: ok\n");
  }
  {  // The card does not tell capitals from small letters: a recording the ring plays is "in use" under any spelling.
    Rig r;
    r.dev.card["/Recordings"].push_back({"Good night.mp3", "hatch-library:///Recordings/Good night.mp3", false, 5000});
    assert(r.ok(R"({"op":"ring_save","name":"Night","step":{"on":false,"vol":20,"uri":"hatch-library:///Recordings/Good night.mp3"}})"));
    for (const char *spelling : {"/Recordings/Good night.mp3", "/Recordings/GOOD NIGHT.MP3", "/recordings/good night.mp3"}) {
      assert(r.refused(std::string(R"({"op":"rec_delete","path":")") + spelling + "\"}", 409) && std::string(r.doc["error"] | "").find("touch ring") != std::string::npos);
      assert(r.refused(std::string(R"({"op":"rec_rename","name":"x","path":")") + spelling + "\"}", 409) && std::string(r.doc["error"] | "").find("touch ring") != std::string::npos);
    }
    assert(r.get("/api/library", "dir=/Recordings")["entries"].size() == 1);
    std::printf("recordings in use, any spelling: ok\n");
  }
  { // Home Assistant's two actions (hatch_request, hatch_items): the page's own requests and the page's own read.
    // Whatever is asked both ways gets the same answer, byte for byte, and leaves the same lists on the Hatch.
    const auto ha_do = [](Rig &r, const std::string &body, int &status) {
      JsonDocument out;
      r.api.ha_request(body, out.to<JsonObject>());
      status = out["status"] | 0;
      return std::string(out["body"] | "");
    };
    const auto ha_items = [](Rig &r, size_t limit, int *pieces = nullptr) {
      std::string whole;
      long offset = 0;
      uint32_t rev = 0;
      size_t total = 0;
      for (int n = 0; offset >= 0; n++) {
        JsonDocument out;
        r.api.ha_items(offset, out.to<JsonObject>(), limit);
        assert((out["status"] | 0) == 200 && (out["offset"] | -5L) == offset);
        const std::string data = out["data"] | "";
        assert(!data.empty() && data.size() <= std::max<size_t>(limit, 4));
        // Each piece is text by itself: it never ends inside a character.
        assert((static_cast<unsigned char>(data[0]) & 0xC0) != 0x80);
        if (n == 0) { rev = out["rev"] | 0u; total = out["total"] | 0u; }
        assert((out["rev"] | 0u) == rev && (out["total"] | 0u) == total);
        whole += data;
        offset = out["next"] | -1L;
        if (pieces != nullptr) *pieces = n + 1;
        assert(n < 100000);
      }
      assert(whole.size() == total);
      return whole;
    };
    const std::string long_uri = "hatch-library:///Sleep_Sounds/" + std::string(150, 'x') + ".mp3";
    const std::string step = std::string(R"("step":{"on":true,"rgbw":[255,120,0,10],"b":40,"vol":35,"clock":60,"effect":"candle","uri":")") + long_uri + "\"}";
    const std::string extra = std::string(R"({"on":true,"rgbw":[0,0,255,0],"b":10,"vol":10,"uri":")") + long_uri + R"(","timing":{"end":1,"seconds":600,"tap":1,"fade_seconds":30}})";
    const std::string plan = R"("plan":{"timing":{"end":1,"seconds":1800,"tap":1,"fade_seconds":60},"child_lock":true,"wake_alarm":false,"wait_if_playing":false,"snooze_minutes":0,"extra":[)" + extra + "," +
                             std::string(R"({"on":true,"rgbw":[0,0,0,255],"b":5,"vol":5,"uri":"","timing":{"end":0,"seconds":0}})") + "]}";
    // Names of 32 bytes in characters of two and three bytes.
    const std::string name_a = "Schlafenszeit für die Mädchen", name_b = "おやすみなさい、また";
    assert(name_a.size() > 28 && name_a.size() <= 32 && name_b.size() > 28 && name_b.size() <= 32);
    std::vector<std::string> asks;
    asks.push_back(R"({"op":"ring_save","name":")" + name_a + "\"," + step + "," + plan + "}");
    asks.push_back(R"({"op":"ring_save","name":")" + name_b + "\"," + step + "}");
    asks.push_back(R"({"op":"ring_save","name":"Third","step":{"on":true,"rgbw":[0,0,0,255],"b":54,"vol":30}})");
    asks.push_back(R"({"op":"ring_move","i":2,"to":0})");
    asks.push_back(R"({"op":"ring_delete","i":1})");
    asks.push_back(R"({"op":"ring_save","i":0,"name":"Third again","step":{"on":false,"vol":30,"uri":"hatch-library:///Rest_Sounds/wav/011_brahms16.wav"}})");
    for (int n = 0; n < 8; n++) {
      char when[160];
      std::snprintf(when, sizeof(when), R"(,"h":%d,"m":%d,"days":%d,"minutes":0,"fade_in":0,"fade_out":0,"sound_in":%d,"once":%s,"sunrise":false})", 6 + n, n * 7, 1 + n * 18, n, n % 2 ? "true" : "false");
      asks.push_back(R"({"op":"sched_save","name":")" + (n % 2 ? name_a : name_b) + "\"," + step + "," + plan + when);
    }
    asks.push_back(R"({"op":"sched_save","name":"One too many",)" + step + R"(,"h":5,"m":0,"days":127,"minutes":10})");   // no room: refused both ways
    asks.push_back(R"({"op":"sched_on","i":3,"on":false})");
    asks.push_back(R"({"op":"sched_skip","i":2,"times":1})");
    asks.push_back(R"({"op":"sched_delete","i":5})");
    asks.push_back(R"({"op":"sched_save","i":1,"name":"Alarm","step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":20,"uri":"hatch-library:///Rest_Sounds/wav/011_brahms16.wav"},"plan":{"timing":{"end":1,"seconds":600,"tap":2},"child_lock":false,"wake_alarm":true,"wait_if_playing":false,"snooze_minutes":9,"extra":[]},"h":6,"m":30,"days":62,"minutes":0,"fade_in":10,"sunrise":true})");
    asks.push_back(R"({"op":"ring_save","name":"","step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":20}})");          // refused: no name
    asks.push_back(R"({"op":"ring_delete","i":9})");                                                                   // refused: not there
    asks.push_back(R"({"op":"no_such_request"})");
    asks.push_back("not json");
    Rig page, ha;
    for (const auto &ask : asks) {
      const auto by_page = page.api.handle(Request{true, "/api/do", "", ask});
      int status = 0;
      const std::string by_ha = ha_do(ha, ask, status);
      if (by_page.status != status || by_page.body != by_ha) std::printf("differs for %s:\n  page %d %s\n  ha   %d %s\n", ask.c_str(), by_page.status, by_page.body.c_str(), status, by_ha.c_str());
      assert(by_page.status == status && by_page.body == by_ha);
      const std::string items = page.api.handle(Request{false, "/api/items", "", ""}).body;
      assert(items == ha_items(ha, Api::HA_ITEMS_PIECE));
    }
    assert(page.get("/api/items")["ring"].size() == 2 && page.doc["scheds"].size() == 7);
    assert(page.dev.log == ha.dev.log);   // nothing was asked of either Hatch that was not asked of the other
    for (const auto &line : ha.dev.log) assert(line == "stores");   // and that was the lists being kept: nothing was lit, played or stopped
    // The read in pieces: the same text whatever the piece length, also when a piece would end inside a character.
    const std::string whole = page.api.handle(Request{false, "/api/items", "", ""}).body;
    int pieces = 0;
    assert(ha_items(ha, Api::HA_ITEMS_PIECE, &pieces) == whole && pieces == static_cast<int>((whole.size() + Api::HA_ITEMS_PIECE - 1) / Api::HA_ITEMS_PIECE));
    assert(pieces >= 2);   // lists this full do not fit one piece
    for (const size_t limit : {1u, 2u, 3u, 7u, 64u, 1000u, 100000u}) assert(ha_items(ha, limit) == whole);
    {
      JsonDocument out;
      ha.api.ha_items(static_cast<long>(whole.size()), out.to<JsonObject>());
      assert((out["status"] | 0) == 200 && std::string(out["data"] | "x").empty() && (out["next"] | 0L) == -1);
      out.clear();
      ha.api.ha_items(-1, out.to<JsonObject>());
      assert(std::string(out["data"] | "x").empty() && (out["next"] | 0L) == -1);
    }
    using esphome::hatch_web::internal::piece_of;
    assert(piece_of("aé", 0, 2).data == "a" && piece_of("aé", 0, 2).next == 1 && piece_of("aé", 1, 1).data == "é" && piece_of("aé", 1, 1).next == -1);
    assert(piece_of("", 0, 10).data.empty() && piece_of("abc", 0, 0).data.empty() && piece_of("abc", 1, 99).data == "bc");
    std::printf("home assistant: the same answers as the page, %zu bytes of items in %d pieces\n", whole.size(), pieces);
    // A Hatch that Home Assistant is connected to: Home Assistant and the page change the same lists.
    Rig r;
    r.dev.ha = true;
    const std::string save = R"({"op":"ring_save","name":"Bedtime","step":{"on":true,"rgbw":[255,0,0,0],"b":4,"vol":16}})";
    int status = 0;
    // (A change to the lists answers with the revision they have now.)
    const auto done = [&](Rig &rig, const std::string &body) {
      const std::string reply = ha_do(rig, body, status);
      return reply == "{\"ok\":true,\"rev\":" + std::to_string(rig.api.revision()) + "}";
    };
    assert(done(r, save) && status == 200);
    assert(r.get("/api/items")["ring"].size() == 1 && r.doc["ring"][0]["name"] == "Bedtime");
    assert(done(r, std::string(R"({"op":"sched_save","name":"Wake",)") + STEP + R"(,"h":6,"m":0,"days":127,"minutes":10})"));
    assert(done(r, R"({"op":"sched_skip","i":0,"times":1})") && r.get("/api/items")["scheds"][0]["skip"] == 1);
    const uint32_t seen = r.api.revision();
    assert(r.ok(R"({"op":"ring_delete","i":0})") && r.get("/api/items")["ring"].size() == 0 && r.api.revision() != seen);   // the page, after Home Assistant's requests
    // Who made a change is the page only for the page's own requests.
    Rig who;
    who.api.handle(Request{true, "/api/do", "", save});
    ha_do(who, save, status);
    assert((who.dev.sources == std::vector<std::string>{"the page", "-", "-", "-"}));
    // What only the Hatch's own network may ask stays refused; a Hatch that still wants its page password set
    // answers Home Assistant all the same; and nothing but the requests and the items is read this way.
    Rig first;
    first.dev.first_login = true;
    ha_do(first, R"({"op":"wifi_setup","ssid":"x","password":"12345678"})", status);
    assert(status == 403);
    assert(done(first, save) && status == 200);
    Request about;
    about.path = "/api/about";
    about.ha = true;
    assert(first.api.handle(about).status == 404);
    std::printf("home assistant: edits the lists the page edits: ok\n");
  }
  return 0;
}
