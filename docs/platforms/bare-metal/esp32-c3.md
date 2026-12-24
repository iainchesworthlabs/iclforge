# ESP32-C3

The ESP32-C3 has one RISC-V core at 160 MHz and **no floating-point unit**. `iclforge::ac3_minimal` decodes here in the fixed-point tier (`-DICLFORGE_DECODE_SCALAR=fixed`, Q7.24 integers with an exponent for each block). It uses the same component as the [ESP32-S3](esp32-s3.md), `firmware/esp-idf/iclforge/`.

## Status

| | |
|---|---|
| Decode | **Correct under QEMU.** CI runs the probe `firmware/baremetal/platform/esp32c3/` on `qemu-riscv32`. Twelve of the fourteen fixtures decode, with PCM that is **identical to the PCM of the x86 host and of the Cortex-M3 leg** (`testdata/fixed-probe-pcm-hashes.json`) |
| Memory | The highest peak is 195,505 bytes of heap (`eac3_atmos_render`). The part has 246,332 bytes free, and the largest block is 114,688. The probe does not run the two 7.1.4 fixtures, because of a limit of 230,000 bytes. They now use 174,850 and 181,258 bytes on the Cortex-M3 leg, but there is no recorded run on this part |
| Speed | **No recorded measurement on a board.** QEMU does not give cycle times. The [ESP32-C6](esp32-c6.md) has a similar core and the same tier. It takes 0.64 of real time for AC-3 5.1 and 0.75 for E-AC-3 5.1, without a network. The [performance trend](../../performance-trend.md#instructions-per-frame-fixed-point-tier) has the instruction counts |
| Encode | Not tested. The two encoders use floating point, which is slow on this part |
| AC-4 | Builds in the fixed-point tier (`CONFIG_ICLFORGE_AC4`, 1,158,768 bytes for an image with only the decoder), but does not fit. The decoder needs 286,365 bytes for 2.0, and the part has 249,180 free. A manual run on the `virt` board of QEMU, with the same instruction set, gave the correct PCM |
| Hardware | No recorded run on a board |
| CI | `build-esp32c3` in `.github/workflows/_build.yml`, each night and after a merge that changes the ESP32 code ([lane table](../../ci-lanes.md#lane-table), [CI for many agents](../../ci-agentic.md#the-tiers)) |

## Why this part, and not another ESP32 variant

Floating-point hardware, not RAM, decides if a part is suitable. Espressif measured a single-precision cosine at about 2,377 cycles on an ESP32-C3, and at 121 cycles on an ESP32-S3 ([Floating-Point Units on Espressif SoCs](https://developer.espressif.com/blog/2025/10/cores_with_fpu/)).

| Part | Usable RAM | Clock | FPU | Vector unit | Suitable |
|---|---|---|---|---|---|
| **ESP32-S3** | 341,760 DIRAM | 240 MHz | single | PIE, integers only; 128-bit float load and store | **Yes**, [the primary target](esp32-s3.md) |
| **ESP32-P4** | 768 KB L2MEM | 400 MHz (360 on v1.x silicon) | single | PIE, integers only; no wide float load | **Yes**, as the fastest sink module, but not in the place of the S3. Wi-Fi comes from the C6 on the board ([ESP32-P4](esp32-p4.md)) |
| ESP32 (LX6) | ~320 KB | 240 MHz | single | none | Possible, but slower |
| ESP32-S2 | 320 KB | 240 MHz | **none** | none | No |
| **ESP32-C3**/C6/C61 | 400/512/320+PSRAM KB | 160 MHz | **none** | none | **Yes, in the fixed-point tier**: this page and [ESP32-C6](esp32-c6.md). The C61 is a proposal, with no board |

Each FPU in this family is single precision, so `double` is slow on all parts. For this reason, the decoder has a type for its numbers, `decode_scalar_t`.

### Why not the ESP32-P4

On 2026-09-08, the project decided not to **replace** the ESP32-S3 with the P4 in the Wi-Fi Sendspin sink. These were the reasons:

- **Its vector unit has no floating point.** The P4 is `RV32IMAFC` with the `Xhwlp` and `Xesppie` extensions of Espressif. The instructions use only 8-bit, 16-bit and 32-bit integers.
- **It has no radio.** It needs an ESP32-C6 or -H2 next to it, or Ethernet.
- **The S3 is sufficient.** It decodes each AC-3 and E-AC-3 fixture in real time.

The P4 has 1.67 times the cycles for each frame, a wider TDM output (16 slots of 32 bits), and more internal RAM.

**Since 2026-09-21, the P4 is an additional module** in a family of sinks that share one circuit board with two ES9080 DACs:

| Module | Level | Aim | Status |
|---|---|---|---|
| C6 | OK | 2.0. No PSRAM | Available |
| C61 | Good | 5.1, with PSRAM | Proposal, no board |
| S3 | Better | Up to 7.1.4 without enhanced coupling, at 16 bits | Available |
| P4 | Best | Up to 9.1.6 with all tools, at 32 bits | [Measured](esp32-p4.md). `hearth_sink` plays a Sendspin stream over Wi-Fi through the C6 |

## Building

The project uses the component `firmware/esp-idf/iclforge/` with `EXTRA_COMPONENT_DIRS`, as in [The ESP-IDF component](esp32-s3.md#the-esp-idf-component). `firmware/baremetal/platform/esp32c3/` is the probe:

```bash
. $IDF_PATH/export.sh
python "$IDF_PATH/tools/idf_tools.py" install qemu-riscv32   # once
cd firmware/baremetal/platform/esp32c3
idf.py set-target esp32c3
idf.py build                                  # -DICLFORGE_DECODE_SCALAR=fixed by default
idf.py qemu
```

`tools/checks/run_esp32c3_probe.sh` runs the probe in CI. It compares the PCM hashes of each fixture with `testdata/fixed-probe-pcm-hashes.json`. The arithmetic uses integers, so the hashes are the same on all architectures. `--scalar=float` builds the tier of the S3 for a comparison.

If a project does not set `ICLFORGE_DECODE_SCALAR`, the component selects the tier for the part. A part with no FPU gets `fixed`.

## Where to go next

- [ESP32-S3](esp32-s3.md) is the primary target, with results from a board.
- [ESP32-C6](esp32-c6.md) has the same tier on a board, with and without Wi-Fi.
- [Cortex-M3 (QEMU reference)](cortex-m3.md) is the reference leg of the fixed-point tier.
- [Bare metal overview](index.md) shows how the pages in this section relate.
