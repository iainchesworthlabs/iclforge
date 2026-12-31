# Bare metal

This section has five parts and one build profile, `iclforge::ac3_minimal`. The profile is the smallest build of the codec. It is one static library, for decode or for encode. It has no exceptions, no RTTI and no direct-form transform tables. A part with no floating-point unit uses the fixed-point tier of the decoder.

**AC-4** has its own library (`libs/ac4`). No bare-metal build has the AC-4 encoder. This is the status of the decoder:

| Part | AC-4 decode |
|---|---|
| [Cortex-M3](cortex-m3.md#status) | A probe runs under QEMU |
| [ESP32-P4](esp32-p4.md#ac-4) | 2.0 and 5.1 in real time on a board. 5.1.4 in real time from a file or a URL, and not from a server |
| [ESP32-S3](esp32-s3.md#ac-4) | On a board, with its state in PSRAM. 2.0 is in real time |
| [ESP32-C6](esp32-c6.md#ac-4) | Builds, but does not fit in memory beside Wi-Fi. The player refuses it |
| [ESP32-C3](esp32-c3.md) | Builds, but does not fit in memory |

On the P4 and the S3, a Hearth sink with the decoder also accepts AC-4 in a Sendspin group ([Hearth](../../hearth/index.md#esp32-sinks)). The published images for the P4 and the S3 have the decoder. The image for the C6 does not.

**TrueHD** (`libs/truehd`) is an option of the component, `CONFIG_ICLFORGE_TRUEHD`, and of the `truehd` overlay of the Hearth sink. The published images for the P4 and the S3 have it, since v0.13.0-beta.1. `firmware/truehd-probe` measured the decoder on the C6, the S3 and the P4. On the [ESP32-S3](esp32-s3.md#truehd), 5.1 at 24 bits took 0.93 of real time in the probe. Through the sink it took 1.20, which is too slow. See the [roadmap](https://github.com/iainchesworthlabs/iclforge/blob/main/ROADMAP.md#library--truehd-module-was-im5-partial).

This table shows the codecs, Hearth, the packages and the evidence for each variant.

--8<-- "docs-snippets/generated/platform-bare-metal.md"

Floating-point hardware, not RAM, decides if a part is suitable. [Why this part](esp32-c3.md#why-this-part-and-not-another-esp32-variant) compares the ESP32 parts.

## Which page

| You have, or you want | Read |
|---|---|
| A part with no operating system, and you build the library | [Cortex-M3](cortex-m3.md). CI measures the profile on this target. The page shows what the profile does not have |
| An ESP32-S3 | [ESP32-S3](esp32-s3.md). Real time on a board, with two example players (`i2s_player`, `hearth_sink`) that use I2S, and the Sendspin sink |
| An ESP32-C3, or another part with no FPU | [ESP32-C3](esp32-c3.md). The fixed-point tier |
| An ESP32-C6 | [ESP32-C6](esp32-c6.md). The two tiers with times from a board, with and without Wi-Fi, and which streams fit |
| An ESP32-P4 | [ESP32-P4](esp32-p4.md). The fastest part in this section. Read about the chip revisions before you flash a board |
| To port, tune or debug memory on an ESP32 | [ESP32 memory layout](memory-layout.md). The flash map, the internal RAM, the PSRAM and the cost of each codec, for the S3, the C6 and the P4 |
| ESPHome | [ESPHome](esphome.md). An external component that plays AC-3 and E-AC-3 through the media player of ESPHome |
| To build `hearth_sink` for a board, add a Kconfig key or change a board configuration | [ESP32 build profiles](build-profiles.md). The locked configuration of each board, and the check in CI |
| To change the ESP32 firmware, or a decoder in it | [Testing and benchmarking the boards](board-bench.md). Which tests run on the host, under QEMU and in CI, and which need a board |

## Where to go next

- [Platforms](../index.md) has the table of all targets.
- [Capabilities](../../library/capabilities.md) has the full list of codec features.
