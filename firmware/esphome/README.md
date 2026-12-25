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
| `buffer_size` | `32768` | The buffer between the network and the decoder. The default holds 0.57 s at 448 kbit/s |
| `num_channels` | `2` | The output channels, 1 or 2 |
| `task_stack_in_psram` | `false` | Puts the 32 KB stack of the decode task in PSRAM. It needs `psram:` |

`ref` in `external_components` selects the version of the component and of the library. Set it to a tag if the project must continue to operate. v0.12.0-beta.1 and older versions do not compile with this configuration.

The source plays `http://` and `https://` addresses if the file name ends in `.ac3`, `.ec3` or `.eac3`. For other files, put `audio_http` of ESPHome after it in the `sources:` list. The decoder folds a wide stream to stereo. A pause keeps the connection open.

### When a play stops with an error

The log gives the reason, and the board continues to run:

| Log | Cause | What to do |
|---|---|---|
| `This chip cannot decode ... in time` | The decoder is more than 1 s behind the sound | Use a stereo file, or a faster chip |
| `Not enough memory to decode ...` | The free heap is less than the decoder can use for this type of stream | Use a stereo file, a smaller `buffer_size`, or a board with PSRAM |
| `The speaker took no sound for 10 s` | The speaker did not start. Frequently, there is no memory for its buffer | Set `buffer_duration: 100ms` for the speaker |

The decoder has the same priority as the main loop of ESPHome, so the two share a core. The memory check uses the largest value that the probe measured for each type of stream. A stream can thus be refused although it fits.

On an ESP32-C6, the first and the third error stopped 12 of 12 plays of 5.1 and Atmos files. The board did not restart, and a stereo file played after each of them. The memory error did not occur on a board; it is tested on a computer only.

A pause starts the 10 s of the speaker again.

## Using the decoder from another component

```yaml
iclforge:
  buffer_size: 16384
```

`buffer_size` is the buffer of the framer. The minimum is 4,160 bytes: one syncframe and the header of the next. Use 16 KB if you do not know the stream. This holds an independent substream and three dependent substreams, as in an Atmos access unit.

## Which chips

| Chip | State |
|---|---|
| ESP32-S3 | CI compiles the setup of this page. There is no recorded play on a board |
| ESP32-C6 | Tested on one board, without PSRAM. Use it only for stereo files |
| ESP32-C3, ESP32-P4 | No recorded build with ESPHome |

**On an ESP32-C6, play only stereo files, and always set `buffer_duration: 100ms` for the speaker:**

```yaml
speaker:
  - platform: i2s_audio
    id: dac
    dac_type: external
    i2s_dout_pin: GPIO7
    sample_rate: 48000
    channel: stereo
    buffer_duration: 100ms

media_source:
  - platform: iclforge
    id: dolby
    buffer_size: 16384
```

The default of 500 ms needs one block of 96,000 bytes, and that is almost all that the chip has. In one of 16 stereo plays, the largest free block was 94,208 bytes, and there was no sound.

These are the results on one board, with ESPHome 2026.12.2 and `buffer_size: 16384`. No person listened to the sound.

| File | `buffer_duration: 100ms` | Default |
|---|---|---|
| AC-3 and E-AC-3 2.0 | 9 of 9 plays came to their end. The lowest free heap was 103,264 bytes | 15 of 16 plays came to their end. The lowest free heap was 24,752 bytes |
| E-AC-3 5.1 | Too slow. A play stops with an error after approximately 2.5 s | The speaker does not start. A play stops with an error after 10 s |
| E-AC-3 with Atmos | Too slow. A play stops with an error after approximately 4.5 s | The same as 5.1 |

AC-3 5.1 is also too slow when it is folded to stereo ([the measured times](../../docs/platforms/bare-metal/esp32-c6.md)). A short file can come to its end.

The component compiles the project as C++23, because the library needs it. The default of ESPHome is C++20.

The ESP-IDF component is for the ESP32-S3, ESP32-C3, ESP32-C6 and ESP32-P4. It decodes in `float` on the S3 and the P4, and in fixed point on the C3 and the C6 ([the S3 page](../../docs/platforms/bare-metal/esp32-s3.md#the-esp-idf-component)). The first ESP32 and the ESP32-S2 are not in its list.

## Memory

In the probe, the AC-3 decoder uses 47,772 to 58,645 bytes of heap. The probe decodes in blocks, and this component decodes full frames. There is no recorded measurement of the component.

The S3 has 304,680 bytes of internal SRAM free on QEMU, before ESPHome and Wi-Fi start. The library does not need PSRAM. But if the board also uses Wi-Fi, a board with PSRAM is better.

The S3 decodes AC-3 5.1 in 0.31 of real time in the probe ([the S3 page](../../docs/platforms/bare-metal/esp32-s3.md#timing)). There is no recorded time for this component.

## How the build gets the library

ESPHome clones the full repository for `external_components`. The component gives the build the directory `firmware/esp-idf/iclforge` of that clone. Thus there is no second download, and ICL Forge does not have to be in the ESP Component Registry.

A `local` source must be in a clone of the repository. A copy of only `firmware/esphome/components` does not have the library.

## Validation

CI does these checks:

- It runs `esphome config` on the `*-test.yaml` configurations in [`tests/`](tests/), with the component from the working tree. This examines the schema and `to_code`.
- It makes sure that ESPHome refuses a `buffer_size` that is too small.
- It compiles [`tests/install-from-git.yaml`](tests/install-from-git.yaml), which has the setup of this page. ESPHome gets the component from GitHub, at the commit of the CI run.
