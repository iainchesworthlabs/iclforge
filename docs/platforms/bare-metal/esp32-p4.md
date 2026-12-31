# ESP32-P4

The ESP32-P4 has two RISC-V cores (RV32IMAFC) with a single-precision FPU, 768 KB of L2MEM, and no radio. It uses the float tier of the decoder, from the same component as the [ESP32-S3](esp32-s3.md), `firmware/esp-idf/iclforge/`. It is the fastest module in the family of Hearth sinks ([ESP32-C3](esp32-c3.md#why-not-the-esp32-p4) compares the modules).

This page has two groups of measurements:

- The AC-3 and E-AC-3 probe, with no network, on 2026-09-23.
- `hearth_sink` with Wi-Fi, from 2026-09-29 to 2026-10-13: [AC-4](#ac-4), [AC-3 and E-AC-3 in the Hearth player](#ac-3-and-e-ac-3-in-the-hearth-player) and [AC-4 from a server](#ac-4-from-a-server).

Unless a section says different, the board has chip revision v1.3 at 360 MHz. In the tables, "x real time" is the decode time divided by the length of the audio. A figure below 1 is real time.

## Status

| | |
|---|---|
| AC-3 and E-AC-3 decode | Correct: all fourteen fixtures, with the correct level in each channel and the correct PCM hashes. The eleven `714-*` files of the [stream set](#stream-set) are also correct |
| AC-3 and E-AC-3 real time | **Each fixture and each stream-set file.** The fixtures take 0.027 to 0.448, and the stream set takes a maximum of 0.700 |
| Memory of the probe | 514,820 bytes free at boot, largest block 385,024. The highest peak is 195,025 (`eac3_atmos_render`) |
| AC-4 decode | An option, `CONFIG_ICLFORGE_AC4`. It is off in the component, and on in the two release profiles. The PCM is identical to the PCM of the host for all twenty test plays and all six core-decoding plays. The board also places objects ([Objects](#objects)) |
| AC-4 real time | 2.0 takes 0.15 to 0.38, and 5.1 takes 0.39 to 0.62. 5.1.4 takes 0.71 to 0.87 with two cores. It plays from a file, a URL and [a server](#514-from-a-server) ([What it decodes in real time](#what-it-decodes-in-real-time)) |
| AC-4 memory | The peak heap is 0.58 MB for 2.0 and 2.2 MB for 5.1.4. The decoder fills the internal RAM: 1 to 8 KB stay free at the lowest |
| TrueHD | `firmware/truehd-probe` measured 0.13 for 2.0 and 0.32 for 5.1 at 24 bits and 48 kHz, on one core with no network. The published images have the decoder since v0.13.0-beta.1. From a Sendspin server, 2.0 takes 0.14 to 0.16 and 5.1 takes 0.32 to 0.34. The two chip revisions had no underrun in five plays of each ([board tests](board-bench.md)) |
| Encode | AC-3 2/0 (0.15) and 5.1 (0.50), and E-AC-3 2/0 (0.29) and 5.1 (0.69), are in real time on one core. E-AC-3 2/0 with coupling, spectral extension and AHT is not (1.11) ([Encode time](#encode-time)) |
| QEMU | Does not emulate this part ([QEMU](#qemu)) |
| CI | Builds this probe, the component with AC-4 (`pack_esp_component.py --with-ac4 --verify --verify-targets esp32p4`) and `hearth_sink` for the two chip revisions. It runs none of them. The jobs are in the `esp` lane of `ci.yml`. They run each night, and after a merge that changes the ESP32 code ([lane table](../../ci-lanes.md#lane-table), [CI for many agents](../../ci-agentic.md#the-tiers)) |

## The board

The board is a DFRobot FireBeetle 2 ESP32-P4, with these parts:

- **The ESP32-P4**, chip revision v1.3. New parts have v3.x ([The chip revision](#the-chip-revision-and-what-it-blocks)).
- **An ESP32-C6-MINI-1** for Wi-Fi 6 and Bluetooth LE. It connects to the P4 through SDIO (`GPIO14` to `GPIO19`). The probe does not use it. `hearth_sink` uses it through `esp_hosted` ([README](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md#on-the-esp32-p4)).
- **Two USB-C connectors**, for two different USB units of the chip. The connector with the label "USB 2.0 OTG" is for the download mode of the ROM. The other connector is the console (`VID_303A`, `PID_1001`). You must connect the two: one to flash, and one to read the output.
- **16 MB of flash and 32 MB of PSRAM.** The probe does not use the PSRAM. The AC-4 decoder does.

## The chip revision, and what it blocks

ESP-IDF v6.1 builds for ESP32-P4 chip revision v3.1 and later by default. The revisions before v3.0 are different hardware, and are not compatible (`components/esp_hw_support/port/esp32p4/Kconfig.hw_support`). On a v1.3 chip, the bootloader refuses to start:

```
ERROR: A fatal error occurred: 'bootloader.bin' requires chip revision in range
[v3.1 - v3.99] (this chip is revision v1.3). Use the force argument to flash anyway.
```

**`idf.py flash` can hide this error.** It uses the `--skip-flashed` option of esptool. On this board, it then wrote nothing, showed no progress, and did not report the cause. The board continued to run its old program. To see the error, flash with esptool directly, without `--skip-flashed`.

To build for v1.x, set these keys. Do not force the flash:

```
CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y
CONFIG_ESP32P4_REV_MIN_100=y
```

**v1.x has a maximum of 360 MHz.** With 400 MHz, `esp_clk_init` stops with `assert failed: esp_clk_init clk.c:105 (res)`, and the chip starts again and again. ESP-IDF selects `CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_360` when you set `ESP32P4_SELECTS_REV_LESS_V3`.

**A v3.x chip** has its own image, `hearth-sink-esp32p4-rev3`. It uses `sdkconfig.p4-rev3` after `sdkconfig.p4`. This sets revisions v3.1 to v3.99, 400 MHz, and PSRAM at 200 MHz. The clock of the I2S controller is the 160 MHz PLL. The TDM frame of sixteen slots needs that clock. [An ESP32-P4 sink](../../hearth/sink-esp32-p4.md#on-the-v3x-kit) has the measurements of a v3.2 chip, and [the board tests](board-bench.md#real-time-figures) have its baseline.

## Reading the console

**Use the second connector.** The OTG connector is only for the download mode of the ROM. The console is on the other connector, with `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y` ([Building](#building)). The chip does not have the `CONFIG_ESP_CONSOLE_USB_CDC` option of the S2 and the S3.

**Use `idf.py monitor`**, or a different tool that toggles DTR and RTS when it connects. A plain serial connection with `pyserial` received nothing in about eight tests. The cause is not known.

This board has no circuit for an automatic reset. To put it into download mode before you flash:

1. Hold the BOOT button (`35/BOOT`).
2. Press the RST button and release it.
3. Release BOOT after about one second.

The chip does not show on the USB connectors until you do this.

## Restarting the board

A restart of this board resets the full system, and takes about one second longer than a CPU reset. The `esp_restart()` of ESP-IDF resets only the CPU core and some modules. After such a restart, the link to the C6 sometimes stopped, and the board had no Wi-Fi:

```text
H_SDIO_DRV: Reset slave using GPIO[54]
H_SDIO_DRV: Card init success, TRANSPORT_RX_ACTIVE
E (4300) SD_TRANS: sd_host_wait_for_event returned 0x107
E (6800) H_SDIO_DRV: sdio_read_task: Failed to read data - -1 838860 838860
I (13070) transport: Not able to connect with ESP-Hosted slave device
E (14620) H_SDIO_DRV: failed to read registers
I (14620) H_SDIO_DRV: Host is resetting itself, to avoid any sdio race condition
```

The problem then stayed after each restart. In the tests of 2026-10-12 on two boards, it occurred in 8 of 16 updates immediately after a USB flash.

**The correction.** `main/system_reset.cpp` changes each restart into a system reset by the RTC watchdog, on a board with `esp_hosted` (the P4 and the H2). This includes the restart after an update, and the restart that `esp_hosted` makes when its link does not start. In the tests, 24 of 24 updates were good, and 8 of 8 boards with the problem became good again. A panic is not included, because it does not use `esp_restart()`. The next boot then corrects the link in about fifteen seconds.

**Effects:**

- The USB-Serial-JTAG port disconnects for one or two seconds at each restart. Connect the serial monitor again.
- The image that runs does the restart after an update. If a board has an image from before this correction, the problem can occur one more time.

**To correct a board that has no Wi-Fi**, run `esptool --chip esp32p4 --port COMn --before default-reset --after watchdog-reset read-mac`. The serial error at the end is correct. If esptool shows `Write timeout`, first run `openocd -c "adapter serial <MAC>" -f board/esp32p4-builtin.cfg -c init -c halt -c "reset run" -c shutdown`. The serial number selects the board, and OpenOCD must stop before you start esptool.

**Do not use these methods in the firmware.** Each one stopped the board until a reset through USB-JTAG:

- `esp_rom_software_reset_system()` leaves the two cores stopped in the ROM.
- A watchdog stage of 20 ms resets the system again and again, because its time limit stays after the reset. Use one second, as ESP-IDF does.
- `esp_cpu_stall()` before the reset keeps the core stopped after the reset.

## What the part carries

These are the results of the fourteen fixtures in the float tier, with no network, at 360 MHz:

| Fixture | x real time | Peak heap in bytes |
|---|---|---|
| AC-3 mono, 2/0, 5.1 | 0.027, 0.051, 0.181 | 47,772 / 49,480 / 56,597 |
| AC-3 5.1 folded to Lo/Ro | 0.144 | 58,645 |
| E-AC-3 2/0, and 5.1 with AHT, spectral extension and coupling | 0.071, 0.176 | 76,090 / 102,342 |
| E-AC-3 §E3.5 enhanced coupling | 0.371 | 129,657 |
| E-AC-3 5.1 folded to Lo/Ro, and in line mode | 0.182, 0.178 | 108,730 / 102,450 |
| Atmos bed without objects | 0.141 | 103,596 |
| Atmos objects, reconstructed | 0.354 | 194,655 |
| Objects on 7.1.4 | 0.417 | 195,025 |
| E-AC-3 7.1.4: a bed and two dependent substreams | 0.429 | 167,386 |
| E-AC-3 7.1.4 folded to Lo/Ro | 0.448 | 173,794 |

All rows are in real time. There is no recorded run of the fixed-point tier on this part.

## Measured, on a board

| | |
|---|---|
| Board | DFRobot FireBeetle 2 ESP32-P4, chip revision v1.3, 360 MHz |
| Flash | 16 MB in DIO mode at 80 MHz. `hearth_sink` uses QIO mode ([Flash mode](#flash-mode)) |
| Tools | ESP-IDF v6.1, GCC esp-15.2.0_20251204 |
| Options | `-Os`, with `-O2` for the important decoder files (`ICLFORGE_MINIMAL_HOT_O2`, the default). Task watchdog off |

The probe decodes six frames of each fixture. The time does not include the level and hash checks.

### Decode time

A frame has 32,000 microseconds of audio.

| Fixture | us/frame | x real time |
|---|---:|---:|
| `ac3_mono` | 864 | 0.027 |
| `ac3_stereo` | 1,633 | 0.051 |
| `ac3_fold` 5.1 to Lo/Ro | 4,618 | 0.144 |
| `eac3_atmos_bed` | 4,536 | 0.141 |
| `eac3_stereo` | 2,273 | 0.071 |
| `eac3` 5.1, AHT, spectral extension, coupling | 5,663 | 0.176 |
| `ac3` 5.1 | 5,804 | 0.181 |
| `eac3_fold` 5.1 to Lo/Ro | 5,849 | 0.182 |
| `eac3_line` 5.1, line mode | 5,721 | 0.178 |
| `eac3_ecpl` 5.1, enhanced coupling | 11,880 | 0.371 |
| `eac3_atmos_objects` | 11,357 | 0.354 |
| `eac3_atmos_render` onto 7.1.4 (1,638 of it to put the objects onto the speakers) | 13,360 | 0.417 |
| `eac3_714` 7.1.4 | 13,741 | 0.429 |
| `eac3_714_fold` 7.1.4 to Lo/Ro | 14,337 | 0.448 |

### Encode time

The encoder probe has six rows ([ESP32-S3](esp32-s3.md#encoding)). These are the results of 2026-12-31 on a v1.3 board at 360 MHz, on one core and with no network. Three runs agreed to 0.1 %, and each output has the same bytes and hash as on the host:

| Row | ms for each frame | x real time | Largest heap |
|---|---:|---:|---:|
| `ac3_stereo` 2/0 | 4.7 | 0.15 | 52,831 |
| `eac3_stereo` 2/0 | 9.4 | 0.29 | 80,210 |
| `ac3` 5.1 | 16.0 | 0.50 | 111,042 |
| `eac3` 5.1 | 22.0 | 0.69 | 158,935 |
| `eac3_ecpl` 2/0, enhanced coupling | 23.0 | 0.72 | 131,215 |
| `eac3_tools` 2/0, coupling, spectral extension and AHT | 35.5 | 1.11 | 143,321 |

To measure this again, build `firmware/baremetal/platform/esp32p4` with `-DICLFORGE_ESP_PROFILE=encoder`.

### Memory

The figures are bytes of internal RAM (`MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT`):

| | Bytes |
|---|---:|
| Free at boot | 514,820 |
| Largest block at boot | 385,024 |
| Free after all fourteen fixtures | 514,564 |
| Largest block after | 294,912 |
| Highest peak (`eac3_atmos_render`) | 195,025 |
| Not released after the end | 12 |
| Main task stack left of 40,960 | 20,272 |

The highest peak is 38 % of the free memory at boot. The image has 357,368 bytes.

### Stream set

The probe also decoded the eleven `714-*.ec3` files of `firmware/hearth-sink/www/`. Each file uses one combination of Annex E coding tools at 7.1.4. All levels agree with `levels_714` in `streams.json`, and all files are in real time:

| Stream | Access units | us/frame | x real time | Peak heap |
|---|---:|---:|---:|---:|
| `714-none.ec3` | 16 | 9,924 | 0.310 | 166,930 |
| `714-cpl.ec3` | 16 | 10,427 | 0.325 | 168,014 |
| `714-ecpl.ec3` | 16 | 22,415 | **0.700** | 196,803 |
| `714-spx.ec3` | 16 | 11,226 | 0.350 | 166,662 |
| `714-aht.ec3` | 16 | 11,849 | 0.370 | 167,886 |
| `714-tpn.ec3` | 16 | 9,976 | 0.311 | 256,584 |
| `714-all.ec3` | 16 | 12,686 | 0.396 | 167,629 |
| `714-walk.ec3` | 150 (4.8 s) | 10,528 | 0.329 | 168,426 |
| `714-tones.ec3` | 63 (2.0 s) | 10,469 | 0.327 | 166,890 |
| `714-blocks2.ec3` | 47 (2-block syncframes) | 4,286 | 0.133 | 80,922 |
| `714-blocks3.ec3` | 32 (3-block syncframes) | 5,898 | 0.184 | 102,722 |

Enhanced coupling (`714-ecpl`) is the slowest. Transient pre-noise (`714-tpn`) uses the most memory. In `streams.json`, these two files need PSRAM, but this part has sufficient internal RAM for them. The last two files have shorter syncframes, so each one takes less time.

## AC-4

`CONFIG_ICLFORGE_AC4` adds the AC-4 inspector, core and decoder of `libs/ac4` to the component. It uses single precision and the smallest profile (`ICLFORGE_MINIMAL_AC4`). The player then also reads a stream that starts with an AC-4 sync word. The ring, the renderer and the sinks are the same as for AC-3 and E-AC-3.

### How it was measured

- **Board.** FireBeetle 2, v1.3, 360 MHz, with Wi-Fi, mDNS, the Sendspin player and the HTTP source on.
- **Configuration.** `sdkconfig.p4` and `sdkconfig.ac4`, with a 64 KB decode stack. The heap includes the PSRAM, but not the [low-power SRAM](#the-low-power-sram). The allocation policy is the default of ESP-IDF.
- **Streams.** Twenty plays of ten-second music streams from the Dolby encoder (DEE), at 23.44, 23.976, 24, 25 and 29.97 fps. A desktop sends them over HTTP, and `POST /play` plays them.
- **Output.** A null sink, which returns immediately. A play thus runs as fast as the decoder.
- **Time.** The time of the decode task, minus the time for the layout, the sink and the PCM hash. A frame has 2,048 samples at 48 kHz (42.7 ms), or 1,920, 2,002 or 1,602 at other frame rates. The first frame is not included, because it does the initial setup.
- **Heap.** The peak of the memory that the play took, from internal RAM and PSRAM.

Two boots of the same image can differ by about 1 ms for each frame.

### What it decodes in real time

These are the results with the firmware in PSRAM and the second core on. The figures for 2.0 and 5.1 are from 2026-10-11, and those for 5.1.4 are from 2026-12-29, after [the change to one step for each channel](#one-step-for-each-channel):

| Layout | Codec mode | x real time |
|---|---|---:|
| 2.0 | SIMPLE | 0.15 |
| 2.0 | A-SPX | 0.21 |
| 2.0 | A-SPX, with the frame-rate converter (23.976, 24, 25 and 29.97 fps) | 0.31 to 0.38 |
| 5.1 | SIMPLE | 0.39 |
| 5.1 | A-SPX | 0.52 |
| 5.1 | A-SPX, A-CPL mode 2 | 0.58 |
| 5.1 | A-SPX, A-CPL mode 3 | 0.62 |
| 5.1.4 | S-CPL | 0.71 |
| 5.1.4 | A-SPX, A-CPL mode 2 | 0.79 |
| 5.1.4 | A-SPX, S-CPL | 0.87 |

AC-3 and E-AC-3 5.1 through the same image take 0.16, and E-AC-3 7.1.4 takes 0.35.

[The next frame's syntax on the second core](#the-next-frames-syntax-on-the-second-core) has the table of all twenty plays with the decoder of 2026-10-11. The sections before it have measurements of older decoders on one core. They show where the time goes, and why the settings are as they are.

### Decode time and memory

This table is from 2026-10-02: one core, with the firmware in flash (QIO mode). The time of the current decoder is shorter. The memory columns show the memory of each stream. "512-byte policy" is the time when allocations above 512 bytes go to PSRAM first ([Allocation policy](#allocation-policy)).

| Stream | Codec mode | To | us/frame | x real time | 512-byte policy | First frame s | Peak heap MB | Lowest free internal RAM KB | Stack left KB |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|
| `20-music-192` | SIMPLE | 2.0 | 12,039 | 0.28 | 0.35 | 0.30 | 0.58 | 4 | 46.1 |
| `20-music-96` | A-SPX | 2.0 | 15,800 | 0.37 | 0.43 | 0.31 | 0.63 | 4 | 42.8 |
| `51-music-384` | SIMPLE | 2.0 | 25,781 | 0.60 | 0.72 | 0.31 | 1.02 | 8 | 45.3 |
| `51-music-384` | SIMPLE | 5.1 | 27,400 | 0.64 | 0.73 | 0.31 | 1.06 | 8 | 45.3 |
| `51-music-192` | A-SPX | 2.0 | 32,553 | 0.76 | 0.89 | 0.31 | 1.08 | 2 | 42.8 |
| `51-music-192` | A-SPX | 5.1 | 35,589 | 0.83 | 0.96 | 0.31 | 1.12 | 3 | 42.8 |
| `51-music-128` | A-SPX, A-CPL 2 | 2.0 | 35,536 | 0.83 | 0.95 | 0.31 | 1.21 | 4 | 43.0 |
| `51-music-128` | A-SPX, A-CPL 2 | 5.1 | 38,823 | 0.91 | 1.03 | 0.31 | 1.25 | 2 | 42.8 |
| `51-music-96` | A-SPX, A-CPL 3 | 2.0 | 45,449 | 1.06 | 1.18 | 0.30 | 1.32 | 6 | 35.4 |
| `51-music-96` | A-SPX, A-CPL 3 | 5.1 | 48,689 | 1.14 | 1.26 | 0.31 | 1.36 | 2 | 35.4 |
| `514-music-256` | A-SPX, A-CPL 2 | 2.0 | 66,867 | 1.57 | 1.72 | 0.34 | 1.78 | 1 | 42.9 |
| `514-music-256` | A-SPX, A-CPL 2 | 5.1.4 | 78,306 | 1.83 | 1.98 | 0.35 | 2.06 | 1 | 42.9 |
| `514-music-512` | A-SPX, S-CPL | 2.0 | 70,968 | 1.66 | 1.82 | 0.34 | 1.84 | 1 | 42.9 |
| `514-music-512` | A-SPX, S-CPL | 5.1.4 | 81,240 | 1.90 | 2.08 | 0.36 | 2.13 | 1 | 42.8 |
| `514-music-768` | S-CPL | 2.0 | 57,022 | 1.34 | 1.50 | 0.35 | 1.89 | 1 | 45.0 |
| `514-music-768` | S-CPL | 5.1.4 | 66,947 | 1.57 | 1.73 | 0.36 | 2.18 | 1 | 45.0 |
| `ims-music-64-23976` | A-SPX, 23.976 fps | 2.0 | 28,502 | 0.68 | 0.77 | 0.30 | 0.82 | 5 | 43.0 |
| `ims-music-64-24` | A-SPX, 24 fps | 2.0 | 21,329 | 0.51 | 0.58 | 0.28 | 0.63 | 5 | 43.0 |
| `ims-music-64-25` | A-SPX, 25 fps | 2.0 | 21,257 | 0.53 | 0.61 | 0.30 | 0.64 | 3 | 42.9 |
| `ims-music-64-2997` | A-SPX, 29.97 fps | 2.0 | 22,978 | 0.69 | 0.80 | 0.24 | 0.75 | 6 | 43.0 |

The number at the end of a stream name is its bit rate in kbit/s, and then its frame rate. The `ims-` streams are immersive stereo.

The standard also permits core decoding of the three 5.1.4 streams:

| Stream | To | us/frame | x real time | 512-byte policy | First frame s | Peak heap MB | Lowest free internal RAM KB | Stack left KB |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| `514-music-256` | 2.0 | 44,971 | 1.05 | 1.19 | 0.32 | 1.44 | 1 | 42.8 |
| `514-music-256` | 5.1.4 | 52,703 | 1.24 | 1.38 | 0.34 | 1.63 | 1 | 42.8 |
| `514-music-512` | 2.0 | 59,393 | 1.39 | 1.57 | 0.33 | 1.66 | 2 | 42.8 |
| `514-music-512` | 5.1.4 | 67,376 | 1.58 | 1.75 | 0.35 | 1.86 | 1 | 42.8 |
| `514-music-768` | 2.0 | 45,236 | 1.06 | 1.23 | 0.33 | 1.70 | 4 | 45.0 |
| `514-music-768` | 5.1.4 | 52,902 | 1.24 | 1.41 | 0.35 | 1.88 | 1 | 45.0 |

### What D14a's third part changed

The name D14a to D14i is a step of the AC-4 work. This step (2026-09-29) made a frame 1.1 to 2.5 times faster:

- The QMF bank uses separate planes for the real and imaginary parts.
- The bit reader has a cache, and the Huffman decoder uses tables.
- Each substream has one transform buffer.

The decode task now uses 20 to 24 KB of its stack, not 49 to 50.

### What D14e changed

This step (2026-10-02) made a frame 30 % to 72 % faster, and did not change the PCM. It had three changes to the code and two settings:

| Change | Effect |
|---|---|
| **Transforms.** One FFT function for each radix and direction (`dsp/fft_kernels.hpp`), and `Imdct::inverse_overlap()` in one pass | The inverse transform of a 5.1 SIMPLE frame takes 5.4 ms, not 8.0. A-SPX takes 8.3 ms for a 5.1 frame, not 16.0, because it keeps the polynomials of its cubic fit |
| **A-CPL.** The interpolation runs one time for each group of subbands that share a parameter | Mode 2 takes 7.7 ms, not 28.3. Mode 3 takes 21.6 ms, not 116.6 |
| **Reconstruction and output.** Fewer copies, and a table for the scale factor gains | The reconstruction of a 5.1 SIMPLE frame takes 8.1 ms, not 15.7 |
| **Compiler.** `-O3` for the kernels, and `-O2` for thirteen decoder files | 4 to 7 ms less for a 5.1 frame. The cost is 80 KB of flash |
| **Flash in QIO mode** | 14 % to 25 % less ([Flash mode](#flash-mode)) |

These settings were tried, but are not in use:

| Setting | Effect at 5.1 | Cost |
|---|---|---|
| `-funroll-loops` for the kernels at `-O2` | 1.3 to 3.2 ms less | 21 KB of flash more than `-O2` |
| `-O3 -funroll-loops` for the kernels | The same as `-O3` | 31 KB more than `-O2` |
| `-O2 -funroll-loops -fschedule-insns -fsched-pressure` for the kernels | 1.3 to 2.8 ms less | 21 KB more than `-O2` |
| `-O3` also for the decoder files | None | 73 KB more than `-O2` |
| L2 cache of 256 KB | 2.6 to 3.7 ms less | 128 KB of internal RAM. 1 KB was free at the end of a play |
| L2 line of 128 bytes | 0.6 to 2.2 ms less, about the variation between two boots | Three of nine plays stopped |
| The automatic prefetch of the cache, from the ROM | Not measured | The board had a panic, and then started again and again until a watchdog reset |
| Flash at 120 MHz | Not measured | It needs `IDF_EXPERIMENTAL_FEATURES` |

The vector extension of the P4 works with integers, so it cannot give the same bits as the `float` kernels.

### Where a frame goes

This table has the microseconds of each stage, on one core with the firmware in flash (2026-10-02). The parse column is the syntax and the Huffman decoding. The reconstruct column is the spectral reconstruction, the stereo and channel processing, the downmix, DRC and the output.

| Stream | To | parse | reconstruct | imdct | QMF analysis | QMF synthesis | A-SPX | A-CPL | converter | frame |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `20-music-192` | 2.0 | 4,373 | 2,139 | 1,422 | 2,231 | 1,830 |  |  |  | 12,039 |
| `20-music-96` | 2.0 | 4,063 | 3,350 | 1,341 | 2,172 | 1,934 | 2,894 |  |  | 15,800 |
| `51-music-384` | 2.0 | 6,810 | 6,591 | 4,284 | 6,001 | 2,012 |  |  |  | 25,781 |
| `51-music-384` | 5.1 | 6,625 | 4,497 | 4,209 | 5,963 | 5,902 |  |  |  | 27,400 |
| `51-music-192` | 2.0 | 6,103 | 7,777 | 4,071 | 5,845 | 1,984 | 6,630 |  |  | 32,553 |
| `51-music-192` | 5.1 | 5,981 | 7,350 | 4,062 | 5,893 | 5,525 | 6,587 |  |  | 35,589 |
| `51-music-128` | 2.0 | 5,046 | 7,505 | 3,931 | 5,931 | 1,976 | 4,134 | 6,820 |  | 35,536 |
| `51-music-128` | 5.1 | 4,973 | 7,320 | 3,896 | 5,936 | 5,574 | 4,172 | 6,749 |  | 38,823 |
| `51-music-96` | 2.0 | 4,369 | 7,027 | 3,686 | 5,832 | 2,001 | 2,596 | 19,693 |  | 45,449 |
| `51-music-96` | 5.1 | 4,395 | 6,574 | 3,673 | 5,799 | 5,484 | 2,618 | 19,920 |  | 48,689 |
| `514-music-256` | 2.0 | 9,943 | 12,226 | 8,738 | 11,491 | 2,007 | 9,342 | 12,867 |  | 66,867 |
| `514-music-256` | 5.1.4 | 10,107 | 15,243 | 8,744 | 11,579 | 9,763 | 9,460 | 13,194 |  | 78,306 |
| `514-music-512` | 2.0 | 17,642 | 15,927 | 9,192 | 11,723 | 2,020 | 14,374 |  |  | 70,968 |
| `514-music-512` | 5.1.4 | 17,637 | 18,576 | 9,160 | 11,723 | 9,674 | 14,376 |  |  | 81,240 |
| `514-music-768` | 2.0 | 19,142 | 14,518 | 9,402 | 11,870 | 1,982 |  |  |  | 57,022 |
| `514-music-768` | 5.1.4 | 18,555 | 17,516 | 9,373 | 11,717 | 9,687 |  |  |  | 66,947 |
| `ims-music-64-23976` | 2.0 | 3,389 | 3,051 | 1,415 | 1,938 | 2,013 | 2,380 |  | 14,108 | 28,502 |
| `ims-music-64-24` | 2.0 | 3,467 | 2,956 | 1,439 | 1,946 | 1,662 | 2,379 |  | 7,320 | 21,329 |
| `ims-music-64-25` | 2.0 | 3,409 | 2,990 | 1,195 | 2,048 | 1,794 | 2,467 |  | 7,181 | 21,257 |
| `ims-music-64-2997` | 2.0 | 3,296 | 2,579 | 998 | 1,614 | 1,577 | 1,964 |  | 10,761 | 22,978 |

- The parse time increases with the bit rate.
- The QMF banks take 0.8 to 1.1 ms for each channel and frame.
- A-CPL takes the same time at 2.0 and at 5.1, because its decorrelators run before the fold.

### Allocation policy

By default, ESP-IDF puts allocations below 16 KB in internal RAM while there is space (`CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL`). `sdkconfig.ac4` keeps this default, because it is the fastest on this part.

With a limit of 512 bytes, 281 to 298 KB of internal RAM stay free, but the decode is slower:

- An AC-4 frame takes 1.08 to 1.24 times as long in the twenty plays, and 1.11 to 1.16 times in core decoding.
- AC-3 and E-AC-3 take 1.05 to 1.5 times as long: 0.19 for AC-3 5.1, 0.25 for E-AC-3 5.1 and 0.54 for 7.1.4.

### The low-power SRAM

By default, ESP-IDF adds the low-power SRAM of the P4 to the heap: 32 KB at 0x50108000 (`CONFIG_ESP_SYSTEM_ALLOW_RTC_FAST_MEM_AS_HEAP`). When the main RAM is full, an allocation can come from this memory. It has no cache, and is very slow. These are the cycles for each access at 360 MHz:

| Memory | Load, each depends on the last | Load in sequence | Store in sequence |
|---|---:|---:|---:|
| Main RAM, 8 KB | 6.0 | 7.0 | 6.0 |
| PSRAM, 8 KB, in the L1 data cache | 6.9 | 7.0 |  |
| PSRAM, 16 MB, each load a cache miss | 167.2 |  |  |
| PSRAM, 4 MB in sequence, not in the cache | | 18.2 |  |
| Low-power SRAM, 8 KB | 173.9 | 194.9 | 173.3 |

The AC-4 decoder fills the main RAM, so some of its buffers went into this memory. One example is the 29.97 fps stream, where the converter took 93.8 ms for a frame. Without the low-power SRAM it takes 12.0 ms. For this reason, `sdkconfig.p4` has this line:

```
CONFIG_ESP_SYSTEM_ALLOW_RTC_FAST_MEM_AS_HEAP=n
```

The heap is then 32,640 bytes smaller. The frame times of the twenty plays became 3 % to 24 % shorter, and 71 % shorter for the 29.97 fps stream. The PCM did not change. **If your own project decodes AC-4 on this part, set the same option.**

There is no recorded measurement of the 8 KB of tightly coupled memory at 0x30100000, which is also in the heap. There is also none of this option on the S3 and the C6.

### Flash mode

`sdkconfig.p4` reads the flash in QIO mode, with four data lines (`CONFIG_ESPTOOLPY_FLASHMODE_QIO`). The default of ESP-IDF is DIO, with two. The clock is 80 MHz in the two modes. With the firmware in flash, QIO saves 14 % to 25 % of an AC-4 frame, and 4 % to 8 % of an AC-3 or E-AC-3 frame:

| Stream | To | DIO us/frame | QIO us/frame | Less | DIO x real time | QIO x real time |
|---|---|---:|---:|---:|---:|---:|
| `51-music-384` | 5.1 | 35,026 | 27,399 | 7,627 (22%) | 0.82 | 0.64 |
| `51-music-192` | 5.1 | 42,921 | 35,621 | 7,300 (17%) | 1.00 | 0.83 |
| `51-music-128` | 5.1 | 46,329 | 38,932 | 7,397 (16%) | 1.08 | 0.91 |
| `51-music-96` | 5.1 | 56,153 | 48,255 | 7,898 (14%) | 1.32 | 1.13 |
| `20-music-192` | 2.0 | 14,905 | 11,148 | 3,757 (25%) | 0.35 | 0.26 |
| `ims-music-64-25` | 2.0 | 25,540 | 21,206 | 4,334 (17%) | 0.64 | 0.53 |

**The mode belongs to the bootloader, not to the application.** An update over the network keeps the bootloader. If a board has a DIO bootloader, flash it one time over USB with its bootloader (`idf.py flash`, or `esptool write-flash @flash_args` from a build directory). An application that you built for QIO also runs with a DIO bootloader, but at DIO speed.

- The QIO bootloader has 24,368 bytes at the Info log level, and the maximum is 24,576. `CONFIG_BOOTLOADER_LOG_LEVEL_WARN` makes it 2.5 KB smaller.
- If the bootloader cannot set the QIO mode of a flash chip, it stays in DIO.
- If the flash of your board has no quad mode, set `CONFIG_ESPTOOLPY_FLASHMODE_DIO=y` after `sdkconfig.p4`.

### The firmware in PSRAM and the second core

Two changes of 2026-10-11 made a frame faster, and did not change the PCM.

**The firmware in PSRAM** (`CONFIG_SPIRAM_XIP_FROM_PSRAM`, in `sdkconfig.p4`). The code of the decoder (1.4 MB) and its constants (0.8 MB) are much larger than the caches. The PSRAM fills a cache line faster than the flash. On one core, an AC-4 frame takes 14 % to 36 % less time. AC-3 and E-AC-3 5.1 take 7 % to 8 % less, and 7.1.4 takes 2 % less.

The cost is 14 KB of image, and no internal RAM. An update over the network works as before.

**The second core** (`CONFIG_ICLFORGE_EXAMPLE_AC4_PARALLEL`, in `sdkconfig.ac4`). The decoder gives work to a second task through `iclforge::ac4::Executor` (`libs/ac4/include/iclforge/ac4/decoder/executor.hpp`). To select it for one play, add `?parallel=off` or `?parallel=on` to the location. These stages use the two cores:

- the inverse transform and the QMF analysis of each channel
- the A-SPX elements
- the A-CPL modules (in mode 3 and for a channel pair, the slots and the decorrelators)
- the gains of the immersive element after A-SPX
- the downmix outputs
- the QMF synthesis and the converter of each output.

No task reads the data that a different task writes, so the PCM is the same. The second task exists only during a play. This made a frame 15 % to 28 % faster than one core.

### A-CPL's interpolation in single precision

The interpolation of the A-CPL parameters (Pseudocode 109 of Part 1) uses single precision in the `float` tier (`acpl::BasicInterpolator<float>`). With `double`, each operation was a software routine, about 46,000 for each frame in A-CPL mode 3. A frame in mode 3 is 14 % faster now, and a frame in mode 2 is 2 % to 3 % faster.

This change moved the PCM of streams with A-CPL by some parts in 10<sup>7</sup>. The PCM of all other streams stayed the same. The P4 and the S3 give the same hash for all twenty plays, with one core or two. These are the hashes of the streams with A-CPL:

| Stream | Codec mode | To | PCM hash |
|---|---|---|---|
| `51-music-128` | A-SPX, A-CPL 2 | 2.0 | `2bc144823ea72fde` |
| `51-music-128` | A-SPX, A-CPL 2 | 5.1 | `7c91e8b9828e38c0` |
| `51-music-96` | A-SPX, A-CPL 3 | 2.0 | `620448a59e186f2d` |
| `51-music-96` | A-SPX, A-CPL 3 | 5.1 | `e8d63b1359038f8e` |
| `514-music-256` | A-SPX, A-CPL 2 | 2.0 | `cbae570067f556d9` |
| `514-music-256` | A-SPX, A-CPL 2 | 5.1.4 | `1087ea4936a6478f` |

### The next frame's syntax on the second core

The decoder reads the syntax of the next frame on the second core, while it reconstructs the current frame. The caller gives the two frames to `Decoder::decode(frame, next)` or `decode_by_block(frame, next, sink)`. The HTTP player thus keeps one frame, and decodes it when the next one arrives. The Sendspin player does not wait: it gives the next frame only if its ring already holds it. The `read_ahead` field of the `sendspin.stream` line counts these frames. The PCM, `metadata()` and `presentations()` are the same as without `next`. The second task has a stack of 24 KB in internal RAM on this part, and the syntax uses a maximum of 13.2 KB.

**With the A-CPL modules on the two cores, and the read-ahead of the Sendspin player,** these are the median times of a frame, as a part of real time (2026-12-25, the kit at 400 MHz, 3 plays from a URL with the null sink, 2 plays from a server with the I2S sink):

| Stream | Source | Before | After |
|---|---|---:|---:|
| `514-tones-256`, to 5.1.4 | URL | 1.227 | 1.159 |
| `514-tones-512`, to 5.1.4 | URL | 1.210 | 1.189 |
| `514-tones-768`, to 5.1.4 | URL | 0.974 | 0.899 |
| `51-music-128`, to 5.1 | URL | 0.618 | 0.588 |
| `51-music-128`, to 5.1 | Server | 0.664 | 0.618 |
| `51-music-192`, to 5.1 | Server | 0.602 | 0.594 |
| `51-music-384`, to 5.1 | Server | 0.484 | 0.455 |
| `51-film-96`, to 5.1 | Server | 0.711 | 0.679 |

The PCM hashes of the four URL streams are the same before and after.

This is the result of all twenty plays on 2026-10-11:

| Stream | Codec mode | To | One core, x real time | Two cores, x real time | us/frame | Slowest frame ms |
|---|---|---|---:|---:|---:|---:|
| `20-music-192` | SIMPLE | 2.0 | 0.19 | 0.15 | 6,302 | 17 |
| `20-music-96` | A-SPX | 2.0 | 0.24 | 0.21 | 8,828 | 19 |
| `51-music-384` | SIMPLE | 2.0 | 0.48 | 0.37 | 15,813 | 31 |
| `51-music-384` | SIMPLE | 5.1 | 0.53 | 0.39 | 16,720 | 34 |
| `51-music-192` | A-SPX | 2.0 | 0.61 | 0.48 | 20,616 | 31 |
| `51-music-192` | A-SPX | 5.1 | 0.68 | 0.52 | 22,359 | 34 |
| `51-music-128` | A-SPX, A-CPL 2 | 2.0 | 0.64 | 0.53 | 22,657 | 29 |
| `51-music-128` | A-SPX, A-CPL 2 | 5.1 | 0.72 | 0.58 | 24,586 | 36 |
| `51-music-96` | A-SPX, A-CPL 3 | 2.0 | 0.72 | 0.58 | 24,820 | 32 |
| `51-music-96` | A-SPX, A-CPL 3 | 5.1 | 0.79 | 0.62 | 26,353 | 37 |
| `514-music-256` | A-SPX, A-CPL 2 | 2.0 | 1.27 | 0.98 | 41,931 | 52 |
| `514-music-256` | A-SPX, A-CPL 2 | 5.1.4 | 1.51 | 1.15 | 48,958 | 63 |
| `514-music-512` | A-SPX, S-CPL | 2.0 | 1.29 | 0.98 | 41,665 | 58 |
| `514-music-512` | A-SPX, S-CPL | 5.1.4 | 1.53 | 1.15 | 48,954 | 74 |
| `514-music-768` | S-CPL | 2.0 | 1.00 | 0.76 | 32,456 | 58 |
| `514-music-768` | S-CPL | 5.1.4 | 1.25 | 0.94 | 40,024 | 74 |
| `ims-music-64-23976` | A-SPX, 23.976 fps | 2.0 | 0.52 | 0.38 | 15,828 | 282 |
| `ims-music-64-24` | A-SPX, 24 fps | 2.0 | 0.43 | 0.32 | 13,350 | 273 |
| `ims-music-64-25` | A-SPX, 25 fps | 2.0 | 0.42 | 0.31 | 12,351 | 24 |
| `ims-music-64-2997` | A-SPX, 29.97 fps | 2.0 | 0.53 | 0.38 | 12,601 | 230 |

The gain of this step is 0 % to 10 % of a frame. It is largest for streams with a high bit rate, where the syntax is a large part of the time.

### One step for each channel

The decoder now takes each channel or object from its spectrum to its output in one step, on one of the two cores. Before, each stage did all the channels, and wrote its result to the PSRAM for the subsequent stage. The memory that a decode takes from the PSRAM decreased from 1.8 MB to 1.1 MB.

These are the median times of a frame, as a part of real time (2026-12-29, five plays of each file at 5.1.4, two cores). The PCM hashes are the same before and after:

| Stream | v1.3, before | v1.3, after | v3.2, before | v3.2, after |
|---|---:|---:|---:|---:|
| `514-tones-256` | 1.17 | 0.79 | 1.10 | 0.73 |
| `514-tones-512` | 1.23 | 0.87 | 1.17 | 0.81 |
| `514-tones-768` | 0.94 | 0.71 | 0.87 | 0.66 |

The slowest frame of a play took 57 to 88 ms. It is one of the first frames, and the DMA queue holds 64 ms. For this reason, a play from a file or a URL starts only when the decoder has two frames (`CONFIG_ICLFORGE_EXAMPLE_HOLD_FIRST_UNIT`, on for this part). This adds 43 ms to the start. On the v1.3 board, it removed the gap of 2 to 9 ms at the start of a play (15 plays with no underrun). A play from a Sendspin server has its start time from the server, and does not need this.

### Paced output

The tables above use a null sink. An I2S sink waits until the frame is in the DMA queue, and the decode and the write are in the same task. If the decode of a frame takes longer than the queue holds, there is an underrun, also when the average is in real time.

For this reason, `sdkconfig.p4` has a queue of 64 ms: 12 descriptors of 256 frames, 24 KB of internal RAM at 2.0. The default queue of 20 ms is too short for 5.1 streams. These plays through the I2S sink at 2.0 used the decoder of 2026-10-02:

| Stream | To | Decoder x real time | Queue | Seconds for 10.1 s of audio | Underruns | Silence ms |
|---|---|---:|---|---:|---:|---:|
| `20-music-192` | 2.0 | 0.28 | default, 20 ms | 10.0 | 0 | 0 |
| `51-music-192` | 2.0 | 0.76 | default, 20 ms | 13.5 | 236 | 3,474 |
| `20-music-192` | 2.0 | 0.28 | 64 ms | 10.0 | 0 | 0 |
| `51-music-384` | 2.0 | 0.60 | 64 ms | 10.0 | 0 | 0 |
| `51-music-192` | 2.0 | 0.76 | 64 ms | 10.0 | 1 | 11 |
| `51-music-128` | 2.0 | 0.83 | 64 ms | 10.0 | 3 | 3 |
| `51-music-96` | 2.0 | 1.06 | 64 ms | 11.4 | 236 | 1,351 |

There is no recorded new run with the current decoder, which decodes all of these streams in real time.

The wide TDM sink, for 5.1 and wider layouts, did not start on chip revision v1.x in these runs. It now opens a 256-bit frame there, and a v1.3 board played 5.1 to 9.1.6 with it ([On the v1.x board](../../hearth/sink-esp32-p4.md#on-the-v1x-board)). It opens a 512-bit frame on v3.x ([An ESP32-P4 sink](../../hearth/sink-esp32-p4.md#what-changes-for-the-audio)). A 512-bit frame has 64 bytes, so a 64 ms queue needs 196 KB of internal RAM.

### The frame-rate converter

AC-4 streams at 23.976, 24, 25 and 29.97 fps need a frame-rate converter (Part 1 clause 6.2.15). These times are from 2026-10-02, on one core with the firmware in flash:

| Stream | Ratio | Samples a frame | us/frame | x real time | Converter us/frame | First frame s |
|---|---|---:|---:|---:|---:|---:|
| `ims-music-64-24` | 25/24 | 2,000 | 21,329 | 0.51 | 7,320 | 0.28 |
| `ims-music-64-23976` | 1001/960 | 2,002 | 28,502 | 0.68 | 14,108 | 0.30 |
| `ims-music-64-25` | 15/16 | 1,920 | 21,257 | 0.53 | 7,181 | 0.30 |
| `ims-music-64-2997` | 1001/960 | 1,602 | 22,978 | 0.69 | 10,761 | 0.24 |

- **Arithmetic.** The filter has 94 or 100 taps for each phase, in `float`. The sum has a fixed sequence (`dsp/resampler_vector.hpp`), so the host, the Cortex-M3 leg and the board give the same samples.
- **Tables.** The compiler calculates the three tables (`dsp/resampler_design.hpp`), without calls to the C library. A table has only half of the phases, because the other half is the same in the opposite direction. The three tables have 196,464 bytes in the image.
- **Memory.** The filter copies its table into RAM, because the flash is too slow for the 188 KB table of 1001/960. That table goes to PSRAM. The two small tables (4.9 and 3.2 KB) go to internal RAM.

### Float output on the host, the Cortex-M3 leg and the board

The `float` decoder must give identical output on all machines. `testdata/ac4-probe-pcm-hashes.json` has the hashes of the six probe fixtures, for the x86-64 host and the Cortex-M3 under QEMU. The hashes of the board are the same (FNV-1a of the sample bits):

| Fixture | Hash |
|---|---|
| `ac4_20_music` | `f860e51f602ae753` |
| `ac4_20_acpl` | `e8b8cfa716dd0e1c` |
| `ac4_51_music` | `6d36d7d2e8a070e9` |
| `ac4_51_acpl` | `dc9687f3f1be5f67` |
| `ac4_514_tones` | `e3c8eeec6565b940` |
| `ac4_20_companding` | `5b93c61c57566b0c` |

On 2026-10-02, the board also agreed with the host on the twenty plays and the six core-decoding plays. The host used GCC 16, Clang 22 and MSVC.

To keep this result, the decoder does not use the `float` functions of the C library, other than `sqrtf` and `floorf`, which are exact. Different C libraries give a different last bit for functions such as `std::pow` and `std::exp2`. One such difference moved 8,960 of 92,160 samples in a stream with companding. The decoder uses `iclforge::internal::scalar_exp2` and `scalar_log2` in their place. Some calls with `double` stay, and their results are rounded to `float` one time.

These are the hashes of four cuts of 24 frames, which are the same on the host, the Cortex-M3 program and the board:

| Cut | Hash |
|---|---|
| 2.0 SIMPLE | `e5812ac315509622` |
| 5.1 | `6fd5e30cd9430f02` |
| 2.0 A-SPX at 25 fps (converter) | `aed7f679dfeee053` |
| 2.0 A-SPX with companding | `24f1c0e157ad0819` |

### What the decoder holds

- **PSRAM** has the large blocks: 0.24 MB for 2.0 in SIMPLE mode, 0.7 to 1.0 MB for 5.1, and 1.7 to 1.8 MB for 5.1.4.
- **Internal RAM** has the many small blocks, until it is full.
- **The peak heap**, with the memory of the network, is 0.58 MB, 1.1 to 1.4 MB and 2.1 to 2.2 MB.
- **The stack** of the decode task uses 19 to 30 KB. A-CPL mode 3 uses the most.
- **The first frame** takes 0.24 to 0.36 s.

### Building with AC-4

Run this command in `firmware/hearth-sink/`:

```bash
idf.py -DIDF_TARGET=esp32p4 \
  "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.hw;sdkconfig.p4;sdkconfig.sendspin;sdkconfig.ac4;sdkconfig.truehd" \
  -DICLFORGE_STAGE_TIMERS=ON build
```

`sdkconfig.ac4` sets `CONFIG_ICLFORGE_AC4` and a decode stack of 40 KB. The image for the measurements on this page also has these settings:

- `ICLFORGE_EXAMPLE_SINK_NULL`
- `ICLFORGE_EXAMPLE_AC4_PCM_HASH`
- `ESP_TASK_WDT_INIT=n`
- a stack of 64 KB
- the credentials of the network.

`tools/hearth/ota.py push` puts the image on the board, but keeps the bootloader ([Flash mode](#flash-mode)).

These options go in the location of a play:

| Option | Effect |
|---|---|
| `?decoding=core` | Core decoding |
| `?hash=off` | A play without the PCM hash, which takes 0.6 ms for each frame at 2.0 |
| `?parallel=off` | A play on one core |

A play ends with these lines: `ac4.lap` (frames, samples, the decode time, the slowest frame and the hash), `ac4.heap`, and one `play.stage[...]` line for each stage.

**The component archive** has the AC-4 sources only with `--with-ac4`. With `--verify`, the packer then builds a test project for each part in the manifest, with the decoder on. CI does this for `esp32p4`, `esp32c3` and `esp32c6`. The compiler calculates the converter tables in `libs/dsp/src/tiered/resampler.cpp`, which takes 8.4 s. `libs/ac4/CMakeLists.txt` increases the limit of the compiler for this file (`-fconstexpr-ops-limit`).

## AC-3 and E-AC-3 in the Hearth player

These times are for the Hearth player on 2026-10-11, with a null sink. They include the decode, the render and the sink. The second core does part of the E-AC-3 work in the `decode-lane` task (`CONFIG_ICLFORGE_EXAMPLE_DECODE_LANE`, on by default). This part is the inverse transforms, the QMF analysis of the bed, the JOC objects and the enhanced coupling. The levels are the same with and without it.

| Stream | To | One core | Two cores |
|---|---|---:|---:|
| `714-walk` | 7.1.4 | 0.39 | 0.31 |
| `714-ecpl` | 7.1.4 | | 0.73 |
| `dee-eac3-51` | 5.1 | | 0.15 |
| `demo`, 4 objects | 7.1.4 | 0.76 | 0.42 |
| `objects-mdct`, 5 objects | 7.1.4 | 0.84 | 0.43 |
| `height`, 6 objects | 7.1.4 | 0.94 | 0.49 |
| `514-joc-dee`, 12 objects | 7.1.4 | 1.59 | 0.79 |

With two cores, each of these streams is in real time over HTTP.

**Over Sendspin**, an object takes about 1.4 ms of a frame (`hearth-testserver`, 7.1.4, null sink, 2026-10-12). The number of objects is the number that `forge probe` shows, with the LFE object:

| JOC objects | 2 | 3 | 4 | 5 | 6 | 8 | 12 | 15 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| x real time | 0.41 | 0.43 | 0.49 | 0.53 | 0.59 | 0.68 | 0.85 | **0.97** |
| Slowest burst | 0.62 | 0.68 | 0.83 | 0.79 | 0.86 | 0.89 | 1.24 | 2.44 |

Fifteen objects caused 24 underruns in a play of 20 s. Channel-based 7.1.4 takes 0.33 with no coding tools, 0.43 with all of them, and 0.62 with enhanced coupling. E-AC-3 5.1 takes 0.18. 108 KB or more of internal RAM stay free.

**If a stream has too many objects, the board plays its bed.** The P4 reports `max_objects` as 12 (`CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_MAX_OBJECTS`). If the first unit of a stream declares more, the player does not reconstruct the objects ([how the player decides](esp32-s3.md#objects)). The declared number does not include the LFE, so it is one less than the number in `forge probe`. The console shows one line: `burst player: a stream declaring 14 objects is past the 12 this board places in real time: playing its bed`.

These are the results with this rule (2026-10-12):

| Stream | Objects in `forge probe` | Declared | x real time | Slowest burst | Result |
|---|---:|---:|---:|---|---|
| `joc15` | 15 | 14 | 0.22 | 0.28 to 0.49 | The bed plays, with 0 or 1 underrun |
| `joc12` | 12 | 11 | 0.85 | 0.99 | The objects play |
| `514-joc-dee` | 12 | 11 | 0.85 | 1.03 | The objects play |
| `714-none` | None | 0 | 0.33 | | Channel-based |

At 5.1, the player does not render the objects, and always plays the bed. There is no recorded test with exactly 12 declared objects.

## AC-4 from a server

A Sendspin group can send an AC-4 stream to the board without a change, with one sync frame in each chunk. The board decodes it with the same decoder as the HTTP source (`ac4_stream.cpp`). These settings control what the board reports to the server:

| Setting | P4 | Meaning |
|---|---|---|
| `CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_AC4` | 1 | The board accepts `ac4` |
| `..._AC4_MAX_CODED_CHANNELS` | 10 | 5.1.4 has 10. For a stream with more channels, the server sends PCM ([results](#514-from-a-server)) |
| `..._AC4_MAX_OBJECTS` | 7 | For a presentation with more objects, and no channels, the server sends PCM (`apps/hearth/engine/src/sink_form.cpp`) |

**Some AC-4 streams play in stereo from a server.** They are streams with more than 10 channels, and presentations that have only objects and have 8 or more. The server decodes them and folds them to 2.0, because the board lists PCM only in stereo. The board plays the same streams on the full layout from a file or a URL, within the limits in [Objects](#objects).

These are the results of 2026-10-12, with streams of 20 s from DEE and a null sink. The time includes the decode and the render, and a frame has 42.7 ms:

| Stream | To | x real time | Slowest burst | Late | Underruns | Lowest free internal RAM |
|---|---|---:|---:|---:|---:|---:|
| `ac4-stereo-64` | 2.0 | 0.22 | 0.38 | 1 | 0 | 14 KB |
| `ac4-20-music-192` | 2.0 | 0.18 | 0.41 | 0 | 0 | 28 KB |
| `ac4-ims-music-64-2997` (29.97 fps converter) | 2.0 | 0.33 | 5.38 | 0 | 0 | 2.9 KB |
| `ac4-51-music-128` | 5.1 | 0.68 | 0.84 | 0 | 0 | 4.3 KB |
| `ac4-51-music-192` | 5.1 | 0.63 | 0.82 | 0 | 0 | 19 KB |
| `ac4-51-music-384` | 5.1 | 0.51 | 0.79 | 0 | 0 | 31 KB |
| `ac4-51-film-96` | 5.1 | 0.73 | 0.84 | 0 | 0 | 3.9 KB |

The output levels agree with the host decoder to 0.01 dB. The player can change from E-AC-3 to AC-4 and back, and releases the memory of the first decoder.

**Risk.** The AC-4 decoder uses almost all of the internal RAM. There is no recorded run of a network update or a lyric document during an AC-4 stream.

### A late chunk

An AC-4 frame depends on the frames before it, back to the last I-frame. If the player drops a late chunk, it loses all audio until the next I-frame. For this reason, the player can decode a late AC-4 chunk and discard its audio. It does so if that loses less (`kExpectedIFrameWaitUs`, [AC-4 from a server on the S3](esp32-s3.md#ac-4-from-a-server)).

These are the results of 2026-10-13, for the streams that had late chunks in one of two plays:

| Stream | Late chunks when dropped | Audio lost | Late chunks when kept | Audio lost |
|---|---:|---:|---:|---:|
| `ac4-stereo-64` | 0 | 0 s | 3 | 0.13 s |
| `ac4-ims-music-64-2997` (29.97 fps) | 3 | 0.97 s | 4 | 0.13 s |
| `ac4-51-music-128` | 3 | 0.98 s | 18 | 0.77 s |
| `ac4-51-film-96` | 0 | 0 s | 2 | 0.09 s |

Three other streams had no late chunks. In a test with a stall of 3.2 s, the new rule lost 1.92 s, and the old rule lost 1.62 s. With a stall of 2.2 s, the figures were 0.77 s and 1.62 s.

### Objects

The player places the objects of an AC-4 presentation on the layout of the board, in blocks of 256 samples (`firmware/esp-idf/iclforge/src/ac4_objects.hpp`). It uses the position, the gain and the ramps, as `forge decode` does. This applies to plays from a file, a URL and a server.

- **A presentation with only objects** can have a maximum of 7 from a server (`CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_AC4_MAX_OBJECTS`). The LFE does not count. The board refuses a presentation with more.
- **A presentation with a bed and objects** has the same limit for its channels and objects together. A channel takes as much time as an object. The LFE does not count. Thus the board places five objects with a stereo bed, and two with a 5.1 bed. If there are more, it plays only the bed, and does not decode the objects.
- **The setting of the listener** can be "never", and then the board plays only the bed. "Always" removes the limit. The default places the objects if the layout has height speakers.
- **A play from a file or a URL** has a limit of 7 (`CONFIG_ICLFORGE_EXAMPLE_AC4_PLAY_MAX_OBJECTS`), with the same count. If there are more, the board leaves some of the stream out, and the sound has no gaps. If there is a bed, the board plays only the bed. If there are only objects, it uses core decoding, which plays the fewer signals that contain the objects (`ac4bridge::to_leave_out()`). Objects that each have their own signal (direct coding) stay complete, because core decoding does not make them fewer. The output can then have underruns.
- **The web page of the board and the console** tell you what the board leaves out. In `/status`, it is `objects_left_out`.

These are the results of 2026-12-29 on the v1.3 board at 5.1.4, with streams of 10 s. The decode does not include the placement of the objects (2.0 ms a frame at most) and the write to the sink:

| Stream | Source | Decode, x real time | Underruns in a play |
|---|---|---:|---:|
| 4 objects, A-JOC | URL | 0.56 | 0 |
| 5 objects, A-JOC with decorrelation | URL | 0.72 | 0 |
| 5 objects, A-JOC with decorrelation | Server | Not measured | 0 |
| 7 objects, A-JOC | URL | 0.79 | 0 |
| 7 objects, A-JOC with decorrelation | URL | 0.88 | 0 |
| 5.1 bed and 4 direct-coded objects | URL | 0.94 | 207 to 215 |
| 5.1 bed and 4 objects, A-JOC | URL | 1.04 | 228 to 229 |
| 16 objects, A-JOC | URL | 1.24 | 231 |
| 15 objects, A-JOC with decorrelation | URL | 1.44 | 232 |

The PCM hashes and the levels of the eight streams are the same as on the host. The lowest free internal RAM was 11 KB.

Those plays had no limit. These are the results of 2026-12-31 with the limit of 7, in three plays of each stream from a URL:

| Stream | What the board leaves out | Decode, x real time | Underruns in a play |
|---|---|---:|---:|
| 7 objects, A-JOC with decorrelation | Nothing | 0.85 to 0.86 | 0 |
| 5.1 bed and 4 direct-coded objects | `objects` | 0.50 to 0.51 | 0 |
| 5.1 bed and 4 objects, A-JOC | `objects` | 0.49 | 0 |
| 16 objects, A-JOC, in 5 signals | `separation` | 0.55 | 0 |
| 15 objects, A-JOC with decorrelation, in 9 signals | `separation` | 0.89 | 0, in 20 plays |

### 5.1.4 from a server

The board accepts 5.1.4 in AC-4 from a server, and a presentation with a maximum of 7 objects. These are the results of 2026-12-31 on the v1.3 board at 5.1.4, in three plays of each stream. A frame has 42.7 ms:

| Stream | Volume | Decode and render, ms | Slowest burst, ms | Sink, ms | Underruns | Lowest free internal RAM |
|---|---:|---:|---:|---:|---:|---:|
| `514-tones-256` | 100 | 34.1 to 34.8 | 53.3 | 8.3 to 9.0 | 0 | 23 KB |
| `514-tones-512` | 100 | 37.7 to 37.8 | 58.5 | 5.3 to 5.4 | 0 | 17 KB |
| `514-tones-768` | 100 | 31.1 to 31.3 | 56.1 | 11.8 to 12.0 | 0 | 16 KB |
| `514-tones-512` | 60 | 37.8 to 38.5 | 58.4 | 4.6 to 5.3 | 0 | 17 KB |
| 7 objects, A-JOC | 100 | 35.5 to 35.8 | 44.3 | 7.1 to 7.4 | 0 | 19 KB |
| 7 objects, A-JOC with decorrelation | 100 | 39.4 to 39.5 | 46.7 | 3.3 to 3.5 | 0 | 21 KB |

No play had a late chunk. The time of the sink includes the wait for the queue. Thus most of it is spare time.

These are the long plays of the same day:

| Stream | Volume | Length | Decode and render, ms | Underruns | Late | Lowest free internal RAM |
|---|---:|---:|---:|---:|---:|---:|
| `514-tones-512` | 100 | 15 min | 37.5 | 0 | 0 | 12 KB |
| `514-tones-512` | 60 | 10 min | 37.6 | 0 | 0 | 15 KB |
| 7 objects, A-JOC with decorrelation | 100 | 10 min | 38.6 | 0 | 0 | 21 KB |

The player divides the output of each block (routing, volume, level meters and the interleave) between the two cores (`iclforge::render::process_outputs()`). It does so only while the decoder does not use the second core. Before this change, `514-tones-512` took 40.5 to 41.2 ms, and had 298 to 345 underruns in 360 frames.

## QEMU

The `qemu-system-riscv32` of ESP-IDF v6.1 emulates only the `esp32c3` of the RISC-V parts. `idf.py qemu` refuses this part, as it refuses the [ESP32-C6](esp32-c6.md#qemu). CI builds for it, and all figures on this page come from a board.

## Building

`firmware/baremetal/platform/esp32p4/` is the probe:

```bash
. $IDF_PATH/export.sh
cd firmware/baremetal/platform/esp32p4
idf.py set-target esp32p4
idf.py build                                  # -DICLFORGE_ESP_PROFILE=decoder by default
```

The component (`firmware/esp-idf/iclforge/CMakeLists.txt`) selects the `float` tier automatically, because the part has an FPU.

To flash a board in the download mode of the ROM, use the OTG connector ([Reading the console](#reading-the-console)):

```bash
python -m esptool --chip esp32p4 -p <OTG-PORT> -b 460800 \
  --before default-reset --after hard-reset write-flash \
  --flash-mode dio --flash-size 16MB --flash-freq 80m \
  0x2000 build/bootloader/bootloader.bin \
  0x8000 build/partition_table/partition-table.bin \
  0x10000 build/iclforge_probe_esp32p4.bin
idf.py -B build -p <CONSOLE-PORT> monitor
```

`idf.py flash` also works, if the build has the correct chip revision ([The chip revision](#the-chip-revision-and-what-it-blocks)).

There is no `run_esp32p4_probe.sh`, because CI has no board. `.github/workflows/_build.yml` only builds this probe.

## Where to go next

- [ESP32-S3](esp32-s3.md) is the primary target for a Wi-Fi Sendspin sink.
- [ESP32-C6](esp32-c6.md) is the smallest module of the family.
- [An ESP32-P4 sink](../../hearth/sink-esp32-p4.md) shows how to build and use the sink, with the v3.x kit and its screen.
- [Bare metal overview](index.md) shows how the pages in this section relate.
