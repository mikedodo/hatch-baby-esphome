"""The Hatch's own web page: its requests against a pretend Hatch (no hardware)."""
from pathlib import Path
import shutil
import subprocess

import pytest
import re

ROOT = Path(__file__).resolve().parents[1]


def json_library():
    """ArduinoJson's headers, which a firmware build leaves in its build folder."""
    found = sorted(ROOT.glob("esphome/.esphome/build/*/managed_components/bblanchon__arduinojson/src/ArduinoJson.h"))
    if not found:
        pytest.skip("build the firmware once: the JSON library comes with a build")
    return found[0].parent


WEB_PARTS = ("hatch_web.cpp", "hatch_web_http.cpp", "hatch_web_device.cpp", "hatch_web_setup.cpp", "hatch_web_travel.cpp")


def web_source():
    """The component on the device, its parts one after the other: the start and the main loop, the web server's
    task, the Device, the set-up, travel mode."""
    return "".join((ROOT / "esphome/components/hatch_web" / part).read_text() for part in WEB_PARTS)


def page_source():
    """The page as it is written (the parts in hatch_web/page/ put together, the catalogue not yet in)."""
    import sys
    sys.path.insert(0, str(ROOT / "esphome/components/hatch_web"))
    import build_page
    return build_page.source()


def build(tmp_path, source, name):
    exe = tmp_path / name
    subprocess.run([shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-I", str(ROOT), "-I", str(ROOT / "esphome/components/hatch_web"),
                    "-I", str(ROOT / "tests/host/hatch_web"), "-isystem", str(json_library()),
                    str(ROOT / "tests/host/hatch_web" / source), "-o", str(exe)], check=True)
    return exe


def test_every_request_of_the_page(tmp_path):
    out = subprocess.run([str(build(tmp_path, "api_test.cpp", "api_test"))], check=True, capture_output=True, text=True).stdout
    assert "web api ok" in out


def test_the_packed_page_is_what_the_sources_give():
    """page_gz.h (what the firmware serves) is built from the files in page/ and catalog.json: it must not lag behind."""
    done = subprocess.run(["python3", str(ROOT / "esphome/components/hatch_web/build_page.py"), "--check"], capture_output=True, text=True)
    assert done.returncode == 0, done.stdout


def test_the_page_is_one_file_that_asks_nothing_of_the_internet():
    """A Hatch in a house without internet must still show its page: no script, style or font from elsewhere. The one
    outside address is the Home Assistant card's public catalogue, for titles and cover pictures when the browser
    reaches it; nothing waits for it."""
    import re
    import sys
    sys.path.insert(0, str(ROOT / "esphome/components/hatch_web"))
    import build_page
    html = build_page.page()
    assert html.count("<script") == 1 and "/*DATA*/" not in html and '"catalog":{' in html
    # (The one link is to the Hatch itself, by its own name, on the "almost there" screen.)
    outside = [u for u in re.findall(r"""(?:src|href)\s*=\s*["']([^"']+)""", html)
               if not u.startswith(("#", "data:")) and u not in ("http://${esc(S.setupName)}.local/", "${esc(u)}")]
    assert outside == [], outside
    assert not re.search(r"@import|url\(\s*['\"]?https?:", html)
    # the only requests it makes are to the Hatch itself
    assert set(re.findall(r"""(?:fetch|get)\(\s*[`"'](/[a-z_/]*)""", html)) <= {"/api/do", "/api/state", "/api/about", "/api/items", "/api/library", "/api/recent", "/api/stock"}
    # (An SVG's namespace, http://www.w3.org/2000/svg, is a name, not an address: nothing is fetched from it.)
    assert {u for u in re.findall(r"https?://[^\s\"'`)<>]*", html) if not u.startswith("http://www.w3.org/2000/svg")} <= {"https://cdn.jsdelivr.net/gh/redi2001/hatch-rest-card@main/", "http://${esc(S.setupName"}
    assert html.count('const CDN = "https://cdn.jsdelivr.net/gh/redi2001/hatch-rest-card@main/"') == 1
    # (Only the catalogue is fetched from there, and its pictures are shown only once it has been reached.)
    assert html.count("fetch(CDN") == 1 and "if (!artOk" in html
    assert len(html.encode()) < 192_000


def test_the_page_takes_its_limits_from_the_hatch():
    """What a person may type or send is decided on the Hatch (web_limits.h, sd_cache/recordings.h) and told to the
    page in /api/about: the page holds no copy of the password rule, the largest recording or the kinds taken. (That
    the page then goes by them is seen in a browser: tests/browser, the chooser's kinds, the m4a, the short password.)"""
    page = page_source()
    assert "S.about.limits" in page and "limits().password" in page and "limits().upload" in page and "limits().label" in page
    for copied in ("{8,63}", "A-Za-z0-9._~-", "50 * 1024", "50 MB", "MP3 or WAV", "8 to 63", '"audio/mpeg,audio/wav', "mp3|wav"):
        assert copied not in page, copied
    api = (ROOT / "esphome/components/hatch_web/api_state.cpp").read_text()
    about = api[api.index("Reply Api::about_("):api.index("Reply Api::state_(")]
    for told in ("limits::PASSWORD_MIN", "limits::PASSWORD_MAX", "limits::PASSWORD_MARKS", "limits::PASSWORD_RULE", "limits::LABEL_MAX",
                 "sd_cache::recordings::MAX_BYTES", "sd_cache::recordings::FORMATS", "sd_cache::audio_ext::storable(kind)"):
        assert told in about, told
    # One place for the numbers: nothing else in the page's code on the Hatch spells them out.
    web = ROOT / "esphome/components/hatch_web"
    for name in ("api.cpp", "api_state.cpp", "api_ops_now.cpp", "api_ops_lists.cpp", "api_ops_setup.cpp", "api_json.h"):
        code = (web / name).read_text()
        assert "8 to 63" not in code and "size() > 32" not in code and "size() > 200" not in code and "> 4096" not in code, name


def test_the_page_is_written_in_parts_and_built_in_a_fixed_order():
    """page/: the frame, the style sheet and the script's parts. Every file there is part of the page, and the
    script's parts come in the order build_page.py names."""
    import sys
    sys.path.insert(0, str(ROOT / "esphome/components/hatch_web"))
    import build_page
    on_disk = sorted(p.name for p in build_page.PAGE.iterdir() if p.is_file())
    assert on_disk == sorted([build_page.FRAME] + build_page.STYLE + build_page.SCRIPT)
    source = build_page.source()
    at = -1
    for name in build_page.SCRIPT:
        part = (build_page.PAGE / name).read_text(encoding="utf-8")
        assert source.count(part) == 1, name
        assert source.index(part) > at, name
        at = source.index(part)
        assert len(part.splitlines()) <= 400, name
    assert source.index("<style>") < source.index((build_page.PAGE / "page.css").read_text(encoding="utf-8")) < source.index("</style>")
    assert "/*STYLE*/" not in source and "/*SCRIPT*/" not in source and source.count("<script>") == 1


def test_the_page_script_parses(tmp_path):
    node = shutil.which("node")
    if not node:
        pytest.skip("node is not installed")
    import re
    import sys
    sys.path.insert(0, str(ROOT / "esphome/components/hatch_web"))
    import build_page
    script = tmp_path / "page.js"
    script.write_text(re.search(r"<script>(.*)</script>", build_page.page(), re.S).group(1))
    subprocess.run([node, "--check", str(script)], check=True)


def test_the_page_makes_a_wav_file_of_what_the_hatch_cannot_play():
    """tests/page/wav_test.mjs: which files go up as they are, the name and size of the WAV file made of the others,
    the longest that fits, the mixing into one channel and the file's bytes. (The decoding is the browser's: seen in
    tests/browser.)"""
    node = shutil.which("node")
    if not node:
        pytest.skip("node is not installed")
    done = subprocess.run([node, str(ROOT / "tests/page/wav_test.mjs")], capture_output=True, text=True)
    assert done.returncode == 0 and "wav ok" in done.stdout, done.stderr[-2000:]


def test_the_simulator_builds(tmp_path):
    """The pretend Hatch the browser test runs against (tests/hatch_web_sim.py) is built from the same sources."""
    build(tmp_path, "sim_main.cpp", "sim")


def test_requests_never_touch_the_hatch_from_the_web_servers_task():
    """The handler runs on the web server's own task with a small stack: it may only pass a request on and wait."""
    import re

    src = web_source()
    # Everything on the web server's task: who is answered, the upload, the handler, and the one way to the main loop.
    ask = src[src.index("Reply HatchWeb::ask_("):src.index("HatchWeb::Auth HatchWeb::auth_(")]
    auth = src[src.index("HatchWeb::Auth HatchWeb::auth_("):src.index("void HatchWeb::take_upload_")]
    handler = src[src.index("void HatchWeb::handleRequest"):src.index("// ---------- the Device (main loop)")]
    for part in (ask, auth, handler):
        for touched in ("controller_", "light_->", "player_", "source_", "api_.handle", "clock_", "window_", "travel_"):
            assert touched not in part, touched
        assert re.search(r"\bsaved_\b", part) is None  # The label and timezone store belongs to the main loop.
    assert auth.index("lock(this->password_mutex_)") < auth.index("saved = this->saved_password_")
    # One round trip, used by every request: handed over, waited for, never answered here.
    assert "xQueueSend" in ask and "xSemaphoreTake" in ask and "xQueueSend" not in handler and "new Job()" not in handler
    assert handler.count("this->ask_(std::move(ask))") == 1 and src.count("new Job()") == 1
    loop = src[src.index("void HatchWeb::loop()"):src.index("// ---------- the web server's task")]
    assert "api_.handle(job->request)" in loop
    can = src[src.index("bool HatchWeb::canHandle"):src.index("void HatchWeb::handleBody")]
    assert "global_captive_portal->is_active()) return false" in can   # the Wi-Fi set-up page keeps every address


def test_the_firmware_upload_address_stays_shut():
    """Keeping the web server running must not open ESPHome's unprotected firmware upload (/update) on the house's
    Wi-Fi: it stays reachable only while the Wi-Fi set-up page is up, as it was before this component."""
    init = (ROOT / "esphome/components/hatch_web/__init__.py").read_text()
    assert 'cg.add_define("USE_WEBSERVER_OTA_DISABLED")' in init
    handler = sorted((ROOT / ".venv-esphome").glob("lib/python*/site-packages/esphome/components/web_server/ota/ota_web_server.cpp"))
    if not handler:
        pytest.skip("ESPHome is not installed here")
    src = handler[0].read_text()
    # The meaning this relies on, in the ESPHome version the firmware is built with.
    gate = src[src.index("#if defined(USE_WEBSERVER_OTA_DISABLED) && defined(USE_CAPTIVE_PORTAL)"):src.index("#elif defined(USE_WEBSERVER_OTA_DISABLED)")]
    assert "global_captive_portal->is_active()" in gate and "is_ota_request &&" in gate
    for built in ROOT.glob("esphome/.esphome/build/zz-webbuild/src/esphome/core/defines.h"):
        assert "#define USE_WEBSERVER_OTA_DISABLED" in built.read_text()


def test_a_request_that_changes_something_must_say_it_is_json():
    """A page on another site can make a browser post a form or plain text to the Hatch, but not JSON."""
    src = web_source()
    handler = src[src.index("void HatchWeb::handleRequest"):src.index("// ---------- the Device (main loop)")]
    assert 'get_header("Content-Type")' in handler and "json_content_type(*type)" in handler and "415" in handler
    assert handler.index("415") < handler.index("this->ask_(")
    page = page_source()
    assert '"Content-Type": "application/json"' in page


def test_a_recording_goes_to_the_card_piece_by_piece_and_only_from_someone_signed_in():
    """POST /api/upload: the one body that is not JSON and is never held in memory. Before a byte is taken: the
    content type no other site's page can send unasked, the sign-in, and the main loop's yes."""
    src = web_source()
    take = src[src.index("void HatchWeb::take_upload_"):src.index("void HatchWeb::answer_upload_")]
    assert (take.index('"application/octet-stream"') < take.index("this->auth_(request, on_ap) != Auth::OK") < take.index("UploadStep::BEGIN")
            < take.index("this->up_ = Up::TAKING") < take.index("recording_write("))
    assert "body_" not in take and "api_.handle" not in take and "controller_" not in take
    body = src[src.index("void HatchWeb::handleBody"):src.index("void HatchWeb::handleRequest")]
    assert body.index("is_upload(request)") < body.index("this->body_.append")
    handler = src[src.index("void HatchWeb::handleRequest"):src.index("// ---------- the Device (main loop)")]
    # The answer comes after the same sign-in as every other request, and before the JSON-only rule.
    assert handler.index("requestAuthentication()") < handler.index("answer_upload_(request)") < handler.index("415")
    # One function decides who is answered, for the upload's bytes and for every answer alike.
    signed = src[src.index("HatchWeb::Auth HatchWeb::auth_("):src.index("void HatchWeb::take_upload_")]
    assert "lock(this->password_mutex_)" in signed and 'authenticate("hatch", saved.value)' in signed and "access::sign_in(" in signed
    assert src.count('authenticate("hatch"') == 2 and "signed_in_" not in src
    assert handler.index("this->auth_(request, ask.setup, &ask.signed_in)") < handler.index("requestAuthentication()")
    # "Signed in" is said of a request only where a kept page password was asked for and given.
    assert signed.count("*signed_in = true;") == 1 and signed.index("*signed_in = false;") < signed.index('get_header("Host")')
    saved = signed[signed.index("case access::SignIn::SAVED:"):signed.index("case access::SignIn::BUILT:")]
    assert saved.index('request->authenticate("hatch", saved.value)') < saved.index("*signed_in = true;")
    loop = src[src.index("void HatchWeb::loop()"):src.index("// ---------- the web server's task")]
    assert "recording_idle_ms() > UPLOAD_QUIET_MS" in loop   # a phone that went away leaves no half file
    page = page_source()
    assert 'setRequestHeader("Content-Type", "application/octet-stream")' in page and '"/api/upload?name=' not in page
    assert "`/api/upload?name=${encodeURIComponent(name)}`" in page
    # Only what the player can decode is taken: no m4a/AAC (a phone's voice memo; the page makes a WAV file of one
    # before it is sent: test_the_page_makes_a_wav_file_of_what_the_hatch_cannot_play).
    # (Which kinds those are the Hatch says itself: test_the_page_takes_its_limits_from_the_hatch.)
    assert "(limits().upload || {}).types" in page
    sd_cache = ROOT / "esphome/components/sd_cache"
    types = (sd_cache / "file_types.h").read_text()
    assert "USE_AUDIO_AAC" not in types and '{audio::AudioFileType::MP3, "mp3"}' in types and '{audio::AudioFileType::WAV, "wav"}' in types
    # A recording that is coming in is given up before the card is unmounted.
    mount = (sd_cache / "card_mount.cpp").read_text()
    unmount = mount[mount.index("void CardMount::unmount()"):mount.index("void CardMount::restart()")]
    assert unmount.index("card_before_unmount()") < unmount.index("esp_vfs_fat_sdcard_unmount")
    card = (sd_cache / "sd_cache_media_source.cpp").read_text()
    hook = card[card.index("void SdCacheMediaSource::card_before_unmount()"):]
    assert "this->library_.recording_abort();" in hook[:hook.index("\n}")]


def test_the_page_turns_itself_off_after_starts_that_do_not_last(tmp_path):
    """These units cannot be opened: three starts in a row that end early, and the page stays off at the next."""
    exe = tmp_path / "boot_guard_test"
    subprocess.run([shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-I", str(ROOT / "esphome/components/hatch_web"), str(ROOT / "tests/host/hatch_web/boot_guard_test.cpp"), "-o", str(exe)], check=True)
    assert "boot guard ok" in subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout
    src = web_source()
    setup = src[src.index("void HatchWeb::setup()"):src.index("void HatchWeb::dump_config()")]
    # The count is taken before anything else of the component runs, and a start that is "off" starts nothing.
    assert setup.index("guard_begin(rtc_boot_guard") < setup.index("make_preference") < setup.index("this->base_->init()")
    off = setup[setup.index("guard_begin"):setup.index("make_preference")]
    assert "this->off_ = true" in off and "return;" in off
    assert "RTC_NOINIT_ATTR BootGuard rtc_boot_guard" in src
    loop = src[src.index("void HatchWeb::loop()"):src.index("// ---------- the web server's task")]
    assert loop.index("guard_survived(rtc_boot_guard)") < loop.index("if (this->off_) return;") < loop.index("xQueueReceive")
    # Starting over erases everything at once and restarts a moment later; so does leaving travel mode. Both must
    # happen on a start where the page is off as well: the restarts are looked at before the loop gives up there.
    assert loop.index("this->start_over_at_ = 0;\n    App.safe_reboot();") < loop.index("if (this->off_) return;")
    assert loop.index("this->restart_at_ = 0;\n    App.safe_reboot();") < loop.index("if (this->off_) return;")
    assert loop.count("App.safe_reboot();") == 2


def test_the_address_is_shown_once_the_hatch_is_on_the_wifi():
    """A Hatch that goes to another house shows its address across the clock when it has joined the Wi-Fi, whenever
    that is, not only at the start. (Its config: tests/test_configs_validated.py.)"""
    src = web_source()
    loop = src[src.index("void HatchWeb::loop()"):src.index("// ---------- the web server's task")]
    assert "connected_since_" in loop and "ip != this->address_shown_" in loop and "!this->ha_seen_" in loop


def test_travel_mode_decides_on_a_host(tmp_path):
    """Travel mode (hatch_web/travel.h): the bottom button's hold and how it is told from starting over, the five
    minutes of the page's network, looking for home only on external power, what is kept."""
    exe = tmp_path / "travel_test"
    subprocess.run([shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-I", str(ROOT / "esphome/components/hatch_web"), str(ROOT / "tests/host/hatch_web/travel_test.cpp"), "-o", str(exe)], check=True)
    assert "travel ok" in subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout


def test_a_look_around_for_networks_does_not_make_the_main_loop_wait(tmp_path):
    """The set-up screen's list and travel mode's look for home ask the radio and collect later (scan.h); nothing
    on the main loop waits for the radio."""
    exe = tmp_path / "scan_test"
    subprocess.run([shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-I", str(ROOT / "esphome/components/hatch_web"), str(ROOT / "tests/host/hatch_web/scan_test.cpp"), "-o", str(exe)], check=True)
    assert "scan ok" in subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout
    # The one call that asks the radio is the one that returns at once.
    component = ROOT / "esphome/components/hatch_web"
    starts = [(source.name, line.strip()) for source in sorted(component.glob("*.cpp")) for line in source.read_text().splitlines()
              if "esp_wifi_scan_start(" in line and not line.lstrip().startswith("//")]
    assert len(starts) == 1 and starts[0][0] == "wifi_scan.cpp" and "esp_wifi_scan_start(&config, false)" in starts[0][1]


def test_a_firmware_on_trial_waits_while_travel_mode_keeps_the_network_off(tmp_path):
    exe = tmp_path / "trial_test"
    subprocess.run([shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
                    "-I", str(ROOT / "esphome/components/hatch_fallback"), str(ROOT / "tests/host/hatch_fallback/trial_test.cpp"), "-o", str(exe)], check=True)
    assert "trial ok" in subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout
    src = (ROOT / "esphome/components/hatch_fallback/hatch_fallback.cpp").read_text()
    loop = src[src.index("void HatchFallback::loop()"):src.index("std::string HatchFallback::text()")]
    assert "judge(limits, up, this->held_ms_, this->held_, network" in loop and "start_forgiven(limits, up, this->held_)" in loop
    release = (ROOT / "esphome/hatch-release.yaml").read_text()
    assert "id(firmware_fallback).set_network_held(id(hatch_web_page).travel() || id(hatch_web_page).radio_taken());" in release


def test_nothing_is_installed_over_a_firmware_on_trial():
    """An update taken while the running firmware is on trial would be written over the proven one. Neither the
    night's automatic update nor the page installs then; and which firmware is the proven one is known by its
    image, not only by the slot (trial_test.cpp has the decisions; this is the wiring)."""
    release = (ROOT / "esphome/hatch-release.yaml").read_text()
    night = release[release.index("- interval: 30s"):release.index("- interval: 250ms")]
    assert "id(firmware_update).night(now.day_of_year, now.minute);" in night and "perform(" not in night
    updater = (ROOT / "esphome/components/hatch_update/hatch_update.cpp").read_text()
    by_itself = updater[updater.index("void HatchUpdate::night("):updater.index("void HatchUpdate::check()")]
    assert "this->fallback_->may_install_by_itself(latest, RUNNING)" in by_itself
    assert by_itself.index("may_install_by_itself") < by_itself.index("perform(false)")
    assert "newer = [](" not in release and ".rejected()" not in night      # decided in trial.h, where it is tested
    assert "id(hatch_web_page).set_update_on_trial(!id(firmware_fallback).proven());" in release
    web = web_source()
    install = web[web.index("bool HatchWeb::update_install(bool allow_older)"):web.index("bool HatchWeb::has_browser_password()")]
    assert install.index("if (this->update_on_trial_) return false;") < install.index("perform(allow_older)")
    # Home Assistant's entity and the night's update reach the same check inside the entity itself.
    entity = (ROOT / "esphome/components/hatch_update/hatch_update.cpp").read_text()
    # (What it then does is tried in tests/host/hatch_update/updater_test.cpp: nothing is written while on trial.)
    perform = entity[entity.index("void HatchUpdate::perform(bool force)"):entity.index("void HatchUpdate::refuse_")]
    assert "case Install::ON_TRIAL: this->refuse_(ON_TRIAL_TEXT); return;" in perform
    assert "job->proven = this->proven_();" in entity
    assert "now.trial = this->update_on_trial_;" in web
    head = (ROOT / "esphome/components/hatch_fallback/hatch_fallback.h").read_text()
    assert "install_by_itself(proven_, latest, current, store_.rejected, note_.rejected_hash)" in head
    # The record kept since the first build with this component reads as it always has; the digest has its own.
    assert "static_assert(sizeof(FallbackStore) == 80 && sizeof(ProvenImage) == 40);" in head
    assert "static_assert(sizeof(InstallNote) == 60);" in head and "INSTALL_NOTE_KEY = 0x48464E31" in head
    assert "FALLBACK_STORAGE_KEY = 0x48464231" in head and "PROVEN_IMAGE_KEY = 0x48465031" in head
    src = (ROOT / "esphome/components/hatch_fallback/hatch_fallback.cpp").read_text()
    early = src[src.index("void HatchFallback::early_check()"):src.index("void HatchFallback::go_back_")]
    assert "at_start(facts)" in early and "had.version == 1" in early and "this->store_.good == this->running_" not in early
    assert "esp_image_get_metadata" in src and "esp_partition_get_sha256" not in src   # read, not hashed, at every start
    proven = src[src.index("case Verdict::PROVEN:"):src.index("case Verdict::GO_BACK:")]
    assert "this->keep_digest_(this->read_digest_(digest), digest);" in proven


def test_who_may_ask_what_decides_on_a_host(tmp_path):
    """access.h: the two networks and the bottom button's window, the Host line, the page's tag, the sign-in."""
    exe = tmp_path / "access_test"
    subprocess.run([shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-I", str(ROOT / "esphome/components/hatch_web"), str(ROOT / "tests/host/hatch_web/access_test.cpp"), "-o", str(exe)], check=True)
    assert "access ok" in subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout


def test_the_hatchs_own_network_and_the_host_line_on_the_hatch():
    """What access.h cannot show: that the Hatch feeds it the real button, the real network and the real Host line."""
    src = web_source()
    head = (ROOT / "esphome/components/hatch_web/hatch_web.h").read_text() + (ROOT / "esphome/components/hatch_web/hatch_web_kept.h").read_text()
    loop = src[src.index("void HatchWeb::loop()"):src.index("// ---------- the web server's task")]
    # The window is read and kept open where the request is answered (the main loop), only for the Hatch's own
    # network, and shut once the Hatch is back on its home Wi-Fi.
    job = loop[loop.index("if (job->request.setup) {"):loop.index("job->reply = this->api_.handle(job->request);")]
    assert job.index("job->request.window = this->window_.is_open(now);") < job.index("this->window_.request(now);")
    assert "is_connected()) this->window_.close();" in loop
    # Only the button opens it: two presses (open_setup), or travel mode's press for the page.
    assert src.count("this->window_.open(") == 2
    opened = src[src.index("void HatchWeb::open_setup()"):src.index("bool HatchWeb::set_wifi(")]
    page = src[src.index("case travel::Act::SHOW_PAGE: {"):src.index("case travel::Act::SAY_ON:")]
    assert "this->window_.open(millis());" in opened and "this->window_.open(millis());" in page
    for gone in ("setup_until_", "setup_open_", "joined_said_", "own_ap_seen_"):
        assert gone not in src and gone not in head, gone
    # The Host line is looked at before anything else of a request, the upload's bytes included; a wrong one is
    # refused, except that on the Hatch's own network a phone's "is this the internet?" page is still sent on.
    auth = src[src.index("HatchWeb::Auth HatchWeb::auth_("):src.index("void HatchWeb::take_upload_")]
    assert auth.index('get_header("Host")') < auth.index("access::host_allowed(") < auth.index("password_mutex_")
    assert "App.get_name()" in auth
    handler = src[src.index("void HatchWeb::handleRequest"):src.index("// ---------- the Device (main loop)")]
    assert handler.index("this->auth_(request, ask.setup, &ask.signed_in)") < handler.index("request->redirect(") < handler.index("case Auth::WRONG_HOST:") < handler.index("PAGE_GZ")
    assert "if (ask.setup && !ask.post && !api && (!root || auth == Auth::WRONG_HOST))" in handler
    # A status the web server's own send() does not know is not sent as 500.
    assert "request->send(4" not in src and "request->send(5" not in src and "request->send(reply.status" not in src
    assert '"403 Forbidden"' in src and '"415 Unsupported Media Type"' in src and '"503 Service Unavailable"' in src
    # The page's tag: the one build_page.py made, answered with "you have it".
    import sys
    sys.path.insert(0, str(ROOT / "esphome/components/hatch_web"))
    import build_page
    packed = (ROOT / "esphome/components/hatch_web/page_gz.h").read_text()
    assert f'#define HATCH_PAGE_ETAG "{build_page.etag(build_page.page())}"' in packed
    assert handler.index("access::etag_matches(*have, HATCH_PAGE_ETAG)") < handler.index('"304 Not Modified"') < handler.index("PAGE_GZ, PAGE_GZ_SIZE")
    assert 'response->addHeader("ETag", PAGE_TAG);' in handler
    # One name for the place ESPHome keeps the network in.
    assert "88491487" not in src and head.count("88491487UL") == 1 and src.count("(ESPHOME_WIFI_KEY, true)") == 2
    release = (ROOT / "esphome/hatch-release.yaml").read_text()
    assert "if (!hatch_web::access::update_address_ok(custom)) custom.clear();" in release


def test_the_set_up_wifi_stays_possible_on_a_hatch_never_added_to_home_assistant():
    """ESPHome closes the set-up Wi-Fi for good when its provisioning window ends. The release image's window is the
    longest the setting holds, which the installed ESPHome can never see as passed."""
    # (That the release image asks for that window: tests/test_configs_validated.py.)
    try:
        import esphome
    except ImportError:
        pytest.skip("ESPHome is not installed here")
    found = [Path(esphome.__file__).parent / "components/provisioning/provisioning.cpp"]
    if not found[0].is_file():
        pytest.skip("this ESPHome has no provisioning window")
    src = found[0].read_text()
    # The meaning this relies on, in the ESPHome version the firmware is built with: a 32-bit count of milliseconds
    # is compared with the setting, so 2^32 - 1 is never passed.
    assert "App.get_loop_component_start_time() > this->timeout_" in src
    assert "uint32_t timeout_{0};" in found[0].with_name("provisioning.h").read_text()
    app = found[0].parents[2] / "core/application.h"
    assert re.search(r"uint32_t\s+(IRAM_ATTR\s+)?(HOT\s+)?get_loop_component_start_time\(\)", app.read_text())
    schema = found[0].with_name("__init__.py").read_text()
    assert "cv.positive_not_null_time_period" in schema    # (there is no 0 for "never")


def test_travel_mode_on_the_hatch():
    """What the pure logic cannot show: that the thin layer is wired as agreed."""
    # (How the release config wires it: tests/test_configs_validated.py.)
    src = web_source()
    begin = src[src.index("void HatchWeb::travel_begin_()"):src.index("void HatchWeb::travel_loop_()")]
    assert "!this->travel_power_->rest_board()" in begin
    early = src[src.index("void HatchWeb::travel_early"):src.index("void HatchWeb::read_home_()")]
    assert "set_enable_on_boot(false)" in early
    loop = src[src.index("void HatchWeb::loop()"):src.index("// ---------- the web server's task")]
    # The buttons are looked at even on a start where the page is off; a network on trial is not "failed" by travel mode.
    assert loop.index("this->travel_loop_();") < loop.index("if (this->off_) return;")
    # (The set-up's part of the loop is a function of its own, called once the page is known to be on.)
    assert loop.index("if (this->off_) return;") < loop.index("this->setup_loop_();") and loop.count("this->setup_loop_();") == 1
    joining = src[src.index("void HatchWeb::setup_loop_()"):src.index("void HatchWeb::answer_names_()")]
    assert joining.index("if (this->travel_.on()) this->join_pending_ = false;") < joining.index("could not be joined")
    assert "this->travel_.request(now);" in loop
    # Travel mode leaves with a restart, every time: the radio is not handed back to ESPHome's Wi-Fi mid-run.
    leave = src[src.index("void HatchWeb::travel_radio_on_()"):src.index("void HatchWeb::travel_page_open_()")]
    assert "this->restart_at_ =" in leave and "enable()" not in leave and "clear_sta()" not in leave
    over = src[src.index("void HatchWeb::start_over()"):src.index("std::string HatchWeb::partitions()")]
    assert over.index("global_preferences->reset();") < over.index("this->travel_.forget();")
    radio = src[src.index("void HatchWeb::travel_radio_off_()"):src.index("TravelNow HatchWeb::travel_now()")]
    assert "wifi->disable();" in radio and "wifi->enable();" in radio and "esp_wifi_set_mode(WIFI_MODE_AP)" in radio
    # Nothing of travel mode writes over the network ESPHome keeps.
    travel = src[src.index("// ---------- travel mode"):src.index("TravelNow HatchWeb::travel_now()")]
    assert "save_wifi_sta" not in travel and ".save(&none)" not in travel and "88491487UL, true).save" not in travel
    page = page_source()
    assert 'act("travel", { on: true })' in page and 'act("travel", { on: false })' in page and "!S.s.travel?.on" in page
    lines = (ROOT / "esphome/components/sd_cache/voice/lines.json").read_text()
    assert '"travel_on": "Travel mode on."' in lines and '"travel_off": "Travel mode off."' in lines
    for clip in ("travel_on", "travel_off"):
        assert (ROOT / f"esphome/components/sd_cache/voice/{clip}.mp3").stat().st_size > 1000
    done = subprocess.run(["python3", str(ROOT / "scripts/build_voice.py"), "--check"])
    assert done.returncode == 0


def _playwright():
    """Where node finds playwright-core, and a Chromium to drive: from the environment, or the usual places."""
    import os
    roots = [Path(p) for p in (os.environ.get("PW_FROM"),) if p] + [ROOT / "tests/browser", ROOT, ROOT.parent / "tools/pw"]
    home = next((r for r in roots if (r / "node_modules/playwright-core/package.json").is_file()), None)
    browser = os.environ.get("CHROMIUM")
    if not browser:
        cache = Path(os.environ.get("PLAYWRIGHT_BROWSERS_PATH") or Path.home() / ".cache/ms-playwright")
        found = sorted(cache.glob("chromium_headless_shell-*/*/chrome-headless-shell")) + sorted(cache.glob("chromium-*/chrome-linux*/chrome"))
        browser = str(found[-1]) if found else None
    return home, browser


def test_the_page_in_a_browser(tmp_path):
    """tests/browser/hatch_web_page.mjs: the page as the firmware serves it, in a real browser, in front of the
    firmware's own request code and a pretend Hatch. Needs node, playwright-core and a Chromium."""
    import os
    node = shutil.which("node")
    home, browser = _playwright()
    if not node or home is None or not browser or not Path(browser).is_file():
        pytest.skip("node, playwright-core (PW_FROM) or a Chromium (CHROMIUM) is not here")
    json_library()   # (the simulator is built from the firmware's sources: skips when that cannot be done)
    env = dict(os.environ, PW_FROM=str(home), CHROMIUM=browser, OUT=str(tmp_path) + "/")
    done = subprocess.run([node, str(ROOT / "tests/browser/hatch_web_page.mjs")], env=env, capture_output=True, text=True, timeout=900)
    # The run goes in named sections and goes on after one that failed: the sections that failed are named first (the
    # first of them is the one to look at: they share the pretend Hatch), then each check that failed under its section.
    out, table, failed, here = done.stdout.splitlines(), [], [], ""
    for line in out[out.index("== sections") + 1:] if "== sections" in out else []:
        if line.startswith("  FAILED"):
            table.append(line.strip())
    for line in out:
        if line.startswith("== "):
            here = line
        elif "FAIL" in line and not line.startswith("  FAILED"):
            failed.append(f"{here[3:60]}: {line.strip()}")
    assert done.returncode == 0 and "ALL OK" in done.stdout, "\n".join(table + failed) or (done.stdout[-1500:] + done.stderr[-1500:])


def test_what_the_original_firmware_kept_stays_through_a_start():
    """What the original firmware kept in the settings store stays through ordinary starts. Starting over forgets the
    original's Wi-Fi and settings and keeps its namespace NVSC."""
    src = (ROOT / "esphome/components/hatch_web/hatch_web.cpp").read_text()
    setup = src[src.index("void HatchWeb::setup()"):src.index("void HatchWeb::loop()")]
    assert "forget_stock_data_" not in setup
    over = src[src.index("void HatchWeb::start_over() {"):src.index("bool HatchWeb::stock_identity()")]
    assert "if (this->forget_stock_) this->forget_stock_data_();" in over
    forget = src[src.index("void HatchWeb::forget_stock_data_() {"):]
    assert 'ns != "esphome" && ns != "phy" && ns != STOCK_IDENTITY' in forget and 'STOCK_IDENTITY = "NVSC"' in src
    assert 'doc["stock_identity"] = dev_.stock_identity();' in (ROOT / "esphome/components/hatch_web/api_state.cpp").read_text()


def test_a_restart_waits_for_the_bottom_button_to_be_let_go(tmp_path):
    """The original bootloader starts its maker's recovery program when the bottom button is down at a start and
    stays down five seconds (the owner's analysis, 2026-12-10). Starting over is asked for with that button held."""
    exe = tmp_path / "restart_gate_test"
    subprocess.run([shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "esphome/components/hatch_web"),
                    str(ROOT / "tests/host/hatch_web/restart_gate_test.cpp"), "-o", str(exe)], check=True)
    assert "restart gate ok" in subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout
    src = (ROOT / "esphome/components/hatch_web/hatch_web.cpp").read_text()
    loop = src[src.index("void HatchWeb::loop()"):src.index("void HatchWeb::start_over()")]
    assert "restart_now(millis(), this->start_over_at_, button_down)" in loop
    assert "restart_now(millis(), this->restart_at_, button_down)" in loop
    assert loop.count("App.safe_reboot();") == 2


def test_the_page_reads_the_original_firmwares_favourites_file():
    """tests/page/stock_test.mjs: the reader of RDL_data.ini (the routines and the top ring's order the original
    firmware kept on the card), from a file made by the documented layout: what it holds, what is not such a file,
    and a routine of theirs as an item of this touch ring."""
    node = shutil.which("node")
    if not node:
        pytest.skip("node is not installed")
    done = subprocess.run([node, str(ROOT / "tests/page/stock_test.mjs")], capture_output=True, text=True)
    assert done.returncode == 0 and "stock ok" in done.stdout, done.stderr[-2000:]
    page = (ROOT / "esphome/components/hatch_web/build_page.py").read_text()
    assert page.index('"stock.js"') < page.index('"library.js"')
