# I2S player

This example decodes AC-3 on an ESP32-S3 and plays it on an I2S DAC.

The stream is the 5.1 fixture in `testdata/baremetal/fixture.hpp`, which the probe also uses. The output stage of the decoder (§7.8) folds it to stereo. The example writes it to I2S at 48 kHz and 16-bit, and repeats it.

## Wiring

Set three pins under `iclforge I2S player` in `idf.py menuconfig`:

| Signal | Other names | Default GPIO |
| --- | --- | --- |
| BCLK | SCK, SCLK | 5 |
| WS | LRCK, LRCLK | 6 |
| DOUT | SDIN, DIN, SD | 7 |

The defaults do not use the strapping pins (0, 45, 46), the USB pins (19, 20) or the console UART (43, 44). You can use each free GPIO. Connect the ground of the board to the ground of the DAC.

The code is for these two DACs, which do not need an MCLK signal:

- MAX98357A, an amplifier that drives a loudspeaker directly.
- PCM5102, with a line-level output. Set its jumper for the internal PLL.

If your DAC needs MCLK, set `std_cfg.gpio_cfg.mclk` in `i2s_player.cpp`.

## Running

```bash
. $IDF_PATH/export.sh
idf.py set-target esp32s3
idf.py -p <PORT> flash monitor
```

If you use the native USB connector of a DevKitC-1, add `SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.hw"`. The console then uses the same cable.

On that connector, the reset after the write can leave the chip in the download mode (`boot:0x0 (DOWNLOAD)`). The watchdog reset of `esptool` starts the application. It did this each time on an ESP32-S3 rev v0.2 on 2026-09-10:

```bash
cd build
python -m esptool --chip esp32s3 -p <PORT> --after watchdog-reset write-flash @flash_args
```

As an alternative, push the RESET button after the write, and then start `idf.py monitor --no-reset`.

A new board can have a USB application that does not answer `esptool`. For the first write, do these steps:

1. Hold the BOOT button.
2. Push the RESET button.
3. Release the BOOT button.

The USB port disconnects at each reset. If your terminal does not open it again, the first lines are lost.

## What it prints

The example prints one line for each pass of the fixture, which is 192 ms of audio. This line is from a DevKitC-1 at 240 MHz on 2026-09-10, with no DAC:

```
lap=152 frames=912 us_per_frame=9880 worst_frame_us=19296 realtime_permille=308 heap_free=284204 i2s_hz=48000 starved_buffers=16 wall_us_per_frame=32094
```

| Field | Meaning |
| --- | --- |
| `realtime_permille` | The decode time as a fraction of the play time. 1000 is real time. |
| `worst_frame_us` | The slowest frame. The DMA has 21 ms of audio, so one slow frame has no effect, but many slow frames do. |
| `i2s_hz` | The true rate of the peripheral, from the number of buffers that the DMA sent. |
| `starved_buffers` | The buffers that the DMA sent without new data. Each is 256 frames of silence. |
| `wall_us_per_frame` | The time of the loop for each frame, since the first pass. It goes down to 32,000. |

The I2S peripheral is a real clock, so a decoder that is too slow makes a sound that you can hear. CI runs the probe on QEMU, which cannot give correct times. In the line above, the sixteen empty buffers were all at the start, before the first frame.

**The buffers have 256 frames.** A frame has 1,536 samples, so each write ends at the end of a buffer. If two or more sent buffers wait, `i2s_channel_write` in ESP-IDF v6.1 starts a new buffer. It then sends the remaining part of the last buffer as zeros. Buffers of 240 frames thus gave 3 ms of silence in each 35 ms, and no counter showed it.

## What it costs

These sizes are from `idf.py size` on ESP-IDF v6.1. The build used `-Os`, with the slowest files of the decoder at `-O2`, and the USB console (`sdkconfig.hw`).

| Item | Bytes |
| --- | --- |
| Internal SRAM (DIRAM) of the image | 93,999 |
| Internal SRAM for the heap, estimate of the linker | 247,761 |
| I2S DMA buffers (4 × 256 frames, stereo, 16-bit) | 4,096 |
| Interleave buffer (one frame, static) | 6,144 |

The option `ICLFORGE_MINIMAL_HOT_O2` sets the `-O2` files (`libs/ac3/minimal.cmake`). It is on by default. With it, a frame takes 9.9 ms, and without it, 11.5 ms. It uses 7.6 KB of flash and no SRAM. To save this flash, set the option to off before `project()`.

The CI build has the UART console. On 2026-09-29, it used 97,263 bytes, and 244,497 stayed for the heap. This example has only the AC-3 decoder. A player for E-AC-3 or Atmos is larger ([the S3 page](../../../../../docs/platforms/bare-metal/esp32-s3.md)).

## Using the component in your own project

The `CMakeLists.txt` of this example uses the same two lines:

```cmake
set(EXTRA_COMPONENT_DIRS "/path/to/iclforge/firmware/esp-idf")
set(ICLFORGE_ESP_PROFILE "decoder")   # or "encoder"
```

Put the two lines **before** `include($ENV{IDF_PATH}/tools/cmake/project.cmake)`, because ESP-IDF looks for components there. `EXTRA_COMPONENT_DIRS` is the directory that contains the components: `firmware/esp-idf`, and not `firmware/esp-idf/iclforge`.

You can use only one of the two profiles in a build. The decoder and the encoders do not fit in the internal SRAM together. Before you change the profile, run `idf.py fullclean`.
