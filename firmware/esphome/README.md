# ICL Forge for ESPHome

This is an external component for ESPHome. It adds ICL Forge to an ESP-IDF build, with a decoder and a framer for streams.

## What this is, and is not

**It connects the library.** `IclForgeComponent` has an `iclforge::ac3::FrameDecoder` and an `iclforge::ac3::io::AccessUnitAccumulator`. You give it bytes, and it gives you PCM in `float`, with one buffer for each channel.

**It decodes only AC-3.** It frames an E-AC-3 stream (bsid above 8), but it does not decode it. `decode()` then returns null, and `failed()` is true. The same is true for Atmos. The component has no AC-4 decoder.

**It is not a `media_player` or a `speaker` source.** The `speaker` platform of ESPHome also uses ESP-IDF, so such a component is possible later.

## Using it

```yaml
external_components:
  - source:
      type: git
      url: https://github.com/iainchesworthlabs/iclforge
      ref: main
      path: firmware/esphome/components
    components: [iclforge]

esp32:
  board: esp32-s3-devkitc-1
  framework:
    type: esp-idf

iclforge:
  version: main   # a git ref of iclforge itself that has firmware/esp-idf/iclforge
  buffer_size: 16384
```

This configuration has two versions:

| Setting | What it selects |
|---|---|
| `ref` in `external_components` | The version of this ESPHome component |
| `version` in `iclforge` | The version of the library |

Set the two to tags if the project must continue to operate.

The component gets the ESP-IDF component from `firmware/esp-idf/iclforge`. Release v0.11.0-beta.1 and later releases have this directory. In v0.10.0-beta.1, the directory was `esp-idf/iclforge`, so you cannot use that version here.

`buffer_size` is the buffer of the framer. The minimum is 4,160 bytes: one syncframe and the header of the next. Use 16 KB if you do not know the stream. This holds an independent substream and three dependent substreams, as in an Atmos access unit.

## Which chips

**The only tested chip is the ESP32-S3.** CI examines the configuration for `esp32-s3-devkitc-1`, but it does not compile it. There is no recorded build of the component for a different chip.

The ESP-IDF component is for the ESP32-S3, ESP32-C3, ESP32-C6 and ESP32-P4. It decodes in `float` on the S3 and the P4, and in fixed point on the C3 and the C6 ([the S3 page](../../docs/platforms/bare-metal/esp32-s3.md#the-esp-idf-component)). The first ESP32 and the ESP32-S2 are not in its list.

## Memory

In the probe, the AC-3 decoder uses 47,772 to 58,645 bytes of heap. The probe decodes in blocks, and this component decodes full frames. There is no recorded measurement of the component.

The S3 has 304,680 bytes of internal SRAM free on QEMU, before ESPHome and Wi-Fi start. The library does not need PSRAM. But if the board also uses Wi-Fi, a board with PSRAM is better.

The S3 decodes AC-3 5.1 in 0.31 of real time in the probe ([the S3 page](../../docs/platforms/bare-metal/esp32-s3.md#timing)). There is no recorded time for this component.

## Why a git dependency and not the registry

ICL Forge is not in the ESP Component Registry. [`.github/workflows/esp-component.yml`](../../.github/workflows/esp-component.yml) gives the reason. `add_idf_component` in ESPHome writes `git:`, `version:` and `path:` into the generated `idf_component.yml`. The component manager of ESP-IDF can thus get the component from a subdirectory of the repository.

## Validation

CI runs `esphome config` on [`tests/iclforge-test.yaml`](tests/iclforge-test.yaml), with the component from the working tree. This examines the schema and `to_code`, which calls `add_idf_component`. CI also makes sure that ESPHome refuses a `buffer_size` that is too small.

CI does not compile the firmware. Such a build would get ICL Forge from the configured version, and not from the change in review.
