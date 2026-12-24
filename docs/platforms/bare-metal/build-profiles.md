# ESP32 build profiles

`hearth_sink` (`firmware/hearth-sink`) is the firmware of an ESP32 board that is a [Hearth sink](../../hearth/index.md#esp32-sinks). Each board has one **build profile**: an ESP-IDF configuration with a name, in one file. CI compares each build of the board with its profile.

In the other pages of this section, "profile" is the smallest build of the codec. A build profile is the configuration of the firmware image of one board.

## What a profile is

ESP-IDF configures a build with Kconfig keys (`CONFIG_...`). A project sets keys in `sdkconfig` fragment files, and gives the build a list of them in `SDKCONFIG_DEFAULTS`. If no fragment sets a key, the key has its Kconfig default. The result is the `sdkconfig` file in the build directory.

A profile sets three items for one board:

- the fragments and their sequence
- the values of the **locked** keys. They control the memory and the features: the size and position of each stack and ring, the caches, and the flash and PSRAM modes
- the **budgets**, which are the size limits of the image.

All profiles are in `firmware/hearth-sink/profiles.json`. Only `tools/hearth/sink_profile.py` reads the file. CI, the packager, the bench tools and the table in the README of the firmware use this script. These are the top-level keys of the file:

| Key | Contents |
|---|---|
| `format` | The format number of the file, 1. The script refuses all others |
| `note` | A description of the file |
| `watch` | 25 name patterns. If a key of a build agrees with a pattern, a profile must lock it, or it must be free ([below](#watch-and-free)) |
| `free` | Five patterns for keys that agree with `watch` but that a build can set. Each has a reason |
| `overlays` | Four named additions to a profile, with the keys that each can change ([below](#overlays-and-other-fragment-lists)) |
| `other_stacks` | Nine other fragment lists in the repository that are not the image of a board, with a description |
| `profiles` | The five profiles |

Each profile has seven fields:

| Field | Contents |
|---|---|
| `target` | The ESP-IDF target: `esp32s3`, `esp32c6` or `esp32p4` |
| `board` | A description of the board |
| `fragments` | The fragments after `sdkconfig.defaults`, in sequence, without the `sdkconfig.` prefix |
| `boards` | The names of the test boards that use this profile ([below](#the-boards-a-profile-names)) |
| `image` | The release image, and its rule: name, flash size, PSRAM and chip revisions. It is `null` if no release publishes the profile |
| `budget` | The maximum size of the application image, the bootloader and the static internal RAM |
| `locked` | The necessary values in the `sdkconfig` of the build |

## Why there is one per board and codec set

A change of a Kconfig default can change the memory of a board, although no fragment changes. On 2026-10-12, this caused HTTP plays (`POST /play`) to fail on the ESP32-S3 boards, while CI was green:

```
heap: heap_caps_malloc could not allocate 32768 bytes (caps 0x804); internal free ..., largest 31744
player: could not start the decode task
```

The default put the stack of the decode task in internal RAM, and no free block there was large enough. CI did not find the error, because no CI job used the configuration of a board. Profiles prevent this problem.

There is a profile for each board, for these reasons:

- The same fragments can give different values if a default depends on a different feature. For example, `sdkconfig.ac4` increases the two decode stacks to 40,960 bytes.
- The flash size and the partition table of a board cannot change over the network. Thus a C6 with 4 MB and a C6 with 16 MB have different profiles and images.
- An ESP32-P4 of chip revision v1.x and one of v3.x refuse the images of each other.

## The profiles

| Profile | Target | Board | Release image | Test boards |
|---|---|---|---|---|
| `s3-n16r8` | `esp32s3` | ESP32-S3-DevKitC-1 N16R8: 16 MB of flash and 8 MB of octal PSRAM, with the AC-4 decoder | `hearth-sink-esp32s3` | S3a, S3b |
| `c6-16mb` | `esp32c6` | An ESP32-C6 with 16 MB of flash and no PSRAM | `hearth-sink-esp32c6-16mb` | C6 |
| `c6-4mb` | `esp32c6` | Any ESP32-C6 module: 4 MB of flash | `hearth-sink-esp32c6` | None |
| `p4-rev1` | `esp32p4` | An ESP32-P4 of chip revision v1.x, such as the FireBeetle 2, with the AC-4 decoder | `hearth-sink-esp32p4-rev1` | P4a, P4b |
| `p4-rev3` | `esp32p4` | An ESP32-P4 of chip revision v3.x with the AC-4 decoder and the lyric screen: the ESP32-P4X-Function-EV-Board and its 7-inch MIPI DSI panel | `hearth-sink-esp32p4-rev3` | P4X |

The C6 images have no AC-4 decoder, because it does not fit in memory beside Wi-Fi ([An ESP32-C6 sink](../../hearth/sink-esp32-c6.md)). All other release images have it.

`python tools/hearth/sink_profile.py list` prints the list from the file, with the full `SDKCONFIG_DEFAULTS` text of each profile.

These pages have more information about the boards:

- what each board plays: [An ESP32-S3 sink](../../hearth/sink-esp32-s3.md), [An ESP32-C6 sink](../../hearth/sink-esp32-c6.md) and [An ESP32-P4 sink](../../hearth/sink-esp32-p4.md)
- the measurements: [ESP32-S3](esp32-s3.md), [ESP32-C6](esp32-c6.md) and [ESP32-P4](esp32-p4.md)
- the correct release image for a board: [Sink firmware](../../hearth/sink-firmware.md#which-image).

### The boards a profile names

`boards` lists the test boards of the project that use the profile. The names come from `tools/hearth/bench.json`: S3a, S3b, C6, P4a, P4b and P4X. A test compares each name with that file, and compares the chip. `c6-4mb` has no board. Only its flash size and its partition table are different from `c6-16mb`.

A board runs one profile at a time. You can [read it from the board](#which-profile-a-running-board-is).

## The fragments and their order

Each profile starts with `sdkconfig.defaults`, and then adds its `fragments`:

| Profile | Fragments after `sdkconfig.defaults`, in sequence |
|---|---|
| `s3-n16r8` | `hw`, `psram`, `psram-4k`, `sendspin`, `ac4`, `truehd`, `s3-fast`, `s3-dcache` |
| `c6-16mb` | `hw`, `sendspin`, `c6`, `sendspin-c6`, `flash16mb` |
| `c6-4mb` | `hw`, `sendspin`, `c6`, `sendspin-c6` |
| `p4-rev1` | `hw`, `p4`, `sendspin`, `ac4`, `truehd` |
| `p4-rev3` | `hw`, `p4`, `p4-rev3`, `sendspin`, `ac4`, `truehd`, `panel`, `panel-dsi` |

ESP-IDF reads the files from left to right. The value in a later file replaces the value in an earlier file. For example:

- `sdkconfig.sendspin` puts the decode task on core 1. `sdkconfig.c6` comes after it and removes that, because the C6 has one core.
- `sdkconfig.c6` selects 4 MB of flash and `partitions_c6.csv`. `sdkconfig.flash16mb` then selects 16 MB and `partitions.csv`.
- `sdkconfig.p4` selects chip revisions v1.x at 360 MHz. `sdkconfig.p4-rev3` then selects v3.01 to v3.99 at 400 MHz.

The guard compares the sequence also. A build with the correct files in a different sequence fails.

| Fragment | Used in | Sets |
|---|---|---|
| `sdkconfig.defaults` | All profiles | Optimisation for size, a main task stack of 8,192 bytes, 16 MB of flash, the `partitions.csv` table, bootloader rollback, 240 MHz. TLS as a client only, and no WPA-Enterprise on a chip with its own radio |
| `sdkconfig.hw` | All profiles | The console on the USB-Serial-JTAG port of the chip |
| `sdkconfig.psram` | S3 | Octal PSRAM at 80 MHz for `malloc`, and the I2S DMA queue. A 32 KB instruction cache. The decode stack of an HTTP play in PSRAM. No core dump |
| `sdkconfig.psram-4k` | S3 | PSRAM first for allocations of 4 KB or more. In `sdkconfig.psram`, the limit is 16 KB |
| `sdkconfig.sendspin` | All profiles | The Sendspin player, Wi-Fi, the HTTP source and the control interface on port 80. No play at boot, and 16 sockets. The decode task on core 1, and lwIP on core 0 |
| `sdkconfig.s3-fast` | S3 | QIO flash, 64-byte lines in the data cache, and code and constants in PSRAM |
| `sdkconfig.s3-dcache` | S3 | A 64 KB data cache |
| `sdkconfig.ac4` | S3 and P4 | The AC-4 decoder, the two decode stacks at 40,960 bytes, and the channel stages of a frame on the two cores |
| `sdkconfig.truehd` | S3 and P4 | The TrueHD decoder, a Sendspin decode stack of 73,728 bytes, and a Sendspin ring of 1,048,576 bytes |
| `sdkconfig.c6` | C6 | The target, 160 MHz, QIO flash, 4 MB of flash with `partitions_c6.csv`, and no fixed core |
| `sdkconfig.sendspin-c6` | C6 | A player for a part with no PSRAM: a 65,536-byte Sendspin ring, 4,864-byte chunks and a 24,576-byte Sendspin decode stack. It has a maximum of two coded channels, and 16-bit I2S slots. It has no lyrics and no delay lines. It also sets the floor for an HTTP play, Opus, and the Wi-Fi code out of IRAM. It has no object reconstruction, so an Atmos stream plays as its bed |
| `sdkconfig.flash16mb` | `c6-16mb` | 16 MB of flash with `partitions.csv` |
| `sdkconfig.p4` | P4 | The target, chip revisions v1.x, 360 MHz, QIO flash, the wide I2S sink and its pins. It also puts code and the Wi-Fi buffers in PSRAM, and keeps the low-power SRAM out of the heap |
| `sdkconfig.p4-rev3` | `p4-rev3` | Chip revisions v3.01 to v3.99, 400 MHz, and the Warn log level of the bootloader, so that the bootloader fits |
| `sdkconfig.panel` | `p4-rev3` | LVGL with its heap in PSRAM, TrueType fonts and their caches, and right-to-left text |
| `sdkconfig.panel-dsi` | `p4-rev3` | The MIPI DSI panel and its touch controller. The capture server is off |

The comment at the start of each fragment has the reason for each line, and the measurement.

## What `locked` holds

`locked` has the necessary value of each key in the `sdkconfig` of the build. The profiles lock 95 keys (C6) to 142 keys (`p4-rev3`). All profiles lock the same 80 keys.

`sink_profile.py snapshot` writes the map from a configured build. It uses two sets of keys:

- each key that a fragment of the profile sets
- each key in the configuration that agrees with a `watch` pattern, and is on or has a value.

Thus most locked values are defaults of ESP-IDF or of the project. If a default changes, the guard finds it.

These are the types of key, with examples (without the `CONFIG_` prefix):

| Type | Examples |
|---|---|
| Chip, flash and partition table | `IDF_TARGET`, `ESPTOOLPY_FLASHSIZE`, `ESPTOOLPY_FLASHMODE_QIO`, `PARTITION_TABLE_CUSTOM_FILENAME`, `ESP_DEFAULT_CPU_FREQ_MHZ_240`, `ESP32P4_REV_MIN_FULL`, `BOOTLOADER_APP_ROLLBACK_ENABLE` |
| PSRAM and heap policy | `SPIRAM`, `SPIRAM_MODE_OCT`, `SPIRAM_USE_MALLOC`, `SPIRAM_MALLOC_ALWAYSINTERNAL`, `SPIRAM_FETCH_INSTRUCTIONS`, `ESP_SYSTEM_ALLOW_RTC_FAST_MEM_AS_HEAP`, `ESP_HOSTED_MEMPOOL_PREFER_SPIRAM`, `ESP_COREDUMP_ENABLE_TO_NONE` |
| Caches | `ESP32S3_DATA_CACHE_SIZE`, `ESP32S3_DATA_CACHE_LINE_64B`, `ESP32S3_INSTRUCTION_CACHE_32KB` |
| Code in IRAM | `ESP_WIFI_IRAM_OPT`, `ESP_WIFI_RX_IRAM_OPT`, `ESP_PHY_IRAM_OPT` |
| Task stacks | `ESP_MAIN_TASK_STACK_SIZE`, `ICLFORGE_EXAMPLE_DECODE_STACK_BYTES`, `ICLFORGE_EXAMPLE_DECODE_STACK_IN_PSRAM`, `ICLFORGE_EXAMPLE_SENDSPIN_DECODE_STACK_BYTES`, `ICLFORGE_EXAMPLE_SENDSPIN_SERVER_STACK_BYTES`, and those of ESP-IDF (`ESP_TIMER_TASK_STACK_SIZE`, `LWIP_TCPIP_TASK_STACK_SIZE`, `MDNS_TASK_STACK_SIZE`) |
| Rings, queues and buffers | `ICLFORGE_EXAMPLE_RING_BYTES`, `ICLFORGE_EXAMPLE_RING_IN_PSRAM`, `ICLFORGE_EXAMPLE_SENDSPIN_RING_BYTES`, `ICLFORGE_EXAMPLE_SENDSPIN_MAX_CHUNK_BYTES`, `ICLFORGE_EXAMPLE_I2S_DMA_DESCRIPTORS`, `LWIP_MAX_SOCKETS` |
| Cores | `ICLFORGE_EXAMPLE_DECODE_CORE`, `ICLFORGE_EXAMPLE_FETCH_CORE`, `ICLFORGE_EXAMPLE_DECODE_LANE`, `LWIP_TCPIP_TASK_AFFINITY_CPU0` |
| Features | `ICLFORGE_SENDSPIN`, `ICLFORGE_AC4`, `ICLFORGE_SENDSPIN_OPUS`, `ICLFORGE_EXAMPLE_SENDSPIN_AC4`, `ICLFORGE_EXAMPLE_PLAY_MIN_FREE_BYTES` |

These are the most important memory keys (names after `ICLFORGE_EXAMPLE_`):

| Key | `s3-n16r8` | `c6-16mb`, `c6-4mb` | `p4-rev1` | `p4-rev3` |
|---|---|---|---|---|
| `DECODE_STACK_BYTES` | 40960 | 32768 | 40960 | 40960 |
| `DECODE_STACK_IN_PSRAM` | 1 | 0 | 0 | 1 |
| `SENDSPIN_DECODE_STACK_BYTES` | 73728 | 24576 | 73728 | 73728 |
| `SENDSPIN_DECODE_STACK_IN_PSRAM` | 1 | 0 | 0 | 0 |
| `SENDSPIN_RING_BYTES` | 1048576 | 65536 | 1048576 | 1048576 |
| `PLAY_MIN_FREE_BYTES` | 0 | 160796 | 0 | 0 |

Two values have a special meaning:

- `n` locks a key in the off position. If the configuration does not have the key, that is also correct.
- `<absent>` means that the configuration must not have the key. `snapshot` writes it if a fragment asks for a key and Kconfig ignores it. For example, `sdkconfig.p4` asks for `ESP32P4_REV_MIN_100`, but `sdkconfig.p4-rev3` selects a different revision.

### The profile's hash

`sink_profile.py identity <profile>` prints the profile name and a hash of 12 digits. The hash is the start of a SHA-256 of `fragments` and `locked`, so a change of one of them changes the hash. The budgets, the boards and the image rule are not in the hash. For example:

```
$ python tools/hearth/sink_profile.py identity s3-n16r8
s3-n16r8 156f7310e8d0
```

With `--cmake`, the command prints `-DICLFORGE_PROFILE=<id> -DICLFORGE_PROFILE_HASH=<hash>`. These two options put the values into the image, and the board reports them ([below](#which-profile-a-running-board-is)).

## `watch` and `free`

`watch` is a list of name patterns, without the `CONFIG_` prefix. They find the keys that control memory:

| Type | Patterns |
|---|---|
| Stacks and position | `*STACK*`, `*IN_PSRAM*` |
| Rings, queues and cores of the player | `ICLFORGE_EXAMPLE_*RING*`, `ICLFORGE_EXAMPLE_I2S_DMA_*`, `ICLFORGE_EXAMPLE_*_CORE`, `ICLFORGE_EXAMPLE_DECODE_LANE`, `ICLFORGE_EXAMPLE_HOLD_FIRST_UNIT`, `ICLFORGE_EXAMPLE_PLAY_MIN_FREE_BYTES` |
| Sendspin and AC-4 | `ICLFORGE_EXAMPLE_SENDSPIN_*`, `ICLFORGE_SENDSPIN*`, `ICLFORGE_EXAMPLE_AC4_*`, `ICLFORGE_AC4*` |
| PSRAM, caches and IRAM | `SPIRAM*`, `ESP32S3_*CACHE*`, `*IRAM_OPT*`, `ESP_HOSTED_MEMPOOL_PREFER_SPIRAM`, `ESP_SYSTEM_ALLOW_RTC_FAST_MEM_AS_HEAP` |
| Flash, table and chip | `ESPTOOLPY_FLASHSIZE*`, `ESPTOOLPY_FLASHMODE*`, `PARTITION_TABLE_CUSTOM_FILENAME`, `ESP32P4_*REV*`, `ESP_DEFAULT_CPU_FREQ_MHZ_*` |
| Bootloader and core dump | `BOOTLOADER_APP_ROLLBACK_ENABLE`, `BOOTLOADER_LOG_LEVEL_*`, `ESP_COREDUMP_ENABLE_TO_*` |

Some keys of a build agree with a pattern, and are on or have a value. The profile must lock each of these keys, or a `free` pattern must agree with it. If not, the guard reports `[unplaced]`. Thus a person must select a value for each new stack or buffer option.

`free` has the exceptions:

| Pattern | Reason |
|---|---|
| `ICLFORGE_EXAMPLE_WIFI_*` | Each board has its own network, in NVS. A published image has none |
| `ICLFORGE_EXAMPLE_HTTP_URL` | The stream that a build plays at boot. It is empty on a board, and has the address of a test server in CI |
| `ICLFORGE_EXAMPLE_SENDSPIN_TRUEHD*` | What the board reports about TrueHD. The C6 profiles do not have the TrueHD decoder, so the keys have no effect there. The other profiles lock them |
| `ICLFORGE_EXAMPLE_PANEL_STACK_BYTES` | The stack of the screen task. It has no effect in a profile without a screen. `p4-rev3` locks it |
| `LV_SPAN_SNIPPET_STACK_SIZE` | A count of text parts in LVGL, not a task stack |

If a key is free and locked, the locked value applies. `snapshot` ignores free keys, so you must add such a lock manually.

## Overlays and other fragment lists

An **overlay** is an addition to the build of a profile. It lists the key patterns that it can change (`touches`). It can also add one fragment, after those of the profile. If you build with an overlay, use the same `--overlay` name with the guard. The guard then ignores the keys of the overlay.

| Overlay | Fragment | Function |
|---|---|---|
| `wifi-credentials` | A file with the network of the board, at the end (`defaults --wifi FILE`) | A build for a test board. The packager refuses to publish an image with a network in it |
| `measure` | `sdkconfig.measure` | An AC-4 play prints the hash of its PCM, for a comparison with the host |
| `panel-capture` | `sdkconfig.panel-capture` | The P4 profile with the screen, and its capture and touch server on port 8081 (no authentication), for a test board. The packager refuses a release image with this server on |
| `qemu-net` | `sdkconfig.qemu-net` | The S3 release profile under QEMU: Ethernet, not Wi-Fi; the capture sink, not I2S; quad PSRAM, not octal; and the console on UART0 |

`other_stacks` has the fragment lists that are not the image of a board. They are in the documentation and in fragment comments. Examples are the bare-metal probes, and the P4 build with a frame buffer and no panel.

`sink_profile.py check-docs` reads the README and the fragments of the firmware, the Hearth pages and the ESP32 platform pages. Each `sdkconfig.defaults;sdkconfig...` list must belong to a profile, to `other_stacks` or to a CI test (`sdkconfig.ci*`). With `--write`, the command also makes the profile table in the README again.

## Budgets

`budget` has three maximum values in bytes. `null` means that there is no limit.

| Profile | `app_bytes_max` | `bootloader_bytes_max` | `internal_static_bytes_max` |
|---|---|---|---|
| `s3-n16r8` | 2,750,000 | 32,768 | 185,000 |
| `c6-16mb` | 2,000,000 | 32,768 | 117,000 |
| `c6-4mb` | 1,966,080 | 32,768 | 117,000 |
| `p4-rev1` | 3,400,000 | 24,576 | No limit |
| `p4-rev3` | 3,950,000 | 24,576 | 175,000 |

- **The application image** is `iclforge_hearth_sink.bin` in the build directory. The limit of `c6-4mb` is the size of its application slot.
- **The bootloader** is `bootloader/bootloader.bin`. On the P4, it starts at `0x2000`, and the partition table is at `0x8000`, so it can have 24,576 bytes.
- **Static internal RAM** is the `DIRAM` figure of `idf.py size --format json2`. Each byte of it makes the heap one byte smaller. The guard checks it only with the size report (`--size-json`).

The budgets need a compiled build. For a configured build, the guard checks all other items.

## The guard

`sink_profile.py verify <profile> --build-dir <dir>` compares a build directory with its profile. The directory can be configured (`idf.py reconfigure`) or built. Each error is one line, `<profile>: [rule] message`, and the command exits with 1. If there is no error, it prints `<profile>: the build holds to its profile`, and exits with 0.

| Rule | Error | Example of the message |
|---|---|---|
| `fragments` | The `SDKCONFIG_DEFAULTS` in the `CMakeCache.txt` of the build is not the list of the profile and its overlays, in sequence | `the build was given sdkconfig.defaults;sdkconfig.hw;... and the profile's are ...` |
| `identity` | The build has no profile name, a different one, or a different hash | `the build carries hash 9ed6f4eb5c70 and profile s3-n16r8 is 156f7310e8d0: it was configured from another definition` |
| `locked` | A locked key has a different value in `sdkconfig` | `CONFIG_ICLFORGE_EXAMPLE_DECODE_STACK_IN_PSRAM is 0, the profile locks 1` |
| `unplaced` | The profile does not lock or free a key that agrees with `watch` | `CONFIG_ICLFORGE_EXAMPLE_NEW_STACK_BYTES=4096 matches a watch pattern and the profile neither locks nor frees it` |
| `budget` | The application image, the bootloader or the static internal RAM is above its limit | `static internal RAM (DIRAM) is 190,112 bytes, over the profile's 185,000` |

`--github` prints the errors as GitHub annotations. `--warn-only` reports them as warnings, and exits with 0.

## How CI enforces a profile

| Where | When | What it checks |
|---|---|---|
| PR Gate, static checks (`_static.yml`) | Each pull request and merge-queue entry | `check-docs`, the tests of the tools, and `check-change` for new Kconfig keys ([below](#a-new-kconfig-key)). The tests compare `profiles.json` with the workflow, the release rules in `tools/ci/check_firmware_package.py` and the baselines |
| PR Gate, `ESP32 profiles` (`_profiles.yml`) | A pull request that changes `firmware/hearth-sink/`, `firmware/esp-idf/` or the two profile tools; each merge-queue entry and push to `main` | Configures each profile with `idf.py reconfigure` in the `espressif/idf:v6.1.1` container, and runs `verify`. It does not compile, so it does not check the budgets |
| PR Gate, image size (`_esp_size.yml`) | A change to a file that the image uses | Builds `c6-4mb`, and compares it with its application slot. A minimum of 10,240 bytes must stay free |
| The build jobs of `_build.yml`, from `ci.yml` | After a merge that changes the ESP code, each night, and in a manual run | Builds and measures each profile, runs `verify` with the budgets, and packages the release images |

If a pull request changes a value in a fragment, or the default of a locked key, the `ESP32 profiles` job fails before the merge. It also finds two changes that are correct alone but not together, because it runs in the merge queue.

### The build jobs

Each board build in `_build.yml` has the same five steps:

1. `sink_profile.py defaults <profile>` gives the `SDKCONFIG_DEFAULTS` text.
2. `sink_profile.py identity <profile> --cmake` gives the two `-D` options for the name and the hash.
3. `idf.py ... build` builds in a separate directory, with a separate `sdkconfig`.
4. `idf.py size --format json2` writes the size report.
5. `sink_profile.py verify <profile> --size-json ...` compares the build with the profile.

If the profile has a release image, `tools/hearth/package_firmware.py package --profile <profile>` then makes the package. It runs the guard again, and refuses a build that does not agree with the profile.

| Profile | Job in `_build.yml` | CI steps |
|---|---|---|
| `s3-n16r8` | `build-esp32s3` | Build, verify and package. A second build with the `qemu-net` overlay runs under QEMU |
| `c6-4mb`, `c6-16mb` | `build-esp32c3` | Build, verify and package |
| `p4-rev1`, `p4-rev3` | `build-esp32c3` | Build, verify and package. `p4-rev1` also has a build with stage timers |

The QEMU run is the only place where CI plays with the release configuration of a board. It checks that `GET /hardware` gives the name and the hash of the profile. It plays one AC-3 stream and two E-AC-3 streams with `POST /play`. It also looks in the console for the positions of the rings and stacks (`sink_profile.py expect-console s3-n16r8` prints these lines). QEMU has no Wi-Fi, so this run does not show the free heap of a board. The C6 and the P4 have no emulator, so CI only builds them.

The job `package-esp32-firmware` then writes the manifest, and runs `tools/ci/check_firmware_package.py` on each image. It checks the chip, the revisions, the flash size and the PSRAM, and that there is no network in the image.

Each guard step runs also when an earlier step of its job failed (`if: !cancelled()`). The repository variable `ESP32_PROFILE_GUARD=warn` changes the errors of the guard into warnings in these jobs. It is not set.

### A new Kconfig key

If a pull request adds a Kconfig key that agrees with `watch`, it must also add the key to the profiles. The static checks run this command, which does not need ESP-IDF:

```bash
python tools/hearth/sink_profile.py check-change --base <base commit>
```

`tools/hearth/kconfig_scan.py` compares two Kconfig files with the base: `firmware/hearth-sink/main/Kconfig.projbuild` and `firmware/esp-idf/iclforge/Kconfig`. The command reports two types of error:

- **A new key that no profile locks.** It agrees with a `watch` pattern, is not `free`, and is in the configuration of a profile. The scan uses the `depends on` lines and `if` blocks to find which profiles have the key. A bool counts only if it has a plain `default y`.
- **A lock on a key that does not exist.** A profile locks a `CONFIG_ICLFORGE_*` key that no Kconfig file has, to a value other than `n`. The key was removed, or its name is incorrect.

The message has the file, the key and the profiles. This is an example, for a new `int` key with a default (it is one line in the output):

```
kconfig: [kconfig] firmware/hearth-sink/main/Kconfig.projbuild: CONFIG_ICLFORGE_EXAMPLE_NEW_STACK_BYTES
is new and the guard watches it, and it is in c6-16mb, c6-4mb, p4-rev1, p4-rev3,
s3-n16r8, which neither lock nor free it: lock its value in profiles.json (the hash
moves: baselines are re-recorded or accepted), or name it in `free`
```

To correct the error, change `profiles.json`. Lock the key in each profile of the message, with the value of that build, or add it to `free` with a reason. A new lock changes the hash of the profile, so the baselines also need a decision ([below](#baselines)).

If the scan cannot find whether a profile has the key, it reports nothing. The `ESP32 profiles` job then finds the error in the configured build. `check-change --all` checks all keys as if they were new.

## Which profile a running board is

`GET /hardware` shows it:

```bash
curl http://<board>/hardware
```

| Field | Contents |
|---|---|
| `profile` | The name of the profile, such as `s3-n16r8` |
| `profile_hash` | The hash of the profile when the image was built |
| `version` | The version of the image: the tag of a release, or the `git describe` text of a checkout |
| `target`, `chip`, `revision`, `psram_bytes` | The chip, its revision and its PSRAM |

Compare `profile` and `profile_hash` with `sink_profile.py identity <profile>` in your checkout:

| `/hardware` shows | Meaning |
|---|---|
| The same name and hash | The image agrees with the profile in your checkout |
| The same name and a different hash | The image comes from an older or newer `profiles.json` |
| Two empty strings | The build did not have the identity options. For example, it used the plain `idf.py` commands of the board pages |

Two other sources can help:

- **The boot line.** When the Sendspin player starts, the board prints one `budget:` line on its console. It prints another line if a network comes on later. `GET /log` also returns it. The line shows how much internal RAM the profile needs, but not the name of the profile:

    ```
    budget: when=boot net=1 internal_free=90931 largest=31744 ask_ring=0 ask_decode_stack=0 ask_fetch_stack=8192 ask_total=8192 ask_biggest=8192 headroom=23552 floor=0 verdict=ok
    ```

    `ask_ring` and `ask_decode_stack` are 0 if the ring and the stack of an HTTP play are in PSRAM. `floor` is `ICLFORGE_EXAMPLE_PLAY_MIN_FREE_BYTES`. [ESP32 memory layout](memory-layout.md#heap-floors-and-how-a-refusal-is-reported) explains the values of `verdict`. The memory of the decoder is not in this line.

- **`GET /firmware`.** It shows the image in each application slot (`running` and `other`, with `version` and `state`), the flash size and the partition table. It has no profile name. It shows if a C6 has 4 MB or 16 MB.

## Building a board from its profile

These are the commands of CI. You must have ESP-IDF v6.1.1 and a checkout of the repository.

- Use a separate build directory and a separate `sdkconfig` for each profile, as below. If not, the second profile gets the configuration of the first.
- Build one profile at a time in a checkout, because the component manager downloads into the project directory.

[The table](#the-profiles) has the target of each profile.

### In WSL or on Linux

```bash
. $IDF_PATH/export.sh
cd firmware/hearth-sink

id=s3-n16r8
target=esp32s3
dir=$HOME/build/hearth-$id

defaults="$(python3 ../../tools/hearth/sink_profile.py defaults $id)"
read -r -a identity <<< "$(python3 ../../tools/hearth/sink_profile.py identity $id --cmake)"

idf.py -B "$dir" -DSDKCONFIG="$dir/sdkconfig" -DIDF_TARGET=$target \
  "-DSDKCONFIG_DEFAULTS=$defaults" "${identity[@]}" build
idf.py -B "$dir" size --format json2 > "$dir/size.json"
python3 ../../tools/hearth/sink_profile.py verify $id --build-dir "$dir" --size-json "$dir/size.json"
```

### On Windows

Use PowerShell 7 (`pwsh`). ESP-IDF refuses Git Bash and other MSYS shells (`MSys/Mingw is not supported`). The size report must be UTF-8, and `>` in PowerShell 7 writes UTF-8.

```powershell
. $env:IDF_PATH\export.ps1
cd firmware\hearth-sink

$id = "s3-n16r8"
$target = "esp32s3"
$dir = "D:\build\hearth-$id"

$defaults = python ..\..\tools\hearth\sink_profile.py defaults $id
$identity = -split (python ..\..\tools\hearth\sink_profile.py identity $id --cmake)

idf.py -B $dir "-DSDKCONFIG=$dir\sdkconfig" "-DIDF_TARGET=$target" "-DSDKCONFIG_DEFAULTS=$defaults" @identity build
idf.py -B $dir size --format json2 > "$dir\size.json"
python ..\..\tools\hearth\sink_profile.py verify $id --build-dir $dir --size-json "$dir\size.json"
```

### After the build

`verify` must print `<profile>: the build holds to its profile`. To check the configuration and not compile, use `reconfigure` in the place of `build`, and run `verify` without `--size-json`. The `ESP32 profiles` job does the same.

To flash the build, use `idf.py -B <dir> -p <PORT> flash monitor`. The board pages show the port, the reset after a flash, the network and the pairing: [An ESP32-S3 sink](../../hearth/sink-esp32-s3.md#build-and-flash), [An ESP32-C6 sink](../../hearth/sink-esp32-c6.md#build-and-flash) and [An ESP32-P4 sink](../../hearth/sink-esp32-p4.md#build-and-flash). A profile build has no network in it. A board keeps its network when you flash it.

The plain `idf.py` commands on those pages use the same fragments. But the image has no profile name, so `verify` reports an `identity` error.

`python tools/hearth/bench_flash.py build <profile> --tag <tag>` runs the same steps from any shell, also from Git Bash. It reads the location of ESP-IDF and the build directory from `tools/hearth/bench.json`, which describes the test boards of the project. To use a different file, set the environment variable `ICLFORGE_BENCH`. [Testing and benchmarking the ESP32 boards](board-bench.md#the-bench-tools) has more about this tool.

## Changing a profile

Put the change of the fragment or the Kconfig file, and the change of `profiles.json`, in the same pull request. This applies to a new value, a fragment that you add or move, a new default of a locked key, and a new key.

1. **Configure each profile that the change can affect.** Use the commands above with `reconfigure`. A change to `sdkconfig.sendspin` or to a Kconfig default can affect all profiles.
2. **Read the report of the guard.** Make a decision for each line:

    | Line | What changed | What to do |
    |---|---|---|
    | `[locked] CONFIG_X is A, the profile locks B` | The value for a board | If the new value is correct, lock it. If not, correct the fragment or the default |
    | `[unplaced] CONFIG_X=A matches a watch pattern ...` | A new key that controls memory | Lock it, or add it to `free` with the reason |
    | `[fragments] the build was given ... and the profile's are ...` | The list or its sequence | Change the `fragments` of the profile. If you added a file, also change the build step |
    | `[budget] ... over the profile's ...` | The size of the image | Make the image smaller. Or increase the budget in the same pull request, and give the reason |

3. **Change `profiles.json`.** Do it manually, or use `sink_profile.py snapshot <profile> --build-dir <dir> --write`, which writes `locked` from the configured build. It prints a `note:` for each key that has a different value from the fragment. Read the diff, because a snapshot removes a manual lock on a free key.
4. **Configure again.** The hash is different, so the first build directory now has an `identity` error. Use a new `identity --cmake` and `reconfigure`.
5. **Make the table in the README again** if the fragments, the image or the boards changed: `python tools/hearth/sink_profile.py check-docs --write`.
6. **Run the tests of the tools**: `python -m unittest discover --start-directory tools/hearth --pattern 'test_*.py'`.

### Baselines

`firmware/hearth-sink/baselines/` has one file for each profile that a test board uses: `s3-n16r8`, `c6-16mb`, `p4-rev1` and `p4-rev3`. A baseline is a recorded run of the board tests (`tools/hearth/board_suite.py`): the figures of a fixed list of plays, and the boot line. [Testing and benchmarking the ESP32 boards](board-bench.md#the-play-suite) describes the tests, their tolerances and the procedure.

Each baseline has the hash of its profile. If you change the profile, a test fails until the pull request has one of these items for each baseline with an old hash:

| Change | Necessary item |
|---|---|
| A locked value changed | A new recording of the baseline on a board, with an image that has the new hash (`board_suite.py run ... --record`) |
| A key was added with its current value, so no figure can change | An entry `profiles.<profile>.baseline_accepted` in `firmware/hearth-sink/suite.json`, with the new hash and the reason |

An entry is valid for one hash only. After a new recording, remove the entry, or the test fails.

The board tests refuse a board if `/hardware` shows a different profile or hash. Thus a baseline always agrees with the profile in the checkout.

### Adding a profile

1. Add the entry with an empty `locked`.
2. Configure it.
3. Run `snapshot --write` to fill `locked`. Until then, `verify` reports `locks no key: run snapshot`.
4. Add its build step to `_build.yml`, in the same form as the others.
5. Add its name to the list in `tools/hearth/test_sink_profile.py`.

The `ESP32 profiles` job finds the new profile automatically.

## Where to go next

- [The README of the firmware](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md#build-profiles) has the generated profile table, and all other information about `hearth_sink`.
- [Testing and benchmarking the ESP32 boards](board-bench.md) has the tests, the baselines and the bench tools.
- [Sink firmware](../../hearth/sink-firmware.md) shows how to install a release image, and how to update a board over its network.
- [Bare metal](index.md) is the overview of the parts.
