"""RGBW night light on four float outputs. Same options as ESPHome's `rgbw` platform, without colour interlock.

`rainbow_switch` (optional) adds a switch that plays the original firmware's rainbow on the light itself.
`effect_select` (optional) adds a select for all the light's own effects: None, Rainbow, Candle, Ocean, Breathing,
With the sound.
`follows_sound` (optional) is what "With the sound" follows: `level`, a lambda giving how loud the sound now leaving
the speaker is (0..1, below 0 while nothing plays), and `depth` (optional), a lambda giving how deep the light follows
it (0..1). Without it that effect holds the brightness that is set."""
import esphome.codegen as cg
from esphome.components import light, output, select, switch
import esphome.config_validation as cv
from esphome.const import CONF_BLUE, CONF_GREEN, CONF_OUTPUT_ID, CONF_RED, CONF_WHITE

AUTO_LOAD = ["switch", "select"]
CONF_RAINBOW_SWITCH = "rainbow_switch"
CONF_EFFECT_SELECT = "effect_select"
CONF_FOLLOWS_SOUND = "follows_sound"
CONF_LEVEL = "level"
CONF_DEPTH = "depth"
# In the order of effects::Kind (effects_math.h).
EFFECTS = [
    "None",
    "Rainbow",
    "Candle",
    "Ocean",
    "Breathing",
    "With the sound",
    "Aurora",
    "Sunset",
    "Twinkle",
    "Skin to Skin",
    "Silent Drift",
    "Coastal Mist",
    "Infant Massage",
    "Morning Dew",
    "Morning Glory",
    "Amethyst",
    "Cherry Blossom",
]

hatch_night_light_ns = cg.esphome_ns.namespace("hatch_night_light")
HatchNightLight = hatch_night_light_ns.class_("HatchNightLight", light.LightOutput, cg.Component)
RainbowSwitch = hatch_night_light_ns.class_("RainbowSwitch", switch.Switch)
EffectSelect = hatch_night_light_ns.class_("EffectSelect", select.Select)

CONFIG_SCHEMA = light.RGB_LIGHT_SCHEMA.extend(
    {
        cv.GenerateID(CONF_OUTPUT_ID): cv.declare_id(HatchNightLight),
        cv.Required(CONF_RED): cv.use_id(output.FloatOutput),
        cv.Required(CONF_GREEN): cv.use_id(output.FloatOutput),
        cv.Required(CONF_BLUE): cv.use_id(output.FloatOutput),
        cv.Required(CONF_WHITE): cv.use_id(output.FloatOutput),
        cv.Optional(CONF_RAINBOW_SWITCH): switch.switch_schema(RainbowSwitch, icon="mdi:looks"),
        cv.Optional(CONF_EFFECT_SELECT): select.select_schema(EffectSelect, icon="mdi:creation"),
        cv.Optional(CONF_FOLLOWS_SOUND): cv.Schema(
            {
                cv.Required(CONF_LEVEL): cv.returning_lambda,
                cv.Optional(CONF_DEPTH): cv.returning_lambda,
            }
        ),
    }
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_OUTPUT_ID])
    await cg.register_component(var, {})
    await light.register_light(var, config)
    cg.add(var.set_red(await cg.get_variable(config[CONF_RED])))
    cg.add(var.set_green(await cg.get_variable(config[CONF_GREEN])))
    cg.add(var.set_blue(await cg.get_variable(config[CONF_BLUE])))
    cg.add(var.set_white(await cg.get_variable(config[CONF_WHITE])))
    if CONF_RAINBOW_SWITCH in config:
        sw = await switch.new_switch(config[CONF_RAINBOW_SWITCH])
        cg.add(sw.set_parent(var))
        cg.add(var.set_rainbow_switch(sw))
    if CONF_EFFECT_SELECT in config:
        sel = await select.new_select(config[CONF_EFFECT_SELECT], options=EFFECTS)
        cg.add(sel.set_parent(var))
        cg.add(var.set_effect_select(sel))
    if CONF_FOLLOWS_SOUND in config:
        follows = config[CONF_FOLLOWS_SOUND]
        cg.add(var.set_sound_level(await cg.process_lambda(follows[CONF_LEVEL], [], return_type=cg.float_)))
        if CONF_DEPTH in follows:
            cg.add(var.set_sound_depth(await cg.process_lambda(follows[CONF_DEPTH], [], return_type=cg.float_)))
