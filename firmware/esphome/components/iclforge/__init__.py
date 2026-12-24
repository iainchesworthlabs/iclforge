"""iclforge as an ESPHome external component.

Two things. The `iclforge` media source (media_source.py) plays AC-3 and E-AC-3 URLs through
ESPHome's `speaker_source` media player. The `iclforge:` component below is for other components: a
C++ object that owns a decoder and the streaming framer, to be fed bytes and give back PCM.

The library is fetched as a GIT dependency rather than from the ESP Component
Registry, because iclforge is not published there yet (see
.github/workflows/esp-component.yml for why that is deliberately not armed).
ESPHome's add_idf_component writes `git:`, `version:` and `path:` straight into
the generated idf_component.yml, which is exactly the form the IDF component
manager wants for a component living in a subdirectory of a repository.

    external_components:
      - source:
          type: git
          url: https://github.com/iainchesworthlabs/iclforge
          ref: main
          path: firmware/esphome/components
        components: [iclforge]

    iclforge:
      version: main   # a ref that has firmware/esp-idf/iclforge
"""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import esp32
from esphome.const import CONF_ID

CODEOWNERS = ["@iainchesworth"]
# esp32 for add_idf_component, and because this is an ESP-IDF-only library:
# there is no Arduino path and no other platform to fall back to.
DEPENDENCIES = ["esp32"]

CONF_VERSION = "version"
CONF_BUFFER_SIZE = "buffer_size"

# Not cg.esphome_ns, which the generated code leaves out: "iclforge" alone there is also the
# library's namespace.
iclforge_ns = cg.global_ns.namespace("esphome").namespace("iclforge")
IclForgeComponent = iclforge_ns.class_("IclForgeComponent", cg.Component)

# The repository the IDF component manager clones, and where the component sits
# inside it. Both are here rather than in the schema because a user overriding
# them is forking, not configuring - and a fork edits this file.
REPO = "https://github.com/iainchesworthlabs/iclforge"
COMPONENT_PATH = "firmware/esp-idf/iclforge"

# Bounds rather than a free integer. The floor is one syncframe plus the header
# of the next, which is what deciding where an access unit ends requires; below
# it no unit can ever be assembled and the decoder would stall reporting
# "buffer too small" forever. The ceiling is a sanity limit: this part has about
# 280 KB of internal SRAM and the decode itself peaks over 230 KB of it, so a
# buffer past 64 KB is not a configuration, it is a mistake.
MIN_BUFFER = 4160
MAX_BUFFER = 65536

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(IclForgeComponent),
        # A git ref: a tag for anything you intend to keep working, a branch if
        # you want to track development and are prepared for it to move.
        cv.Optional(CONF_VERSION, default="main"): cv.string_strict,
        cv.Optional(CONF_BUFFER_SIZE, default=16384): cv.All(
            cv.int_range(min=MIN_BUFFER, max=MAX_BUFFER),
        ),
    }
).extend(cv.COMPONENT_SCHEMA)


def add_library(version):
    """Add the ESP-IDF component at a git ref to the build."""
    # ESPHome compiles as C++20 and the library's headers need C++23 (std::expected).
    cg.set_cpp_standard("gnu++23")
    esp32.add_idf_component(
        name="iclforge",
        repo=REPO,
        ref=version,
        path=COMPONENT_PATH,
    )


async def to_code(config):
    add_library(config[CONF_VERSION])

    var = cg.new_Pvariable(config[CONF_ID], config[CONF_BUFFER_SIZE])
    await cg.register_component(var, config)
