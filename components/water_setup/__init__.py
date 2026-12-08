"""Enable ESPHome's captive DNS lifecycle for the firmware-hosted custom UI.

The stock web_server enables captive mode only with its prebuilt local index.
Our local JS/CSS use local:false with empty hosted URLs, so opt into the same
C++ implementation explicitly and account for its sockets here.
"""

import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.components import web_server_base
from esphome.const import PLATFORM_ESP32

DEPENDENCIES = ["wifi", "web_server"]
DOMAIN = "water_setup"


def validate_config(config):
    web_server_base.consume_captive_dns_sockets(config, DOMAIN)
    return config


CONFIG_SCHEMA = cv.All(cv.Schema({}), cv.only_on(PLATFORM_ESP32), validate_config)


def final_validate(config):
    full = fv.full_config.get()
    if "ap" not in full["wifi"]:
        raise cv.Invalid("water_setup requires a fallback Wi-Fi access point")
    if full["wifi"]["ap"]["ap_mode"] != "FALLBACK":
        raise cv.Invalid("water_setup requires ap_mode: FALLBACK")
    if full["web_server"]["port"] != 80 or full["web_server"].get("local") is not False:
        raise cv.Invalid("water_setup requires the custom web interface on port 80 with local: false")
    return config


FINAL_VALIDATE_SCHEMA = final_validate


async def to_code(config):
    cg.add_define("USE_WEBSERVER_CAPTIVE")
    web_server_base.add_captive_dns_library()
