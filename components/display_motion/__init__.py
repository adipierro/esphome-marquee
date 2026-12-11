import esphome.codegen as cg
import esphome.config_validation as cv

DEPENDENCIES = ["display", "font"]

ns = cg.esphome_ns.namespace("display_motion")
Clock = ns.class_("Clock", cg.Component)
Text = ns.class_("Text", cg.Component)
Number = ns.class_("Number", cg.Component)
Highlight = ns.class_("Highlight", cg.Component)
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
    cv.Optional("numbers", default=[]): cv.ensure_list(cv.Schema({
        cv.GenerateID(): cv.declare_id(Number),
        cv.Optional("duration", default="250ms"): cv.positive_time_period_milliseconds,
        cv.Optional("digits", default=4): cv.int_range(min=1, max=11),
        cv.Optional("label", default=""): cv.string,
        cv.Optional("suffix", default=""): cv.string,
    }).extend(cv.COMPONENT_SCHEMA)),
    cv.Optional("highlights", default=[]): cv.ensure_list(cv.Schema({
        cv.GenerateID(): cv.declare_id(Highlight),
        cv.Optional("period", default="2s"): cv.positive_time_period_milliseconds,
        cv.Optional("min_brightness", default="35%"): cv.percentage,
    }).extend(cv.COMPONENT_SCHEMA)),
})


async def to_code(config):
    for key in ("clocks", "dashboards", "texts", "numbers"):
        for item in config[key]:
            var = cg.new_Pvariable(item["id"])
            await cg.register_component(var, item)
            cg.add(var.set_duration(item["duration"]))
            if key == "numbers":
                cg.add(var.set_digits(item["digits"]))
                cg.add(var.set_label(item["label"]))
                cg.add(var.set_suffix(item["suffix"]))
    for item in config["highlights"]:
        var = cg.new_Pvariable(item["id"])
        await cg.register_component(var, item)
        cg.add(var.set_period(item["period"]))
        cg.add(var.set_min_brightness(item["min_brightness"]))
