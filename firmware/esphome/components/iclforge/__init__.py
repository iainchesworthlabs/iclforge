"""iclforge as an ESPHome external component.

Two things. The `iclforge` media source (media_source.py) plays AC-3 and E-AC-3 URLs through
ESPHome's `speaker_source` media player. The `iclforge:` component below is for other components: a
C++ object that owns a decoder and the streaming framer, to be fed bytes and give back PCM.

The library comes from the checkout this file is in. ESPHome clones the whole repository for
`external_components`, whatever `path:` says, so firmware/esp-idf/iclforge and the libs/ it is
built from are already on the disk, at the same ref. The build uses that directory in place.

It is not a git dependency of the IDF component manager (`git:` and `path:` in
idf_component.yml): the manager copies only the directory `path:` names into the build, and the
component's CMake then finds no libs/ above it. iclforge is not in the ESP Component Registry
either (.github/workflows/esp-component.yml).

    external_components:
      - source:
          type: git
          url: https://github.com/iainchesworthlabs/iclforge
          ref: main
          path: firmware/esphome/components
        components: [iclforge]

    iclforge:
"""

from pathlib import Path

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import esp32
from esphome.const import CONF_ID
from esphome.core import EsphomeError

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

# The ESP-IDF component in this checkout. parents[4] is the root of the repository.
LIBRARY_COMPONENT = Path(__file__).resolve().parents[4] / "firmware" / "esp-idf" / "iclforge"

# `version` chose the library's ref while it was a git dependency. `ref` of external_components is
# now the one version, and a configuration that still has the option is told so.
NO_VERSION = cv.invalid(
    "'version' is not an option any more: the library has the version that 'ref' of "
    "'external_components' selects. Remove 'version'."
)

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
        cv.Optional(CONF_VERSION): NO_VERSION,
        cv.Optional(CONF_BUFFER_SIZE, default=16384): cv.All(
            cv.int_range(min=MIN_BUFFER, max=MAX_BUFFER),
        ),
    }
).extend(cv.COMPONENT_SCHEMA)


def add_library():
    """Add the ESP-IDF component of this checkout to the build."""
    if not (LIBRARY_COMPONENT / "CMakeLists.txt").is_file():
        raise EsphomeError(
            f"iclforge: no ESP-IDF component at {LIBRARY_COMPONENT}. The ESPHome component "
            "is built from the whole repository: use the git source in "
            "firmware/esphome/README.md, or a local source inside a clone."
        )
    # ESPHome compiles as C++20 and the library's headers need C++23 (std::expected).
    cg.set_cpp_standard("gnu++23")
    esp32.add_idf_component(name="iclforge", path=str(LIBRARY_COMPONENT))


async def to_code(config):
    add_library()

    var = cg.new_Pvariable(config[CONF_ID], config[CONF_BUFFER_SIZE])
    await cg.register_component(var, config)
