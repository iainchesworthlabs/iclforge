# ICL Forge for ESPHome

This is an external component for ESPHome. It has two parts:

- **The media source `iclforge`** plays an AC-3 or E-AC-3 file from an HTTP address through the `speaker_source` media player of ESPHome. Home Assistant sees a usual player.
- **The component `iclforge:`** is for other components. You give bytes to `IclForgeComponent`, and it gives you PCM in `float`, one access unit at a time, with one buffer for each channel.

The two parts decode AC-3 and E-AC-3. An Atmos stream plays as its bed. There is no AC-4 or TrueHD decoder.

## Playing a stream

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

i2s_audio:
  i2s_lrclk_pin: GPIO6
  i2s_bclk_pin: GPIO5

speaker:
  - platform: i2s_audio
    id: dac
    dac_type: external
    i2s_dout_pin: GPIO7
    sample_rate: 48000
    channel: stereo

media_source:
  - platform: iclforge
    id: dolby

media_player:
  - platform: speaker_source
    name: Player
    media_pipeline:
      speaker: dac
      sources: [dolby]
      format: NONE
```

Keep `format: NONE`. With a different format, Home Assistant converts the file before it sends it, and the board does not get the AC-3.

| Option | Default | Description |
|---|---|---|
| `version` | `main` | The version of ICL Forge |
| `buffer_size` | `32768` | The buffer between the network and the decoder. The default holds 0.57 s at 448 kbit/s |
| `num_channels` | `2` | The output channels, 1 or 2 |
| `task_stack_in_psram` | `false` | Puts the 32 KB stack of the decode task in PSRAM. It needs `psram:` |

The source plays `http://` and `https://` addresses if the file name ends in `.ac3`, `.ec3` or `.eac3`. For other files, put `audio_http` of ESPHome after it in the `sources:` list. The decoder folds a wide stream to stereo. A pause keeps the connection open.

## Using the decoder from another component

```yaml
iclforge:
  version: main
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

**The only tested chip is the ESP32-S3.** CI examines the configuration for `esp32-s3-devkitc-1`, but it does not compile it. It compiles for that chip with ESP-IDF 5.5.6, the default of ESPHome, and with 6.1.1. There is no recorded play on a board, and no recorded build for a different chip.

The component compiles the project as C++23, because the library needs it. The default of ESPHome is C++20.

The ESP-IDF component is for the ESP32-S3, ESP32-C3, ESP32-C6 and ESP32-P4. It decodes in `float` on the S3 and the P4, and in fixed point on the C3 and the C6 ([the S3 page](../../docs/platforms/bare-metal/esp32-s3.md#the-esp-idf-component)). The first ESP32 and the ESP32-S2 are not in its list.

## Memory

In the probe, the AC-3 decoder uses 47,772 to 58,645 bytes of heap. The probe decodes in blocks, and this component decodes full frames. There is no recorded measurement of the component.

The S3 has 304,680 bytes of internal SRAM free on QEMU, before ESPHome and Wi-Fi start. The library does not need PSRAM. But if the board also uses Wi-Fi, a board with PSRAM is better.

The S3 decodes AC-3 5.1 in 0.31 of real time in the probe ([the S3 page](../../docs/platforms/bare-metal/esp32-s3.md#timing)). There is no recorded time for this component.

## Why a git dependency and not the registry

ICL Forge is not in the ESP Component Registry. [`.github/workflows/esp-component.yml`](../../.github/workflows/esp-component.yml) gives the reason. `add_idf_component` in ESPHome writes `git:`, `version:` and `path:` into the generated `idf_component.yml`. The component manager of ESP-IDF can thus get the component from a subdirectory of the repository.

## Validation

CI runs `esphome config` on the configurations in [`tests/`](tests/), with the component from the working tree. This examines the schema and `to_code`, which calls `add_idf_component`. CI also makes sure that ESPHome refuses a `buffer_size` that is too small.

CI does not compile the firmware. Such a build would get ICL Forge from the configured version, and not from the change in review.
