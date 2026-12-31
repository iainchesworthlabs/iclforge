# Testing and benchmarking the ESP32 boards

This page shows how the project tests the `hearth_sink` firmware (`firmware/hearth-sink`) on the ESP32-S3, the ESP32-C6 and the ESP32-P4. Some tests need no board, and CI runs them. Others are plays on a board, and the tools compare them with a recorded baseline. It is for a developer who changes the firmware, a decoder in it, or the tools.

A *profile* is one locked build of the firmware for one board ([ESP32 build profiles](build-profiles.md)). An image has the name of its profile, and a hash of 12 digits. `GET /hardware` reports the two.

Four of the five profiles have a baseline from a board: `s3-n16r8` (S3a), `c6-16mb` (C6), `p4-rev1` (P4b) and `p4-rev3` (P4X). `c6-4mb` has none, because no test board has 4 MB of flash. A person runs the board tests. No CI job has a board.

## What is tested where

| Layer | What it tests | Where it runs | Board necessary |
|---|---|---|---|
| Host tests of `libs/device` | The device logic that needs no SDK | Pull-request gate, Linux GCC build | No |
| Tests of the tools | The board tests, the bench tools and the flash tool with simulated boards; `suite.json` and the baselines | Pull-request gate, `Static` | No |
| Profile guard | Each profile, configured and compared with its locked values | Pull-request gate, `ESP32 profiles` | No |
| QEMU, ESP32-S3 | The probes, the plays of `hearth_sink`, the release configuration, a Sendspin play | `esp` lane, after a merge and each night | No |
| QEMU, ESP32-C3 | The PCM of the fixed-point decoder, bit for bit | `esp` lane | No |
| Builds with no emulator | The C6 and P4 images: built and compared with their profiles and budgets, but not run | `esp` lane | No |
| The board tests | Plays on the part with Wi-Fi: correct output, decode time, stack and heap | Manually | Yes |

### Host tests

`libs/device` is the device logic that does not use ESP-IDF, so a desktop compiler can build and test it. It has these parts:

- the interleave and the slot conversion
- the models of the playout and of the DAC queue
- the sink planner
- the block ring and the log ring
- the Improv protocol, and the pairing records
- the rules for a firmware image and its trial
- the hardware report.

Its tests are one Catch2 program, `iclforge-device-tests`:

```bash
cmake --preset config-linux-gcc && cmake --build --preset build-linux-gcc
ctest --preset test-linux-gcc -L device
```

The Python tools have their tests in the same directory (`tools/hearth/test_*.py`). They use only the standard library:

```bash
python -m unittest discover --start-directory tools/hearth --pattern 'test_*.py'
```

`tools/hearth/test_board_suite.py` runs the board tests with a simulated board. It also checks the files:

- each stream of `suite.json` is in the repository
- each AC-4 row has a hash from the host
- each profile has a list of plays
- each baseline has the rows of its profile, and no others.

`tools/hearth/sink_build_fixture.py` makes a `hearth_sink` build directory for the tests of the packager, the installer and the update.

### QEMU: the S3 and the C3

The `esp` lane runs two parts under QEMU, in the `espressif/idf:v6.1.1` image from Espressif.

**ESP32-S3** (`build-esp32s3`, `qemu-system-xtensa`):

- **The footprint probe**, for decode, encode and AC-4 (`tools/checks/run_esp32s3_probe.sh`).
- **`hearth_sink` with a capture sink, not I2S.** The tests play from a FAT volume in flash, and use TDM with 16-bit slots and with sixteen slots. They render a stream with height objects onto 7.1.4, and get an E-AC-3 stream over the Ethernet of QEMU. A browser operates the web page of the device, and the firmware is updated over the network.
- **The stream set.** 38 streams (5 AC-3 and 33 E-AC-3) are in `firmware/hearth-sink/www/`. `streams.json` gives the level of each slot on a 7.1.4 output. CI plays each stream with `POST /play`, other than two that need PSRAM. `tools/checks/check_stream_set.py` checks for `result=pass`, no lost sync, the correct number of access units, and a level in each slot within 1 % + 20 of the host.
- **The release configuration.** This is the `s3-n16r8` profile with the `qemu-net` overlay, which changes only the hardware that QEMU does not have. [ESP32 build profiles](build-profiles.md#the-build-jobs) describes the checks. `tools/checks/check_esp_console.py --min-budget-headroom 4096` also looks for a panic, a second boot or an allocation that failed.

The `hearth-esp32s3` job then plays to the emulated board over Sendspin, with the `hearth-testserver` of the repository. It compares the levels with a test sink, and it uses Improv to give a network to a board that has none.

**ESP32-C3** (`build-esp32c3`, `qemu-system-riscv32`): the fixed-point probe (`tools/checks/run_esp32c3_probe.sh`). The fixed-point tier gives the same PCM on all machines. The script compares the `pcm_hash` lines with `testdata/fixed-probe-pcm-hashes.json`, which the x86-64 host and the [Cortex-M3](cortex-m3.md) leg also use.

### What QEMU cannot run

- **The ESP32-C6.** The `qemu-system-riscv32` of ESP-IDF v6.1 emulates only the `esp32c3`. CI builds the C6 probe and the two C6 images, and compares the images with their profiles and budgets.
- **The ESP32-P4.** There is no emulator for this part. CI does the same for the P4 probe and the two P4 images.
- **Wi-Fi, I2S, octal PSRAM and the USB console on the S3.** The `qemu-net` overlay uses Ethernet, the capture sink, quad PSRAM and UART0.
- **Speed.** QEMU does not give cycle times. The probes print `us_per_frame`, but no check uses it.
- **The heap of a board.** Without Wi-Fi, the emulated S3 has 226,679 bytes of internal RAM free at boot, and a largest block of 135,168. An S3 board with the network had 75,503 and 34,816. Thus a play can fail on a board and pass under QEMU.

All real-time figures, and all heap figures with Wi-Fi, come from a board. All results from the C6 and the P4 also come from a board.

### What runs in CI, and in which lane

| Job | Workflow | When | What it checks |
|---|---|---|---|
| `Static` | `pr-gate.yml` → `_static.yml` | Each pull request and merge-queue entry | The tests of the tools, `sink_profile.py check-docs` and `sink_profile.py check-change` |
| Linux GCC build | `pr-gate.yml` | A pull request or queue entry that changes code | All `ctest` cases, with the `device` tests |
| `ESP32 profiles` | `pr-gate.yml` → `_profiles.yml` | A pull request or queue entry that changes `firmware/hearth-sink/`, `firmware/esp-idf/` or the profile tools; each push to `main` | Configures all five profiles and runs `sink_profile.py verify`. It does not compile, so it does not check the budgets |
| Image size | `pr-gate.yml` → `_esp_size.yml` | A pull request or queue entry that changes the contents of the image | Builds the 4 MB C6 image, and compares it with its slot |
| `build-esp32s3`, `hearth-esp32s3`, `build-esp32c3`, `package-esp32-firmware`, `build-footprint` | `ci.yml` → `_build.yml`, the `esp` lane | A push to `main` that starts the lane, and each night | The QEMU runs above. Builds each profile and checks it with its budgets. Packages the published images |

The `esp` lane does not run on a pull request, so an error under QEMU shows on `main` after the merge. To run the lane on a branch first, use `gh workflow run ci.yml --ref <branch>`. [CI lanes](../../ci-lanes.md#lane-table) has the paths of the lane, and [the CI pipeline](../../ci-agentic.md#the-pull-request-gate) has the stages of the gate.

The steps after the first probe in `build-esp32s3` and `build-esp32c3` also run when an earlier step failed (`if: !cancelled()`).

## The play suite

`tools/hearth/board_suite.py` plays a fixed list of streams on a board, and compares the run with the baseline of the profile. The list is `firmware/hearth-sink/suite.json`:

| Key | Contents |
|---|---|
| `format` | The format number of the file, 1 |
| `note` | A description of the file |
| `frame_us` | 32,000: the length of an AC-3 or E-AC-3 frame in microseconds |
| `tolerance` | The margins (below), and the measurements that they come from |
| `streams` | Each stream by name: its file, its codec, its `units` (access units), and for AC-4 its hash on the host |
| `profiles` | For each profile: `plays` (the rows, in sequence), a different `tolerance` if necessary, and `baseline_accepted` for a baseline with an older hash |

A row has the name of a stream, and how to play it. `python tools/hearth/board_suite.py plan --profile s3-n16r8` prints the rows of a profile. Each profile with a board plays 30 s of AC-3 2.0 at 192 kbit/s (938 frames). It also plays 30 s of E-AC-3 2.0 at 96 kbit/s. All profiles other than the C6 also play AC-4 streams of three or four frames.

### What a run does

```bash
python tools/hearth/board_suite.py run --profile s3-n16r8 --board S3a --session <id> \
    --restart --boots 3 --repeat 2 --compare firmware/hearth-sink/baselines/s3-n16r8.json
```

The script does these steps in sequence. It stops at the first refusal:

1. **Lock.** It takes the lock of the board ([below](#one-person-at-a-board-at-a-time)). If it took the lock, it releases it at the end.
2. **Identity.** `GET /hardware` must give the name and the hash of the current profile, and `GET /status` must show `stopped`. The script refuses all other boards.
3. **Boot.** With `--restart`, it starts the board again and reads the `budget:` line. With `--boots N`, it does this N times and keeps the worst boot.
4. **Plays.** It serves the streams from its own computer, and plays each row with `POST /play`. It reads `GET /status` until the play ends, and then reads `GET /log`. With `--repeat N`, it plays each row N times.
5. **Checks** for each row. The play must finish, with `result=pass`. The board must decode all units, with no lost sync, no underrun, no allocation that failed and no restart. For an AC-4 row, the PCM hash must agree with the host.
6. **Figures** for each row. These are the decode time, the free bytes of the decode stack, and the lowest headroom of the sink queue. For more than one play, it keeps the median time, and the worst of the other figures.
7. **Record.** It writes `board-run.json`. `--compare FILE` compares the run with a baseline. `--record` writes the baseline of the profile, if the run has no error.

The exit code is 0 for a good run, 1 for an error or a regression, and 2 for a refusal.

### The PCM hash

The stream of an AC-4 row has a `pin`. This is the name of a hash in `testdata/ac4-probe-pcm-hashes.json`: the hash of the decoded PCM on the x86-64 host and on the Cortex-M3 under QEMU. The board prints its own hash on the `ac4.<label>=` line, and the two must be the same. They are the same for the three 2.0 streams on the S3 and the P4.

- **Only an image with the `measure` overlay prints the hash** (`CONFIG_ICLFORGE_EXAMPLE_AC4_PCM_HASH=1`). The overlay does not change the hash of the profile. Without it, the row fails with "no PCM hash on the AC-4 line".
- **If the hash is different**, the board did not decode the same samples as the host. The row fails, and the script records nothing.
- **The 5.1 stream has no hash from the host** if the sink has a different layout. It has `pin_layout: 5.1`, but the two outputs of the I2S sink need a fold to 2.0. The row records the layout and the hash of the board, and `compare` uses that hash later. This test does not compare the output of six channels with the host. [ESP32-P4 → AC-4](esp32-p4.md#ac-4) has the 5.1 measurements.

AC-3 rows, E-AC-3 rows and Sendspin rows have no PCM hash. For them, the script checks the number of units, the result and the sync.

### The real-time figure

`decoder_permille` is the decode time of a frame, in thousandths of the length of its audio. 1000 is real time. A figure of 123 is 12.3 % of real time. The source of the figure is different for each type of row:

| Row | Source | Divided by |
|---|---|---|
| AC-3 or E-AC-3 with `POST /play` | `us_per_frame` minus `render_us_per_frame` and `sink_us_per_frame`, from `GET /status` | 32,000 µs |
| AC-4 with `POST /play` | The `decoder_permille` of the `ac4.<label>=` line | The audio of a frame |
| Sendspin | `burst_us` of the `sendspin.stream=` line: the mean time of a burst, minus the write to the sink | 32,000 µs; for AC-4, the `period_us` of the stream, 42,667 |

The Sendspin figure includes the renderer, but the `/play` figure does not. Compare a Sendspin row only with its own baseline.

`realtime_permille` in `GET /status` is a different figure. On an I2S sink, it includes the time that the task waits for the DAC. On an S3, it is thus 981 to 992 for all stereo plays.

### The tolerance

`compare` uses the margins of `suite.json`. They come from ten plays of each row on an S3. A profile with a larger variation has its own margins, with the measurements in a `note`.

| Figure | It is a regression if it is | Profiles with a different margin |
|---|---|---|
| Decode time for each frame | Above the baseline by more than 5 % or 5 permille (the larger of the two) | `p4-rev1`, `p4-rev3`: 12 % (their AC-4 rows have three or four frames, and vary by about 6 %) |
| Free bytes of the decode stack | More than 512 bytes below | |
| Lowest headroom of the sink queue | More than 2 ms below | |
| Boot: largest internal block | More than 1,024 bytes below | `c6-16mb`: 12,288; `p4-rev1`: 8,192 |
| Boot: free internal RAM | More than 2,048 bytes below | `p4-rev1`: 4,096 |
| Glitched plays of a Sendspin row | More than one above the baseline | The S3 has a margin of two for the E-AC-3 row |
| Lowest heap during a Sendspin play | Below the margin, for rows that have one | S3: 2,048 for E-AC-3 and for the AC-4 music; `c6-16mb`: 3,072 for E-AC-3 |
| State, units, boot verdict, PCM hash | Different | |
| Underruns on a `/play` row | More than zero | |

A better figure is never an error. If the decode time is below the baseline by more than the margin, the script prints `improved: … re-baseline`. Record a new baseline in the pull request that made the decoder faster.

### What a mismatch means

| Message | Meaning | What to do |
|---|---|---|
| `the board says it is '…', not <profile>`, or `carries <profile> at hash …` | The image has a different profile, or an older or newer version of this one | Build the profile from your checkout, and put it on the board |
| `the board's /status is 'playing'` (or `flash`) | A person uses the board, or a play did not stop | Find who uses the board, before you change anything |
| `… units, expected …`, `sink underrun(s)`, `failed allocation(s)`, `the board rebooted during the play` | The play had an error | Read the log of the board, and play the row again. If the error occurs again, the image has a defect |
| `PCM hash … is not the host's …` | The AC-4 PCM of the board is different from the host | The decoder in this build has a defect |
| `regression: <row>: the decoder takes N permille …` | The decode is slower than the baseline and its margin | Find the cause. Change a baseline only in a pull request that changes the profile or the code, and that has a run on a board |
| `regression: boot: …` | There is less internal RAM, or a smaller largest block, than in the worst boot of the baseline. Or the verdict is different | Find what the image now keeps in RAM at boot. Look first at its static RAM (`idf.py size`) |
| `improved: … re-baseline` | The decode is faster than the baseline and its margin | Record a new baseline in the pull request that made the change |
| `note: the baseline was recorded under profile hash …` | The baseline comes from an earlier version of the profile ([below](#a-baseline-under-another-hash)) | Nothing |

### Sendspin rows

The `hearth-testserver` of the repository plays each row with `"via": "sendspin"`. The server connects to the board, pairs with it and sends the stream as bursts. The script then reads the `sendspin.stream=` line of the board (`tools/hearth/suite_sendspin.py`).

The C6 refuses HTTP plays, because they do not fit in memory. Its `/play` rows thus expect the refusal (`state: failed`, `why: memory`, no restart). Only the Sendspin rows test its audio.

The computer that runs the script must have the server. Build it from your checkout (you must have vcpkg):

```bash
cmake --preset config-linux-gcc -DVCPKG_MANIFEST_FEATURES=hearth \
    -DICLFORGE_BUILD_HEARTH=ON -DICLFORGE_BUILD_EXAMPLES=OFF
cmake --build --preset build-linux-gcc --target hearth-testserver
```

Give the path of the program with `--testserver` or `ICLFORGE_TESTSERVER`. Build it again when `libs/sendspin` or the test server changes. If a run has a Sendspin row and no server, it stops before it takes the lock.

A Sendspin row also records these figures:

| Figure | Meaning |
|---|---|
| `plays`, `glitched_plays` | The number of plays, and of plays with a *glitch*: a late, dropped or invalid chunk, an underrun or a resynchronisation. A glitch occurs sometimes on a good board, so it does not cause the row to fail |
| `units` | The number of bursts that were played, late or dropped. All bursts must be in one of these groups |
| `play_heap_free` | The lowest free internal heap during the stream |
| `late`, `dropped`, `invalid`, `resyncs`, `stream_underruns`, `ring_high`, `worst_error_us` | The worst value of all plays of the row |

An AC-4 file has three or four frames, which is too short for a stream. If a stream has `sendspin_seconds`, the server plays it again and again for that time.

## Baselines

`firmware/hearth-sink/baselines/` has one file for each profile. `board_suite.py run --record` writes it from a run with no error. It refuses `--only`, because the baseline is one run of all the rows.

| Field | Contents |
|---|---|
| `profile`, `profile_hash` | The profile, and its hash at the time of the recording |
| `version` | The version of the image: the `git describe` text of the checkout |
| `chip`, `board`, `recorded` | The chip, the name of the board, and the time in UTC |
| `boot` | The `budget:` line of the worst boot: `internal_free`, `largest`, the `ask` values, `headroom`, `verdict` and `floor` |
| `boot_samples` | `internal_free` and `largest` of each boot |
| `plays` | For each row: `state`, `frames`, `units`, `decoder_permille` and its samples, `decode_stack_free`, `underruns`, `dry_ms`, `min_headroom_ms` and `resync_bytes`. An AC-4 row also has a `pcm_hash`, and a Sendspin row has the figures above |
| `findings` | Empty, because the script does not record a run with an error |

### The boot budget line

When the network and the Sendspin player are on, the firmware prints one line. This is an example from an older S3 image (it is one line on the console):

```text
budget: when=boot net=1 internal_free=86231 largest=31744 ask_ring=0 ask_decode_stack=0
ask_fetch_stack=8192 ask_total=8192 ask_biggest=8192 headroom=23552 floor=0 verdict=ok
```

[ESP32 memory layout](memory-layout.md#heap-floors-and-how-a-refusal-is-reported) explains the fields and the verdicts. The line shows only the first allocations of a play. The decoder and the I2S queue come later, and the plays test them.

The figures vary between boots. For example, the largest block of the C6 was 124,928 bytes on four boots, 122,880 on three and 118,784 on one. A baseline thus has the worst of eight boots.

### A baseline under another hash

A baseline has the hash of its profile, and each change of the profile changes the hash. There are two types of change:

- **A locked value changed.** A figure can be different now. Record the baseline again on a board, in the same pull request.
- **A key was added with its current value.** For example, it is a new switch in the off position. No figure can change. Keep the baseline, and accept it in `suite.json` with the new hash:

```json
"baseline_accepted": {"profile_hash": "156f7310e8d0", "why": "which key was added, and why no figure moved"}
```

`tools/hearth/test_board_suite.py` checks this in the `Static` job. If the hash of a baseline is not the hash of the profile, `baseline_accepted` must have the current hash and a reason. The entry is valid for one hash only. After a new recording, remove the entry, or the test fails.

`compare` accepts an older baseline, and prints a note with its hash. But the script always refuses an *image* with a different hash.

## Real-time figures

These figures come from the baseline files. Each is the median of five plays, as permille of real time, with the lowest and the highest in brackets. A lower figure is faster, and 1000 is real time.

| Profile | Chip | Board | Recorded (UTC) | Image |
|---|---|---|---|---|
| `s3-n16r8` | ESP32-S3 | S3a | 2026-12-26 | `v0.14.0-beta.1` |
| `p4-rev1` | ESP32-P4 | P4b | 2026-12-31 | `v0.15.0-beta.1-15-ge363bb6975` |
| `p4-rev3` | ESP32-P4 | P4X | 2026-12-29 | `v0.14.0-beta.1-47-g2c7f7e6421-d` |
| `c6-16mb` | ESP32-C6 | C6 | 2026-12-31 | `v0.15.0-beta.1-5-gdc240c966-di`, from a checkout with a local change in the probes |

**With `POST /play`** (the C6 refuses these plays):

| Stream | `s3-n16r8` | `p4-rev1` | `p4-rev3` |
|---|---|---|---|
| AC-3 2.0, 192 kbit/s | 121 (120–122) | 61 (61–61) | 54 (54–54) |
| E-AC-3 2.0, 96 kbit/s | 83 (83–83) | 41 (40–41) | 38 (37–38) |
| AC-3 5.1, eight 32-bit slots | | 152 (151–153) | |
| AC-3 5.1 onto 9.1.6, sixteen 32-bit slots | | | 134 (134–135) |
| AC-4 2.0, A-SPX, 192 kbit/s | 517 (503–524) | 223 (216–234) | 239 (236–242) |
| AC-4 2.0, A-CPL | 602 (594–608) | 238 (237–259) | 265 (254–273) |
| AC-4 2.0, A-SPX with companding, 48 kbit/s | 611 (606–621) | 254 (248–258) | 281 (258–304) |
| AC-4 5.1, 192 kbit/s, folded to 2.0 (`p4-rev3`: onto 9.1.6) | | 513 (507–557) | 582 (564–587) |

**With Sendspin**. No play had a glitch or an underrun:

| Stream | `s3-n16r8` | `p4-rev1` | `p4-rev3` | `c6-16mb` |
|---|---|---|---|---|
| AC-3 2.0 | 202 (202–203) | 76 (76–77) | 74 (74–74) | 587 (584–607) |
| E-AC-3 2.0 | 164 (163–164) | 57 (57–58) | 58 (58–59) | 692 (688–697) |
| AC-4 2.0, A-SPX | 506 (504–511) | 171 (169–175) | 200 (196–201) | |
| AC-4 2.0, A-CPL | 635 (634–638) | | | |
| AC-4 5.1 | | 458 (454–463) | 567 (565–569) | |
| TrueHD 2.0 | 543 (543–544) | 154 (154–154) | 141 (140–141) | |
| TrueHD 5.1 | | 338 (337–339) | 323 (322–324) | |

**At boot**, the worst of eight boots:

| Profile | Internal RAM free | Largest block | Headroom | Verdict |
|---|---|---|---|---|
| `s3-n16r8` | 86,507 | 45,056 | 36,864 | `ok` |
| `p4-rev1` | 264,343 | 172,032 | 131,072 | `ok` |
| `p4-rev3` | 103,827 | 73,728 | 65,536 | `ok` |
| `c6-16mb` | 142,996 | 126,976 | 94,208 | `below-floor` (the floor is 160,796) |

These are the results, and their limits:

- Each row decodes in real time on its board. With Sendspin, the S3 uses 51 % to 64 % of real time for AC-4 2.0 and 54 % for TrueHD 2.0. The C6 uses 59 % to 69 % for AC-3 and E-AC-3 2.0.
- The AC-4 `/play` rows have only three or four frames. They show that the PCM is correct, but the time varies by up to 16 %. The Sendspin AC-4 rows play for 20 s, and vary less.
- The lowest free internal heap of the S3 during an E-AC-3 stream on Sendspin was 57,347 bytes.
- The figures come from one board of each chip.
- Most plays with 5.1 or more channels are not in these tests. The page for each chip has them: [ESP32-S3](esp32-s3.md), [ESP32-C6](esp32-c6.md) and [ESP32-P4](esp32-p4.md).

## The bench tools

The tools are in `tools/hearth/`. They find the boards in a *bench file*, which is a JSON table. `tools/hearth/bench.json` has the boards of the owner of the repository. For your own boards, write a file with the same structure, and give its path in `ICLFORGE_BENCH`.

| Key | Contents |
|---|---|
| `locks` | The directory of the lock files |
| `idf`, `idf_tools` | The ESP-IDF checkout, and its tools directory |
| `builds` | The directory for the builds: one directory for each build, with the name `<tag>-<profile>` |
| `wifi_fragment` | The path of a fragment with the SSID and the password of the network. The bench file does not have these values |
| `boards` | For each board: `chip`, `host` (address), `port` (serial port), `lock` (lock file) and `mac_tail` (the last three octets of its MAC). Some boards also have `after_flash`, `ota`, `restart_kills_c6_link` or `log_bytes` |

All tools use the name of a board, so the address, the port and the lock always belong to the same board.

| Command | Function | Writes to the board |
|---|---|---|
| `bench.py boards`, `bench.py status [--probe]` | Shows the table and the locks. With `--probe`, also the `GET /status` state of each board | No |
| `bench.py lock take BOARD`, `lock show BOARD`, `lock release BOARD` | The lock of one board | No |
| `bench.py log BOARD`, `bench.py snapshot BOARD…` | The console, or `/hardware` and `/status`, without the network values | No |
| `bench.py console BOARD [--reset]` | The serial console, without the network values (needs `pyserial`) | No |
| `bench.py scrub --check FILE…`, `scrub --mask FILE…` | Counts or hides the network values in files | No |
| `bench_flash.py build PROFILE --tag T [--wifi] [--overlay NAME]` | Builds the profile, and compares it with the profile as CI does | No |
| `bench_flash.py flash BOARD --build-dir D --session ID` | Flashes over USB with `esptool`, after a check of the lock and the MAC | Yes |
| `bench_flash.py ota BOARD --build-dir D --session ID` | Updates over the network with `ota.py push`, after a check of the lock. It refuses a board with `"ota": false` | Yes |
| `bench_flash.py verify BOARD --build-dir D [--profile P]` | Compares the board with the build | No |
| `bench_flash.py reset BOARD --session ID` | Resets the system with the watchdog reset of `esptool`, and waits for the board | Resets it |
| `board_suite.py run …` | [The play suite](#the-play-suite) | Plays |

### One person at a board at a time

If two persons use a board at the same time, each sees errors that look like defects in their own work. Before you use a board, find out if it is free:

```bash
python tools/hearth/bench.py status --probe
```

The command prints the lock of each board: who has it, the purpose and the end time (`OVERDUE` after that time). It also prints the `state` from `GET /status`:

| State | Meaning |
|---|---|
| `stopped` | The board is free. The tests start only in this state |
| `playing` | A play runs. If the board has no lock, a person did not stop it |
| `finished`, `failed` | The last play ended, and nobody stopped it |
| `flash` | A firmware update runs |

The command cannot see a person at the desk. It also cannot see an `idf.py`, an `esptool`, an `ota.py` or a serial console on the port. Look for these, and ask.

Then do these steps:

1. Take the lock.
2. Use the board.
3. Put its original image on it again.
4. Release the lock.

```bash
python tools/hearth/bench.py lock take S3a --session <id> --purpose "baseline" --minutes 30
python tools/hearth/bench.py lock release S3a --session <id>
```

Only one person can take a lock. `release` refuses the lock of a different person. If a lock is overdue, ask its owner. `bench_flash.py flash`, `ota` and `reset` refuse a board if you do not have its lock. `board_suite.py run` takes the lock itself, or uses yours.

### Building, flashing, verifying

```bash
python tools/hearth/bench_flash.py build s3-n16r8 --tag mychange --wifi
python tools/hearth/bench_flash.py ota S3a --build-dir <builds>/mychange-s3-n16r8 --session <id>
python tools/hearth/bench_flash.py verify S3a --build-dir <builds>/mychange-s3-n16r8 --profile s3-n16r8
```

- **`build`** does the same build as CI. With `--wifi`, it adds the network fragment at the end, with the `wifi-credentials` overlay. The image keeps the name and the hash of the profile, so the board tests accept it. `--overlay measure` adds the PCM hash for the AC-4 rows. `--configure-only` stops after `idf.py reconfigure` and the guard, which takes only seconds.
- **`flash`** first reads the MAC of the chip. If its last three octets are not the `mac_tail` of the board, it writes nothing. `--app-only` writes the application and `otadata`, and keeps the bootloader, the partition table, NVS and the storage. `--erase` also removes the pairing records and the network of the board.
- **`verify`** compares the project and the version with the build. With `--profile`, it also compares the name and the hash of the profile in `GET /hardware`.

### Reading a board without its network values

The SSID and the password are in the network fragment, and in each build directory that uses it. The tools remove them from their output:

- `bench.py log` hides the values and the address of the access point. It removes each line with a pairing token or key. It makes one request, so it prints a maximum of 4 KB of the log.
- `bench.py snapshot` and `bench_flash.py` hide the values in the output of `/hardware`, `/status`, `esptool` and `idf.py`.
- `bench.py scrub --check FILE…` counts the values in files, in plain, JSON, percent and hexadecimal form. It prints only the count. `--mask` replaces them in the files.

`board_suite.py` does not copy the network data from `GET /status`.

## Hazards

These problems occurred on the test boards.

**Reading a board**

- **`GET /log` has the SSID**, in the `connected with` line and in `network: wifi station on '…'`. Use `bench.py log`, not the raw log. Run `bench.py scrub --check` on each file that you attach to a pull request.
- **`GET /log` answers with 4 KB at a time** from a 16 KB ring. To get the remaining part, use the `X-Log-Next` header. A P4 prints more than 4 KB before its `budget:` line, so the first answer does not have that line.
- **A board that played does not have its boot line in the log.** A board with no PSRAM keeps 2 KB of log (`CONFIG_ICLFORGE_LOG_BYTES`). To get the boot figures, use `--restart`. `--record` refuses a run without a boot line.
- **The board makes `GET /hardware` one time**, when the control interface starts. Later changes are not in it.
- **One boot is not sufficient for a baseline**, because the figures vary ([the boot budget line](#the-boot-budget-line)).

**Restarting and flashing**

- **A P4 with an image from before [#1434](https://github.com/iainchesworthlabs/iclforge/pull/1434) can lose its Wi-Fi after a restart or an update.** The link to its C6 then stops. The image that runs does the restart, so the problem can occur one more time during the update to a newer image. To correct it, use `bench_flash.py reset`, which runs `esptool --before default-reset --after watchdog-reset read-mac`. For a board with `restart_kills_c6_link`, `board_suite.py run --restart` needs `--reset-by esptool` or `--accept-restart-fault`.
- **`esptool` exits with 1 after a good watchdog reset.** The USB port of the P4 disconnects during the reset, and pySerial reports it. `bench_flash.py flash` accepts this error after a verified write, and reports all other errors.
- **A hard reset can put a board into the download mode of the ROM.** Set `"after_flash": "watchdog-reset"` for such a board in the bench file.
- **`flash --otadata-only` boots the first application slot.** It is correct only while the necessary image is in `ota_0`. Read `ota.py status` first, because an update can move the image to `ota_1`.
- **A plain `flash` writes more than the application.** It also writes the bootloader, the partition table, the audio sample and the storage. `--app-only` does not.

**Building**

- **The export script of ESP-IDF refuses Git Bash and MSYS shells** ("MSys/Mingw is not supported"). `bench_flash.py` removes the MSYS variables, and uses `pwsh` if it is installed.
- **A build that did not run can look correct**, because an unset `$LASTEXITCODE` in PowerShell is 0. The tool exits with 127 if it cannot find `idf.py`. It also fails if the build has no `project_description.json`.
- **`idf.py size` configures the build directory again.** Use it only on a directory that you can build again.

**Sendspin rows**

- **Keep one state directory** (`--sendspin-state`). It has the key and the pairing records of the test server. With a new directory, the board sees a new server each time. A board keeps only eight pairing records, so the older servers lose their pairing.
- **The script removes only its own pairing record**, with `forget <server_id>`. A `forget` with no name removes all servers. `--keep-pairing` keeps the record.
- **Do not read the status of a C6 while it plays.** Its HTTP server uses the same heap as the stream. A play with a `/status` request each second caused a restart of the board (2026-10-12). The script reads the totals from the log after the stream.
- **If a change gives more free RAM to a C6, check its refusal.** The board can then accept an HTTP play that does not fit. Change `CONFIG_ICLFORGE_EXAMPLE_PLAY_MIN_FREE_BYTES` in the same pull request.
- **A different server loses the board** while a Sendspin row plays. For example, Music Assistant must connect to the board again later.

## A new board or profile

**A new board of a chip that has a profile** needs one row in the bench file. The row has the name, the chip, the address, the serial port, the lock file and the `mac_tail`. For your own bench file, that is all. For the `bench.json` of the repository, `tools/hearth/test_bench.py` checks these rules:

- Names, addresses, ports, locks and MAC values are unique.
- Each board in `profiles.json` is in the bench file, with the correct chip.
- The number of boards is the same as in the test. Change the test in the same pull request.

Before you record anything from the new board, compare it with the existing baseline.

**A new profile** needs a list of plays before it can have a baseline. `suite.json` must have an entry for each profile, but the list can be empty. `c6-4mb` has one row, which expects a refusal, and no baseline.

To record a baseline:

1. Add the rows to the `plays` of the profile in `suite.json`. A new stream is a file in the repository with its `units`. An AC-4 stream also needs a `pin` in `testdata/ac4-probe-pcm-hashes.json`.
2. Build the image from your checkout: `bench_flash.py build <profile> --tag T --wifi`. For an AC-4 row, add `--overlay measure`.
3. Take the lock of the board, and write down which image it runs.
4. Put the build on the board (`ota` or `flash`), and then use `verify`.
5. Measure the variation. Run with `--restart --boots 8 --repeat 5` some times, and read `decoder_permille_samples` and `boot_samples` in `board-run.json`. If a figure varies by more than the margin, give the profile its own `tolerance`, with a `note`.
6. Record: `board_suite.py run --profile <profile> --board <name> --session <id> --restart --boots 8 --repeat 5 --record`. If the run has an error or no boot line, the script writes nothing.
7. Run again with `--compare` and the new file. There must be no error.
8. Put the original image on the board again, and release the lock.
9. Open one pull request with the rows, the baseline and any tolerance. Give the board, the image, and the number of plays and boots.

The `Static` job then checks that the baseline has the correct rows, no error, and the current hash of the profile.

For a new row in an existing profile, do the same steps. Record the full baseline again.

## Where to go next

- [ESP32-S3](esp32-s3.md), [ESP32-C6](esp32-c6.md) and [ESP32-P4](esp32-p4.md) have more measurements of each part.
- [Sink firmware](../../hearth/sink-firmware.md) has the published images, and shows how to update a board.
- [CI lanes](../../ci-lanes.md) shows which change starts the `esp` lane.
- [`firmware/hearth-sink/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md) has the control interface of the firmware (`/hardware`, `/status`, `/log`, `/play`) and its build profiles.
