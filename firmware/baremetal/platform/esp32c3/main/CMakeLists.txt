# The ESP32-C3 application: IDF's app_main plus its clock, and the REAL probe -
# firmware/baremetal/probe.cpp or encode_probe.cpp, the same files the host, the
# arm-none-eabi leg and the S3 build, checking the same fixtures against the
# same levels and the same hashes. The esp32s3 sibling's copy of this file
# carries the reasoning; only the paths and the target differ.
if(ICLFORGE_ESP_PROFILE STREQUAL "encoder")
    set(ICLFORGE_ESP_PROBE_SRC "../../../encode_probe.cpp")
else()
    set(ICLFORGE_ESP_PROBE_SRC "../../../probe.cpp")
endif()

idf_component_register(
    SRCS "main.cpp"
         "${ICLFORGE_ESP_PROBE_SRC}"
         "../../../stage_timers.cpp"
    INCLUDE_DIRS ""
    REQUIRES iclforge esp_timer esp_hw_support esp_rom freertos)

# fixture.hpp is testdata/baremetal's (the i2s_player example plays the same stream); the rest
# of the probes' headers sit beside them.
target_include_directories(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../.."
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../testdata/baremetal")

# What this part can actually give the decode. The allocator reports 249,180
# bytes free, and that is NOT the number: this heap is regioned, its largest
# block is 114,688, and the 7.1.4 fixture - a 238,094-byte peak - failed on a
# 6,144-byte request with the total still showing eleven kilobytes spare. So
# the budget is what the part was observed to manage rather than what it says
# it has, and a fixture above it is skipped and named (probe.cpp's
# over_budget) instead of aborting the run.
#
# Raising it is a measurement, not an edit: run the leg, see which fixture
# fails and where, and move this to just under it.
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    ICLFORGE_PROBE_HEAP_BUDGET_BYTES=230000)

# The encode probe's 7.1 measurement switch, the same option and default as
# firmware/baremetal/CMakeLists.txt gives the hosted shapes and the S3 and P4
# projects beside this one - see their comments. encode_probe.cpp does not
# compile without the definition.
# idf.py -DICLFORGE_ESP_PROFILE=encoder -DICLFORGE_PROBE_SEVEN_ONE=ON build
set(ICLFORGE_PROBE_SEVEN_ONE OFF CACHE BOOL
    "Encode probe: add the 7.1 access-unit fixture (a footprint measurement; does not fit)")
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    "ICLFORGE_PROBE_SEVEN_ONE=$<BOOL:${ICLFORGE_PROBE_SEVEN_ONE}>")
