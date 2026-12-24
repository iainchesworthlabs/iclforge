# ICL Forge for ESPHome

An ESPHome external component with two parts:

- **The `iclforge` media source** plays an AC-3 or E-AC-3 file or stream from an HTTP address through
  ESPHome's own `speaker_source` media player, so Home Assistant sees an ordinary player.
- **The `iclforge:` component** is for writing other components: a C++ object
  (`IclForgeComponent`) that is fed bytes and gives back planar float PCM, one access unit at a time.

Both read AC-3 and E-AC-3. An Atmos stream plays as its bed, which is the complete mix. There is no
AC-4 or TrueHD.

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

`format: NONE` matters: with any other format Home Assistant converts the file before it sends it, and
the board never sees the AC-3.

| Option | Default | |
|---|---|---|
| `version` | `main` | The git ref of ICL Forge to build |
| `buffer_size` | `32768` | Bitstream held between the network and the decoder: 0.57 s at 448 kbit/s |
| `num_channels` | `2` | `1` folds to mono |
| `task_stack_in_psram` | `false` | The decode task's 32 KB stack in PSRAM; needs `psram:` |

The source takes `http://` and `https://` addresses whose file name ends in `.ac3`, `.ec3` or `.eac3`,
so it can stand in one `sources:` list with ESPHome's `audio_http` for everything else; put it first. A
wider stream is folded to stereo by the decoder's own downmix. Pause holds the connection open.

## Using the decoder from another component

```yaml
iclforge:
  version: main
  buffer_size: 16384
```

`buffer_size` is the framer's working buffer. The floor of 4,160 bytes is one syncframe plus the header
of the next, which is what deciding where an access unit ends requires. 16 KB holds an independent
substream and three dependents, the shape of an Atmos access unit.

The `external_components` `ref` picks the version of this ESPHome component, and `version` the version
of the library it fetches. Pin both to tags for anything you intend to keep working. `version` has to
name a ref that has `firmware/esp-idf/iclforge` (v0.10.0-beta.1 has it at `esp-idf/iclforge`).

The component compiles the whole project as C++23, which the library's headers need and ESPHome's
default (C++20) is not.

## Which chips

**Tested on the ESP32-S3 only.** CI validates the configuration for an S3 board
(`esp32-s3-devkitc-1`) and compiles nothing, and no ESPHome build of the
component has been run on another part. What it wraps is the ESP-IDF
component, whose manifest lists the ESP32-S3, ESP32-C3, ESP32-C6 and ESP32-P4:
the decode arithmetic follows the part, `float` on the S3 and the P4 and fixed
point on the C3 and C6
([`docs/platforms/bare-metal/esp32-s3.md`](../../docs/platforms/bare-metal/esp32-s3.md#the-esp-idf-component)).
The original ESP32 and the S2 are not in the manifest.

## Memory

The probe's AC-3 rows peak at 47,772 to 58,645 bytes of heap, in the block form
of the decoder, which the media source uses. The media source adds its bitstream buffer and a
32 KB stack for the decode task. The `iclforge:` component uses the whole-frame form and has not
been measured. The part has 304,680 bytes of internal SRAM free under QEMU before
ESPHome's own components and WiFi take their share, which is why PSRAM is worth
having on a board that will also run WiFi — the library does not require it,
but ESPHome is not the only thing on the part.

The S3 decodes AC-3 5.1 in real time on a board (0.31x of a frame in the probe's
timing runs of 2026-09-09 to 2026-09-11; [the S3 page](../../docs/platforms/bare-metal/esp32-s3.md#timing)
has the table). It has not been timed through this component.

## Why a git dependency and not the registry

ICL Forge is not published to the ESP Component Registry yet — see
[`.github/workflows/esp-component.yml`](../../.github/workflows/esp-component.yml)
for why that publish job is deliberately not armed. ESPHome's
`add_idf_component` writes `git:`, `version:` and `path:` straight into the
generated `idf_component.yml`, which is the form the IDF component manager wants
for a component living in a subdirectory of a repository, so nothing is blocked
on publishing.

## Validation

`esphome config` runs over the files in [`tests/`](tests) in CI, against a **local**
source pointing at the working tree. That exercises the schema and `to_code` —
including the `add_idf_component` call, whose signature is not covered by any
stability promise. CI also asserts that a `buffer_size` no access unit fits in
is *rejected*, because a bound that never rejects is not a bound.

CI does not compile the firmware: that would clone ICL Forge at the configured
ref and build the whole IDF project, which says nothing about the code under
review because the ref it fetched is not that code.
