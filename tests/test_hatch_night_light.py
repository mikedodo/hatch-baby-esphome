"""The night light's fade: arithmetic on the host, and that the Plus config uses the component."""
from pathlib import Path
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]


def test_fade_math(tmp_path):
    host = ROOT / "tests/host/hatch_night_light"
    component = ROOT / "esphome/components/hatch_night_light"
    executable = tmp_path / "fade_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(host), "-I", str(component), str(host / "fade_test.cpp"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)


def test_stock_brightness_curve(tmp_path):
    """The original firmware's brightness curve, its inverse, and fades that stay a straight line in light."""
    host = ROOT / "tests/host/hatch_night_light"
    component = ROOT / "esphome/components/hatch_night_light"
    executable = tmp_path / "curve_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(host / "mock"), "-I", str(host), "-I", str(component), str(host / "curve_test.cpp"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)


def test_rainbow(tmp_path):
    """The built-in rainbow: the cycle's arithmetic, and how the light begins, plays and ends it."""
    host = ROOT / "tests/host/hatch_night_light"
    component = ROOT / "esphome/components/hatch_night_light"
    executable = tmp_path / "rainbow_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(host / "mock"), "-I", str(host), "-I", str(component), str(host / "rainbow_test.cpp"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)


def test_effects(tmp_path):
    """Candle, ocean and breathing: the arithmetic (range, pace, floors, palette, seed), and the light playing them."""
    host = ROOT / "tests/host/hatch_night_light"
    component = ROOT / "esphome/components/hatch_night_light"
    executable = tmp_path / "effects_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(host / "mock"), "-I", str(host), "-I", str(component), str(host / "effects_test.cpp"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)


def test_sound_follow(tmp_path):
    """With the sound: the smoothing and the depth on known levels, and the light playing it."""
    host = ROOT / "tests/host/hatch_night_light"
    component = ROOT / "esphome/components/hatch_night_light"
    executable = tmp_path / "sound_follow_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(host / "mock"), "-I", str(host), "-I", str(component), str(host / "sound_follow_test.cpp"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)


def test_audio_level(tmp_path):
    """The level the light follows: up for a quiet voice, down for the hiss between sentences, steady for a steady
    sound, on the beat for music."""
    executable = tmp_path / "audio_level_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(ROOT / "esphome/components/speaker_source"), str(ROOT / "tests/host/speaker_source/audio_level_test.cpp"),
        "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)


def test_one_numbering_of_the_effects_everywhere(tmp_path):
    """The select's options (light.py), the arithmetic's names (effects_math.h) and the names a favourite's number
    stands for (hatch_plus/favorites.h) are the same list in the same order: the two headers are compiled and asked,
    and the select's list is the module's own. (The config's side of it: tests/test_configs_validated.py.)"""
    esphome_components = pytest.importorskip("esphome.components", reason="ESPHome is not installed here")
    if str(ROOT / "esphome/components") not in esphome_components.__path__:
        esphome_components.__path__.append(str(ROOT / "esphome/components"))
    from esphome.components.hatch_night_light import light
    program = tmp_path / "names.cpp"
    program.write_text("""#include <cstdio>
#include "effects_math.h"
#include "favorites.h"
int main() {
  using namespace esphome;
  for (int i = 0; i < hatch_night_light::effects::KIND_COUNT; i++) std::printf("%s|", hatch_night_light::effects::NAMES[i]);
  std::printf("\\n");
  for (int i = 0; i < hatch_plus::LIGHT_EFFECT_COUNT; i++) std::printf("%s|", hatch_plus::LIGHT_EFFECT_OPTIONS[i]);
  std::printf("\\n");
  return 0;
}
""")
    exe = tmp_path / "names"
    subprocess.run([shutil.which("c++"), "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "esphome/components/hatch_night_light"),
                    "-I", str(ROOT / "esphome/components/hatch_plus"), str(program), "-o", str(exe)], check=True)
    maths, favourites = subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout.splitlines()
    assert maths.rstrip("|").split("|") == favourites.rstrip("|").split("|") == list(light.EFFECTS)
    assert light.EFFECTS[0] == "None" and len(light.EFFECTS) == 17


def test_the_fade_is_made_in_light():
    header = (ROOT / "esphome/components/hatch_night_light/hatch_night_light.h").read_text()
    # Both ends go through the original firmware's curve, are mixed, and go back.
    assert "create_default_transition() override" in header
    assert "light_of(this->state_, this->start_values_" in header and "curve::split(" in header
