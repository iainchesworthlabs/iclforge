"""AC-3 and E-AC-3 over HTTP, as a media source of ESPHome's `speaker_source` media player.

    media_source:
      - platform: iclforge
        id: dolby

    media_player:
      - platform: speaker_source
        name: Player
        media_pipeline:
          speaker: dac
          sources: [dolby]
          format: NONE   # Home Assistant then sends the file's own URL and does not convert it
"""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import esp32, media_source, psram
from esphome.const import (
    CONF_BUFFER_SIZE,
    CONF_ID,
    CONF_NUM_CHANNELS,
    CONF_TASK_STACK_IN_PSRAM,
)

from . import CONF_VERSION, add_library, iclforge_ns

DEPENDENCIES = ["esp32", "network"]

IclForgeMediaSource = iclforge_ns.class_(
    "IclForgeMediaSource", cg.Component, media_source.MediaSource
)

CONFIG_SCHEMA = cv.All(
    media_source.media_source_schema(IclForgeMediaSource)
    .extend(
        {
            cv.Optional(CONF_VERSION, default="main"): cv.string_strict,
            # Bitstream held between the network and the decoder: 32 KB is 0.57 s at 448 kbit/s.
            cv.Optional(CONF_BUFFER_SIZE, default=32768): cv.int_range(min=8192, max=1048576),
            cv.Optional(CONF_NUM_CHANNELS, default=2): cv.int_range(min=1, max=2),
            cv.Optional(CONF_TASK_STACK_IN_PSRAM): psram.validate_task_stack_in_psram,
        }
    )
    .extend(cv.COMPONENT_SCHEMA),
    cv.only_on_esp32,
)


async def to_code(config):
    add_library(config[CONF_VERSION])
    esp32.request_http_client()
    esp32.require_certificate_bundle()

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await media_source.register_media_source(var, config)
    cg.add(var.set_buffer_size(config[CONF_BUFFER_SIZE]))
    cg.add(var.set_channels(config[CONF_NUM_CHANNELS]))
    if config.get(CONF_TASK_STACK_IN_PSRAM):
        cg.add(var.set_task_stack_in_psram(True))
        psram.request_external_task_stack()
