"""hatch_display: the Hatch Rest 4-digit clock, driven over UART1 like the stock firmware.

The display has its own MCU; the ESP32 only sends frames (19200 8O1, TX GPIO27). See docs/display-protocol.md:
  08 S0 S1 S2 S3 M   digits (stock font) + misc (bit 0 = centre colon)
  18 B               brightness, from a 16-entry table: level 0 = brightest, 15 = off
The display stays dark until it receives a brightness frame, so one is sent at setup.
"""
import esphome.codegen as cg
from esphome.components import uart
import esphome.config_validation as cv
from esphome.const import CONF_BRIGHTNESS, CONF_ID

CONF_HATCH_BABY_ID = "hatch_baby_id"

hatch_display_ns = cg.esphome_ns.namespace("hatch_display")
HatchBaby = cg.esphome_ns.namespace("hatch_baby").class_("HatchBaby", cg.Component)
HatchDisplay = hatch_display_ns.class_("HatchDisplay", cg.Component, uart.UARTDevice)

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(HatchDisplay),
            # 0 = brightest, 15 = off (the display's own scale).
            cv.Optional(CONF_BRIGHTNESS, default=4): cv.int_range(min=0, max=15),
            cv.Optional(uart.CONF_UART_ID): cv.use_id(uart.UARTComponent),
            cv.Optional(CONF_HATCH_BABY_ID): cv.use_id(HatchBaby),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.has_exactly_one_key(uart.CONF_UART_ID, CONF_HATCH_BABY_ID),
)


def _final_validate(config):
    if uart.CONF_UART_ID in config:
        return uart.final_validate_device_schema(
            "hatch_display", baud_rate=19200, data_bits=8, parity="ODD", stop_bits=1, require_tx=True
        )(config)
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    if uart.CONF_UART_ID in config:
        cg.add_define("USE_HATCH_DISPLAY_UART")
        await uart.register_uart_device(var, config)
    else:
        cg.add_define("USE_HATCH_DISPLAY_BABY")
        cg.add(var.set_hatch_baby(await cg.get_variable(config[CONF_HATCH_BABY_ID])))
    cg.add(var.set_initial_brightness(config[CONF_BRIGHTNESS]))
