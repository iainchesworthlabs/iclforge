# ESP32-S3

The Espressif ESP32-S3 has two Xtensa LX7 cores at 240 MHz, a single-precision floating-point unit (FPU), 512 KB of internal SRAM and an I2S peripheral. The minimum-footprint profile of the library decodes and encodes on it.

The AC-3 and E-AC-3 probes use only internal SRAM. The Hearth Sendspin sink and the AC-4 decoder need a board with 8 MB of PSRAM.

The [Cortex-M3 leg on QEMU](cortex-m3.md) is the reference target without an FPU. The S3 decodes in `float`.

## Status

| Function | Status |
|---|---|
| AC-3 decode | Correct: mono, stereo, 5.1, and 5.1 folded to Lo/Ro stereo. Each channel level is equal to the level in `testdata/baremetal/fixture.hpp`. |
| E-AC-3 decode | Correct: 2/0, 5.1 and 7.1.4, with AHT, spectral extension and rematrixing (§7.5.4). The folds to stereo and line mode are also correct. |
| E-AC-3 enhanced coupling (§E3.5) | Correct, on its own fixture. |
| Atmos bed | Correct, with `DecoderConfig::skip_object_reconstruction`. |
| Atmos objects | Correct. The board reconstructs the [objects](#objects) and can [place them on loudspeakers](#placed-on-loudspeakers). |
| Encode | AC-3 and E-AC-3, in six rows, with one substream. [Encoding](#encoding) gives the shapes that do not fit. |
| AC-4 decode | Correct on the board and on QEMU, with its state in PSRAM. 2.0 is in real time, and 5.1 in SIMPLE mode is almost at the limit. See [Playback speed](#playback-speed). |
| TrueHD decode | Correct in a probe. The Hearth sink has it, for 2.0. See [TrueHD](#truehd). |
| Memory of the probe | It fits in internal SRAM. The largest heap is 195,025 bytes, and 304,680 bytes are free (QEMU, 2026-09-29). |
| Memory kept after the decoder closes | 12 bytes. While enhanced coupling is in use, 23,552 bytes. |
| Audio output | Two examples use the I2S peripheral. See [Examples](#examples). |
| Sendspin sink | The Hearth sink is a Sendspin player on Wi-Fi. See [As a Sendspin sink](#as-a-sendspin-sink) and [the sink guide](../../hearth/sink-esp32-s3.md). |
| Real time, decode | Yes, for all fourteen AC-3 and E-AC-3 fixtures of the probe. See [Timing](#timing). |
| Real time, encode | Yes for 2/0 in AC-3 (0.35) and in E-AC-3 (0.73). See [Encoding](#encoding). |
| ESPHome | An external component that plays AC-3 and E-AC-3 through the media player of ESPHome. See [ESPHome](esphome.md). |
| CI | `build-esp32s3` and `hearth-esp32s3`, on QEMU. A gate for a pull request does not run them. |

The CI jobs are in the `esp` lane of `ci.yml`. They run each night, and after a merge to `main` that changes the ESP32 code. The [lane table](../../ci-lanes.md#lane-table) gives the paths, and [CI for many agents](../../ci-agentic.md#the-tiers) gives the tiers.

The decoder and the encoder are two different builds, because the two do not fit in this memory together. The configuration stops if you select the two.

## What the part can and cannot do

The time is a fraction of the length of a frame, which is 32 ms. Less than 1.0 is faster than real time. The times are from an ESP32-S3-DevKitC-1 at 240 MHz, on 2026-09-09 to 2026-09-11. "Host" is a measurement on a computer.

| Function | Result on this part | Evidence |
|---|---|---|
| AC-3 decode, 1/0, 2/0 and 3/2 + LFE | Yes: 0.07, 0.11 and 0.31 | Board: `ac3_mono`, `ac3_stereo`, `ac3` |
| E-AC-3 decode, 2/0 and 5.1, with AHT, spectral extension and coupling | Yes: 0.17 and 0.34 | Board: `eac3_stereo`, `eac3` |
| E-AC-3 enhanced coupling (§E3.5) | Yes: 0.62 | Board: `eac3_ecpl` |
| E-AC-3 7.1.4, with two dependent substreams | Yes: 0.90 | Board: `eac3_714` |
| Fold to stereo in line mode (§7.8) | Yes: AC-3 5.1 0.28, E-AC-3 5.1 0.37, E-AC-3 7.1.4 0.92 | Board: `ac3_fold`, `eac3_fold`, `eac3_714_fold` |
| Line mode, with dynrng words and dialnorm 24 | Yes: 0.36 at 5.1 | Board: `eac3_line` |
| Atmos bed, without the objects | Yes: 0.28 | Board: `eac3_atmos_bed` |
| Atmos objects, with JOC in the MDCT bands | Yes: 0.66 | Board: `eac3_atmos_objects` |
| Objects on a 7.1.4 layout | Yes: 0.78 | Board: `eac3_atmos_render` |
| JOC in the QMF domain (`Domain::kQmf`) | Not in internal SRAM. The state is about 233 KB in `float`, and it needs PSRAM. | Host |
| The full renderer of TS 103 420 §4.3 (extents, zones, snap) | No. Each object is a point source. | Not in the code |
| Transient pre-noise processing (§3.7) | Correct on QEMU, with the stream `51-tpn.ec3`. There is no recorded time. | QEMU |
| The direct-form reference transform | No, by design: `DecodeError::kNoReferenceTransform`. | Each leg examines this error |
| AC-3 encode, 2/0 and 5.1 | The bytes agree with the host: 0.35 and 1.01 | Board: `ac3_stereo`, `ac3` |
| E-AC-3 encode, 2/0 and 5.1 | The bytes agree with the host: 0.73 and 1.74 | Board: `eac3_stereo`, `eac3` |
| E-AC-3 encode, 2/0 with tools | The bytes agree with the host: 1.64, and 1.32 with enhanced coupling | Board: `eac3_tools`, `eac3_ecpl` |
| E-AC-3 5.1 encode with AHT or coupling | No recorded run that fits. See [Encoding](#encoding). | Host |
| Encode with dependent substreams (7.1, 5.1.2, 5.1.4, 7.1.4) | No. 7.1.4 needs 601,954 bytes. | Host |
| Encode of Atmos objects | No. It is not in the profile. | Host |
| Decode and encode in one image | No | Configuration |
| The second core and PSRAM | The Hearth sink and the AC-4 probe use them. The AC-3 and E-AC-3 probes do not. | [AC-3 and E-AC-3 in the Hearth player](#ac-3-and-e-ac-3-in-the-hearth-player) |
| AC-4 decode, 2.0, 5.1 and 5.1.4 | Correct. 2.0 is in real time. | Board and QEMU: [AC-4](#ac-4) |

## Building

ESP-IDF controls the top-level build, as Gradle does for [Android](../android.md). For this reason, there is no ICL Forge preset for this target, and no file in `cmake/toolchains/`.

### The ESP-IDF component

[`firmware/esp-idf/iclforge/`](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/esp-idf/iclforge/README.md) is the profile as an ESP-IDF component. A project in a different repository needs only these two lines:

```cmake
set(EXTRA_COMPONENT_DIRS "/path/to/iclforge/firmware/esp-idf")
set(ICLFORGE_ESP_PROFILE "decoder")   # or "encoder"
```

The component sets the options of the root `CMakeLists.txt` and adds the root directory with `add_subdirectory()`. It does not have its own list of source files, because two lists can become different.

The decoder uses `float` on a part that has an FPU, such as this one. It uses the fixed-point tier on a part without an FPU, such as the [ESP32-C3](esp32-c3.md). ESP-IDF gives this fact in `SOC_CPU_HAS_FPU`. To select the arithmetic, set `ICLFORGE_DECODE_SCALAR` to `float` or `fixed` before `project()`. You can also use `idf.py -DICLFORGE_DECODE_SCALAR=...`.

`idf_component.yml` has the metadata and the list of targets. `tools/packaging/pack_esp_component.py --verify` builds each target from the archive. With `--with-ac4`, the archive also has the AC-4 decoder for `CONFIG_ICLFORGE_AC4` ([ESP32-P4](esp32-p4.md#building-with-ac-4)).

**The component is not in the ESP Component Registry.** `esp-component.yml` examines the manifest and makes the archive in the `esp` lane. Its upload job runs only when a person starts it on a `v` tag. A published version cannot be replaced.

`tools/checks/check_esp_component_targets.py` examines the links of the component without ESP-IDF, in the static job of each pull request. It reads the CMake files for each combination of the Kconfig symbols. It fails when a file links to an `iclforge::` target that the build does not define. It does not read the source files.

### The probes

`firmware/baremetal/platform/esp32s3/` is the probe. It measures the memory and the time of the codec, and it compares each output with the host:

```bash
. $IDF_PATH/export.sh
cd firmware/baremetal/platform/esp32s3
idf.py set-target esp32s3
idf.py build
idf.py qemu                    # no board needed
idf.py -p <PORT> flash monitor # a real board
```

`tools/checks/run_esp32s3_probe.sh` runs the probe on QEMU and examines the results. `--encoder` runs the encoder, and `--ac4` runs the AC-4 decoder.

`firmware/baremetal/platform/esp32c3/` is the same probe for the ESP32-C3, in the fixed-point tier. See [ESP32-C3](esp32-c3.md#building).

The build uses ESP-IDF v6.1.0, which has Xtensa GCC 15.2.0 and `-std=gnu++26`. The C++23 code of the library compiles with `-fno-exceptions -fno-rtti`. The libstdc++ problem in [esp-idf#18172](https://github.com/espressif/esp-idf/issues/18172) is only in GCC 14.2.

## Examples

`i2s_player` is in `firmware/esp-idf/iclforge/examples/`. The Hearth sink is its own project, `firmware/hearth-sink/`. CI builds the two.

### I2S player

`i2s_player` decodes the AC-3 5.1 fixture in its own image, folds it to stereo, and writes it to an I2S DAC. The output is 48 kHz and 16-bit, and it repeats. This example shows that the codec operates. It does not get audio from a source.

Three GPIOs are under `iclforge I2S player` in `idf.py menuconfig`. The defaults are BCLK 5, WS 6 and DOUT 7. These defaults do not use the strapping pins, the USB pins or the console pins. The example does not set an MCLK pin, so add one if your DAC needs it. The code is for a MAX98357A and a PCM5102.

### Hearth sink

`hearth_sink` decodes AC-3 and E-AC-3 from the flash, an SD card, a FAT volume or an HTTP body. It reads the stream in pieces, through a ring of 32 KB (the default) and a framing buffer of 16 KB. CMake selects the source and the sink from these directories:

| Source | Function |
|---|---|
| `partition` | Flash (the default) |
| `sd` | An SD card, through SDMMC |
| `fatfs` | A FAT volume in flash |
| `http` | An HTTP body, through Wi-Fi |

| Sink | Function |
|---|---|
| `i2s` | An I2S DAC (the default). It uses standard I2S for one or two channels, and TDM for three or more. The slots are 32-bit or 16-bit, on one line or two. |
| `i2s_wide` | One line with a 512-bit TDM frame. Only the ESP32-P4 has it. |
| `capture` | It converts the audio and examines it. CI uses it. |
| `null` | It counts the blocks. |

Select them under *iclforge hearth sink* in `idf.py menuconfig`. You also set the output layout there, as a name such as `5.1.4` or as a list of speakers. The player renders each stream to that layout. `PUT /layout` changes the layout without a new build, and `iclforge/sink_plan.hpp` then selects standard I2S or TDM.

One S3 line has four 32-bit slots or eight 16-bit slots. Two lines have two times as many, so sixteen 16-bit slots is the maximum ([Slot widths](../../hearth/sink-esp32-s3.md#slot-widths)).

The sink reads a stream in pieces, so it cannot use `iclforge::ac3::split_frames`, which needs the full stream. It uses `iclforge::ac3::io::AccessUnitAccumulator`, which has the same rule for the boundaries. This class makes no allocation, and it gives access units to the decoder. An access unit is an independent substream together with its dependent substreams (§E3.8.2).

`build-esp32s3` runs the sink on QEMU in these shapes. QEMU has no I2S peripheral, so each shape uses the `capture` sink. That sink uses the same conversion functions as the `i2s` sink (`libs/device/include/iclforge/interleave.hpp`).

| Overlays on `sdkconfig.defaults` | What the shape does |
|---|---|
| `sdkconfig.ci` | It plays AC-3 5.1 from `partition`, folded to Lo/Ro. It plays the stream two times, to examine the rewind. |
| `sdkconfig.ci-tdm` | It plays from `fatfs` to eight TDM slots. The unused slots must contain zeros. |
| `sdkconfig.ci-tdm`, `sdkconfig.ci-tdm16` | The same, with 16-bit slots. |
| `sdkconfig.ci-tdm`, `sdkconfig.ci-tdm916` | A 9.1.6 layout on sixteen 16-bit slots, in two lines. |
| `sdkconfig.ci-render` | It places a height-object stream on 7.1.4, in twelve slots. Each level must be within one unit of the `eac3_atmos_render` row. |
| `sdkconfig.ci-http` | It gets an E-AC-3 stream through the emulated Ethernet. The step also uses `GET /status`, `POST /volume`, `POST /play` and `POST /stop`, and a second step uses the web page. |
| `sdkconfig.ci-http`, `sdkconfig.ci-http714` | It plays the [stream set](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/www/README.md) on 7.1.4. Each level must agree with `www/streams.json`. |
| `sdkconfig.ci-http`, `sdkconfig.ci-http714`, `sdkconfig.ci-lane` | It plays eight streams of the set on two cores, with emulated PSRAM. |

Other steps play the release shape of the S3 board, and update the Sendspin player through the network. The step *Build every sink and source combination* builds `i2s`, `sd`, `http` and `null`, but it does not run them. QEMU has no SDMMC host and no Wi-Fi.

Host tests examine the conversion (`test_interleave.cpp`), the selection of the slots (`test_sink_plan.cpp`) and the model of the DMA queue (`test_dac_queue_model.cpp`). They are in `libs/device/tests/`. The `i2s` sink ran on two S3 boards, in standard mode and in TDM, but no DAC was on the pins ([On two boards](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md#on-two-boards)).

CI compares the level of each channel with the host result for the same file. The host command is `forge decode … downmix=loro drcmode=line`. Thus a stream that decodes to silence fails.

Each QEMU leg also fails when the console shows one of these conditions (`tools/checks/check_esp_console.py`):

- A panic.
- A second start of the chip.
- A failed allocation.

The stream set also has a minimum for the free internal RAM (`--min-heap-free`), because twelve channels use the most memory.

#### As a Sendspin sink

`sdkconfig.sendspin` makes the sink a Sendspin player on Wi-Fi. It has these functions:

- The Noise responder.
- Pairing by a token, or by a code that the console and the page show.
- The time filter of Sendspin.
- `player@v1`, for the stereo PCM of Music Assistant.
- `_iclforge_player@v1` of Hearth, which sends AC-3, E-AC-3 and AC-4 without a decode.

The player always lists `ac3` and `eac3`. It also lists `ac4` when the image has the AC-4 decoder and the 64 KB data cache, as the release image does. The limits are 2 channels and 25 frames each second ([AC-4 from a server](#ac-4-from-a-server)).

To prepare a board, see [An ESP32-S3 sink](../../hearth/sink-esp32-s3.md).

The player uses the end-of-frame interrupts of the I2S channel to calculate the play time of each block (`libs/device/include/iclforge/playout.hpp`). It corrects an error in the decoded PCM: it drops or repeats one frame in 256.

On 2026-09-16, two ESP32-S3-DevKitC-1-N16R8 boards played the E-AC-3 JOC fixture as one group for ten minutes. They were on the same Wi-Fi network, with no DAC. `hearth-testserver` was the server, and each burst had 32 ms of audio.

| Result | 2.0, 32-bit standard I2S | 5.1, eight 16-bit TDM slots |
|---|---|---|
| Bursts played | 18,774 of 18,774 | 18,774 of 18,774 |
| Underruns, late, dropped | 0, 0, 0 | 0, 0, 0 |
| Decode and render of a burst, average | 20.9 ms | 24.3 ms |
| Decode and render of a burst, maximum | 40.3 ms | 48.8 ms |

The server compared the play times of the boards 602 times, one time each second. The difference was not more than 549 µs. [The README of the sink](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md#on-two-boards) gives four conditions of the network that stopped playback before this run.

`hearth-esp32s3` plays to the same player on the emulated Ethernet (`sdkconfig.ci-sendspin`), after `build-esp32s3`. `tools/checks/run_sendspin_qemu.sh` pairs `hearth-testserver` with the emulated board and plays the fixture. It then compares the levels with the WAV file of a test sink (`tools/checks/check_sendspin_levels.py`). The server needs GCC 16 and vcpkg, so this job has its own container.

## Memory

Three numbers for the memory of this part are correct, and each has a different meaning:

| Quantity | Bytes | Description |
|---|---|---|
| Physical SRAM | 524,288 | The 512 KB in the datasheet |
| − IRAM and instruction cache | 32,768 | 0x40370000 to 0x40378000, on the instruction bus only |
| = Window for data | 491,520 | `SOC_DRAM_LOW` to `SOC_DRAM_HIGH` |
| Data cache, in that window | 32,768 | `CONFIG_ESP32S3_DATA_CACHE_SIZE` |
| DIRAM pool in `idf.py size` | 341,760 | After the reserved areas of the ROM |
| **Free at run time** | **304,680** | `heap_caps_get_free_size` before the decode, on QEMU, on 2026-09-29. A board gave 316,196 on 2026-09-11. |

Do not use the "remain" value of `idf.py size` for a memory budget. It is an estimate of the linker.

These are the results on QEMU on 2026-09-29. The peaks and the numbers of allocations are the same as on the Cortex-M3 leg and on the [ESP32-P4](esp32-p4.md#memory).

| Image | DIRAM of the image | Largest heap |
|---|---:|---:|
| Decoder | 102,596 | 195,025 |
| Encoder | 108,452 | 158,911 |

[7.1.4, the widest programme](#714-the-widest-programme) gives the peak of each decoder fixture.

### Contiguity

| Condition | Free | Largest block |
|---|---|---|
| Before the decode | 304,680 | 241,664 |
| After the decode | 304,432 | 155,648 |

The heap has regions. The largest block, and not the total, tells you if a large allocation is possible.

### IRAM and the caches

ESP-IDF gives unused IRAM to the heap for 32-bit access only, and `malloc` does not use it. In the probe, this pool is 0 bytes, because the image uses all of the 16,384 bytes. The instruction cache of the probe is at its minimum of 16 KB. A data cache of 16 KB would give 16,384 bytes to the heap, but the reads from flash would be slower.

### Stack

The probe decodes in the main task. `sdkconfig.defaults` sets a stack of 40,960 bytes. On QEMU on 2026-09-29, the decoder left 19,216 bytes unused, and the encoder left 32,768 bytes. The runner fails if less than 8,192 bytes stay unused.

### In the Sendspin sink

The Sendspin sink has the least free internal RAM. Wi-Fi, lwIP, two HTTP servers, mDNS, the Sendspin session and the decoder all use it.

`sdkconfig.psram-4k` sets `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` to 4,096. Thus an allocation of 4 KB or more goes to PSRAM. With the earlier limit of 16 KB, an E-AC-3 stream left only 247 to 543 bytes free. The new limit makes an E-AC-3 decode about 14 % longer.

These are the lowest values of free internal RAM during a Sendspin play of the release image (S3a, 2026-10-28):

| Stream | Least internal RAM free |
|---|---:|
| AC-3 | 64,335 |
| E-AC-3 | 44,135 |
| AC-4 music | 47,423 |
| AC-4 with A-CPL | 74,127 |

A larger `CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL` has no effect, because small allocations in ESP-IDF v6.1 can use that reserve. On QEMU, CI keeps the minimum at 20,480 bytes.

## Timing

The probe reports `decode_us`, `us_per_frame` and `realtime_permille` for each codec. A frame has 1,536 samples at 48 kHz, so its length is 32,000 µs. A `realtime_permille` of 1000 is real time.

The times from `idf.py qemu` are not the times of the hardware. Use QEMU only for correct output and for memory.

### Measured, on an ESP32-S3-DevKitC-1-N16R8

The board has chip revision v0.2, at 240 MHz, with PSRAM off. The dates are 2026-09-09 to 2026-09-11, and there is no later run of this probe for time. Each fixture gave the correct level in each channel.

| Fixture | µs for each frame | × real time |
|---|---:|---:|
| `ac3_mono` | 2,229 | 0.07 |
| `ac3_stereo` | 3,476 | 0.11 |
| `eac3_stereo` | 5,550 | 0.17 |
| `ac3_fold` | 8,833 | 0.28 |
| `eac3_atmos_bed` | 9,066 | 0.28 |
| `ac3` 5.1 | 9,963 | 0.31 |
| `eac3` 5.1 | 10,988 | 0.34 |
| `eac3_line` | 11,520 | 0.36 |
| `eac3_fold` | 11,691 | 0.37 |
| `eac3_ecpl` | 19,768 | 0.62 |
| `eac3_atmos_objects` | 21,199 | 0.66 |
| `eac3_atmos_render` | 25,105 | 0.78 |
| `eac3_714` | 28,815 | 0.90 |
| `eac3_714_fold` | 29,554 | 0.92 |

At 160 MHz, the first version of the decoder was 1.44 to 1.49 times slower. The ratio of the clocks is 1.50, so the limit is the calculation and not the flash.

The probe has an instruction cache of 16 KB. In the Hearth sink with Wi-Fi, a cache of 32 KB makes a 7.1.4 frame 3.1 ms to 3.8 ms faster.

### Where the time went

`-DICLFORGE_STAGE_TIMERS=ON` measures each stage of the decoder on the board. It uses the `ICLFORGE_ZONE_SCOPED_N()` markers that Tracy also uses. The probe then prints one `<fixture>.stage[<zone>]` line for each stage. One pair of markers takes 2.4 µs, and a frame has a maximum of 99 pairs.

The FPU is single-precision, so each `double` operation is a call to a software routine in the ROM. Such a call can take some hundreds of cycles. In the first version, `double` arithmetic was the largest cost, and E-AC-3 5.1 took 2.46 times real time. A desktop computer and the Cortex-M3 leg do not show this cost.

These are the stages of an E-AC-3 5.1 frame of 11.3 ms now:

| Stage | Time |
|---|---:|
| Inverse transform (IMDCT) | 3.5 ms |
| AHT | 2.7 ms |
| Spectral extension | 1.5 ms |
| Bit allocation | 0.4 ms |
| Mantissas | 0.4 ms |
| Access unit | 0.4 ms |

### What changed

These changes made the decoder fast on this part:

| Change | Effect |
|---|---|
| All the arithmetic from the bitstream to the coefficients uses `decode_scalar_t`, which is `float` in this profile. | It removes the software `double` calls. |
| A table of exact powers of two replaces the division. | The values are the same. |
| `ICLFORGE_MINIMAL_HOT_O2` compiles the slowest files at `-O2`. | It is on for this project. The first five files used 39,192 bytes of flash and no internal SRAM. |
| `BitReader::read()` uses a 64-bit cache. | It does not read one bit at a time. |
| A block with the same exponents and parameters keeps its bit allocation. | A 5.1 frame does the bit allocation 6 times, and not 36 times. |
| `memcpy` replaces `std::copy` for the output. | On this part, `std::copy` uses a slow `memmove` in the ROM. |
| The decoder moves the object data, and does not copy it. | It uses less memory. |

Other builds use `double`, so their output did not change. `libs/ac3/tests/encoder/test_enhanced_coupling.cpp` compares each `float` function for enhanced coupling with its `double` function.

### 7.1.4, the widest programme

The fixture `eac3_714` is E-AC-3 7.1.4 at 640 kbit/s: a 5.1 bed and two dependent substreams (`k71Rear`, `kTopQuad`). It has the most channels that the encoder makes. A 7.1.4 frame takes 2.6 times as long as a 5.1 frame. The [instruction count](../../performance-trend.md#instructions-per-frame) of the Cortex-M3 leg gives the same ratio.

These are the peaks of all the fixtures on 2026-09-29. They are the same on QEMU and on the Cortex-M3 leg.

| Fixture | Largest heap | Allocations for each frame |
|---|---:|---:|
| `ac3_mono` | 47,772 | 1 |
| `ac3_stereo` | 49,480 | 1 |
| `ac3` 5.1 | 56,597 | 3 |
| `ac3_fold` | 58,645 | 3 |
| `eac3_stereo` | 76,090 | 4 |
| `eac3` 5.1 | 102,342 | 3 |
| `eac3_line` | 102,450 | 3 |
| `eac3_atmos_bed` | 103,596 | 11 |
| `eac3_fold` | 108,730 | 3 |
| `eac3_ecpl` | 129,657 | 3 |
| `eac3_714` | 167,386 | 14 |
| `eac3_714_fold` | 173,794 | 14 |
| `eac3_atmos_objects` | 194,655 | 22 |
| `eac3_atmos_render` | 195,025 | 27 |

### Folded to stereo

The output stage (§7.8) does the dialnorm, the folds to Lo/Ro, Lt/Rt and mono, and the overload protection of RF mode. Its arithmetic for each sample is in `decode_scalar_t`. The gains and the mix coefficients are `double`.

The fixtures `ac3_fold`, `eac3_fold` and `eac3_714_fold` fold to Lo/Ro stereo in line mode. The fixture `eac3_line` has no fold, but it has dynrng words and dialnorm 24. Each level is correct on each leg.

#### What the fold cost

| Fixture | Time of the fold in a frame |
|---|---:|
| `eac3_fold` | 841 µs |
| `eac3_714_fold` | 1,121 µs |

For `eac3_714_fold`, 0.55 ms puts the twelve channels into the six inputs of the fold, and 0.28 ms is the fold. The remaining time is mostly the preparation of the frame, in `double`.

Line mode has no cost for each sample when a stream has no dynrng words and dialnorm 31. In `eac3_line`, line mode adds 670 µs to the frame.

#### What changed in the stage

The stage processes 256 samples at a time, and does not keep a full frame. `output.cpp` is in the `-O2` list, for 2,688 bytes of flash. These changes did not change the output: 408 decodes in the `double` build agreed byte for byte.

Before these changes, the fold took 3,175 µs for `eac3_fold` and 4,063 µs for `eac3_714_fold`.

#### In the Hearth sink

On 2026-09-11, the same changes made the play of `714-walk.ec3` through Wi-Fi to 2.0 faster. The time went from 1.15 to 1.00 of real time. The Hearth player is now faster than that. [AC-3 and E-AC-3 in the Hearth player](#ac-3-and-e-ac-3-in-the-hearth-player) gives the later results.

### Encoding

The encoder probe has six rows. Each row encodes six frames of a synthetic programme. The probe compares the number of bytes and the FNV-1a hash with `firmware/baremetal/encode_fixture.hpp`.

The times are from the board on 2026-09-10. The memory and the instructions are from the CI runs of 2026-09-29. The instructions are those of the Cortex-M3 leg, for one frame.

| Row | ms for each frame | × real time | Largest heap | Allocations for each frame | Instructions |
|---|---:|---:|---:|---:|---:|
| `ac3_stereo` 2/0 | 11.1 | **0.35** | 52,815 | 29 | 9,136,000 |
| `eac3_stereo` 2/0 | 23.5 | **0.73** | 80,186 | 29 | 12,673,000 |
| `ac3` 5.1 | 32.2 | 1.01 | 111,026 | 51 | 24,867,000 |
| `eac3_ecpl` 2/0, §E3.5 | 42.3 | 1.32 | 131,191 | 33 | 48,201,000 |
| `eac3_tools` 2/0, coupling, spectral extension and AHT | 52.6 | 1.64 | 143,297 | 38 | 16,917,000 |
| `eac3` 5.1 | 55.5 | 1.74 | 158,911 | 55 | 33,179,000 |

These shapes did not fit when a computer measured them. The plain 5.1 row then needed 223,020 bytes, and it now needs 158,911. There is no later measurement, so some of these shapes can possibly fit now.

| Shape | Largest heap, first measurement |
|---|---:|
| E-AC-3 5.1 with spectral extension | 205,718 (it fits, but it has no row) |
| E-AC-3 5.1 with coupling | 289,202 |
| E-AC-3 5.1 with AHT | 312,744 |
| E-AC-3 5.1 with AHT, coupling and spectral extension | 369,790 |
| E-AC-3 7.1.4, with three encoders | 601,954 |
| Atmos objects (not in the profile) | about 300,000 |

The encoder build has 298,824 bytes free in internal SRAM, and the largest block is 233,472 (QEMU, 2026-09-29). [Building](../../building.md#what-the-encode-direction-costs) has the full table of the memory.

#### Where the encode time goes

These are the largest stages of an E-AC-3 5.1 frame of 55 ms:

| Stage | Time |
|---|---:|
| Plan of the exponent runs | 14.7 ms |
| Transient detection and forward transform | 7.5 ms |
| Bit allocation | 5.1 ms |
| Delta segments (`choose_delta_segments`) | 4.8 ms |
| Mantissa bit counts | 4.5 ms |

Most of this work is integer arithmetic. Its cost is the number of candidates that the encoder examines, about 18 in each frame.

#### The front end in float

The transient detector, the window and the forward transform use the scalar of the profile (`iclforge/ac3/detail/encode_scalar.hpp`), which is `float` here. In `double`, these stages took 129 ms of an E-AC-3 5.1 frame. [Building](../../building.md#minimum-footprint-decoder-profile) describes the option.

#### The rest of the encoder in float

The coefficients, the coupling tools, the spectral extension and the dither decisions also use `float`. The AHT and the arithmetic of the masking model are `double`. The change to `float` did not change the hash of a fixture.

The `float` build has its own `log2` and `exp` (`libs/base/internal/iclforge/base/arithmetic/scalar_math.hpp`). The `logf` functions of three C libraries do not agree in the last bit, and the hashes must agree on all the legs.

You can also build the full library with `-DICLFORGE_ENCODE_SCALAR=float`. The nightly run compares it with the `double` encoder (`tools/checks/check_encode_scalar_quality.py`). The worst channel must be within 0.5 dB. On the five gold streams, the two results are the same to 0.01 dB.

#### The search and the planner

The search for the bit rate runs two times in each frame: with delta segments (§7.2.2.6) and without them. Each pass starts from its own answer in the last frame. The encoder calculates the masking curve one time for each run, and then applies only the offset (§7.2.2.7).

Two tests compare these methods with the earlier code: `libs/ac3/tests/encoder/test_exp_strategy.cpp` and `libs/ac3/tests/core/test_bitalloc.cpp`.

You can stop the use of delta segments with `delta_allocation` in `iclforge::ac3::EncoderConfig` and `iclforge::ac3::eac3::FrameConfig`. In the CLI, use `delta=off`. In the tools string of `eac3-encode`, use `nodelta`. This removes about 9.4 ms from an E-AC-3 5.1 frame. On the gold streams, the worst channel of E-AC-3 loses 0.01 dB, and AC-3 loses nothing.

### What is left, and what would move it

These changes are possible, but they are not in the code:

| Area | Possible change |
|---|---|
| Objects | The decoder already has the MDCT coefficients of the bed. JOC could use them, and not analyse the PCM again. |
| Enhanced coupling | Two of the three inverse transforms of a block are also those of the adjacent blocks. A cache would save about 1 ms of each frame. |
| 7.1.4 | The channels of a dependent substream go through 73 KB of vectors. The decoder could write them directly to the output. |
| Allocations | Each frame makes 1 to 27 allocations. The goal of the profile is zero. They have no important effect on the time. |
| Hand-written kernels | They could help the inverse transform, which is 3.5 ms of a 5.1 frame of 11.3 ms. The project option `-ffp-contract=off` does not let the compiler use `madd.s`. |

A player does not have to keep a full frame of output. `decode_access_unit_by_block` gives blocks of 256 samples from the memory of the decoder ([Decoding](../../library/decoding.md#block-granular-output)).

### Running it yourself

    idf.py -p <PORT> flash monitor

If you connect to the native USB connector of the board, set `SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.hw"`. The file `sdkconfig.hw` gives the reason. To get the time of each stage, add `-DICLFORGE_STAGE_TIMERS=ON`.

On a DevKitC-1, the computer cannot start the application through the native USB connector. Each reset from the computer starts the download mode (`boot:0x0 (DOWNLOAD)`). Do these steps:

1. Write the image to the board as usual.
2. Start `idf.py monitor --no-reset`.
3. Push the RESET button on the board.

The probe waits three seconds before its first line, so that the USB connection can start again.

ESP-IDF keeps `sdkconfig` in the project directory, and all the build directories use the same file. If you build for QEMU after a build for the hardware, the QEMU build prints nothing. Give each build its own file with `-DSDKCONFIG=<build dir>/sdkconfig`, or delete `sdkconfig` between the builds.

## Objects

`joc.cpp` and `oamd.cpp` are in each build of this profile. The fixture has six objects on a 5.1 downmix at 448 kbit/s. Its largest heap is 194,655 bytes. The largest single allocation of the full probe is 36,864 bytes. The first version needed 449,826 bytes, and it did not fit.

These properties of the profile make the objects fit:

- `Domain::kMdctBand`, and not `Domain::kQmf`.
- `ReconstructionState` in `float`.
- Buffers for the number of objects in the stream, and not for `kMaxObjects`.
- `iclforge::ac3::eac3::release_ecpl_scratch()`, which releases the buffer of the enhanced coupling.

The last item is important on a system with tasks. The buffer has 23,552 bytes, and it belongs to the thread. A thread that does not stop never releases it. The probe calls the function between the fixtures.

**You can decode only the bed.** The bed of an Atmos stream is usual E-AC-3 5.1, and the objects are extra data. With `DecoderConfig::skip_object_reconstruction`, the decoder does not allocate `ReconstructionState`. `libs/ac3/tests/oba/test_atmos.cpp` makes sure that the channels are the same, bit for bit. The decoder still gives `object_metadata`.

**The Sendspin player selects the bed automatically.** A board tells the server how many objects it can place in real time (`max_objects`, from `CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_MAX_OBJECTS`). If the first unit of a stream has more objects, the player plays only the bed (`iclforge/object_limit.hpp`). On the S3, the value is 0.

The next table is the reason for that value. The board had the limit set to 2, on a 7.1.4 layout with the second core on (S3a, 2026-10-12). The time is a fraction of a 32 ms frame.

| Stream | Objects | Objects reconstructed | Bed only |
|---|---|---|---|
| joc4 | 3 | 1.13, 96 late | 0.55, 1 late |
| demo | 3 | 1.07, 63 late | 0.51, 3 late |
| objects-mdct | 4 | 1.14, 92 late | 0.47, 5 late |
| height | 5 | 1.35, 174 late | 0.50, 10 late |
| 514-joc-dee | 11 | 2.27, 360 late | 0.54, 0 late |
| joc3 | 2 | 0.98, 680 underruns | Not applicable: 2 is within the limit |

Thus even 2 objects are too slow on Sendspin.

### Placed on loudspeakers

An object is a mono signal with a position. `PcmBlock` gives a view of each object together with the bed ([Decoding](../../library/decoding.md#block-granular-output)). The row `eac3_atmos_render` places the objects on a 7.1.4 layout, as a player does:

1. `iclforge::spatial::pan_direction` calculates the gains of each object, one time for each unit.
2. The renderer adds each object to the eleven loudspeakers, in blocks of 256 samples.
3. The LFE of the bed goes to the twelfth channel.

The scene is `tools/generators/atmos_height_scene.txt`. Three objects are at the ceiling, and one is halfway up.

Each of the twelve levels agrees with the host. `render_fixture.hpp` has the host values, so this row finds only a change. The tests in `libs/render/tests/` show that the renderer is correct.

On the board on 2026-09-10, the decode and the render took 25,105 µs (0.78). The render was 3,261 µs of this. The calculation of the gains is in `double`, and that is its largest cost. A `float` version, or a calculation only when an object moves, would be faster.

## Configuration

`firmware/baremetal/platform/esp32s3/sdkconfig.defaults` has the settings and the reasons for them. Two settings are important for each project that decodes:

- **`CONFIG_ESP_MAIN_TASK_STACK_SIZE=40960`.** The default of ESP-IDF is 3,584 bytes, which is too small for a codec. An overflow does not show as a stack overflow. It shows as a `LoadProhibited` panic in the idle task of the other core. Measure your own task with `uxTaskGetStackHighWaterMark()`.
- **`CONFIG_ESP_TASK_WDT_INIT=n`.** The probe uses the full CPU without a stop, so the watchdog must be off. In a product, keep the watchdog on, and give the decoder its own task.

PSRAM is off in the AC-3 and E-AC-3 probes, so that they measure the internal SRAM. The AC-4 probe uses the emulated PSRAM in the QEMU of ESP-IDF v6.1 (`esp_develop_9.2.2_20260417`). The Hearth Sendspin sink needs the 8 MB of PSRAM on the board.

## AC-3 and E-AC-3 in the Hearth player

These are the times of the Hearth player on an ESP32-S3-DevKitC-1-N16R8, on 2026-10-11 and 2026-10-12. The image had `sdkconfig.s3-fast`, Wi-Fi on and a null sink. The time is the decode, the render and the sink, as a fraction of a 32 ms frame.

The HTTP columns are from `POST /play`. The Sendspin columns are from `hearth-testserver`, which is the usual path. Sendspin is slower, because Wi-Fi and lwIP use the same two cores. An empty cell has no recorded result.

| Stream | Layout | HTTP, one core | HTTP, two cores | Sendspin, one core | Sendspin, two cores |
|---|---|---:|---:|---:|---:|
| `714-walk`, each tool in turn | 7.1.4 | 0.76 | 0.68 | 0.93 | 0.82 |
| `714-none`, no tool | 7.1.4 | 0.70 | 0.61 | 0.87 | 0.78 |
| `714-all`, all the tools | 7.1.4 | 0.89 | 0.80 | 0.99 | 0.95 |
| `714-aht` | 7.1.4 | 0.81 | 0.73 | | |
| `714-ecpl`, enhanced coupling | 7.1.4 | 1.58 | **1.25** | 1.61 | **1.33** |
| `714-walk` | 2.0 | 0.74 | 0.66 | | |
| `dee-eac3-51`, E-AC-3 | 5.1 | 0.35 | 0.31 | 0.42 | 0.38 |
| `dee-ac3-51`, AC-3 | 5.1 | 0.32 | 0.32 | 0.42 | 0.42 |
| `51-ecpl` | 5.1 | 0.58 | 0.48 | | |
| JOC, 2 objects | 7.1.4 | | | 0.98 | **0.95** |
| JOC, 3 objects | 7.1.4 | | | 1.13 | **0.98** |
| `demo`, 4 objects | 7.1.4 | 1.11 | 0.92 | 1.26 | **1.07** |
| `objects-mdct`, 5 objects | 7.1.4 | 1.20 | **1.02** | 1.39 | **1.14** |
| `height`, 6 objects | 7.1.4 | 1.41 | **1.15** | 1.57 | **1.35** |
| `514-joc-dee`, 12 objects | 7.1.4 | 2.57 | **1.95** | | |

The number of objects is the number that `forge probe` reports, and it includes the LFE. The bold results are too slow, or they had underruns. On Sendspin, 2 objects had 113 underruns and 3 objects had 370. At 2.0, the JOC streams take 0.29 to 0.36 on Sendspin, because the player does not reconstruct the objects.

These methods make the player fast:

- **The decoder does not clear the memory that it writes later.** Only the unused bins are cleared (`clear_unwritten` in `eac3_decoder.cpp`).
- **The player keeps its decoder.** `FrameDecoder::reset()` and `Eac3Decoder::reset()` prepare the decoder for a new track. The buffers stay allocated.
- **JOC runs in single precision.** The QMF banks `dsp::QmfAnalysisF` and `dsp::QmfSynthesisF` are `float`. They agree with the `double` banks to 140 dB (`test_joc_single.cpp`).
- **The second core does part of the work.** The `decode-lane` task does the inverse transforms, the QMF analysis of the bed, the JOC objects and part of the enhanced coupling. The PCM is the same on one core and on two (`libs/ac3/tests/decoder/test_lanes.cpp`).

`CONFIG_ICLFORGE_EXAMPLE_DECODE_LANE` sets the use of the second core. It is on by default only on a part with PSRAM. The task has a stack of 12 KB in internal RAM, or in PSRAM when the decode stack is there. In the PSRAM it has 16 KB, or 24 KB for the Sendspin player of an image with AC-4. It also uses 23 KB of PSRAM for enhanced coupling. CI runs it in one shape (`sdkconfig.ci-lane`).

**These streams are too slow:** enhanced coupling at 7.1.4, and objects on a 7.1.4 layout. The two cores read the same PSRAM through the same cache. One object takes 3.1 ms to 3.7 ms of a frame here, and 1.0 ms to 1.4 ms on the P4.

The limit of the [ESP32-C6](esp32-c6.md) is its memory, and not its speed.

## AC-4

The component has an AC-4 decoder (`CONFIG_ICLFORGE_AC4`), in `float`. The release image of the S3 has it. The PCM of each stream agrees with the host and with the P4, on QEMU and on the board. On this part, the state of the decoder is in PSRAM.

### Where its memory goes

The decoder does not fit in internal RAM together with Wi-Fi. These are the largest heaps in the probe, which has 347,051 bytes free in internal RAM:

| Fixtures | Largest heap |
|---|---:|
| 2.0 | 286,365 to 418,110 |
| 5.1 | 696,375 to 859,616 |
| 5.1.4 | 1,494,319 |

ESP-IDF puts an allocation below `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` in internal RAM, and a larger one in PSRAM. The decoder makes many blocks of 8 KB to 16 KB, so this limit is important. The next table gives the internal RAM that each fixture used on QEMU, for four limits. It is from a version of the decoder that used more memory.

| Fixture | 16,384 | 4,096 | 512 | 0 |
|---|---:|---:|---:|---:|
| `ac4_20_music`, 2.0 | 247,608 | 29,588 | 3,188 | 0 |
| `ac4_20_acpl`, 2.0 A-CPL | 256,856 | 31,528 | 5,032 | 0 |
| `ac4_20_companding`, 2.0 | 263,756 | 43,728 | 4,468 | 0 |
| `ac4_51_music`, 5.1 | 340,188 | 67,844 | 12,012 | 0 |
| `ac4_51_acpl`, 5.1 A-CPL | 339,532 | 48,704 | 8,612 | 0 |
| `ac4_514_tones`, 5.1.4 | 340,840 | 108,452 | 14,140 | 0 |

At 16,384 bytes, 5.1 and wider streams use almost all of the internal RAM, and Wi-Fi cannot operate. At 512 bytes, the decoder uses only 3 KB to 14 KB there.

`CONFIG_ICLFORGE_AC4_INTERNAL_BELOW` is this limit, and it is 512 on the S3. The player sets it when an AC-4 play starts. At the end of the play, it sets the usual value again. The AC-4 probe uses the same limit (`firmware/baremetal/platform/esp32s3/sdkconfig.ac4`). On the P4, the option keeps the value of ESP-IDF.

The position of the memory does not change the PCM. CI keeps the internal RAM below 6,000 bytes at 2.0, 14,000 at 5.1 and 16,000 at 5.1.4.

### What stays in internal RAM, and why

| Item | Position |
|---|---|
| The stack of the decode task | In internal RAM in the probe, which uses 18,448 to 21,568 bytes. In PSRAM in the Hearth sink ([The decode stack goes in PSRAM](#the-decode-stack-goes-in-psram)). |
| Allocations below 512 bytes | In internal RAM, 3 KB to 14 KB in total. |
| Data of the image | In internal RAM: 51,469 bytes of DIRAM in the AC-4 probe. The tables of the decoder stay in flash. |
| DMA buffers of the I2S sink | In internal RAM: 24 KB at 2.0 in 32-bit slots. The decoder does not use DMA. |
| Interrupts | No code of the decoder runs in an interrupt, or while the cache is off. |
| Buffers of the transforms and the QMF banks | In PSRAM, through the data cache. [The 512-byte limit stays](#the-512-byte-limit-stays) gives the cost. |

### Against the ESP32-P4

| Property | ESP32-S3 | [ESP32-P4](esp32-p4.md#ac-4) |
|---|---|---|
| PCM | Agrees with the host | Agrees with the host |
| CPU | Xtensa at 240 MHz | RISC-V at 360 MHz or 400 MHz |
| Cache for data | 64 KB in the release image | 128 KB of L2 |
| PSRAM | Octal, at 80 MHz | Hex, at 200 MHz |
| 2.0 | 0.40 and 0.50 | 0.15 and 0.21 |
| 5.1 | 0.94 to 1.41 | 0.42 to 0.73 |
| 5.1.4 | 2.13 to 2.61 | 1.01 to 1.21 |

The last three rows are the decode time as a fraction of the frame, with two cores. The P4 page gives the later results of the P4.

### On the board

The first runs on a board were on 2026-10-10, on an ESP32-S3 revision v0.2 with 8 MB of octal PSRAM and 16 MB of flash. The Hearth sink had Wi-Fi on, a null sink and the hash of the PCM on. Music streams from DEE came from a computer through HTTP. The method is the same as [on the P4](esp32-p4.md#how-it-was-measured).

- **The PCM is correct.** The hash of each of the twenty plays is equal to the hash on the P4 and on the host.
- **The default memory configuration is slow.** On one core, only 2.0 in SIMPLE mode was in real time (0.87). 5.1 took 2.1 to 3.2, and 5.1.4 took 4.4 to 5.6.
- **The first frame is the slowest.** It took 69 ms to 70 ms at 2.0, 141 ms to 184 ms at 5.1, and 249 ms to 299 ms at 5.1.4.

[Playback speed](#playback-speed) has the results with the release configuration.

#### The decode stack goes in PSRAM

With Wi-Fi and the Sendspin player on, no block of internal RAM was larger than 31,744 bytes. A 5.1 stream with A-CPL mode 3 uses 32,560 bytes of stack. For this reason, the decode task has a stack of 40,960 bytes in PSRAM.

The option is `CONFIG_ICLFORGE_EXAMPLE_DECODE_STACK_IN_PSRAM` (`PlayerConfig::decode_stack_in_psram`). It is on by default for an S3 image with AC-4 and PSRAM. A 2.0 A-SPX frame takes 4 % to 5 % longer, and 28 KB of internal RAM becomes free.

#### The 512-byte limit stays

Each cell gives the time of the decoder as a fraction of the frame, and the least internal RAM free during the play. The stack was in PSRAM. These times are from one core with the default memory configuration, on 2026-10-10.

| Stream | 512 | 2,048 | 4,096 | 8,192 | 16,384 |
|---|---|---|---|---|---|
| `20-music-192`, 2.0 SIMPLE | 0.88, 79.7 KB | 0.87, 60.3 KB | 0.87, 54.0 KB | 0.80, 1.6 KB | 0.85, 2.1 KB |
| `20-music-96`, 2.0 A-SPX | 1.09, 76.8 KB | 1.08, 54.4 KB | 1.08, 53.7 KB | 1.03, 4.9 KB | 1.06, 4.2 KB |
| `51-music-384`, 5.1 SIMPLE | 2.14, 78.2 KB | 2.17, 43.9 KB | 2.12, 38.6 KB | 2.02, 0.6 KB | 2.08, 1.0 KB |
| `51-music-96`, 5.1 A-CPL 3 | 3.24, 76.2 KB | 3.17, 44.4 KB | 3.18, 34.6 KB | 3.11, 1.4 KB | 3.13, 1.2 KB |
| `ims-music-64-2997`, 2.0 at 29.97 fps | 1.88, 75.5 KB | 1.87, 51.4 KB | 1.84, 43.2 KB | 1.82, 1.0 KB | 1.80, 0.4 KB |

A limit of 4,096 bytes makes a frame only 1 % to 2 % faster, and it uses 23 KB to 42 KB more internal RAM. A limit of 8,192 bytes or more leaves too little for Wi-Fi and lwIP. The PCM is the same at each limit.

#### What the board's timers leave

- **2.0 is in real time**, in SIMPLE mode and in A-SPX mode.
- **5.1 in SIMPLE mode is almost at the limit** (0.94), with no margin for Wi-Fi traffic.
- **The other 5.1 modes and 5.1.4 are too slow.** No single stage has most of the time, so one fast kernel would not correct this. The vector unit of the S3 is integer only, and the decoder uses `float`.

Hearth decodes the streams that the S3 cannot decode in real time, and sends PCM to the board.

### Playback speed

These are the results on the same board on 2026-10-10 and 2026-10-11, with Wi-Fi on and a null sink. Each play gave the same PCM hash as the host.

**The memory configuration.** The decoder reads its code and its tables from the flash through the caches. A faster path to that memory thus makes a large difference. The time is a fraction of the frame, on one core:

| Stream | DIO flash, 32-byte lines | QIO flash | QIO, 64-byte lines | QIO, 64-byte lines, 64 KB cache | All the settings |
|---|---:|---:|---:|---:|---:|
| `20-music-192`, 2.0 SIMPLE | 0.87 | 0.78 | 0.68 | 0.62 | 0.51 |
| `20-music-96`, 2.0 A-SPX | 1.09 | 0.92 | 0.81 | 0.72 | 0.61 |
| `51-music-384`, 5.1 SIMPLE | 2.13 | 1.85 | 1.60 | 1.46 | 1.30 |
| `51-music-96`, 5.1 A-CPL mode 3 | 3.24 | 2.87 | 2.55 | 2.34 | 2.16 |
| `514-music-768`, 5.1.4 S-CPL | 4.90 | 4.36 | 3.75 | 3.33 | 2.93 |
| `ims-music-64-2997`, 29.97 fps | 1.86 | 1.71 | 1.45 | 1.32 | 1.12 |
| E-AC-3 `714-walk`, 7.1.4 | 0.99 | 0.87 | 0.81 | 0.80 | 0.75 |

| Setting | File | Cost |
|---|---|---|
| QIO flash (`CONFIG_ESPTOOLPY_FLASHMODE_QIO`) | `sdkconfig.s3-fast` | The bootloader sets this mode, so the board needs one USB write with `idf.py flash`. A network update does not change the mode. |
| 64-byte lines (`CONFIG_ESP32S3_DATA_CACHE_LINE_64B`) | `sdkconfig.s3-fast` | None |
| Constants and code in PSRAM (`CONFIG_SPIRAM_RODATA`, `CONFIG_SPIRAM_FETCH_INSTRUCTIONS`) | `sdkconfig.s3-fast` | 2.3 MB of the 8 MB of PSRAM |
| 64 KB data cache (`CONFIG_ESP32S3_DATA_CACHE_64KB`) | `sdkconfig.s3-dcache` | 32 KB of the internal heap |

Put these files after `sdkconfig.psram` and `sdkconfig.ac4`, with `sdkconfig.s3-dcache` last. The S3 release image has them all. The 64 KB cache helps AC-4, but it has almost no effect on AC-3 and E-AC-3.

**The second core.** The transforms, the QMF banks, A-SPX, A-CPL and the output of each channel run on the two cores. `CONFIG_ICLFORGE_EXAMPLE_AC4_PARALLEL` sets this, and `sdkconfig.ac4` has it on. For one play, add `?parallel=off` or `?parallel=on` to the location. The two cores use the same caches and the same bus, so the decoder does not become two times as fast.

[The next frame's syntax on the second core](#the-next-frames-syntax-on-the-second-core) has the results of the twenty plays.

#### A-CPL's interpolation in single precision

The `float` decoder calculates Pseudocode 109 in single precision. On this part, each `double` operation is a call to software. With the release settings, a 5.1 frame with A-CPL mode 3 went from 1.57 to 1.44 of its length. The other nineteen plays changed by 3 % or less. [The P4 page](esp32-p4.md#a-cpls-interpolation-in-single-precision) describes the change and its hashes.

#### The next frame's syntax on the second core

`Decoder::decode(frame, next)` reads the syntax of the next frame on the second core while the first core reconstructs this frame. [The P4 page](esp32-p4.md#the-next-frames-syntax-on-the-second-core) describes it.

These are the results of 2026-10-11 with `sdkconfig.s3-fast` and `sdkconfig.s3-dcache`:

| Stream | Codec mode | To | One core | Two cores | µs for each frame | Worst frame, ms |
|---|---|---|---:|---:|---:|---:|
| `20-music-192` | SIMPLE | 2.0 | 0.51 | 0.40 | 16,909 | 39 |
| `20-music-96` | A-SPX | 2.0 | 0.61 | 0.50 | 21,378 | 40 |
| `51-music-384` | SIMPLE | 2.0 | 1.29 | 0.94 | 39,938 | 68 |
| `51-music-384` | SIMPLE | 5.1 | 1.30 | 0.94 | 40,201 | 73 |
| `51-music-192` | A-SPX | 2.0 | 1.45 | 1.14 | 48,708 | 70 |
| `51-music-192` | A-SPX | 5.1 | 1.60 | 1.23 | 52,362 | 74 |
| `51-music-128` | A-SPX, A-CPL 2 | 2.0 | 1.58 | 1.25 | 53,416 | 66 |
| `51-music-128` | A-SPX, A-CPL 2 | 5.1 | 1.73 | 1.33 | 56,818 | 73 |
| `51-music-96` | A-SPX, A-CPL 3 | 2.0 | 1.73 | 1.33 | 56,608 | 73 |
| `51-music-96` | A-SPX, A-CPL 3 | 5.1 | 1.90 | 1.41 | 60,100 | 79 |
| `514-music-256` | A-SPX, A-CPL 2 | 2.0 | 2.89 | 2.29 | 97,511 | 118 |
| `514-music-256` | A-SPX, A-CPL 2 | 5.1.4 | 3.36 | 2.61 | 111,540 | 136 |
| `514-music-512` | A-SPX, S-CPL | 2.0 | 2.84 | 2.24 | 95,780 | 125 |
| `514-music-512` | A-SPX, S-CPL | 5.1.4 | 3.31 | 2.56 | 109,086 | 150 |
| `514-music-768` | S-CPL | 2.0 | 2.48 | 1.80 | 76,963 | 129 |
| `514-music-768` | S-CPL | 5.1.4 | 2.94 | 2.13 | 90,939 | 156 |
| `ims-music-64-23976` | A-SPX, 23.976 fps | 2.0 | 1.09 | 0.87 | 36,135 | 502 |
| `ims-music-64-24` | A-SPX, 24 fps | 2.0 | 0.92 | 0.69 | 28,710 | 490 |
| `ims-music-64-25` | A-SPX, 25 fps | 2.0 | 0.92 | 0.67 | 26,884 | 46 |
| `ims-music-64-2997` | A-SPX, 29.97 fps | 2.0 | 1.12 | 0.86 | 28,690 | 405 |

A later change removed the slow first frames of the 24 fps and 29.97 fps streams ([AC-4 from a server](#ac-4-from-a-server)).

### Running it

```bash
. $IDF_PATH/export.sh
tools/checks/run_esp32s3_probe.sh --ac4      # under QEMU, gated
cd firmware/baremetal/platform/esp32s3           # or on a board
idf.py -B build-ac4 -DSDKCONFIG=build-ac4/sdkconfig \
  "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.ac4;sdkconfig.hw" build
idf.py -B build-ac4 -p <PORT> flash monitor
```

The runner compares the hash of each fixture with its pin. It also examines the internal RAM, the largest heap, the allocations and the stack. Each fixture prints `<fixture>.esp32s3.internal_peak_bytes`, `psram_peak_bytes` and `first_frame_us`. For the Hearth sink, add `sdkconfig.ac4` to the overlays of the board ([the sink guide](../../hearth/sink-esp32-s3.md#build-and-flash)).

On a board with Wi-Fi, set the layout with `PUT /layout`. Then send `POST /play` with the address of the stream. At the end of the play, the `ac4.*` and `stream.*` lines give the results, and `GET /log` returns them.

A location can have these options for one play: `decoding=core`, `hash=off`, `parallel=off` and `below=<bytes>`. The last one is the limit for internal RAM.

### AC-4 from a server

A Sendspin group can send an AC-4 stream to the board without a decode. Each chunk has one sync frame, with the data type `ac4`. The release profile `s3-n16r8` lists this type, because it has the decoder and the 64 KB data cache.

The board gives these limits to the server:

| Limit | Value | Option |
|---|---|---|
| Coded channels | 2 | `CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_AC4_MAX_CODED_CHANNELS` |
| Frames each second | 25 | `CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_AC4_MAX_FRAME_RATE` |
| Objects | 0 | `CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_MAX_OBJECTS` |

If a stream is more than a limit, the server decodes it and sends PCM. If such a frame comes to the board, the decoder refuses it and writes a line on the console.

These are the results on Sendspin on 2026-10-12, from `hearth-testserver`. Each play was 20 s long. The board (S3b) used a null sink and two cores.

| Stream | Frame rate | × real time | Worst burst | Late | Underruns | Least internal RAM free |
|---|---:|---:|---:|---:|---:|---:|
| `ac4-stereo-64` (A-SPX) | 23.44 | 0.57 to 0.58 | 0.85 to 0.91 | 6 to 27 | 0 | 87 KB |
| `ac4-20-music-192` (SIMPLE) | 23.44 | 0.48 | 0.88 | 4 | 0 | 89 KB |
| `ac4-20-speech-128` | 23.44 | 0.59 | 0.88 | 8 | 0 | 87 KB |
| `ac4-ims-film-96-24` | 24 | 0.74 | 1.2 | 7 | 0 | 83 KB |
| `ac4-ims-music-128-25` | 25 | 0.76 | 1.3 | 4 | 0 | 83 KB |
| `ac4-ims-music-64-2997` | 29.97 | 0.97 | 1.7 | 3 | 0 and 39 | 85 KB |
| `ac4-51-music-128` | 23.44 | Refused: more than 2 channels | | | | |

A frame of the 24, 25 and 29.97 fps streams takes 30 ms to 33 ms. At 29.97 fps, no time is left for the Wi-Fi traffic. For this reason, the limit is 25 frames each second.

The tables for all the frame lengths in Table 186 are in the image. Thus the first frame at 24 and 29.97 fps takes 47 ms and 54 ms. Before, it took 0.41 s to 0.49 s.

**The start of a play, and a stall.** The first chunks of a play are late, because the board makes its decoder while the clock of the server runs. An AC-4 frame needs the frames before it, back to the last I-frame. If the player drops one late chunk, it loses all the audio up to the next I-frame.

For this reason, the player can decode a late chunk and discard its audio. The player compares the two methods for each late chunk, and it uses the method that loses less audio. The rule uses these quantities:

- `late` is how late the chunk is.
- `r` is the decode time of a chunk as a fraction of its length. It starts at 0.6 for each stream, and then follows the measured time.
- The player keeps the chunk when `late * r <= (1 - r) * 0.5 s`.

`lost_frames` in the `sendspin.stream=` line gives the frames that did not go to the sink. These are the results of three plays of each stream (S3b):

| Stream | Lost at the start, chunks dropped | Lost at the start, chunks kept |
|---|---|---|
| `ac4-stereo-64` | 0.98, 0.98, 0.90 s | 0.04, 0.00, 0.04 s |
| `ac4-20-music-192` | 0.98, 0.98, 0 s | 0.09, 0.00, 0.04 s |
| `ac4-ims-film-96-24` | 0.96, 0.96, 0.96 s | 0.42, 0.05, 0.63 s |
| `ac4-ims-music-128-25` | 0.96, 0.96, 0.96 s | 0.16, 0.92, 0.36 s |

`hearth-testserver --stall-after 5 --stall-ms N` simulates a stall. The server sends about 1.85 s of audio before the play time, so a shorter stall has no effect. These are the results for `ac4-20-music-192`:

| Stall | Lost, chunks dropped | Lost, chunks kept | Late chunks, chunks kept |
|---|---|---|---|
| 2.2 s | 1.62, 2.60 s | 1.02, 0.55 s | 24 and 13, all kept |
| 2.6 s | 2.60 s | 1.83 s | 43, 29 kept |
| 3.2 s | 1.62, 2.60 s | 2.09 s | 49, 11 kept |

The plays that kept chunks had 0 to 3 underruns. The plays that dropped them had 0 or 1. There is no recorded run of this rule with a longer stall.

## TrueHD

The TrueHD decoder of `libs/truehd` is behind `CONFIG_ICLFORGE_TRUEHD`. The S3 image of the Hearth sink has it, for 2.0. `firmware/truehd-probe` decodes eight fixtures on a board and compares each with the PCM hash of the strict decode of FFmpeg. All the fixtures agreed.

The results are from one run of each configuration on one board, in DIO flash mode, without Wi-Fi and I2S. The decoder had the change of draft PR #1815. The time is the decode time as a fraction of the length of the sound.

| Configuration of the probe | 5.1, 24 bit | 5.1, 16 bit | 2.0, 24 bit | 2.0 at 192 kHz | Least internal heap free |
|---|---:|---:|---:|---:|---:|
| `sdkconfig.s3` | 1.095 | 0.970 | 0.554 | 1.706 | 88,064 bytes |
| `sdkconfig.s3` and `sdkconfig.s3mem` | 0.931 | 0.823 | 0.432 | 1.573 | 32,952 bytes |

`sdkconfig.s3mem` has the memory settings of the Hearth sink, but not its flash mode. These are a 32 KB instruction cache, a 64 KB data cache with 64-byte lines, and the code and constants in PSRAM.

**5.1 is too slow in the sink.** A measurement build of the sink on 2026-11-11 gave these results with Wi-Fi, for one play of each stream:

| Stream | Time for a 20 ms chunk | × real time |
|---|---:|---:|
| 5.1, 24 bit | 23.9 ms | 1.20 |
| 5.1, 16 bit | 20.1 ms | 1.01 |
| 2.0 | 11.0 ms | 0.55 |

The S3 image lists `truehd`, and gives a limit of two coded channels (`CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_TRUEHD_MAX_CODED_CHANNELS`). The server sends the 2.0 presentation or PCM.

These facts limit the results of the probe:

- The mean time of a 5.1 unit is less than its sound of 833 µs, but the slowest unit took 1,106 µs. A player needs a ring to absorb it.
- The probe did not use Wi-Fi, which takes memory from the same internal heap.
- There is no recorded run in QIO mode.
- Without the change of PR #1815, the probe stopped in the first decode with the PSRAM settings. The cause is not known.

## What the port required from the library

**No large `thread_local` data.** FreeRTOS puts the thread-local data of a task in the stack of that task, for each task in the image. The enhanced coupling had 32 KB of such data. Thus the IPC task of ESP-IDF, with a stack of 1 KB, could not start. Now only a pointer is thread-local.

**`float` for the decoder.** The FPU is single-precision, and `double` coefficients also need two times the memory. `libs/ac3/variants/decode-scalar-{float32,float64}/` has `decode_scalar_t`. It is `float` in this profile and `double` in the other builds. Each build can select it with `-DICLFORGE_DECODE_SCALAR=float`.

The third value, `fixed`, is for a part without an FPU, such as the ESP32-C3 and the ESP32-C6. [Building](../../building.md#minimum-footprint-decoder-profile) describes it.

## Open work

- **Objects on Sendspin.** The S3 plays only the bed, because the objects are too slow ([Objects](#objects)).
- **Allocations in the decode loop.** The goal is zero, and a frame makes 1 to 27. To get to zero, the public types need members with a fixed capacity. The runner fails at more than 100.
- **A vector path for `float`.** The vector unit of the S3 is integer only, so `f32x4` becomes four scalar operations. The 128-bit load `EE.LDF.128.IP` could help, but GCC cannot use it well. It needs hand-written assembly code.
- **The search of the encoder.** The plan of the exponent runs and the bit allocation take the most time in E-AC-3 5.1 ([Encoding](#encoding)). The AHT is still `double`.

## Where to go next

- [ESP32-P4](esp32-p4.md): the same component on a faster part with more memory.
- [ESP32-C6](esp32-c6.md): the fixed-point tier on a board with Wi-Fi.
- [ESP32-C3](esp32-c3.md): the fixed-point tier on a part without an FPU.
- [ESPHome](esphome.md): the external component for ESPHome projects.
- [Cortex-M3 (QEMU reference)](cortex-m3.md): the first bare-metal target, without an FPU.
- [Bare metal overview](index.md): an introduction to the pages in this section.
