import esphome.codegen as cg
import esphome.config_validation as cv

DEPENDENCIES = ["display", "font"]

ns = cg.esphome_ns.namespace("display_motion")
Clock = ns.class_("Clock", cg.Component)
Text = ns.class_("Text", cg.Component)
DashboardTransition = ns.class_("DashboardTransition", cg.Component)

CONFIG_SCHEMA = cv.Schema({
    cv.Optional("clocks", default=[]): cv.ensure_list(cv.Schema({
        cv.GenerateID(): cv.declare_id(Clock),
        cv.Optional("duration", default="250ms"): cv.positive_time_period_milliseconds,
    }).extend(cv.COMPONENT_SCHEMA)),
    cv.Optional("dashboards", default=[]): cv.ensure_list(cv.Schema({
        cv.GenerateID(): cv.declare_id(DashboardTransition),
        cv.Optional("duration", default="400ms"): cv.positive_time_period_milliseconds,
    }).extend(cv.COMPONENT_SCHEMA)),
    cv.Optional("texts", default=[]): cv.ensure_list(cv.Schema({
        cv.GenerateID(): cv.declare_id(Text),
        cv.Optional("duration", default="250ms"): cv.positive_time_period_milliseconds,
    }).extend(cv.COMPONENT_SCHEMA)),
})


async def to_code(config):
    for key in ("clocks", "dashboards", "texts"):
        for item in config[key]:
            var = cg.new_Pvariable(item["id"])
            await cg.register_component(var, item)
            cg.add(var.set_duration(item["duration"]))
