# ESP32-C6

The ESP32-C6 has one RISC-V core at 160 MHz (RV32IMAC) and no floating-point unit. Its 512 KB of SRAM is shared with Wi-Fi 6, Bluetooth LE and 802.15.4. ESP-IDF does not support PSRAM on this part. The decoder uses the fixed-point tier, from the same component as the [ESP32-C3](esp32-c3.md).

The measurements on this page come from a board on 2026-09-15, without a network and with Wi-Fi and a TCP stream in use. The I2S figures are from 2026-09-16.

The decoder uses less memory now. In CI, the highest peak of the fourteen fixtures is 195,505 bytes. The two 7.1.4 fixtures use 174,850 and 181,258 bytes, where the tables below have 227,662 and 234,070. There is no recorded new measurement on this part.

## Status

| | |
|---|---|
| Decode | Correct for all fourteen fixtures. The PCM is identical to the PCM of the x86-64 host, the Cortex-M3 leg and the ESP32-C3 leg (`testdata/fixed-probe-pcm-hashes.json`) |
| Real time, no network | AC-3 5.1 (0.64), E-AC-3 5.1 with AHT, spectral extension and coupling (0.75), an Atmos bed (0.59), E-AC-3 7.1 (0.87), and all stereo and mono rows. The other rows are too slow |
| Real time, with Wi-Fi and a stream | AC-3 5.1 (0.82), E-AC-3 5.1 with the same tools (0.96) and an Atmos bed (0.71). E-AC-3 5.1 at 192 kbit/s (0.64), and stereo and mono (0.17 to 0.41), are also in real time. E-AC-3 7.1 (1.09) and the other rows are too slow |
| Memory, no network | Each fixture fits. 383,416 bytes are free, and the largest peak is 234,070 |
| Memory, with Wi-Fi and a stream | About 236,000 bytes are free. All fixtures fit, other than 7.1.4 (227,662), which needs one large block. With the Wi-Fi code in flash, 7.1.4 also fits, but the decode is slower |
| Encode | Correct, but too slow for real time: 2.14 for AC-3 2/0, and 2.99 to 12.00 for the other rows. The two encoders use floating point, and this part has no FPU ([Encode time](#encode-time)) |
| AC-4 | Builds (`CONFIG_ICLFORGE_AC4`), but does not fit beside Wi-Fi. The player refuses it ([AC-4](#ac-4)) |
| QEMU | Does not emulate this part ([QEMU](#qemu)) |
| CI | Builds the component, this probe and `hearth_sink` (4 MB and 16 MB flash), and runs none of them. The jobs run each night, and after a merge that changes the ESP32 code ([lane table](../../ci-lanes.md#lane-table), [CI for many agents](../../ci-agentic.md#the-tiers)) |

On this page, a number such as 0.64 is the decode time divided by the frame time (32 ms). A number above 1 is too slow for real time.

## What the part carries

These figures are for the fixed-point tier, with Wi-Fi and a TCP stream of 1,536 kbit/s:

| Stream | Real time | Fits in memory |
|---|---|---|
| AC-3 2/0 and 1/0 | Yes: 0.28 and 0.17 | Yes: 49,328 and 47,608 bytes of peak |
| E-AC-3 2/0 | Yes: 0.41 | Yes: 108,094 |
| AC-3 5.1 | Yes: 0.82. Folded to stereo, no: 1.25 | Yes: 56,685 |
| E-AC-3 5.1 | Yes: 0.96 with AHT, spectral extension and coupling, 0.71 for an Atmos bed, 0.64 at 192 kbit/s. No with enhanced coupling (2.09), in line mode (1.38) or folded to stereo (1.92) | Yes: 164,066, 121,139 and 120,978 |
| E-AC-3 7.1 | No: 1.09 at 288 kbit/s with no Annex E tools | Yes: 152,926 |
| E-AC-3 7.1.4 | No: 1.88 without a network | No with the default Wi-Fi configuration. Yes with [the Wi-Fi code in flash](#wifis-code-kept-in-flash) |
| Atmos objects, reconstructed or on 7.1.4 | No: 6.52 and 6.71 | Yes, with a minimum of 18,152 bytes free |

In the float tier with the network, only mono is in real time (0.52).

### 2/0, 5.1 and 7.1 from one generator

The probe has no 7.1 fixture. A copy of the probe decoded three streams from `firmware/hearth-sink/www/`. They have no Annex E tools and 32 access units each. The run measured time and heap, and did not check levels. The table has microseconds for each frame:

| Stream | No network | Wi-Fi and a stream | Peak heap |
|---|---:|---:|---:|
| `layout-20.ec3` 2/0, 192 kbit/s | 7,487 (0.23) | 9,872 (0.31) | 93,270 |
| `layout-51.ec3` 5.1, 192 kbit/s | 16,492 (0.52) | 20,322 (0.64) | 120,978 |
| `layout-71.ec3` 7.1, 288 kbit/s | 27,816 (0.87) | 34,755 (1.09) | 152,926 |

## Measured, on a board

| | |
|---|---|
| Board | ESP32-C6, QFN40, chip revision v0.2, 16 MB of flash (DIO, 80 MHz) |
| Tools | ESP-IDF v6.1, GCC esp-15.2.0_20251204 |
| Options | `-Os`, with `-O2` for the important decoder files (`ICLFORGE_MINIMAL_HOT_O2`, the default) |
| Other | Task watchdog off, 160 MHz |

The probe decodes six frames of each fixture. The time does not include the level and hash checks.

### Decode time

The table has microseconds for each frame, and the fraction of the 32,000 microseconds of a frame. Without a network, two runs agreed to 3 microseconds. With Wi-Fi, three runs were different by up to 16 %, and the table has the slowest run.

| Fixture | Fixed | Fixed, Wi-Fi | Float | Float, Wi-Fi |
|---|---:|---:|---:|---:|
| `ac3` 5.1 | 20,500 (0.64) | 26,164 (0.82) | 83,324 (2.60) | 100,056 (3.13) |
| `ac3_fold` 5.1 to Lo/Ro | 33,002 (1.03) | 40,100 (1.25) | 87,152 (2.72) | 104,083 (3.25) |
| `ac3_stereo` 2/0 | 6,436 (0.20) | 8,822 (0.28) | 28,631 (0.89) | 34,454 (1.08) |
| `ac3_mono` 1/0 | 3,486 (0.11) | 5,332 (0.17) | 13,389 (0.42) | 16,518 (0.52) |
| `eac3` 5.1, AHT, spectral extension, coupling | 23,941 (0.75) | 30,613 (0.96) | 105,618 (3.30) | 122,993 (3.84) |
| `eac3_ecpl` 5.1, enhanced coupling | 54,629 (1.71) | 67,036 (2.09) | 231,125 (7.22) | 270,525 (8.45) |
| `eac3_atmos_bed` 5.1 bed | 18,970 (0.59) | 22,674 (0.71) | 73,246 (2.29) | 86,377 (2.70) |
| `eac3_atmos_objects` | 178,686 (5.58) | 208,748 (6.52) | 223,255 (6.98) | 258,915 (8.09) |
| `eac3_stereo` 2/0 | 10,193 (0.32) | 13,133 (0.41) | 40,417 (1.26) | 48,418 (1.51) |
| `eac3_714` 7.1.4 | 60,240 (1.88) | not run | 275,780 (8.62) | not run |
| `eac3_fold` 5.1 to Lo/Ro | 51,902 (1.62) | 61,512 (1.92) | 117,682 (3.68) | 136,404 (4.26) |
| `eac3_714_fold` 7.1.4 to Lo/Ro | 103,183 (3.22) | not run | 294,249 (9.20) | not run |
| `eac3_line` 5.1, line mode | 36,650 (1.15) | 44,294 (1.38) | 111,316 (3.48) | 131,286 (4.10) |
| `eac3_atmos_render` onto 7.1.4 | 184,477 (5.76) | 214,565 (6.71) | 231,213 (7.23) | 269,475 (8.42) |

"Not run" is a fixture above the heap limit of the Wi-Fi build (`ICLFORGE_PROBE_HEAP_BUDGET_BYTES`, 215,000).

The fixed-point tier is 2.3 to 4.6 times faster than float. For the two rows with objects it is 1.25 times faster, because the JOC transform is always float. With the network, the fixed-point decode takes 16 % to 53 % longer.

### Encode time

The encoder probe has six rows ([ESP32-S3](esp32-s3.md#encoding)). These are the results of 2026-12-31, with no network. Three runs gave the same times, and each output has the same bytes and hash as on the host:

| Row | ms for each frame | x real time | Largest heap |
|---|---:|---:|---:|
| `ac3_stereo` 2/0 | 68.5 | 2.14 | 52,831 |
| `eac3_stereo` 2/0 | 95.6 | 2.99 | 80,210 |
| `eac3_tools` 2/0, coupling, spectral extension and AHT | 148.9 | 4.65 | 143,321 |
| `ac3` 5.1 | 185.0 | 5.78 | 111,042 |
| `eac3` 5.1 | 241.6 | 7.55 | 158,935 |
| `eac3_ecpl` 2/0, enhanced coupling | 384.0 | 12.00 | 131,215 |

Enhanced coupling takes the longest on this part. On the ESP32-P4, which has an FPU, it takes less than the row with coupling, spectral extension and AHT. To measure this again, build `firmware/baremetal/platform/esp32c6` with `-DICLFORGE_ESP_PROFILE=encoder`.

### Where the time goes

This is the time of each stage in microseconds for each frame, in the fixed-point tier without a network (`-DICLFORGE_STAGE_TIMERS=ON`):

| Stage | `ac3` 5.1 | `ac3_stereo` | `eac3` 5.1 | `eac3_atmos_bed` | `eac3_stereo` |
|---|---:|---:|---:|---:|---:|
| IMDCT and overlap-add | 13,398 | 3,846 | 11,553 | 11,599 | 3,943 |
| AHT dequantisation and inverse | - | - | 4,434 | - | 1,680 |
| spectral extension | - | - | 4,096 | - | 1,641 |
| mantissa read and dequantisation | 2,550 | 1,272 | 500 | 2,916 | 415 |
| decoupling | 1,174 | 7 | - | - | - |
| bit allocation | 1,073 | 435 | 766 | 907 | 448 |
| exponents | 363 | 221 | 337 | 510 | 172 |
| everything else | 2,254 | 983 | 2,628 | 3,259 | 2,231 |
| total | 20,812 | 6,764 | 24,314 | 19,191 | 10,530 |

The transform and the overlap-add take 64 % of an AC-3 5.1 frame and 48 % of an E-AC-3 5.1 frame. The [ESP32-S3](esp32-s3.md#where-the-time-went) takes 4.8 ms and 3.4 ms for the same stage, with its FPU at 240 MHz.

### The fixed-point arithmetic on this core

A Q7.24 product on this core uses the two halves of a 64-bit multiply. The changes in the table made the arithmetic faster, and did not change the PCM of any fixture. The tests are `libs/ac3/tests/core/test_fixed32.cpp`, `libs/ac3/tests/core/test_mdct_fixed.cpp` and `libs/ac3/tests/decoder/test_block_norm.cpp`.

The figures are microseconds for each frame, without a network. Each row includes the rows above it:

| Change | `ac3` 5.1 | `eac3` 5.1 |
|---|---:|---:|
| The first build | 34,619 | 38,673 |
| Products of the IMDCT without the saturation test, which their values cannot need (`mdct_fixed.hpp`) | 27,981 | 32,331 |
| The overlap-add with 32 bits (`block_norm.hpp`) | 24,382 | 28,847 |
| The transform in IRAM | 24,088 | 28,894 |
| The float output made from the bits of the integer | 22,102 | 27,505 |
| One saturation test in the product of `Fixed32` (`fixed32.hpp`) | 21,713 | 26,257 |
| The scaling of `Fixed32` with 32 bits | 20,491 | 25,658 |
| The transform moved out of IRAM again | 20,531 | 25,838 |
| AHT and spectral extension without the saturation test, and with 32-bit divisions | 20,495 | 24,237 |
| A better start value for the integer square root | 20,499 | 23,941 |

The position of the code in flash changes a build by about 100 microseconds. The transform is not in IRAM, because the gain was small and the cost was 5,056 bytes of heap.

### Memory

All figures are bytes. The Wi-Fi column has the range of three runs.

| | No network | Wi-Fi and a stream |
|---|---:|---:|
| Free at boot | 383,416 | 295,104 |
| Free after the connection to the network | - | 241,432 to 241,636 |
| Free before the decode, with the stream | 383,416 | 236,080 to 236,580 |
| Largest block before the decode | 352,256 | 217,088 to 221,184 |
| Lowest free during the run | 145,364 | 18,152 to 19,084 |
| Main task stack left of 32,768 | 10,520 | 10,512 |

The Wi-Fi image has 88,312 fewer bytes free at boot, because parts of the Wi-Fi code are in RAM. The connection uses about 53,500 bytes more, and the receive task uses 5,000 to 7,000.

This is the peak heap for each fixture. It is the same with and without the network:

| Fixture | Fixed | Float |
|---|---:|---:|
| `ac3` 5.1 | 56,685 | 56,421 |
| `ac3_fold` 5.1 to Lo/Ro | 58,733 | 58,469 |
| `ac3_stereo` 2/0 | 49,328 | 49,304 |
| `ac3_mono` 1/0 | 47,608 | 47,596 |
| `eac3` 5.1, AHT, spectral extension, coupling | 164,066 | 156,602 |
| `eac3_ecpl` 5.1, enhanced coupling | 153,593 | 153,113 |
| `eac3_atmos_bed` 5.1 bed | 121,139 | 120,659 |
| `eac3_atmos_objects` | 211,883 | 211,403 |
| `eac3_stereo` 2/0 | 108,094 | 105,518 |
| `eac3_714` 7.1.4 | 227,662 | 220,366 |
| `eac3_fold` 5.1 to Lo/Ro | 170,422 | 162,958 |
| `eac3_714_fold` 7.1.4 to Lo/Ro | 234,070 | 226,774 |
| `eac3_line` 5.1, line mode | 164,142 | 156,678 |
| `eac3_atmos_render` onto 7.1.4 | 212,253 | 211,773 |

### The network load

`CONFIG_ICLFORGE_PROBE_NETWORK_WIFI` (`firmware/baremetal/platform/esp32c6/main/net/wifi/`) gives the probe the load of a Sendspin player. It connects to the access point with modem sleep off, and listens on TCP port 4953. A task at priority 5 reads the data and discards it. The decoder runs at priority 1, and starts after the first 32,768 bytes.

A host sent 1,536 kbit/s, the rate of 48 kHz 16-bit stereo PCM. The part received 1,500 to 1,537 kbit/s during the decode. The longest gap was 81 to 114 ms. The link was 802.11n on channel 1 at -61 dBm, not Wi-Fi 6.

### The buffers of the player

These are the buffers of the Hearth sink for a 2.0 layout. All are in internal RAM:

| Buffer | Bytes |
|---|---:|
| Ring | 65,536 |
| Two chunk buffers | 9,824 |
| Stack of the decode task | 24,576 |
| Block buffers for 2 slots and 2 outputs | 8,192 |
| I2S DMA queue | 12,672 |
| E-AC-3 decoder, 2/0 (host, fixed point, 64-bit pointers) | 46,738 |

The decoder uses the same memory for each frame. Thus the changes in the free heap during a play come from Wi-Fi and the network stack.

**The block buffers have the size of the layout in use.** Before, they had the size of the largest layout (16 slots and 8 outputs), which is 34,816 bytes. The new size gives 26,624 bytes back for 2.0, and 23,552 for 2.1. In 12 E-AC-3 plays each on a board (2026-12-24, with a ring of 49,152 bytes), the lowest free heap was 83.7 KB at 2.0 and 59.8 KB at 2.1. A change to 5.1 and back during a play left 51.6 KB. With the ring of 65,536 bytes and the larger TCP window, the figures are 49.6 KB, 17.7 KB and 33.2 KB. No play had a glitch. If there is no memory for a new layout, the board keeps the layout that it has.

**A layout with more than two channels needs a larger DMA queue.** The line then sends TDM with 8 slots. With 16-bit slots, the queue is 49,152 bytes, which is 36,864 more than for 2.0. With the old block buffers and a 2.1 layout, the lowest free heap in 12 E-AC-3 plays was 5.8 KB, and the median was 23.7 KB. If the board has two speakers, set its layout to 2.0.

### PCM from a server

If the board cannot decode a stream, Hearth sends PCM (`player@v1`). A server never has more unplayed audio with the board than the size of the ring. For the ring of 64 KB, that is 336 ms of 16-bit stereo from aiosendspin, which includes the 64 ms in the DMA queue. It is also 2.6 s of AC-3 at 192 kbit/s. If the link stops for longer, the listener hears a break.

These are the breaks in 12 plays of 15 s from aiosendspin 14 for each build (2026-12-24, 2.0, ring of 48 KB, -53 to -63 dBm). The bench changed the build after each four plays:

| Build | Plays with a break | Underruns | Audio left out |
|---|---:|---:|---:|
| Mailbox 6, window 5,760 (the defaults of lwIP) | 5 | 72 | 6.7 s |
| Mailbox 32, window 5,760 | 5 | 7 | 13.4 s |
| Mailbox 32, window 11,520 | 3 | 7 | 0.7 s |

- With a mailbox of 6, a play could break 7 to 38 times. A full mailbox refuses a segment, and the server sends it again after about 250 ms.
- The long breaks of 1 s and more came with pings of 0.4 to 1.7 s, so the link itself had stopped. No ring that fits can cover that.
- The third build had no ping over 60 ms, and lost up to 0.37 s in one break. The ring is thus larger now.
- With the ring of 64 KB, 3 of 12 plays of 60 s had a break, against 7 of 12 for the third build. In each of the three, a ping took 505 to 1,214 ms, so the link itself had stopped.

These older results are from one afternoon at -60 dBm, with `hearth-testserver --pcm --tone` and a 15 s tone. The quality of the link changed from minute to minute:

| Test | Result |
|---|---|
| Time of the player for 1,000 frames | 1.8 to 2.0 ms, which is 9 % of the core |
| Underruns in 15 s, 16-bit, 1,000 frames for each chunk, 15 runs | 10 to 65, median 22 |
| The same with 500 frames for each chunk, 6 runs | 1, 1, 2, 2, 9, 35 |
| The same with 24-bit samples, 666 frames for each chunk, 5 runs | 1, 1, 1, 4, 4 |
| 1,000 frames, with a larger TCP window and mailbox, 3 runs | 5, 7, 7. The lowest free heap changed from 96 KB to 75 KB |
| The CPU during a 320 ms gap | Idle for 70 to 90 ms of each 100 |
| Ping from a wired PC to the ESP32 boards | 2 ms minimum, 8 to 18 ms mean, 35 to 90 ms maximum |

**The cause is the link, not the CPU.** The player waits for the remaining part of a message. At that time, a larger window and a larger ring did not fit beside the decoder.

**The solution is a shorter chunk.** If the buffer of a sink holds less than one second, Hearth sends PCM in chunks of 10 ms or less.

aiosendspin, which Music Assistant uses, cuts PCM into 25 ms chunks and has no field for a board's
limit. A chunk of 16-bit stereo is 4,813 bytes with its header, so the board takes chunks of up to
4,864 bytes. It refused every one while the limit was 4,096. A 24-bit chunk is 7,213 bytes, which
would take 4.7 KB more of the heap that the coded paths need, so the board lists 16-bit PCM alone.

### Opus from a server

libopus 1.6.1 decoded 48 kHz stereo music in 20 ms packets, in fixed point, with Wi-Fi on. There were three sets of 200 packets:

| Item | 128 kbit/s | 64 kbit/s |
|---|---|---|
| Mean decode time for a packet | 7.5 to 7.8 ms, 37 to 38 % of the core | 6.4 to 7.2 ms, 32 to 36 % |
| Slowest packet | 11 ms (one of 600 took 51 ms) | 9.4 to 11.5 ms |
| Decoder state | 27,060 bytes of heap | the same |
| Stack | about 16.4 KB | the same |

The ring holds about 2.3 s of Opus at 128 kbit/s. The cost is 27 KB of heap, a 17 KB stack, and lossy audio.

**In a stream** (`CONFIG_ICLFORGE_SENDSPIN_OPUS`, `hearth-testserver --pcm --opus --tone`), three runs of 1,500 packets had no underruns and no late, dropped or invalid packets. The player used 11.8 ms for a packet, which is 59 % of the core. The lowest free heap was 51 KB, against 96 KB for PCM. PCM streams in the same minutes had 14 and 17 underruns.

### WiFi's code kept in flash

By default, ESP-IDF puts parts of the Wi-Fi code in RAM. These five options control it: `CONFIG_ESP_WIFI_IRAM_OPT`, `CONFIG_ESP_WIFI_EXTRA_IRAM_OPT`, `CONFIG_ESP_WIFI_RX_IRAM_OPT`, `CONFIG_ESP_WIFI_SLP_IRAM_OPT` and `CONFIG_ESP_PHY_IRAM_OPT`. This table compares the default with all five off:

| | Default | Options off |
|---|---:|---:|
| Code in RAM (`idf.py size`) | 93,190 | 44,804 |
| Free at boot | 295,104 | 343,968 |
| Free before the decode | 236,080 to 236,580 | 285,408 to 285,428 |
| Largest block before the decode | 217,088 to 221,184 | 262,144 to 270,336 |
| Lowest free during the run | 18,152 to 19,084 | 37,528 to 38,588 |
| `eac3_714` 7.1.4 | out of heap | 95,547 (2.99) |
| `eac3_714_fold` 7.1.4 to Lo/Ro | not run | 155,716 (4.87) |
| `ac3` 5.1 | 26,164 (0.82) | 34,871 (1.09) |
| `eac3` 5.1 | 30,613 (0.96) | 39,716 (1.24) |
| `eac3_atmos_bed` 5.1 bed | 22,674 (0.71) | 33,526 (1.05) |
| `ac3_stereo` 2/0 | 8,822 (0.28) | 14,978 (0.47) |
| `eac3_stereo` 2/0 | 13,133 (0.41) | 17,444 (0.55) |
| `ac3_mono` 1/0 | 5,332 (0.17) | 6,555 (0.20) |

With the options off, each fixture fits, and the stream still arrives at its full rate. But the decode is slower, and 5.1 is not in real time.

## I2S

The part has one I2S controller. ESP-IDF v6.1 permits 128 bits for each TDM frame (`I2S_LL_SLOT_FRAME_BIT_MAX`). Thus one line carries a maximum of eight 16-bit slots or four 32-bit slots.

A test opened each slot count from 2 to 16, and wrote one second of 48 kHz frames:

| Slot width | Accepted | Correct speed (999 ms) | Too fast (937 ms) |
|---|---|---|---|
| 16 bits | 2 to 8 slots | 2, 4, 6, 7 and 8 slots | 3 and 5 slots |
| 24 bits | 2 to 5 slots | 2 and 4 slots | 3 and 5 slots |
| 32 bits | 2 to 4 slots | 2, 3 and 4 slots | - |

With 3 or 5 slots, the driver divides the clock by an integer that is not exact, so the output is 6.7 % fast. **Use the full frame of 128 bits: eight 16-bit slots or four 32-bit slots.** Write zeros to the slots that you do not use. No DAC was connected for this test.

**Conversion.** The decoder gives planar `float` blocks, and `libs/device/include/iclforge/interleave.hpp` converts them to slots. If the part has no FPU (`CONFIG_SOC_CPU_HAS_FPU` is not set), the component makes the integers directly from the bits of the float. These are microseconds for each frame, with `-Os`:

| Work for each frame | In float | From the bits |
|---|---:|---:|
| Eight 16-bit slots (`interleave_16in16`) | 12,052 | 3,839 |
| Four 32-bit slots (`interleave_24in32`) | 5,197 | 1,428 |
| A stereo pair (`interleave_16`) | 2,879 | 770 |
| A float level meter on eight slots | 9,153 | - |

**A full play.** The streaming example played onto eight 16-bit slots from flash, without a network. These are microseconds for each frame of 32,000:

| Stream | Decode | Render | Sink | Total |
|---|---:|---:|---:|---:|
| 7.1 | 28,923 | 3,617 | 12,309 | 44,849 (1.40) |
| 5.1 | 17,131 | 2,762 | 11,982 | 31,875 (0.996) |

The 5.1 stream plays, with 24 of 1,536 writes that found an empty queue (16 ms in total). The 7.1 stream is too slow.

## AC-4

The fixed-point tier of the AC-4 decoder builds for this part with `CONFIG_ICLFORGE_AC4`. These figures come from the host and QEMU on 2026-10-03:

| | Fixed | Float |
|---|---:|---:|
| Image with only the AC-4 decoder (`idf.py size`, `-Os`) | 1,164,592 bytes | 942,464 bytes (an older build) |
| Static RAM | 48,560 bytes | - |
| Tables of the frame-rate converter, in flash | 196,464 bytes, Q1.30 | 196,464 bytes, `float` |
| Tables of the inverse transform, in flash | about 69 KB, Q7.24 | about 53 KB, `float` |

This is the memory of a decode, from the AC-4 probe on the Cortex-M3 leg:

| Fixture | Peak heap | Stack |
|---|---:|---:|
| `ac4_20_music` 2.0, A-SPX | 286,365 | 18,380 |
| `ac4_20_companding` 2.0, A-SPX with companding | 329,147 | 21,064 |
| `ac4_20_acpl` 2.0, A-CPL | 426,918 | 21,064 |
| `ac4_51_music` 5.1 | 704,311 | 21,064 |
| `ac4_51_acpl` 5.1, A-CPL | 868,424 | 21,064 |
| `ac4_514_tones` 5.1.4 | 1,502,903 | 21,064 |

With Wi-Fi, the part has about 236,000 bytes free, which is less than the smallest peak. Without a network it has 383,416, which is sufficient for 2.0 only. The PCM is identical to the PCM of the x86-64 host (`testdata/ac4-fixed-probe-pcm-hashes.json`).

### On the board

The board `hearth-db4c40` (16 MB of flash) ran `hearth_sink` with `sdkconfig.ac4` on 2026-10-10, with Wi-Fi on:

- **AC-4 does not fit.** A play starts with 117,328 bytes free. After the ring and the stack, 26,420 bytes remain, and a 2.0 stream needs 286,365.
- **The player refuses it.** Before it makes a decoder, it compares the free heap with 286,365 bytes. The play then fails with `why: "memory"`, and the board continues to run. A wider stream needs more memory than this limit.
- **There is no recorded decode time.** 2.0 can fit only without the network, and such a sink is not a product here.

Thus Hearth sends AC-4 programmes to a C6 sink as PCM. This is an accepted limit.

## QEMU

QEMU from ESP-IDF v6.1 emulates only the `esp32c3` of the RISC-V parts. `idf.py qemu` refuses this part with "QEMU is not supported for target esp32c6". CI builds for the part, and all figures come from a board.

## Building

`firmware/baremetal/platform/esp32c6/` is the probe:

```bash
. $IDF_PATH/export.sh
cd firmware/baremetal/platform/esp32c6
idf.py set-target esp32c6
idf.py build                                  # fixed-point tier, no network
idf.py -DICLFORGE_DECODE_SCALAR=float build   # the float tier
idf.py -p <PORT> flash monitor
```

For the Wi-Fi load, use `sdkconfig.wifi`. Put the credentials (`CONFIG_ICLFORGE_PROBE_WIFI_SSID` and `CONFIG_ICLFORGE_PROBE_WIFI_PASSWORD`) in a separate file that is not in the repository:

```bash
idf.py -B build-wifi -DSDKCONFIG=build-wifi/sdkconfig \
  "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.wifi;/path/to/credentials" build
```

The probe prints `net.ip=` when it has an address, and waits for a stream for a maximum of two minutes. Any program that connects and sends data is sufficient. The figures above used this sender:

```python
import socket, sys, time

host, port, kbit, path = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
payload = open(path, "rb").read()
chunk = kbit * 1000 // 8 * 32 // 1000  # bytes per 32 ms
with socket.create_connection((host, port)) as s:
    offset, due = 0, time.perf_counter()
    while True:
        data = (payload[offset:] + payload)[:chunk]
        offset = (offset + chunk) % len(payload)
        s.sendall(data)
        due += 0.032
        time.sleep(max(0.0, due - time.perf_counter()))
```

## What was not measured

- The levels of the three streams from `firmware/hearth-sink/www/`.
- Wi-Fi 6, other stream rates, and modem sleep.
- The float tier with the Wi-Fi code in flash.
- Encode with Wi-Fi.

The probe does not play sound. `hearth_sink` runs on this board, and [its README](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md#on-the-esp32-c6) has the clock, the memory and the results with two boards.

## Where to go next

- [ESP32-C3](esp32-c3.md): the same tier under QEMU in CI.
- [ESP32-S3](esp32-s3.md): the part with an FPU, where each fixture decodes in real time.
- [Bare metal overview](index.md): how the pages in this section relate.
