"""hatch_baby: Hatch Rest Baby (hw_type 6, 11.0.0) co-processor (0x55) and NTP8918 amplifier (0x2A)."""
from esphome import automation, pins
import esphome.codegen as cg
from esphome.components import binary_sensor, gpio_expander, i2c, light, media_player, speaker
import esphome.config_validation as cv
from esphome.const import (
    CONF_ADDRESS,
    CONF_ID,
    CONF_INPUT,
    CONF_INTERRUPT_PIN,
    CONF_INVERTED,
    CONF_MODE,
    CONF_NUMBER,
    CONF_OUTPUT,
    CONF_RESET_PIN,
    CONF_TRIGGER_ID,
)

DEPENDENCIES = ["i2c"]
AUTO_LOAD = ["binary_sensor"]

CONF_HATCH_BABY = "hatch_baby"
CONF_AMP_ADDRESS = "amp_address"
CONF_BCLK_PIN = "bclk_pin"
CONF_TOUCH = "touch"
CONF_ON_SLIDER = "on_slider"
CONF_ON_KNOCK = "on_knock"

hatch_baby_ns = cg.esphome_ns.namespace("hatch_baby")
HatchBaby = hatch_baby_ns.class_("HatchBaby", cg.Component)
HatchBabyPin = hatch_baby_ns.class_("HatchBabyPin", cg.GPIOPin, cg.Parented.template(HatchBaby))
SliderTrigger = hatch_baby_ns.class_("SliderTrigger", automation.Trigger.template(cg.int_))
KnockTrigger = hatch_baby_ns.class_("KnockTrigger", automation.Trigger.template())

ALLOWED_PINS = (0, 1, 2, 3)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(HatchBaby),
        cv.Required(i2c.CONF_I2C_ID): cv.use_id(i2c.I2CBus),
        cv.Optional(CONF_ADDRESS, default=0x55): cv.i2c_address,
        cv.Optional(CONF_AMP_ADDRESS, default=0x2A): cv.i2c_address,
        cv.Optional(CONF_RESET_PIN): pins.internal_gpio_output_pin_schema,
        cv.Optional(CONF_INTERRUPT_PIN): gpio_expander.validate_interrupt_pin,
        cv.Optional(CONF_BCLK_PIN, default=26): cv.int_range(min=0, max=39),
        cv.Optional("light_id"): cv.use_id(light.LightState),
        cv.Optional("media_player_id"): cv.use_id(media_player.MediaPlayer),
        cv.Optional("speaker_id"): cv.use_id(speaker.Speaker),
        cv.Optional(CONF_TOUCH): binary_sensor.binary_sensor_schema(
            icon="mdi:gesture-tap",
            entity_category="diagnostic",
        ),
        cv.Optional("amplifier_problem"): binary_sensor.binary_sensor_schema(
            device_class="problem",
            icon="mdi:volume-off",
            entity_category="diagnostic",
        ),
        cv.Optional(CONF_ON_SLIDER): automation.validate_automation(
            {cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(SliderTrigger)}
        ),
        cv.Optional(CONF_ON_KNOCK): automation.validate_automation(
            {cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(KnockTrigger)}
        ),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_i2c_bus(await cg.get_variable(config[i2c.CONF_I2C_ID])))
    cg.add(var.set_address(config[CONF_ADDRESS]))
    cg.add(var.set_amp_address(config[CONF_AMP_ADDRESS]))
    cg.add(var.set_bclk_pin(config[CONF_BCLK_PIN]))

    if reset_pin := config.get(CONF_RESET_PIN):
        cg.add(var.set_reset_pin(await cg.gpio_pin_expression(reset_pin)))
    if interrupt_pin := config.get(CONF_INTERRUPT_PIN):
        cg.add(var.set_interrupt_pin(await cg.gpio_pin_expression(interrupt_pin)))

    if light_id := config.get("light_id"):
        cg.add_define("USE_HATCH_BABY_LIGHT")
        cg.add(var.set_light(await cg.get_variable(light_id)))

    if "media_player_id" in config or "speaker_id" in config or "amplifier_problem" in config:
        cg.add_define("USE_HATCH_BABY_AUDIO")
        if player_id := config.get("media_player_id"):
            cg.add(var.set_media_player(await cg.get_variable(player_id)))
        if speaker_id := config.get("speaker_id"):
            cg.add(var.set_speaker(await cg.get_variable(speaker_id)))
        if amp_prob := config.get("amplifier_problem"):
            cg.add(var.set_amplifier_problem_sensor(await binary_sensor.new_binary_sensor(amp_prob)))

    if touch_conf := config.get(CONF_TOUCH):
        cg.add_define("USE_HATCH_BABY_TOUCH")
        cg.add(var.set_touch_sensor(await binary_sensor.new_binary_sensor(touch_conf)))

    for conf in config.get(CONF_ON_SLIDER, []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(trigger, [(cg.int_, "delta")], conf)

    for conf in config.get(CONF_ON_KNOCK, []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(trigger, [], conf)


def validate_mode(value):
    if value[CONF_INPUT] == value[CONF_OUTPUT]:
        raise cv.Invalid("Mode must be either input or output")
    return value


def validate_pin_number(value):
    value = cv.int_range(min=0, max=7)(value)
    if value not in ALLOWED_PINS:
        raise cv.Invalid(f"Pin {value} is not valid on hatch_baby 0x55 GPIO; allowed: {ALLOWED_PINS}")
    return value


HATCH_BABY_PIN_SCHEMA = pins.gpio_base_schema(
    HatchBabyPin,
    validate_pin_number,
    modes=[CONF_INPUT, CONF_OUTPUT],
    mode_validator=validate_mode,
).extend({cv.Required(CONF_HATCH_BABY): cv.use_id(HatchBaby)})


@pins.PIN_SCHEMA_REGISTRY.register(CONF_HATCH_BABY, HATCH_BABY_PIN_SCHEMA)
async def hatch_baby_pin_to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    parent = await cg.get_variable(config[CONF_HATCH_BABY])
    cg.add(var.set_parent(parent))
    cg.add(var.set_pin(config[CONF_NUMBER]))
    cg.add(var.set_inverted(config[CONF_INVERTED]))
    cg.add(var.set_flags(pins.gpio_flags_expr(config[CONF_MODE])))
    return var
