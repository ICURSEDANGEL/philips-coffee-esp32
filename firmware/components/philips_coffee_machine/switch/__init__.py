import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import switch
from esphome.const import CONF_ID

from .. import CONTROLLER_ID, PhilipsCoffeeMachine, philips_coffee_machine_ns

DEPENDENCIES = ["philips_coffee_machine"]

CLEAN_DURING_START = "clean"
POWER_ON_REPEAT_DELAY = "power_on_repeat_delay"

power_switch_namespace = philips_coffee_machine_ns.namespace("philips_power_switch")
PowerSwitch = power_switch_namespace.class_("Power", switch.Switch, cg.Component)

CONFIG_SCHEMA = (
    switch.switch_schema(PowerSwitch)
    .extend(
        {
            cv.GenerateID(): cv.declare_id(PowerSwitch),
            cv.Required(CONTROLLER_ID): cv.use_id(PhilipsCoffeeMachine),
            cv.Optional(CLEAN_DURING_START, default=True): cv.boolean,
            cv.Optional(
                POWER_ON_REPEAT_DELAY, default="500ms"
            ): cv.positive_time_period_milliseconds,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


def to_code(config):
    controller = yield cg.get_variable(config[CONTROLLER_ID])
    var = cg.new_Pvariable(config[CONF_ID])
    yield cg.register_component(var, config)
    yield switch.register_switch(var, config)

    cg.add(var.set_cleaning(config[CLEAN_DURING_START]))
    cg.add(var.set_power_on_repeat_delay(config[POWER_ON_REPEAT_DELAY]))
    cg.add(controller.register_power_switch(var))
