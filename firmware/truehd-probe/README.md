# truehd-probe

This program measures the TrueHD decoder of `libs/truehd` on an ESP32 chip. It decodes eight fixtures of `testdata/truehd` from the flash. It compares each result with the PCM hash of the strict decode of FFmpeg (`pcm_sha256` in `testdata/truehd/manifest.json`). The samples for the hash are 24-bit, shifted left by 8, as interleaved 32-bit little-endian words.

The program prints these results as `key=value` lines:

- The microseconds and the CPU cycles of an access unit, as the mean and the slowest. The program makes four passes and uses the lowest time of each unit.
- The time as a fraction of real time.
- The heap of the decoder, and the stack of the task.
- `result=pass` or `result=fail`, on the last line.

The program uses no network and no I2S. It uses PSRAM only with the overlay `sdkconfig.s3mem`. Thus the results are for the decoder alone. The build uses `-O2`, or `-Os` with `TRUEHD_PROBE_OPT=Os`. The results of the boards are in `results/`.

## Build

```
. D:\esp\esp-idf\export.ps1            # with IDF_TOOLS_PATH=D:\esp\tools
$b = 'D:\esp\build\iclforge\truehd-probe-esp32c6'
idf.py -B $b -DSDKCONFIG="$b\sdkconfig" -DIDF_TARGET=esp32c6 "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.c6" build
```

`sdkconfig.s3` and `sdkconfig.p4` are for the other two chips. Always use `-DSDKCONFIG`. Without it, `idf.py` writes `sdkconfig` into this directory, and the build for the next chip fails.

`CONFIG_TRUEHD_PROBE_TASK_STACK_BYTES` is the stack of the decode task, 128 KB by default. The decoder on `main` used about 60 KB, and 48 KB is too small. With the change of draft PR #1815, it used only 8,804 to 9,280 bytes on the S3 and the C6. On the S3, the heap of the decoder then went from 158,020 to 188,740 bytes.

### The S3 with the sink's memory settings

```
$b = 'D:\ac3bld\perf-c5\probe-s3-mem'
idf.py -B $b -DSDKCONFIG="$b\sdkconfig" -DIDF_TARGET=esp32s3 "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.s3;sdkconfig.s3mem" build
```

`sdkconfig.s3mem` comes after `sdkconfig.s3`. It has the memory settings of the Hearth sink on the S3:

- A 32 KB instruction cache.
- A 64 KB data cache with 64-byte lines.
- The code and the constants in PSRAM.

It does not have the QIO flash mode, because the bootloader sets that mode.

The heap of the decoder stays in internal RAM (`CONFIG_SPIRAM_USE_CAPS_ALLOC`). The overlay uses 55,112 bytes of the internal heap, so 221,708 bytes are free at the start.

These are the results of one run of each image on one ESP32-S3 (240 MHz, DIO flash), with the decoder of draft PR #1815. Each fixture had the correct hash. The time is a fraction of the length of the audio, and less than 1 is fast enough. The files are `results/esp32s3.txt` and `results/esp32s3-mem.txt`.

| Configuration | 5.1, 24 bit | 5.1, 16 bit | 2.0 at 192 kHz | Slowest unit, 5.1 24 bit | Least internal heap free |
|---|---:|---:|---:|---:|---:|
| `sdkconfig.s3` | 1.095 | 0.970 | 1.706 | 2,598.74 µs | 88,064 bytes |
| `sdkconfig.s3` and `sdkconfig.s3mem` | 0.931 | 0.823 | 1.573 | 1,105.94 µs | 32,952 bytes |

A 5.1 unit at 48 kHz has 40 samples, which is 833 µs of audio. With the overlay, the mean unit takes 776 µs, but the slowest takes longer than its audio. A player thus needs a ring.

The probe has no Wi-Fi and no I2S. In the Hearth sink with these settings, 5.1 at 24 bit is too slow: 23.9 ms for each 20 ms of audio. [The S3 page](../../docs/platforms/bare-metal/esp32-s3.md#truehd) gives the results.

With the decoder of `main` (`57fef9af0`), the PSRAM settings stopped the probe in the first decode. The cause is not known.

To read the console of that S3 after a write, use `esptool --after hard-reset`. With `--after watchdog-reset`, the console printed nothing.

Two more overlays help to find an error. Put them after the defaults:

| Overlay | Function |
|---|---|
| `sdkconfig.bisect` | It prints each step of the first unit. |
| `sdkconfig.trace` | It compiles the decoder with `-finstrument-functions` and turns on C++ exceptions. After an exception, it prints the last forty functions. Use `addr2line` on the `.elf` file to get their names. |

## Run on a board, and put the board back

The program goes into `ota_0` of the partition table of the sink, and you erase `otadata`. The chip then starts it. The bootloader, NVS (name, network and pairings) and `ota_1` do not change.

1. Reserve the board: `python tools/hearth/bench.py lock take <board>`.
2. Make the lease file `D:\ac3bld\board-<name>.lock` (see `D:\ac3bld\BOARD-LOCKS.md`).
3. Compare the MAC address with `tools/hearth/bench.json`.
4. Run the commands below. The first two **make a copy of the data that you replace**: `otadata` and all 4 MB of `ota_0`.

```
python -m esptool --port COMx read-flash 0x10000 0x2000 backup\otadata.bin
python -m esptool --port COMx read-flash 0x20000 0x400000 backup\ota0_full.bin
python -m esptool --port COMx erase-region 0x10000 0x2000
python -m esptool --port COMx write-flash 0x20000 <build>\iclforge_truehd_probe.bin
python capture.py COMx --seconds 400 --out result.txt
```

`capture.py` reads the console until it finds `result=`. It holds DTR and RTS low, so that the chip does not reset when the port opens.

Then put the image of the board back:

```
python -m esptool --port COMx write-flash 0x10000 backup\otadata.bin 0x20000 backup\ota0_full.bin
```

1. Read the two regions again, and compare their hashes with the copies.
2. Run `python tools/hearth/bench.py status --probe`. The board must answer `/status`.
3. Release the lease.

Do not leave a GDB session open on the USB-Serial-JTAG port of a board, and do not kill one. On the S3, the port then refused each write until the cable was disconnected and connected again.
