"""Register Child Dosimeter with Tessera's firmware host."""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import smart_display
from esphome.const import CONF_ID

DEPENDENCIES = ["smart_display"]

namespace = cg.esphome_ns.namespace("child_dosimeter")
ChildDosimeter = namespace.class_("ChildDosimeter", cg.Component)
CONFIG_SCHEMA = cv.Schema(
    {cv.GenerateID(): cv.declare_id(ChildDosimeter)}
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    component = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(component, config)
    await smart_display.register_plugin(component, __file__)
