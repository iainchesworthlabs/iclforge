# ICL Forge as an ESP-IDF component

This component decodes Dolby Digital (AC-3) and Dolby Digital Plus (E-AC-3) on the ESP32-S3, ESP32-C3, ESP32-C6 and ESP32-P4. It can also encode, but only the S3 has a recorded run of the encoder.

It uses the minimum-footprint profile of the library: a static library without exceptions and RTTI, for internal SRAM. The decoder uses `float` on a part with a floating-point unit (FPU), and fixed point on a part without one. With `CONFIG_ICLFORGE_AC4`, it also decodes [AC-4](#ac-4).

`CMakeLists.txt` sets the options of the repository, adds the root directory, and links `iclforge::ac3_minimal`. Thus the component uses the same target definitions as the other platforms.

The component adds the layer that needs FreeRTOS:

- **`iclforge::Player`** ([`include/iclforge/player.hpp`](include/iclforge/player.hpp)). A fetch task reads a `ByteSource` into a ring buffer. A decode task decodes the stream in blocks, renders each block to the layout, and writes it to a `PcmSink`. `PlayerConfig` has the layout, the fold, the objects, the cores, the priorities and the ring. To make a player, you write the source and the sink.
- **`iclforge::Control`** ([`include/iclforge/control.hpp`](include/iclforge/control.hpp)). A REST interface and a web page, on `esp_http_server`. Your code gives it callbacks, so that the task of the server does not touch the player. `GET /api` lists the routes, and [the README of the Hearth sink](../../hearth-sink/README.md#controlling-it) describes them. The page is in [`ui/`](ui). The build compresses it with gzip.
- **`iclforge/interleave.hpp`**. It converts planar `float` to interleaved 16-bit or 24-in-32 samples, and fills unused slots with zeros.
- **`iclforge::DacQueueModel`** ([`iclforge/dac_queue_model.hpp`](../../../libs/device/include/iclforge/dac_queue_model.hpp)). It calculates the content of the DMA queue of an I2S DAC. For each play, it counts the blocks that came to an empty queue, the length of the silence and the smallest margin.

The headers that do not need ESP-IDF are in the library [`libs/device`](../../../libs/device), which has tests on the host. The component adds its include directory.

The player renders with two classes of the `iclforge::render` library. The desktop player uses the same code.

| Class | Function |
|---|---|
| `iclforge::render::OutputLayout` ([`layout.hpp`](../../../libs/render/include/iclforge/render/layout.hpp)) | The loudspeakers of the player, one for each slot. The text is a name (`2.0`, `5.1`, `7.1.4`, `9.2.4`), a list (`L,R,C,LFE,Ls,Rs`) or angles. |
| `iclforge::render::LayoutRenderer` ([`render.hpp`](../../../libs/render/include/iclforge/render/render.hpp)) | It makes one block for each slot from the coded channels and the objects. For stereo and mono, it uses the fold of the decoder (§7.8). For other layouts, it places each channel with `iclforge::spatial::pan_direction`. If the layout has height loudspeakers, it places the objects by their positions. |

`idf_component.yml` is the manifest for the registry. The component is not in the registry. [The CI workflow](../../../.github/workflows/esp-component.yml) gives the reason.

## Using it

Add these lines to the top-level `CMakeLists.txt` of your project. The two `set` lines must be before the `include` line, because ESP-IDF looks for components there:

```cmake
set(EXTRA_COMPONENT_DIRS "/path/to/iclforge/firmware/esp-idf")   # the directory CONTAINING components
set(ICLFORGE_ESP_PROFILE "decoder")                      # or "encoder"
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
```

You can use only one of the two profiles in a build. The decoder, the AC-3 encoder and the E-AC-3 encoder do not fit in the internal SRAM of the S3 together. Before you change the profile, run `idf.py fullclean`, because the build directory keeps the CMake cache variables.

In the archive for the registry, `libs/ac3` and `cmake` are in this directory ([`tools/packaging/pack_esp_component.py`](../../../tools/packaging/pack_esp_component.py)). The CMake code of the component finds the library in the two cases.

## Object reconstruction

`CONFIG_ICLFORGE_OBJECTS` (on by default) builds the reconstruction of an E-AC-3 Atmos stream's
objects. Turn it off on a part that cannot do it in real time, such as the
[ESP32-C6](../../../docs/platforms/bare-metal/esp32-c6.md): the player then plays the stream's bed,
with the same samples as `PlayerConfig::Objects::kNever`, and the image is about 90 KB smaller.

## AC-4

`CONFIG_ICLFORGE_AC4` in `idf.py menuconfig` adds the AC-4 decoder. It is off by default. The player then recognises an AC-4 stream by its sync word. It uses the same ring, renderer and sinks, with `iclforge::ac4::SyncFrameSplitter` and `iclforge::ac4::Decoder`.

The decoder needs PSRAM. In the probe, it uses 286 KB of heap at 2.0 and 1.50 MB at 5.1.4. It also needs a decode task with a stack of 40 KB, which `firmware/hearth-sink/sdkconfig.ac4` sets.

| Part | Result |
|---|---|
| [ESP32-P4](../../../docs/platforms/bare-metal/esp32-p4.md#ac-4) | 2.0 and 5.1 are in real time. 5.1.4 is slower. |
| [ESP32-S3](../../../docs/platforms/bare-metal/esp32-s3.md#ac-4) | 2.0 is in real time with the release settings. |
| [ESP32-C6](../../../docs/platforms/bare-metal/esp32-c6.md#ac-4) | It builds in fixed point, but it does not fit together with Wi-Fi. |
| ESP32-C3 | It builds in fixed point, but 2.0 needs more memory than the part has. |

On the S3, an AC-4 play keeps the state of the decoder in PSRAM. `CONFIG_ICLFORGE_AC4_INTERNAL_BELOW` is the limit: a smaller allocation goes to internal RAM. It is 512 bytes on the S3. The player sets this limit only during an AC-4 play.

The Hearth sink also plays AC-4 from a Sendspin group on the P4 and the S3. An archive has the AC-4 source files only if you make it with `pack_esp_component.py --with-ac4`.

## The examples

| Example | Function |
|---|---|
| [`examples/i2s_player`](examples/i2s_player/README.md) | It decodes a fixture in the image and plays it on an I2S DAC. It prints the time of each pass, from the clock of the DAC. |
| [`firmware/hearth-sink`](../../hearth-sink/README.md) | A full player, in its own project. It reads from flash, an SD card, a FAT volume, HTTP or a Sendspin server, and plays to an I2S or TDM DAC. It also gets updates through the network. |

CI builds the two with `espressif/idf:v6.1.1`, in the `esp` lane of `ci.yml`. This lane runs each night, and after a merge to `main` that changes the ESP32 code ([the lane table](../../../docs/ci-lanes.md#lane-table)). CI also runs the Hearth sink on QEMU and compares the level of each slot. The times on QEMU are not the times of a board.

## On a board

The examples set the CPU to 240 MHz in `sdkconfig.defaults`. The default of ESP-IDF is 160 MHz.

If you use the native USB connector of an ESP32-S3-DevKitC-1, add the `sdkconfig.hw` overlay of the example: `SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.hw"`. The console then uses the same cable. Each reset from the computer starts the download mode, and not the application. Do these steps:

1. Write the image to the board.
2. Push the RESET button of the board.
3. Start `idf.py monitor --no-reset`.

If you build more than one configuration, give each its own build directory and its own `-DSDKCONFIG=<build dir>/sdkconfig`.

## Further reading

[The ESP32-S3 page](../../../docs/platforms/bare-metal/esp32-s3.md) has the memory, the times and the changes that the library needed.
