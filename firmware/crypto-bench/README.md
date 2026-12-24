# crypto-bench

This program measures cryptography on an ESP32 board, in CPU cycles. It measures SHA-256, HMAC-SHA-256 and the authenticated encryption of the Sendspin transport.

It compares two implementations:

- The PSA Crypto API, which the firmware uses. ESP-IDF sends its work to the SHA and AES peripherals of the chip.
- The portable C++ code of `iclforge::base::crypto`.

The program also makes sure that the two results are equal, bit for bit. For each operation, it measures the stack and the temporary heap. `main/crypto_bench.cpp` describes the method and the output. `tools/hearth/crypto_bench_report.py` makes the tables from a capture.

This is a measurement tool, and not firmware for a product. It prints to the USB Serial/JTAG console. It starts no Wi-Fi and no HTTP server, so the board is off the network until you put its image back.

## Build

```
. $IDF_PATH/export.ps1
idf.py -B D:/esp/build/iclforge/crypto-bench-esp32s3 "-DSDKCONFIG=D:/esp/build/iclforge/crypto-bench-esp32s3/sdkconfig" set-target esp32s3
idf.py -B D:/esp/build/iclforge/crypto-bench-esp32s3 "-DSDKCONFIG=D:/esp/build/iclforge/crypto-bench-esp32s3/sdkconfig" build
```

Use the same commands for `esp32c6` and `esp32p4`. Give each target its own build directory and its own `SDKCONFIG`, because the targets use the same source directory. ESP-IDF reads `sdkconfig.defaults.<target>` only when it makes a new `sdkconfig`.

The P4 settings are for the boards of revision 1.x (360 MHz). A kit of revision 3 uses the lines of `firmware/hearth-sink/sdkconfig.p4-rev3`.

## On a Hearth board

The project has the partition table of the Hearth sink. `bench_flash.py flash --app-only` thus writes only `app` and `otadata`. It does not change the bootloader, the table or NVS, which has the pairings and the network of the board.

Always reserve the board, and always put back its image. **The layout and the slot width are not in the flash. Each reset sets them to 2.0 and 32.**

1. Run `bench.py status --probe`.
2. Reserve the board: `bench.py lock take BOARD --session ID --purpose "crypto bench"`.
3. Make the older lease file `D:\ac3bld\board-<name>.lock`. In these files, the names of the two S3 boards are the opposite of the usual names. See `D:\ac3bld\BOARD-LOCKS.md`.
4. Record `bench.py snapshot BOARD`, `GET /layout` and `GET /slot-width`.
5. Read `otadata` (0x10000, 0x2000) with `esptool read-flash`, and keep the file.
6. Read the first megabyte of `ota_0` (0x20000, 0x100000) with `esptool read-flash`, and keep the file.
7. Write the image: `bench_flash.py flash BOARD --build-dir <this project's build> --session ID --app-only`. The command waits for an HTTP answer that does not come, and it exits with 1. It verified the write before that.
8. Capture the results: `bench.py console BOARD --seconds 70 --out capture.log`. The program prints one pass every 20 s.
9. Put the two files from steps 5 and 6 in a directory with a `flasher_args.json`. This file must give their offsets: `app` for the `ota_0` file, and `otadata`.
10. Run the command from step 7 with that directory. The board answers again on its first version.
11. Send `PUT /slot-width` and `PUT /layout` with the values from step 4. Then read the two values again.
12. Release the board: `bench.py lock release BOARD --session ID`. Then delete the lease file.

## The P4X kit: no USB, over OTA

The P4X kit (chip v3.2) is usually on Ethernet with power from the cable, and nothing is on its USB connector. It gets the program through a network update.

Its bootloader has app rollback (`firmware/hearth-sink/partitions.csv`). A new image must accept itself, and this program never does. Thus each reset, for example after a crash or a power cut, starts the earlier image again.

Build the program with the report on Ethernet and the overlay for revision 3:

```
idf.py -B D:/esp/build/iclforge/crypto-bench-esp32p4x-ota "-DSDKCONFIG=D:/esp/build/iclforge/crypto-bench-esp32p4x-ota/sdkconfig" \
    "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.p4-rev3" -DCRYPTO_BENCH_REPORT=ethernet set-target esp32p4
idf.py -B D:/esp/build/iclforge/crypto-bench-esp32p4x-ota "-DSDKCONFIG=D:/esp/build/iclforge/crypto-bench-esp32p4x-ota/sdkconfig" build
```

This build has the project name `iclforge_hearth_sink` and the version `crypto-bench-ota`, but it is not the sink. The update of the sink refuses other project names (`refuse_image` in `libs/device/include/iclforge/firmware_image.hpp`).

**The update overwrites the other slot.** Before you start, read `/firmware` to see what is in that slot.

1. Reserve the kit with the lease file and `bench.py lock take P4X`. `D:\ac3bld\BOARD-LOCKS.md` gives the persons that you must tell.
2. Record `GET /hardware`, `/firmware`, `/layout` and `/slot-width`.
3. Send the image: `bench_flash.py ota P4X --build-dir <that build> --session ID`. The command ends with a timeout error, because the image never accepts itself. The upload is correct.
4. Wait about two minutes for the pass. The program then starts the Ethernet port.
5. Get the results from TCP port 8080: `curl http://<address>:8080/ > capture.log`. DHCP gives the address.
6. Start the earlier image: `curl http://<address>:8080/restore`.
7. Make sure that `GET /hardware` gives the earlier version.
8. Send `PUT /slot-width` and `PUT /layout` with the values from step 2.
9. Release the two locks.

If you do not do step 6, the board starts the earlier image three minutes after the first read. It also does this fifteen minutes after its start.

## Report

```
python tools/hearth/crypto_bench_report.py --board esp32s3=s3.log --board esp32c6=c6.log \
    --board esp32p4=p4.log --board esp32p4x=p4x.log --pc crypto_bench_pc.json
```

The PC results come from `iclforge-cryptobench` (`tests/performance/crypto_bench.cpp`) with `--json-out`.
