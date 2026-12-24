# Bare metal

This page is for a board with no operating system and some hundreds of kilobytes of RAM. The library builds for it as `iclforge::ac3_minimal`: one static archive with no exceptions, no RTTI and no direct-form transform tables.

The reference target is the `mps2-an385` machine of QEMU, with the `arm-none-eabi` compiler. It is a Cortex-M3 with no floating-point unit, so software does all floating-point operations. CI measures the profile on this target.

## Status

| | |
|---|---|
| AC-3 decode | Correct: mono, stereo, 5.1, and 5.1 folded to Lo/Ro stereo in line mode (§7.8). Each channel level agrees with `testdata/baremetal/fixture.hpp` |
| E-AC-3 decode | Correct: 5.1, 2/0 and 7.1.4, with AHT, spectral extension and §7.5.4 rematrixing. The folds of 5.1 and 7.1.4 to stereo, and 5.1 in line mode with dynrng words and dialnorm 24, are also correct |
| E-AC-3 §E3.5 enhanced coupling | Correct, with its own fixture |
| Atmos bed and objects | Correct. The decoder reconstructs the objects, and puts them onto 7.1.4 by their positions (`eac3_atmos_render`) |
| Fixed-point decode | `-DICLFORGE_DECODE_SCALAR=fixed` decodes all of the rows above with Q7.24 integers. The PCM is identical to the PCM of the x86 host and of an ESP32-C3 under QEMU (`testdata/fixed-probe-pcm-hashes.json`). It uses 0.33 of the instructions of the default build: `eac3.instructions_per_frame=4241000` against 12,942,000 |
| Encode | A separate profile, `ICLFORGE_MINIMAL_ENCODER`. Six rows cover 5.1 and 2/0 with each encoder, and 2/0 with the E-AC-3 tools. Each result agrees with `encode_fixture.hpp`. The image has 226,780 bytes, the peak is 158,911 bytes, and a frame takes 9.1 M to 48.2 M instructions ([Building](../../building.md#what-the-encode-direction-costs)) |
| AC-4 decode | A third probe, `run_baremetal_probe.sh --ac4`, decodes six streams. The PCM is identical to the PCM of the x86-64 host ([The AC-4 probe](#the-ac-4-probe)) |
| Image size | 355,709 bytes: 293,092 `.text`, 400 `.data`, 62,217 `.bss` |
| Peak heap | 195,025 bytes with objects on 7.1.4 (`eac3_atmos_render`), 194,655 with reconstructed objects, 173,794 for 7.1.4 folded to stereo, and 167,386 for 7.1.4 as coded |
| Heap after the end | 12 bytes, for one `__cxa_thread_atexit` record |
| Allocations for each frame | 1 to 27 ([the footprint table](../../performance-trend.md#minimum-footprint-decoder)) |
| Audio output | None. The probe decodes its fixtures and prints the levels |
| Hardware | No recorded run on a board |
| CI | `build-footprint` in `.github/workflows/_build.yml`, each night and after a merge that changes the ESP32 code ([lane table](../../ci-lanes.md#lane-table), [CI for many agents](../../ci-agentic.md#the-tiers)). A pull request does not run it |

Decode and encode are separate builds. If you ask for the two of them, configure stops, because they do not fit in memory together.

## Building and running it

```bash
# Cross-compile for arm-none-eabi and run the probe on QEMU
tools/checks/run_baremetal_probe.sh

# The same profile natively, no emulator
tools/checks/run_baremetal_probe.sh --host

# Instructions per frame under QEMU -icount, deterministic and gated
tools/checks/run_baremetal_probe.sh --icount

# The AC-4 decoder's probe, in its own build: the same three ways
tools/checks/run_baremetal_probe.sh --ac4
tools/checks/run_baremetal_probe.sh --ac4 --host
tools/checks/run_baremetal_probe.sh --ac4 --icount
```

**`--icount` counts instructions.** QEMU does not give cycle times. With `-icount shift=0`, the clock of the guest moves one nanosecond for each instruction, and the probe reads the 25 MHz timer (`ICLFORGE_BAREMETAL_CLOCK=timer`). Thus each microsecond in the output is a thousand Thumb-2 instructions. The result is the same on each host and in each run, and CI compares it with a limit.

`--stage-timers` counts the instructions of each stage. Instructions are not cycles, so this is not a speed on a true part.

The scripts use these presets, which you can also use directly:

- `config-arm-none-eabi-minimal` and `build-arm-none-eabi-minimal`
- `config-linux-gcc-minimal` or `config-linux-llvm-minimal` for the host. `--host` uses the GCC preset.
- The same names with `-ac4` after `minimal` for the AC-4 probe, but not for LLVM.

Only GCC and Clang can build the profile. [Building from source](../../building.md#minimum-footprint-decoder-profile) shows what the profile changes. [The footprint table](../../performance-trend.md#minimum-footprint-decoder) has the measurements.

## What you give up

The profile replaces the usual contents of `libs/ac3`. If a component that needs the full library is on, configure stops with a list.

| Not compiled | Result |
|---|---|
| With `ICLFORGE_MINIMAL_DECODER`: the encoder, the container writers, WAV files, the analysis and QC functions, and the object encoder | Decode only. `libs/ac3/minimal.cmake` lists the compiled files, with a reason for each. `ICLFORGE_MINIMAL_ENCODER` is the opposite profile |
| The direct-form transform tables | 1,900,544 bytes of `.bss` are not in the image. `DecoderConfig::fast_imdct = false` gives `DecodeError::kNoReferenceTransform` |

## The probe

| Program | Function |
|---|---|
| `firmware/baremetal/probe.cpp` | Decodes six frames of each of fourteen fixtures, and compares each channel level with `testdata/baremetal/fixture.hpp` |
| `encode_probe.cpp` | Compares a byte count and an FNV-1a hash with `encode_fixture.hpp` |
| `ac4_probe.cpp` | Decodes six AC-4 streams with `Decoder::decode_by_block`, and measures the stack |

Each program prints `key=value` lines. The script compares them with limits: levels, image size, peak heap, retained bytes and allocations.

The probes are not unit tests, because the profile needs `ICLFORGE_BUILD_TESTS=OFF`. They answer three questions:

- Does the archive link alone?
- Does it give the correct audio on a 32-bit part?
- What does it cost?

The fixtures do not follow a change of the encoder automatically, and no test shows that they are old. To make them again, use these commands:

- `python tools/generators/gen_baremetal_fixture.py --forge <path>`
- `python tools/generators/gen_baremetal_ac4_fixture.py --forge <path>`

### The AC-4 probe

The probe decodes six streams (`firmware/baremetal/ac4_fixture.hpp`), with two to four frames each, at 48 kHz and 2,048 samples for each frame. Four come from the Dolby encoder (DEE), and the two A-CPL streams are constructed.

These figures are for `float`, with GCC 14.2.1, `-Os` and QEMU 10.2.1, on 2026-10-02:

| Fixture | Frames | Instructions a frame | Peak heap | Allocations a frame, steady | Stack |
|---|---:|---:|---:|---:|---:|
| `ac4_20_music`, 2.0 | 3 | 54,766,000 | 413,611 | 56 | 16,580 |
| `ac4_20_acpl`, 2.0 A-CPL | 4 | 57,284,000 | 601,504 | 50 | 19,480 |
| `ac4_51_music`, 5.1 | 3 | 116,737,000 | 946,390 | 147 | 19,480 |
| `ac4_51_acpl`, 5.1 A-CPL | 4 | 122,882,000 | 1,147,590 | 84 | 19,480 |
| `ac4_514_tones`, 5.1.4 | 2 | 206,264,000 | 1,800,312 | 203 | 19,480 |
| `ac4_20_companding`, 2.0 with companding | 3 | 58,818,000 | 462,435 | 73 | 19,480 |

A later change made the peaks and the instruction counts smaller, and the image larger. [The performance trend](../../performance-trend.md#the-ac-4-decoder) has the current table.

**Limits.** The script keeps each column below a limit that is about 10 % higher than the figure. The limits are `ICOUNT_CEILING_AC4` in `tools/checks/run_baremetal_probe.sh`, and `testdata/ac4-probe-ceilings.json`. No heap remains after the decoders stop.

**PCM.** The hash of each fixture is the same on this leg, on the x86-64 host and on an ESP32-P4 board (`testdata/ac4-probe-pcm-hashes.json`, [ESP32-P4](esp32-p4.md#float-output-on-the-host-the-cortex-m3-leg-and-the-board)). The [P4 page](esp32-p4.md#what-it-decodes-in-real-time) has the times on a part with an FPU.

**Fixed-point tier** (`--ac4 --scalar=fixed`). The six fixtures take 6.7 M to 43.0 M instructions for each frame, which is 0.27 to 0.30 of the `float` tier. The hashes are the same on this leg, on the x86-64 host and on RV32IMC (`testdata/ac4-fixed-probe-pcm-hashes.json`). There is no recorded complete AC-4 decode on a board in this tier.

## Porting to another part

Two items are specific to a target, and they are in `firmware/baremetal/platform/`:

- a stub for the thread pointer (`baremetal/tls.cpp`)
- the linker script and the start code of the board.

No code in the library depends on the target.

Floating-point hardware decides if a part is suitable. Without an FPU, software does each `double` operation. In this profile `decode_scalar_t` is `float`, because the FPUs of small parts are single precision. The [ESP32-C3 page](esp32-c3.md) compares the parts of one company.
