# ESP32 memory layout

This page shows how the Hearth sink firmware (`hearth_sink`) uses flash and RAM on three ESP32 boards:

- an ESP32-S3-DevKitC-1-N16R8
- an ESP32-C6 with 4 MB or 16 MB of flash
- an ESP32-P4 of chip revision v1.x, or v3.x with the lyric panel.

It is for a developer who ports, tunes or debugs the firmware. It has the results only. The board pages ([ESP32-S3](esp32-s3.md), [ESP32-C6](esp32-c6.md), [ESP32-P4](esp32-p4.md)) and the sink guides explain the measurements.

## Reading the figures

Each image is built from a **profile**. A profile is a locked list of `sdkconfig` fragments, the values that control the memory, and the size limits (budgets) of the image. [`profiles.json`](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/profiles.json) has the five profiles, and [the README of the firmware](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md#build-profiles) lists them. On this page, a value from a profile is a setting. A value with a build and a date is a measurement.

| Term | Meaning |
|---|---|
| **Static internal RAM** | The `DIRAM` figure of `idf.py size`: the code in RAM, `.data` and `.bss`. It is taken before `app_main` runs |
| **Internal heap** | The remaining internal RAM, for `malloc`, task stacks, the Wi-Fi buffers and the decoder. "Free" is `heap_caps_get_free_size(MALLOC_CAP_INTERNAL \| MALLOC_CAP_8BIT)` |
| **Largest free block** | The largest single allocation that the internal heap can make. A stack or a ring is one allocation, so it must fit in this block |
| **PSRAM** | External RAM behind the data cache. With `CONFIG_SPIRAM_USE_MALLOC`, `malloc` selects the memory by size. A block smaller than `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` goes to internal RAM first. A larger block goes to PSRAM first. If the first memory is full, `malloc` uses the other |
| **Baseline** | The record of the board tests for a profile, in [`firmware/hearth-sink/baselines/`](https://github.com/iainchesworthlabs/iclforge/tree/main/firmware/hearth-sink/baselines). The test starts a board eight times, and then plays each stream five times. The boot figures come from the `budget:` line of the board, with Wi-Fi and the Sendspin player on. A range on this page is the range of the eight starts |

These are the baselines, with UTC dates:

| Baseline | Board | Image | Date |
|---|---|---|---|
| `s3-n16r8` | S3a | `v0.14.0-beta.1` | 2026-12-26 |
| `c6-16mb` | C6 | `v0.15.0-beta.1-5-gdc240c966-di` | 2026-12-31 |
| `p4-rev1` | P4b | `v0.15.0-beta.1-15-ge363bb697` | 2026-12-31 |
| `p4-rev3` | P4X, with its panel | `v0.14.0-beta.1-47-g2c7f7e642-d` | 2026-12-29 |

`c6-4mb` has no test board and no baseline. The S3 profile now uses internal RAM first only for allocations below 4 KB (`sdkconfig.psram-4k`). S3 measurements from before 2026-10-28 on this page used 16 KB.

## Side by side

| | ESP32-S3 (N16R8) | ESP32-C6 | ESP32-P4 |
|---|---|---|---|
| Profile and its release image | `s3-n16r8` (`hearth-sink-esp32s3`) | `c6-4mb` (`hearth-sink-esp32c6`); `c6-16mb` (`hearth-sink-esp32c6-16mb`) | `p4-rev1` (`hearth-sink-esp32p4-rev1`); `p4-rev3` (`hearth-sink-esp32p4-rev3`, with the panel) |
| Cores and arithmetic | Two Xtensa LX7 at 240 MHz with a single-precision FPU; `float` | One RISC-V at 160 MHz with no FPU; fixed point | Two RISC-V at 360 MHz (v1.x) or 400 MHz (v3.x) with a single-precision FPU; `float` |
| Internal RAM | 512 KB | 512 KB, shared with the radio | 768 KB, and 32 KB of low-power SRAM that is not in the heap |
| PSRAM | 8 MB, octal, 80 MHz | None | 32 MB, hex, 200 MHz |
| Flash | 16 MB, QIO | 4 MB or 16 MB, QIO | 16 MB, QIO at 80 MHz |
| Partition table and application slots | `partitions.csv`, two of 4 MiB | `partitions_c6.csv`, two of 1.875 MiB (4 MB); `partitions.csv` (16 MB) | `partitions.csv`, two of 4 MiB |
| Space for the bootloader | 32,768 bytes from 0x0 | 32,768 bytes from 0x0 | 24,576 bytes from 0x2000 |
| Where the code runs | PSRAM, copied at start: 2.3 MB of the 8 | Flash, through the cache | PSRAM, copied at start |
| Caches | Instruction 32 KB; data 64 KB in 64-byte lines | 16 KB for code and data, in 32-byte lines | 16 KB instruction cache, and a 128 KB L2 cache in 64-byte lines |
| Wi-Fi | Its code in RAM; its buffers go to PSRAM first | Its code in flash | On the ESP32-C6 of the board; the buffers of the SDIO link in PSRAM |
| Static internal RAM, and its budget | 176,854; 185,000 | 111,823; 117,000 | 166,948 for `p4-rev3`; 175,000. No figure for v1.x |
| Internal heap free at boot, with Wi-Fi and the Sendspin player | 86,507 to 103,299 | 142,996 to 146,768 | 264,343 to 264,375 for `p4-rev1`; 103,827 to 103,911 for `p4-rev3` |
| Largest free block then | 45,056 on each boot | 126,976 to 131,072 | 172,032 for `p4-rev1`; 73,728 for `p4-rev3` |
| `malloc` uses internal RAM first below | 4,096 bytes; 512 bytes during an AC-4 play | All sizes | 16,384 bytes |
| Stack of the decode task | 40,960 bytes for an HTTP play and 73,728 for a Sendspin stream, in PSRAM | 32,768 internal for an HTTP play; 24,576 internal for a Sendspin stream | The sizes of the S3, internal. In `p4-rev3`, both are in PSRAM |
| Sendspin ring | 1,048,576 bytes in PSRAM | 65,536 bytes, internal | 1,048,576 bytes in PSRAM |
| Memory limit for a play | AC-4: 286,365 bytes of heap. No limit for AC-3 and E-AC-3 | HTTP play: 160,796 bytes of internal RAM. Sendspin: 2 coded channels. AC-4: 286,365 bytes of heap | AC-4: 286,365 bytes of heap. No limit for AC-3 and E-AC-3 |
| Lowest internal heap free, AC-3 2.0 on Sendspin | 77,599 | 105,604 | 228,559 |
| Lowest internal heap free, E-AC-3 2.0 on Sendspin | 57,347 | 79,948 | 207,447 |

The heap rows come from the baselines. The two last rows for the P4 are for `p4-rev1`. The static RAM row is `idf.py size` on builds of 2026-10-12 and 2026-10-13.

## The flash map

Each board has two application slots, `ota_0` and `ota_1`. The `otadata` partition selects the slot that boots. The partition table is at 0x8000, and the bootloader is below it.

```text
partitions.csv: 16 MB of flash (the S3, the P4, and a C6 built with sdkconfig.flash16mb)

name      type  offset    size                 what
nvs       data  0x009000  0x006000    24 KiB   the board's name, network and pairings
phy_init  data  0x00F000  0x001000     4 KiB
otadata   data  0x010000  0x002000     8 KiB   which application slot boots
ota_0     app   0x020000  0x400000     4 MiB   application slot; a USB flash writes this one
ota_1     app   0x420000  0x400000     4 MiB   application slot
coredump  data  0x820000  0x010000    64 KiB   a panic's core dump (the S3 image writes none)
audio     data  0x830000  0x040000   256 KiB   the sample stream the partition source reads
storage   fat   0x870000  0x040000   256 KiB   the FAT volume of the fatfs source
reserve   data  0x8B0000  0x400000     4 MiB   unused; the table ends at 0xCB0000

partitions_c6.csv: 4 MB of flash (any C6 module)

nvs       data  0x009000  0x006000    24 KiB
phy_init  data  0x00F000  0x001000     4 KiB
otadata   data  0x010000  0x002000     8 KiB
ota_0     app   0x020000  0x1E0000  1.875 MiB
ota_1     app   0x200000  0x1E0000  1.875 MiB
coredump  data  0x3E0000  0x010000    64 KiB   the table ends at 0x3F0000; no audio, no storage
```

The two files are [`partitions.csv`](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/partitions.csv) and [`partitions_c6.csv`](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/partitions_c6.csv).

- **An update over the network** writes the slot that is not in use, and the new image boots on trial. If the board resets before the image accepts itself, the other slot boots again (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`). [Sink firmware](../../hearth/sink-firmware.md#what-the-board-does-during-an-update) has the sequence.
- **A USB flash** writes the bootloader, the partition table, an empty `otadata`, the application (into `ota_0`), `audio` and `storage`. An empty `otadata` boots `ota_0`, and nothing is on trial.
- **Nothing writes `nvs`.** It is at 0x9000 in the two tables. Thus a board keeps its name, its network and its pairings.
- **The partition table, the flash size, the flash mode and the bootloader** change only over USB. The flash mode (DIO or QIO) belongs to the bootloader.

## Heap floors, and how a refusal is reported

A decoder that cannot allocate memory calls `abort()`, which starts the board again and ends its Sendspin session. The floors refuse a play before that. Each floor is the minimum for the smallest stream, and a wider stream needs more.

**The boot budget line.** When the network and the Sendspin player are on, the board prints `budget: when=boot net=1 internal_free=... largest=... ask_ring=... ask_decode_stack=... ask_fetch_stack=... ask_total=... ask_biggest=... headroom=... floor=... verdict=...`. The `ask` values are the ring and the stacks that an HTTP play takes from internal RAM. `headroom` is the largest free block minus the largest `ask`. These are the values of `verdict`:

| `verdict` | Meaning |
|---|---|
| `ok` | There is sufficient memory |
| `short-block` | No free block holds the largest `ask` |
| `short-total` | The total free memory is too small |
| `below-floor` | The floor for an HTTP play refuses the play |

**The HTTP play floor** is `CONFIG_ICLFORGE_EXAMPLE_PLAY_MIN_FREE_BYTES`: 160,796 in the two C6 profiles, and 0 in the others. A `POST /play` with less free internal RAM fails immediately. `GET /status` shows `"failed": true` and `"why": "memory"`, with the free bytes in `error`. The console shows `player: a play here needs 160796 bytes of internal RAM free and N are: refused (CONFIG_ICLFORGE_EXAMPLE_PLAY_MIN_FREE_BYTES)`. This floor has no effect on a Sendspin stream.

**The AC-4 floor** is 286,365 bytes of heap, with PSRAM. This is the smallest peak of all the AC-4 test streams. Below it, an HTTP play fails with `"why": "memory"` and `player: AC-4 needs at least 286365 bytes of heap and N are free: refused`. For a Sendspin stream, the same line starts with `burst player:`. In practice, only a part with no PSRAM is below this floor.

**Coded channels on Sendspin** (`CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_MAX_CODED_CHANNELS`): 2 on the C6. The player refuses a wider syncframe before it makes a decoder. The console shows `burst player: refusing a 6-channel syncframe: more than the 2 this part decodes in this build` one time for each stream. Each refused chunk counts as invalid.

**A lyric document** needs free internal RAM of three times its size and 8,192 bytes. If PSRAM has no space, it needs twelve times its size. If not, the console shows `sendspin: lyrics not taken: N bytes of internal heap free, M needed`, and the stream plays without lyrics.

**An allocation that fails** prints `heap: <function> could not allocate N bytes (caps 0x...); internal free X, largest Y` before the abort. `tools/checks/check_esp_console.py` refuses a console record with this line.

CI runs the S3 under QEMU. The set of streams and the Sendspin configuration must keep 20,480 bytes of internal RAM free, and the decode lane configuration must keep 204,800 ([ESP32-S3](esp32-s3.md#hearth-sink)).

## ESP32-S3 (N16R8)

The ESP32-S3-DevKitC-1-N16R8 has 16 MB of flash and 8 MB of octal PSRAM. Internal RAM is the limit of this board. Wi-Fi, lwIP, two HTTP servers, mDNS, the Sendspin session and the decoder share it.

| | Figure | Source |
|---|---|---|
| Flash | 16 MB in QIO mode (`sdkconfig.s3-fast`), with 4 MiB slots. Budgets: application 2,750,000 bytes, bootloader 32,768. QIO saves 8 % to 15 % of an AC-4 frame, and 11 % to 19 % of an AC-3 or E-AC-3 frame | `profiles.json`; `hearth-eb2c64`, 2026-10-10 ([Playback speed](esp32-s3.md#playback-speed)) |
| Internal RAM | 524,288 bytes. The instruction bus alone uses 32,768 at 0x40370000: 16 KB of instruction cache and 16 KB of IRAM. The other 491,520 are for data, minus the data cache | [Memory](esp32-s3.md#memory) |
| Caches | Instruction 32 KB (`sdkconfig.psram`), which is 16 KB above the minimum. Data 64 KB in 64-byte lines (`sdkconfig.s3-fast`, `sdkconfig.s3-dcache`), which takes 32 KB more of the heap than a 32 KB cache. An AC-4 play then starts with 62 KB free, not 95 | `hearth-eb2c64`, 2026-10-11 ([Playback speed](esp32-s3.md#playback-speed)) |
| Code and constants | In PSRAM (`CONFIG_SPIRAM_FETCH_INSTRUCTIONS`, `CONFIG_SPIRAM_RODATA`): 2.3 MB of the 8 MB. The three settings use about 1 KB of internal RAM | `sdkconfig.s3-fast` |
| Static internal RAM | 176,854 bytes, budget 185,000. The default configuration with no network has 88,563, with 46,232 of `.bss` | `idf.py size`, 2026-10-12; [the cost table in the README](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md#what-it-costs) |
| Heap with no network | 304,680 bytes free, largest block 241,664, in the footprint probe (16 KB instruction cache, 32 KB data cache). A board had 316,196 free on 2026-09-11 | QEMU, 2026-09-29 ([Memory](esp32-s3.md#memory), [Contiguity](esp32-s3.md#contiguity)) |
| Heap at boot, with Wi-Fi and the Sendspin player | 86,507 to 103,299 bytes free | Baseline `s3-n16r8` |
| Largest free block, with Wi-Fi | 45,056 bytes. In the images of 2026-10-12 it was 31,744, and a decode stack of 40,960 bytes in internal RAM then made `POST /play` fail with `could not allocate ... bytes`. For this reason, the stack is in PSRAM | Baseline; the failure on two boards, 2026-10-12 |
| In PSRAM | The items in [the list below](#what-the-s3-keeps-in-psram) | `profiles.json` |
| The 512-byte rule | During an AC-4 play, `malloc` uses internal RAM first only below `CONFIG_ICLFORGE_AC4_INTERNAL_BELOW`, 512 bytes on this part. The player sets 4,096 again after the play. The decoder then keeps 3 to 14 KB in internal RAM, and 0.42 to 1.83 MB in PSRAM. A limit of 4,096 saved 1 % to 2 % of a frame, but used 23 to 42 KB more internal RAM. A limit of 8,192 or more left only 0.4 to 5 KB | [Where its memory goes](esp32-s3.md#where-its-memory-goes); `hearth-eb2c64`, 2026-10-10 ([The 512-byte limit stays](esp32-s3.md#the-512-byte-limit-stays)) |
| In internal RAM | The I2S queue: 12 descriptors of 256 frames, 24 KB for 2.0 in 32-bit slots. Allocations below the limit. Interrupt handlers, and code that runs with the flash cache off | [What stays in internal RAM, and why](esp32-s3.md#what-stays-in-internal-ram-and-why) |
| Core dump | None (`CONFIG_ESP_COREDUMP_ENABLE_TO_NONE`). It needs 4,016 bytes of internal RAM | `idf.py size`, 2026-09-25 |
| Floors | No HTTP play floor. PSRAM is sufficient for the AC-4 floor. The only internal `ask` is the 8,192-byte fetch stack, so `headroom` is 26,624 and `verdict` is `ok` | Baseline |

This is the memory for each codec. The Sendspin figures for AC-3 and E-AC-3 come from an image with the older 16 KB limit:

| Stream | Decoder peak | During a play | Source |
|---|---|---|---|
| AC-3 5.1 | 56,597 bytes | Sendspin: 21 to 79 KB of internal heap free at the lowest | Peak: a P4 board, 2026-09-23 ([What the part carries](esp32-p4.md#what-the-part-carries)). Sendspin: S3b, `ce0e099db`, 2026-10-12 ([AC-3 and E-AC-3 in the Hearth player](esp32-s3.md#ac-3-and-e-ac-3-in-the-hearth-player)) |
| E-AC-3 5.1 | 102,342 bytes with AHT, spectral extension and coupling; 129,657 with enhanced coupling | Sendspin: 0.8 to 14 KB free | The same |
| E-AC-3 7.1.4 | 167,386 bytes as coded, 173,794 folded to stereo, 195,025 with objects on 7.1.4 | Sendspin: 23 to 1,100 bytes free | Peak: QEMU, 2026-09-29. Sendspin: the same |
| AC-4 2.0 | 286,365 to 418,110 bytes | HTTP: 0.40 to 0.43 MB of PSRAM, and 77 to 80 KB of internal RAM free. With the 64 KB cache, 31 to 49 KB free for all layouts. Sendspin: 47 to 74 KB free (2026-10-29) | [Where its memory goes](esp32-s3.md#where-its-memory-goes), [On the board](esp32-s3.md#on-the-board), [AC-4 from a server](esp32-s3.md#ac-4-from-a-server) |
| AC-4 5.1 | 696,375 to 859,616 bytes | HTTP to 5.1: 0.78 to 1.06 MB of PSRAM, and 72 to 78 KB free. The decode stack used 32,560 bytes in A-CPL mode 3. On Sendspin, the image reports 2 channels, and the server sends PCM | The same |
| AC-4 5.1.4 | 1,494,319 bytes | HTTP to 5.1.4: 1.71 to 1.82 MB of PSRAM, and 62 to 75 KB free. It fits, but the decode takes more than two times real time | The same; [Playback speed](esp32-s3.md#playback-speed) |
| TrueHD 5.1 | 188,740 bytes of internal heap | Probe only: 88,064 bytes free with its own settings, and 32,952 with the memory settings of the sink. This probe had no Wi-Fi, no I2S and no player | `firmware/truehd-probe` on a board ([TrueHD](esp32-s3.md#truehd)) |

With the 16 KB limit, the AC-3 and E-AC-3 decoders and the network filled the internal RAM. An E-AC-3 stream left only 247 to 543 bytes free, and an allocation that fails starts the board again. For this reason, the limit is now 4 KB. In the baseline, an E-AC-3 2.0 stream leaves 57,347 bytes free. The decode of an E-AC-3 stream takes about 14 % longer (`sdkconfig.psram-4k`).

A new internal allocation in the player is thus a risk. [The sink guide](../../hearth/sink-esp32-s3.md#memory) shows the console messages.

### What the S3 keeps in PSRAM

- The code and the constants.
- The two rings: 32,768 bytes for an HTTP play, and 1,048,576 for Sendspin.
- The stack of the decode task: 32,768 bytes, or 40,960 with AC-4. This saves 28 KB of internal RAM. A 2.0 A-SPX frame takes 4 % to 5 % longer ([The decode stack goes in PSRAM](esp32-s3.md#the-decode-stack-goes-in-psram)).
- The stack of the decode lane (16,384 bytes), and its working memory for enhanced coupling (23 KB).
- With AC-4, the stack of the worker on the second core (32,768 bytes).
- Allocations of 4 KB or more.
- The buffers of Wi-Fi and lwIP, which go to PSRAM first.
- The last 16 KiB of the console.
- A lyric document with a maximum of 2,048 bytes of text.

## ESP32-C6 (4 MB and 16 MB)

This part has one core, no FPU and no PSRAM. The code runs from flash. The buffers of the player, the Wi-Fi buffers and the decoder share the 512 KB. Only the partition table is different between the two images. Memory is the limit, and the sink plays AC-3 and E-AC-3 with a maximum of two coded channels ([An ESP32-C6 sink](../../hearth/sink-esp32-c6.md)).

| | Figure | Source |
|---|---|---|
| Flash | QIO mode (`sdkconfig.c6`). `c6-4mb` has 1.875 MiB slots, and an application budget of 1,966,080 bytes, which is the slot. `c6-16mb` has 4 MiB slots (`sdkconfig.flash16mb`), and a budget of 2,000,000. The bootloader budget is 32,768. QIO keeps about 8 % of the part idle, and DIO keeps 1 % | `profiles.json`; AC-3 2.0 on Wi-Fi, 2026-09-17 |
| Cache | 16 KB for code and data, in 32-byte lines. For this reason, the tables of the fixed-point transform are in `.data`. As constants in flash, they made a burst 1.5 % of the part slower | The C6 board, `c6-16mb` ([#1511](https://github.com/iainchesworthlabs/iclforge/pull/1511), 2026-10-13) |
| Wi-Fi code | In flash. `CONFIG_ESP_WIFI_IRAM_OPT`, `_EXTRA_IRAM_OPT`, `_RX_IRAM_OPT`, `_SLP_IRAM_OPT` and `CONFIG_ESP_PHY_IRAM_OPT` are off (`sdkconfig.sendspin-c6`) | The probe, 2026-09-15 ([WiFi's code kept in flash](esp32-c6.md#wifis-code-kept-in-flash)) |
| Static internal RAM | 111,823 bytes for the two images, budget 117,000: `.bss` 43,664, `.data` 21,655, and code in RAM | `idf.py size`, 2026-10-12 and 2026-10-13 ([#1474](https://github.com/iainchesworthlabs/iclforge/pull/1474), [#1511](https://github.com/iainchesworthlabs/iclforge/pull/1511)) |
| Heap with no network | 383,416 bytes free, largest block 352,256, in the footprint probe | A board, 2026-09-15 ([Memory](esp32-c6.md#memory)) |
| Heap at boot, with Wi-Fi and the Sendspin player | 142,996 to 146,768 bytes free, largest block 126,976 to 131,072 | Baseline `c6-16mb` |
| Memory for a Sendspin stream | A ring of 65,536 bytes, a decode stack of 24,576, and chunks of 4,096 bytes maximum. No delay lines and no lyric document. With a 64 KB ring, the largest block was 1,824 bytes, and a Wi-Fi receive buffer needs 1,848 | `sdkconfig.sendspin-c6`, 2026-09-17 to 2026-09-20 |
| Memory for an HTTP play | 134,008 bytes: the ring (32,768), the decode stack (32,768), the fetch stack (8,192), the I2S queue (12,672) and the smallest decoder (47,608, AC-3 1/0) | `sdkconfig.sendspin-c6` |
| I2S queue | 12 descriptors of 256 frames in 16-bit slots: 12,288 bytes for 2.0, with 384 of descriptors. Eight TDM slots need 49 KB | `sdkconfig.sendspin-c6` |
| Core dump and log | A core dump is on, and uses 1,140 bytes of static RAM. `GET /log` keeps the last 2 KiB of the console | `idf.py size`, 2026-09-25 |
| Opus | 27,060 bytes of decoder state, and about 16.4 KB of the 24 KB decode stack | [Opus from a server](esp32-c6.md#opus-from-a-server) |
| Floors | An HTTP play needs 160,796 bytes of free internal RAM: the 134,008 above, and 26,788 for the network. The board has less at boot, so it refuses each HTTP play, and the boot line shows `verdict=below-floor`. It also refuses a Sendspin stream with more than 2 coded channels. An image with the AC-4 decoder refuses an AC-4 play below 286,365 bytes | Baseline `c6-16mb` |

This is the memory for each codec, in the fixed-point tier:

| Stream | Decoder peak | In the sink | Source |
|---|---|---|---|
| AC-3 2.0 | 49,328 bytes | 105,604 bytes free at the lowest on Sendspin | Probe, 2026-09-15; baseline `c6-16mb` |
| E-AC-3 2.0 | 108,094 bytes. A 2.0 stream with coupling now uses 24,576 less ([#1494](https://github.com/iainchesworthlabs/iclforge/pull/1494)) | 79,948 bytes free on Sendspin | The same |
| AC-3 5.1 and E-AC-3 5.1 | 56,685 and 164,066 bytes. E-AC-3 now uses 109,806 | Refused. The two streams fit in the probe with Wi-Fi. In the sink, each stopped in about 12 seconds, because an allocation failed. There is no recorded new run with the smaller decoder | Probe, 2026-09-15 ([Memory](esp32-c6.md#memory)). Sink, 2026-09-22 ([An ESP32-C6 sink](../../hearth/sink-esp32-c6.md)) |
| E-AC-3 7.1.4 | 227,662 bytes. The CI probe now has 174,850 | Refused | 2026-09-15 ([ESP32-C6](esp32-c6.md)) |
| AC-4 | 286,365 to 426,918 bytes for 2.0, 704,311 to 868,424 for 5.1, 1,502,903 for 5.1.4 | Refused: a play starts with 117,328 bytes free. Hearth sends PCM | Cortex-M3 leg, 2026-10-03. `hearth-db4c40`, 2026-10-10 ([AC-4](esp32-c6.md#ac-4)) |

On this board, each byte of static RAM is a byte less of heap. [#1474](https://github.com/iainchesworthlabs/iclforge/pull/1474) removed 27,776 bytes of static tables. A stereo stream does not use their coding tools. They were for enhanced coupling (10,240 and 5,536), transient pre-noise (3,072) and the MDCT of the object decoder (8,928).

## ESP32-P4 (v1.x, and v3.x with the panel)

The P4 has the most internal RAM and 32 MB of PSRAM, but no radio. Wi-Fi comes from the ESP32-C6 on the board, through SDIO. The two chip generations need two images, and each image refuses the other chip ([An ESP32-P4 sink](../../hearth/sink-esp32-p4.md#two-chips-two-images)). Unless the table says different, the measurements come from a DFRobot FireBeetle 2 with chip revision v1.3.

| | Figure | Source |
|---|---|---|
| Chip revision | `p4-rev1`: v1.0 to v1.99, 360 MHz. `p4-rev3`: v3.1 to v3.99, 400 MHz, with the lyric panel | `profiles.json` ([The chip revision](esp32-p4.md#the-chip-revision-and-what-it-blocks)) |
| Flash | 16 MB in QIO mode at 80 MHz (`sdkconfig.p4`), with 4 MiB slots. The application budget is 3,400,000 bytes for `p4-rev1` and 3,950,000 for `p4-rev3`, which has 473 KB of fonts. QIO saves 14 % to 25 % of an AC-4 frame, and 4 % to 8 % of an AC-3 or E-AC-3 frame | 2026-10-02 ([Flash mode](esp32-p4.md#flash-mode)) |
| Bootloader | It must fit in 24,576 bytes, from 0x2000 to the partition table. For v1.x, it has 24,368 with the Info log level and QIO. For v3.x, it has 25,152 with Info, which is too large. `p4-rev3` thus uses the Warn level, with 22,448 | `sdkconfig.p4`; `sdkconfig.p4-rev3`, 2026-10-12 |
| Internal RAM | 768 KB. The footprint probe, with no network and no PSRAM, had 514,820 bytes free at boot, and a largest block of 385,024 | A board, 2026-09-23 ([Memory](esp32-p4.md#memory)) |
| Low-power SRAM | 32 KB at 0x50108000, with no cache: 174 to 195 cycles for each access, against 6 to 7 for the main RAM. `CONFIG_ESP_SYSTEM_ALLOW_RTC_FAST_MEM_AS_HEAP=n` keeps it out of the heap. With it in the heap, the 29.97 fps converter took 93.8 ms for a frame, not 12.0. The 8 KB of tightly coupled memory at 0x30100000 is in the heap, and has no measurement | 2026-10-01 and 2026-10-02 ([The low-power SRAM](esp32-p4.md#the-low-power-sram)) |
| Caches | A 16 KB instruction cache, and a 128 KB L2 cache in 64-byte lines. The firmware runs from PSRAM (`CONFIG_SPIRAM_XIP_FROM_PSRAM`): 1.4 MB of code and 0.8 MB of constants with AC-4. This saves 14 % to 36 % of the time of a frame on one core, and uses no internal RAM | 2026-10-11 ([The firmware in PSRAM and the second core](esp32-p4.md#the-firmware-in-psram-and-the-second-core)) |
| Static internal RAM | 166,948 bytes for `p4-rev3`, budget 175,000. The v1.x profile has no budget and no recorded figure | `idf.py size`, 2026-10-12 |
| Heap at boot, with Wi-Fi and the Sendspin player | `p4-rev1`: 264,343 to 264,375 free, largest 172,032. `p4-rev3`: 103,827 to 103,911 free, largest 73,728 | Baselines `p4-rev1` and `p4-rev3` |
| In PSRAM | The firmware, and allocations of 16 KB or more. The two rings (32,768 and 1,048,576 bytes), the stack of the decode lane (16,384), and the last 16 KiB of the console. The buffers of the SDIO link, about 31 blocks of 1,536 bytes (`CONFIG_ESP_HOSTED_MEMPOOL_PREFER_SPIRAM`). A lyric document with a maximum of 16,384 bytes of text | `profiles.json`, `sdkconfig.p4` |
| In internal RAM | The stack of the decode task: 40,960 bytes for an HTTP play, and 73,728 for a Sendspin stream. The AC-4 decoder uses 19 to 30 KB. In `p4-rev3`, both stacks are in PSRAM. With AC-4, the stack of the worker on the second core for an HTTP play: 24,576 bytes. A core dump uses 3,652 bytes of static RAM | 2026-10-02 ([What the decoder holds](esp32-p4.md#what-the-decoder-holds)); `firmware/esp-idf/iclforge/src/player.cpp` |
| I2S queue | In internal RAM: 12 descriptors of 256 frames, 24 KB for 2.0, or 196 KB for a TDM frame of sixteen slots | `profiles.json` |
| Allocation policy | The policy of ESP-IDF: internal RAM first below 16,384 bytes, and `CONFIG_ICLFORGE_AC4_INTERNAL_BELOW` is also 16,384. A limit of 512 bytes left 281 to 298 KB of internal RAM free, but a frame took 1.08 to 1.24 times as long | 2026-10-02 ([Allocation policy](esp32-p4.md#allocation-policy)) |
| Panel (`p4-rev3`) | All in PSRAM. The frame buffer has 1,228,800 bytes (1024 by 600 at 16 bits), and the two render buffers have 81,920 each. The LVGL heap has the glyph caches, with about 100 KB maximum for each of four faces. The stack of the screen task has 16,384 bytes | `sdkconfig.panel`; a v1.3 board with no panel ([Memory and time](../../hearth/sink-esp32-p4.md#memory-and-time)) |
| Floors | No HTTP play floor. PSRAM is sufficient for the AC-4 floor. On Sendspin, the AC-4 image reports 10 channels, so a 5.1.4 stream plays. For an E-AC-3 stream with more than 12 objects, the board plays the bed | Board 1, 2026-10-12 ([AC-4 from a server](esp32-p4.md#ac-4-from-a-server)) |

This is the memory for each codec:

| Stream | Decoder peak | Internal RAM free at the lowest | Source |
|---|---|---|---|
| AC-3 5.1 | 56,597 bytes | 228,559 bytes for AC-3 2.0 on Sendspin | Probe, 2026-09-23 ([What the part carries](esp32-p4.md#what-the-part-carries)); baseline `p4-rev1` |
| E-AC-3 5.1 | 102,342 bytes | Sendspin: 207,447 bytes for 2.0, and 211 to 218 KB for 5.1 on the AC-4 image | The same; board 1, 2026-10-12 |
| E-AC-3 7.1.4 | 167,386 bytes as coded. The eleven files of the stream set have 80,922 to 256,584 | Sendspin: 108 KB or more | Probe, 2026-09-23 ([Stream set](esp32-p4.md#stream-set)); board 1, `ce0e099db`, 2026-10-12 ([AC-3 and E-AC-3 in the Hearth player](esp32-p4.md#ac-3-and-e-ac-3-in-the-hearth-player)) |
| AC-4 2.0 | HTTP: 0.58 to 0.63 MB of internal RAM and PSRAM | HTTP: 4 KB. Sendspin: 14 to 28 KB, or 2.9 KB with the frame-rate converter | Board 2, 2026-10-02 ([Decode time and memory](esp32-p4.md#decode-time-and-memory)); board 1, 2026-10-12 ([AC-4 from a server](esp32-p4.md#ac-4-from-a-server)) |
| AC-4 5.1 | HTTP to 5.1: 1.06 to 1.36 MB | HTTP: 2 to 8 KB. Sendspin: 3.9 to 31 KB | The same |
| AC-4 5.1.4 | HTTP to 5.1.4: 2.06 to 2.18 MB | HTTP: 1 KB. Sendspin: 16 KB or more | The same; [5.1.4 from a server](esp32-p4.md#514-from-a-server) |

An AC-4 play fills the internal RAM of this board. The blocks of 8 to 16 KB go to internal RAM until it is full. The large blocks go to PSRAM: 0.24 MB for 2.0, 0.7 to 1.0 MB for 5.1, and 1.7 to 1.8 MB for 5.1.4. This is the faster arrangement. There is no recorded run of a network update or a lyric document during an AC-4 stream ([AC-4 from a server](esp32-p4.md#ac-4-from-a-server)).

## Rules of thumb

### What to keep out of internal RAM

- **A block that is almost as large as the largest free block.** On an S3 with Wi-Fi, that is 34,816 bytes. Put a 32 KB stack or a ring in PSRAM with its own option: `CONFIG_ICLFORGE_EXAMPLE_DECODE_STACK_IN_PSRAM`, `..._SENDSPIN_DECODE_STACK_IN_PSRAM` or `..._RING_IN_PSRAM`. The size rule of `malloc` has no effect on a task stack. FreeRTOS takes it from internal RAM, unless you create the task with capabilities.
- **Static tables in functions, for optional coding tools.** They are `.bss` in each image, also if no stream uses the tool. Make the table a member of the heap object that exists only while the tool runs, or a constant in flash.
- **Constants, if a cache miss is cheap.** On the S3 and the P4, the code and the constants run from PSRAM. On the C6, a table that the decoder reads in each block stays in `.data`, because the code shares the 16 KB cache ([#1511](https://github.com/iainchesworthlabs/iclforge/pull/1511)).
- **`thread_local` buffers.** FreeRTOS takes the thread-local area of each task from the stack of that task, and its size comes from the full image. A `thread_local` buffer of 32 KB thus adds 32 KB to each task. The IPC task of ESP-IDF has a 1 KB stack, so the application fails before `app_main` <!-- ste-off -->([What the port required from the library](esp32-s3.md#what-the-port-required-from-the-library))<!-- ste-on -->.
- **Documents with many small blocks.** The peak of a parsed lyric document is about ten times its text, and each block is below 16 KB. The Sendspin player reads and keeps it with PSRAM first, for that task only (`PsramScope`).
- **Buffers that keep their largest size.** A JSON document of more than 4,096 bytes releases the receive buffers of the Sendspin player. Audio chunks keep them, so a stream does not allocate memory for each chunk ([#1408](https://github.com/iainchesworthlabs/iclforge/pull/1408)).
- **The low-power SRAM of the P4.** If your own project decodes on a P4, set `CONFIG_ESP_SYSTEM_ALLOW_RTC_FAST_MEM_AS_HEAP=n`.
- **A second graphics heap.** The allocator of LVGL uses only PSRAM (`CONFIG_LV_USE_CUSTOM_MALLOC`), because `malloc` puts each block below 16 KB in internal RAM.

Two items must stay in internal RAM:

- **DMA buffers.** The firmware allocates them by capability, and no limit moves them.
- **The working memory of the decoder.** In PSRAM, a frame takes 1.08 to 1.24 times as long on the P4, and E-AC-3 on the S3 has underruns. The 512-byte rule of the S3 is only for AC-4 plays, where Wi-Fi had only 0.4 to 5 KB without it.

### How to measure

For static RAM, use a build:

- `idf.py size --format json2` gives `DIRAM`. `python tools/hearth/sink_profile.py verify <profile> --build-dir <dir> --size-json <file>` compares it, the application and the bootloader with the budgets of the profile. CI runs the two commands for each profile that it builds.
- `idf.py size-components` and `idf.py size-files` give the same figures for each archive and each object file.
- For `.bss` by section, read the linker map in the build directory. The total of an archive can be larger than its part of the image, because the linker removes copies. `tools/checks/footprint_report.py` reads the map for the [Cortex-M3](cortex-m3.md) probe.
- The "remain" figure of `idf.py size` is an estimate of the linker. On the S3 probe it was 239,164, and the allocator reported 304,680.

For the heap, use a board. The firmware has no heap route, but it prints these lines. `GET /log` returns the last 16 KiB of the console on a board with PSRAM, and 2 KiB on the C6. `python tools/hearth/ota.py log --host <board> --follow` shows it continuously.

| Line | When |
|---|---|
| `budget:` | At boot, and when a network comes on later: the free heap, the largest block, the `ask` values and the verdict ([above](#heap-floors-and-how-a-refusal-is-reported)) |
| `sendspin: player up with internal heap N free, largest block M` | When the Sendspin player starts |
| `heap: internal free N (largest block M), psram free P` | When an HTTP play has its source open, before the decoder allocates memory |
| `sendspin.progress ... heap_free=N heap_largest=M heap_least=L` | Each 125 chunks of a Sendspin stream |
| `sendspin.stream= ... heap_free=L` | At the end of a Sendspin stream. `L` is the lowest free internal heap during the stream |
| `stream.decode_stack_free=N` | At the end of an HTTP play. The `sendspin` object of `GET /status` also has `decode_stack_free` and `server_stack_free` |
| `ac4.heap internal_start=... internal_least=... internal_peak=... psram_start=... psram_least=... psram_peak=...` | At the end of an AC-4 play |

`GET /hardware` has `psram_bytes`, `profile` and `profile_hash`. `GET /firmware` has the partition table and the two slots.

To compare a board with limits:

- Run `tools/checks/check_esp_console.py --min-heap-free <bytes> --min-budget-headroom <bytes>` on a console record. For the C6, add `--budget-verdict below-floor`.
- Run `python tools/hearth/board_suite.py run --profile <profile> --restart --boots 8 --repeat 5` with `--record` or `--compare <baseline>`, on a test board that you reserved.
- Run `tools/checks/run_esp32s3_probe.sh`, and also with `--ac4`, for the decoder alone under QEMU. It gives the peak heap of each fixture and, for AC-4, the internal RAM and the PSRAM.
- On an S3 image with AC-4, add `?below=N` to the location of a play to set the allocation limit for that play.

### Traps

- **An update over the network replaces the slot that is not in use.** After one update, the previous image is in the other slot. After two updates, the first image is in neither slot, and you must send it again.
- **The chip revision of a P4 selects the image.** A v1.x image refuses a v3.x chip, and a v3.x image refuses a v1.x chip. `GET /hardware` and `esptool chip-id` show the revision, and `ota.py` selects the image from it ([Sink firmware](../../hearth/sink-firmware.md#which-image)). On v1.x, 400 MHz causes an assertion at each boot.
- **The flash mode belongs to the bootloader.** With a DIO bootloader, a QIO application runs at DIO speed. An update over the network keeps the bootloader. Flash the board one time over USB, with its bootloader, to change to QIO.
- **The bootloader of the P4 has 24,576 bytes.** A new ESP-IDF, log level or chip revision can make it too large, and the build then fails.
- **The largest free block controls an allocation.** A C6 with 11,016 bytes free did not have a block for a 1,848-byte Wi-Fi buffer. The largest block was 1,824.
- **QEMU has no Wi-Fi.** The release configuration of the S3 boots under QEMU with 226,679 bytes free and a largest block of 135,168. A board has about 75,000 and 34,816. Thus a large stack that fits under QEMU can fail on a board.
- **A lowest-free figure depends on the previous plays.** On an S3, an AC-3 stream after an E-AC-3 stream showed 7.2 KB free. As the first stream after a boot, it showed 58 to 60 KB. Record the figures after a restart, in a fixed sequence.
- **More free RAM can make a floor too low.** After the C6 got 27,776 bytes back, a play started and then failed. The floor changed from 134,008 to 160,796.
- **`CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL` does not keep a reserve.** In ESP-IDF v6.1, small allocations take the reserve when the other internal RAM is full.

## Where to go next

- [ESP32-S3](esp32-s3.md), [ESP32-C6](esp32-c6.md) and [ESP32-P4](esp32-p4.md) have the measurements and their methods.
- [An ESP32-S3 sink](../../hearth/sink-esp32-s3.md), [An ESP32-C6 sink](../../hearth/sink-esp32-c6.md) and [An ESP32-P4 sink](../../hearth/sink-esp32-p4.md) show how to build and flash each board.
- [Testing and benchmarking the ESP32 boards](board-bench.md) has the play suite, the baselines and the bench tools.
- [Sink firmware](../../hearth/sink-firmware.md) shows which image a board needs, and how to update it over the network.
- [The README of the firmware](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md) has all settings and console lines.
