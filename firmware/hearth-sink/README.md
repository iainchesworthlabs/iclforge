# Hearth sink

This firmware makes an ESP32-S3, ESP32-C6 or ESP32-P4 board an audio player. It decodes AC-3 and E-AC-3, and plays them on an I2S or TDM DAC. With `sdkconfig.ac4`, it also decodes [AC-4](#ac-4).

The audio comes from a flash partition (the default), a FAT volume, an SD card, an HTTP body or a Sendspin server. The firmware reads the stream in pieces, through a ring of 32 KB (the default) and a framing buffer of 16 KB.

The project is adjacent to the ESP-IDF component of the library, and uses it as a dependency (`main/idf_component.yml`). The archive of the component does not contain this project. For a smaller example with the stream in its own image, see [`i2s_player`](../esp-idf/iclforge/examples/i2s_player).

## What it demonstrates

**Input in pieces.** `iclforge::ac3::split_frames` and `iclforge::ac3::split_access_units` need the full stream. A network or an SD card cannot give that. `iclforge::ac3::io::AccessUnitAccumulator` applies the same rule to a buffer of the caller, and makes no allocation.

**Access units.** `Eac3Decoder::decode_access_unit_by_block` needs an independent substream together with its dependent substreams (§E3.8.2). The accumulator thus gives access units, and not syncframes.

**Blocks.** The decoder gives 256 samples at a time, with the coded channels and the objects. The player renders each block to the layout and writes it to the sink. For a layout with sixteen slots, it keeps 16 KB, and not the 96 KB of a full frame. See [Layouts](#layouts-and-more-than-two-channels).

**One decoder for AC-3 and E-AC-3.** `Eac3Decoder` reads Annex E, and also a plain AC-3 syncframe. With `CONFIG_ICLFORGE_AC4`, the player recognises an AC-4 stream by its sync word. It then uses `iclforge::ac4::SyncFrameSplitter` and `iclforge::ac4::Decoder`.

**Two interfaces.** The source and the sink are directories that CMake selects. The player does not know which of them is in the build. See [`main/byte_source.hpp`](main/byte_source.hpp) and [`main/audio_sink.hpp`](main/audio_sink.hpp).

**Two tasks and a ring.** They are in the component, as `iclforge::Player` ([`include/iclforge/player.hpp`](../esp-idf/iclforge/include/iclforge/player.hpp)). A fetch task on core 0 reads the source into the ring. A decode task on core 1 decodes and writes to the sink. If the network stops for a short time, the ring supplies the decoder. The size of the ring, its memory and the cores are under *iclforge hearth sink* in `idf.py menuconfig`.

| Source | Function |
| --- | --- |
| `partition` | Flash (the default) |
| `sd` | An SD card, through SDMMC |
| `fatfs` | A FAT volume in flash |
| `http` | An HTTP body, through the network |

| Sink | Function |
| --- | --- |
| `i2s` | An I2S DAC (the default), in standard mode or TDM, on one line or two. For the ESP32-S3 and the ESP32-C6. |
| `i2s_wide` | One line with a wider frame, for the ESP32-P4. |
| `capture` | It converts the audio and examines it. CI uses it. |
| `null` | It counts the blocks. |

Select the source, the sink and the output layout in `idf.py menuconfig`, under *iclforge hearth sink*.

## Build profiles

Each type of board has one locked configuration, a **profile**. [`profiles.json`](profiles.json) has them all. A profile gives these items:

- The configuration files, in the order in which ESP-IDF reads them.
- The values of the important keys: the stacks, the rings, the caches, the flash mode and the PSRAM mode.
- The limits for the size of the image.

CI builds each profile (`python3 tools/hearth/sink_profile.py defaults <profile>`), and a build that does not agree with its profile fails. `sink_profile.py check-docs --write` generates this table:

<!-- sink-profiles:begin -->

| Profile | Fragments after `sdkconfig.defaults`, in order | Release image | Boards |
|---|---|---|---|
| `c6-16mb` | `hw`, `sendspin`, `c6`, `sendspin-c6`, `flash16mb` | `hearth-sink-esp32c6-16mb` | C6 |
| `c6-4mb` | `hw`, `sendspin`, `c6`, `sendspin-c6` | `hearth-sink-esp32c6` | none |
| `p4-rev1` | `hw`, `p4`, `sendspin`, `ac4`, `truehd` | `hearth-sink-esp32p4-rev1` | P4a, P4b |
| `p4-rev3` | `hw`, `p4`, `p4-rev3`, `sendspin`, `ac4`, `truehd`, `panel`, `panel-dsi` | `hearth-sink-esp32p4-rev3` | P4X |
| `s3-n16r8` | `hw`, `psram`, `psram-4k`, `sendspin`, `ac4`, `truehd`, `s3-fast`, `s3-dcache` | `hearth-sink-esp32s3` | S3a, S3b |

<!-- sink-profiles:end -->

If you change a profile, one of its files or the default of a locked key, also change `profiles.json` in the same pull request. Such a pull request needs a run on a board.

## Running it

Connect an I2S DAC to the three pins under `iclforge hearth sink` in `idf.py menuconfig`. The defaults are BCLK 5, WS 6 and DOUT 7. Then build and write the image:

```bash
. $IDF_PATH/export.sh
idf.py set-target esp32s3
idf.py -p <PORT> flash monitor
```

`idf.py flash` also writes `stream/sample.ac3` into the `audio` partition.

**On Windows, use PowerShell and `export.ps1`.** ESP-IDF does not operate in Git Bash, and gives the error `MSys/Mingw is not supported`. WSL has no such problem.

**The native USB connector.** For the native USB connector of a DevKitC-1, build with `SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.hw"`. The console then uses the same cable. The reset after the write can leave the chip in the download mode (`boot:0x0 (DOWNLOAD)`). [`i2s_player`](../esp-idf/iclforge/examples/i2s_player/README.md#running) shows the watchdog reset that starts the application. You can also push the RESET button and start `idf.py monitor --no-reset`.

**More than one build.** Give each build its own directory **and** its own `-DSDKCONFIG=<build dir>/sdkconfig`. Without this, all the builds use one `sdkconfig` in the project directory.

Do not run two builds of this project at the same time. All the builds download their dependencies into the same `managed_components/` directory, and one can fail with `FileExistsError`. If this occurs, build again.

To run without a board:

```bash
SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.ci" idf.py build
idf.py qemu
```

`sdkconfig.ci` selects the `capture` sink and stops after two passes. The `capture` sink makes the same calls and the same conversion as the `i2s` sink, but it has no peripheral. It cannot show that a DAC makes a sound.

### The flash layout

| Table | Boards | Application slots |
|---|---|---|
| `partitions.csv` | Boards with 16 MB of flash: the S3, the P4, and the C6 with `sdkconfig.flash16mb` | Two of 4 MiB |
| `partitions_c6.csv` | A C6 module with 4 MB of flash | Two of 1.875 MiB, and no `audio` and `storage` partitions |

`otadata` tells the bootloader which slot to start. The bootloader has `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`. After a network update, the new image is on trial. If the board resets before the image accepts itself, the earlier image starts again.

`idf.py flash`, or `esptool write-flash @flash_args` from the build directory, writes these items:

- The bootloader and the partition table.
- An empty `otadata`. The bootloader then starts `ota_0`, and that image is not on trial.
- The application, into `ota_0`.
- `audio` and `storage`.

A write through USB does not change `nvs` at `0x9000`. Thus the board keeps its name, its network and its Sendspin pairings. You can change the partition table, the flash size and the bootloader only through USB.

### Updating over the network

Each of these commands sends the application image, `iclforge_hearth_sink.bin`. Do not send the merged factory image.

```bash
python tools/hearth/ota.py push --build-dir <build dir> --host hearth-eb2c64.local
idf.py -C <this directory> -B <build dir> ... build ota --host hearth-eb2c64.local
curl -T <build dir>/iclforge_hearth_sink.bin http://hearth-eb2c64.local/firmware
```

`ota.py` examines the image and the board before it sends the image. It also sends the SHA-256 of the file. It then waits until the board accepts the new image or goes back to the old one.

You can also use the web page of the board. **Update firmware…** in its Firmware section sends the file. The section shows the two slots, the trial and the result of the last update. It also has **Restart** and **Roll back**.

The board does an update in this sequence:

1. **Flash mode.** All plays stop, the board tells its servers about the restart, and the Sendspin service stops.
2. **The other slot.** The board writes the image there. It then examines the SHA-256 in the image and each byte in the flash. If the request has a `Content-Digest`, it also examines that.
3. **The restart.** The board starts the new image, on trial.
4. **The trial.** The image accepts itself after 30 s with a network address, the HTTP server and the Sendspin player (`CONFIG_ICLFORGE_FIRMWARE_TRIAL_HOLD_S`). If this does not occur in 5 minutes (`_DEADLINE_S`), or if the board resets, the earlier image starts again.

| Request | Function |
|---|---|
| `GET /firmware` | The two slots, the trial, the progress of an upload and the result of the last update. It also tells you if each image agrees with its SHA-256. |
| `PUT /firmware/rollback` | Start the image in the other slot. |
| `POST /restart` | Start the same image again. |
| `PUT /firmware/mode` | Body `flash` starts the flash mode. Body `normal` stops it, with a restart. |

The `PUT` requests must go to the IP address of the board or to its `.local` name. This prevents a request from a different web page. **The images have no signature.** Each person on the network can update a board.

### Updates from GitHub releases

With `sdkconfig.pull` (`CONFIG_ICLFORGE_FIRMWARE_PULL`), a board can also find and install a newer release from GitHub.

| Request | Function |
|---|---|
| `GET /firmware/available` | The state: whether the board can get updates, the channel, the version that it found, its trust anchors and the signer. |
| `POST /firmware/check` | Look for a newer release. |
| `PUT /firmware/from-release` | Install the version in the body. The board examines the image as in an upload, and starts it on trial. |
| `PUT /firmware/channel` | Select `stable` or `beta`. |

The board trusts an index of the channel (`hearth-update-<channel>.json`), which has the SHA-256 of each image. The file `hearth-update-<channel>.sig.json` has its signature and the certificate chain. These conditions must be true:

- The chain ends at a **trust anchor in the image** (`CONFIG_ICLFORGE_EXAMPLE_TRUST_ANCHORS`). A build without an anchor installs nothing.
- The certificate is for code signing, with the name for the channel (`CONFIG_ICLFORGE_FIRMWARE_LEAF_STABLE`, `_BETA`).
- The index is not older than an index that the board accepted before.

The connection uses TLS with three root certificates (`tls_roots.pem`), and the board must know the date. `tools/checks/run_pull_qemu.py` tests the full sequence on QEMU (`sdkconfig.ci-pull`).

### Without a cable

You can get this data through the network:

- **The core dump of the last crash.** It is in the `coredump` partition, and a restart does not erase it. `GET /firmware` gives the task, the address and the image. `GET /firmware/coredump` sends the dump, and `DELETE /firmware/coredump` erases it. `ota.py coredump --host H --elf <that image's ELF>` prints the backtrace of each task. The S3 has no core dump, because its internal SRAM does not have the space (`sdkconfig.psram`).
- **The last output of the console.** The board keeps 16 KiB in PSRAM, or 2 KiB without PSRAM (`CONFIG_ICLFORGE_LOG_BYTES`). `GET /log` sends it, and `ota.py log --host H --follow` shows it continuously. It does not contain the Sendspin pairing token.

## What it prints

This is the console of a CI run on QEMU with the `capture` sink, on 2026-09-29. Do not use its times, because QEMU does not have the speed of a board.

```
iclforge hearth_sink: AC-3 or E-AC-3 onto 2.0
source: partition 'audio' at 0x830000, 10752 bytes of audio in 262144
heap: internal free 315656 (largest block 258048), psram free 0
sink: capture 48000 Hz 24-in-32 x2 in 2 slots (no peripheral, no pacing)
player: ring 32768 bytes in internal SRAM, fetch on core 0 at priority 5, decode on core 1 at priority 6
player: layout 2.0, 2 slots, the decoder's Lo/Ro fold
player: a play's first unit is held until its second has decoded
stream: AC-3 acmod=7 channels=6 substreams=1 dialnorm=-31 objects=no, onto 2.0 (2 slots)
lap=1 frames=6 us_per_frame=13612 worst_frame_us=48642 realtime_permille=425 render_us_per_frame=224 sink_us_per_frame=586 resync=0 ring_low=- heap_free=149544
lap=2 frames=12 us_per_frame=9104 worst_frame_us=48642 realtime_permille=284 render_us_per_frame=161 sink_us_per_frame=461 resync=0 ring_low=0 heap_free=190756
stream: partition ended (passes)
stream.rms[0]=107811
stream.rms[1]=106647
capture.slots=2 capture.channels=2 capture.low_byte_set=0 capture.padding_nonzero=0 capture.carried_nonzero=36861 capture.rms=107231
stream.units=12 stream.held=0 stream.resync_bytes=0 stream.sink=capture-i2s stream.sink_frames=72 stream.source=partition stream.fetched=21504 stream.layout=2.0 stream.layout_mismatches=0 stream.ring_low=0 stream.decode_stack_free=19144 stream.audio_ms=384 stream.wall_ms=30
result=pass
```

| Field | Meaning |
|---|---|
| `heap:` | The free internal RAM before the decoder starts. If an allocation fails, a second `heap:` line gives its size and the free memory. |
| `player: layout` | The layout, and how the player makes it: a fold, or the renderer. |
| `stream:` | The type of the stream, its coded layout, its substreams, its dialnorm and its objects. |
| `us_per_frame` | The time of a frame. `render_us_per_frame` and `sink_us_per_frame` are parts of it. For a real sink, the sink time is mostly the wait for the DAC. |
| `realtime_permille` | The same time as a fraction of real time. It has no meaning with the `null` sink or on QEMU. |
| `resync` | The bytes that the player skipped to find a sync word. |
| `ring_low` | The smallest quantity in the ring while the source continued to send. 0 shows that the decoder waited for the source. |
| `stream.sink_frames` | The blocks since the start of the board, for all the plays. A frame has six blocks. |
| `stream.held` | The units that the decoder released one call later (§3.7). |
| `stream.layout_mismatches` | The units with a decoded layout different from their header. |
| `stream.audio_ms`, `stream.wall_ms` | The length of the audio and the time of the play. If the play time is longer, the difference is silence. |
| `stream.fetched` | The bytes from the source. |
| `stream.rms[n]` | The RMS level of slot `n`, multiplied by 1,000,000. |

`CONFIG_ICLFORGE_EXAMPLE_REPORT_EVERY_FRAMES` adds a `progress=` line after each N frames.

**The levels are the test.** `result=pass` alone tells you only that some units decoded without an error. CI compares the levels with the host result of `forge decode … downmix=loro drcmode=line`, which is 107,370 and 106,234. The difference of 0.4 % comes from `float` on the board and `double` on the host.

**The start of a play.** With `CONFIG_ICLFORGE_EXAMPLE_HOLD_FIRST_UNIT`, the player keeps the first access unit until the decode of the second is complete. The sink then starts with two frames in its queue. This adds 32 ms before the sound. `sdkconfig.psram` turns it on for network plays.

**The DMA queue.** `sdkconfig.psram` sets a queue of twelve descriptors of 256 frames, which is 64 ms (`CONFIG_ICLFORGE_EXAMPLE_I2S_DMA_DESCRIPTORS`, `CONFIG_ICLFORGE_EXAMPLE_I2S_DMA_FRAMES`). It uses 16 KB more internal SRAM than the default. For a 7.1.4 stream folded to 2.0, the default queue was empty for 251 of 1,512 blocks. The longer queue was never empty.

The `i2s` sink adds a line of this shape:

```
sink.writes=<frames> sink.underruns=<count> sink.dry_ms=<ms> sink.min_headroom_ms=<ms> sink.dma_ms=<depth>
```

When the DMA has no new data, it plays zeros and gives no error. The sink thus calculates the content of the queue from the sample rate. The error of the calculation is less than one descriptor.

| Field | Meaning |
|---|---|
| `sink.underruns` | The blocks that came to an empty queue |
| `sink.dry_ms` | How long the queue was empty |
| `sink.min_headroom_ms` | The smallest quantity in the queue when a block came |
| `sink.dma_ms` | The length of the queue |

These values are for one play. `sink_begin_play()` in [`main/audio_sink.hpp`](main/audio_sink.hpp) sets them to zero.

For the decode times of the S3, see [the S3 page](../../docs/platforms/bare-metal/esp32-s3.md#timing).

## On the board

These results are from an ESP32-S3-DevKitC-1-N16R8 at 240 MHz, on 2026-09-10, with no DAC. The I2S peripheral sends the audio at the correct rate without a DAC.

**The default configuration plays in real time.** This run used `partition`, `i2s` and `2.0` (`sdkconfig.defaults;sdkconfig.hw`). It played the AC-3 5.1 sample 150 times (`CONFIG_ICLFORGE_EXAMPLE_MAX_LAPS=150`):

```
lap=150 frames=900 us_per_frame=31251 worst_frame_us=33420 realtime_permille=976 render_us_per_frame=750 sink_us_per_frame=20271 resync=0 ring_low=0 heap_free=198084
sink.writes=5400 sink.underruns=0 sink.dry_ms=0 sink.min_headroom_ms=5 sink.dma_ms=21
stream.units=900 stream.held=0 stream.resync_bytes=0 stream.sink=i2s stream.sink_frames=5400 stream.source=partition stream.fetched=1612800 stream.layout=2.0 stream.layout_mismatches=0 stream.ring_low=0 stream.decode_stack_free=19704 stream.audio_ms=28800 stream.wall_ms=28707
```

The play had 28.8 s of audio, and no block came to an empty queue. Of the 31 ms for each frame, about 10 ms was the decode and 20 ms was the wait for the DAC.

**A 7.1.4 render.** The fixture `stream/height.ec3` played from the FAT volume to `7.1.4`, with its objects, through the `capture` sink. The decode took 22.8 ms and the render took 3.2 ms of the 32 ms frame. The `capture` sink then examined each sample, which took 8.7 ms more.

**A network play needs PSRAM.** With `http`, `i2s` and `2.0` on Wi-Fi, the player did not start with all its memory in internal SRAM. With `sdkconfig.psram`, it played 64 seconds of an E-AC-3 stream with no empty queue:

```
lap=1 frames=2000 us_per_frame=31078 worst_frame_us=36502 realtime_permille=971 render_us_per_frame=878 sink_us_per_frame=13017 resync=0 ring_low=8192 heap_free=48967
stream.rms[0]=56699
stream.rms[1]=47349
sink.writes=12000 sink.underruns=0 sink.dry_ms=0 sink.min_headroom_ms=4 sink.dma_ms=64
stream.units=2000 stream.held=0 stream.resync_bytes=0 stream.sink=i2s stream.sink_frames=12000 stream.source=http stream.fetched=3584000 stream.layout=2.0 stream.layout_mismatches=0 stream.ring_low=8192 stream.decode_stack_free=17104 stream.audio_ms=64000 stream.wall_ms=63824
```

A play of ten minutes also had the correct levels, and the queue was not empty during the play. It had 18,750 access units, and the slowest frame took 33.6 ms.

The control surface starts before the tasks of the player. If it starts later, no block of internal RAM is large enough for its stack.

## Controlling it

Set `CONFIG_ICLFORGE_EXAMPLE_CONTROL_PORT` to start `iclforge::Control` on that port. The configurations for the network set 80. The default is 0, which starts no server.

`GET /` is a web page that shows and controls the player with these routes. `GET /api` lists the routes as text. A bad body gives `400`. A request that the board cannot do now gives `409`. A route that the board does not have gives `404`.

These routes control a play:

| Route | Function |
| --- | --- |
| `GET /status` | The play and the network, as JSON |
| `GET /hardware` | The chip, the PSRAM, the slots of the sink and the firmware version, as JSON |
| `POST /play` | Body: a URL for `http`, or a path for `fatfs` and `sd`. The answer is `202 Accepted`, and `/status` gives the result. `partition` answers `409`. |
| `POST /stop` | Stop the play. |
| `POST /volume` | Body: a linear gain, `0.0` to `1.0`. |
| `GET /log` | The last output of the console |

These routes set the output:

| Route | Function |
| --- | --- |
| `GET /layout`, `PUT /layout` | The output layout: a name (`5.1.4`) or a list (`L,R,C,LFE,Ls,Rs`). A stream from a server takes it at once, and `POST /play` takes it at the next play. A layout with more slots than the sink gives `409`. |
| `GET /layout-options` | The layouts `1.0` to `9.1.6`, each `supported`, `limits` or `unavailable`, with the reason. See [Choosing the speaker layout](../../docs/hearth/sink-layouts.md). |
| `GET /slot-width`, `PUT /slot-width` | `16` or `32` bits. It applies to the next play. A line has 128 bits in a frame on the S3 and the C6, so this also changes the maximum number of slots. |
| `GET /wiring`, `PUT /wiring` | `1` if a second I2S line is connected, or `0`. The ESP32-C6, `i2s_wide`, `capture` and `null` have no second line. |
| `GET /trim`, `PUT /trim` | The level and the distance of each loudspeaker, such as `L level=-1.5 distance=2.4`, or `reset` |
| `GET /identify`, `POST /identify` | The test tone: `off`, `all`, a loudspeaker such as `Ls`, or a loudspeaker and `loop` |
| `GET /dynamic-range`, `PUT /dynamic-range` | `standard` or `late-night`, on a board with a Sendspin player. It applies to the next stream from a server. `late-night` uses the `compr` words of AC-3 and E-AC-3, or the speaker DRC mode of AC-4. |

These routes set the board:

| Route | Function |
| --- | --- |
| `GET /name`, `PUT /name` | The name of the board, with a maximum of 64 bytes. mDNS and the servers show it. |
| `PUT /network` | Body: an SSID, a newline and a passphrase. It applies at the next start. |
| `GET /network-preference`, `PUT /network-preference` | `auto`, `ethernet` or `wifi`, on a board with [Ethernet](#ethernet) and Wi-Fi |
| `GET /timezone`, `PUT /timezone` | A name from `GET /time-zones`, a POSIX time zone, or `none` for UTC |
| `GET /ntp-server`, `PUT /ntp-server` | A host name or an IPv4 address, or `none`. With `none`, the board uses the server from DHCP, and then `pool.ntp.org`. |
| `GET /time-sync`, `PUT /time-sync` | `on` (the default) or `off`. With `off`, the board uses no time server and shows no time. See [the time](../../docs/hearth/sink-esp32-p4.md#the-time-of-day). |
| `GET /preferences` | All the preferences of the board, their values and their possible values, as JSON. See [the Preferences sheet](../../docs/hearth/sink-esp32-p4.md#adjust-and-preferences). |
| `GET /pairing`, `POST /pairing` | The paired servers. Body: `open`, `cancel`, `forget`, or `forget` and a `server_id`. See [Pairing](#pairing). |
| `POST /reset-preferences` | Set the preferences of the screen to their defaults. |
| `POST /factory-reset` | Body: `erase everything`. It erases the name, the network, the pairings and the settings. |

These routes are only for a board with a screen:

| Route | Function |
| --- | --- |
| `GET /now-playing`, `PUT /now-playing` | The view for a song without lyrics: `speakers`, `title`, `clock`, `meters`, `off` or `dark` |
| `GET /speakers-style`, `PUT /speakers-style` | `glow` or `pulse` |
| `GET /dim-after`, `PUT /dim-after` | The minutes before the screen dims, 1 to 240, or `never` |
| `GET /idle-view`, `PUT /idle-view` | The idle screen after that time: `lit`, `dim`, `clock` or `dark` |
| `GET /brightness`, `PUT /brightness` | The backlight, 10 to 100 percent |
| `GET /clock-format`, `PUT /clock-format` | `24` or `12`, and `seconds` to show them |
| `GET /night-schedule`, `PUT /night-schedule` | The two times between which the screen is dark, such as `22:00-07:00 on` |
| `GET /night-idle`, `PUT /night-idle` | `on` if the night schedule also applies to the idle screen, or `off` |
| `GET /panel-stats` | The cost of the screen, as JSON |

[Updating over the network](#updating-over-the-network) gives the `/firmware` routes and `POST /restart`.

`state` in `/status` is `opening`, `playing`, `finished`, `failed` or `stopped`. This is a `/status` from QEMU after a play:

```
{"state":"finished","location":"http://10.0.2.2:8000/demo.ec3","source":"http","sink":"capture-i2s","layout":"2.0","volume":1.000,
 "stream":{"codec":"E-AC-3","acmod":7,"channels":6,"substreams":1,"dialnorm":-31,"objects":true,"objects_rendered":false,"objects_left_out":"","slots":2},
 "frames":250,"held":0,"us_per_frame":4075,"worst_frame_us":46299,"render_us_per_frame":112,"sink_us_per_frame":252,"realtime_permille":127,
 "resync_bytes":0,"fetched_bytes":448000,"ring_low":6144,"passes":1,"layout_mismatches":0,"finished":true,"failed":false,"why":"end of stream","error":0}
```

`sink_slots` is the maximum number of slots of the sink. In `stream`, `layout` is the layout of this play, and the `layout` at the top is that of the next play. `render` is `loro`, `ltrt` or `mono` for a fold, `channels` for placed channels, or `objects` for placed objects. `objects_left_out` tells what an AC-4 play leaves out because the board cannot decode all the objects in real time: `objects` if only the bed plays, `separation` if the objects play as the fewer signals that contain them, or nothing. `coded` gives the channels of the stream, and `silent` gives the loudspeakers that get no signal:

```
"sink":"capture-tdm","sink_slots":12, ...
"stream":{..."slots":12,"layout":"7.1.4","render":"channels","coded":"L,C,R,Ls,Rs,LFE","silent":"Lrs,Rrs,Vhl,Vhr,Lts,Rts"}
```

The player plays only the first programme of a stream with more than one programme. It refuses a stream with a sample rate other than 48 kHz. `why` is then `sample rate`, and `error` gives the rate.

The task of the HTTP server does not touch the player. The requests go through a queue to `app_main`.

To get to the server on QEMU, start the emulator with a port forward. `idf.py qemu` does not let you change the network options.

```bash
(cd build && esptool --chip=esp32s3 merge-bin --output=qemu_flash.bin --pad-to-size=16MB @flash_args)
qemu-system-xtensa -M esp32s3 -m 32M -drive file=build/qemu_flash.bin,if=mtd,format=raw \
  -drive file=build/qemu_efuse.bin,if=none,format=raw,id=efuse \
  -global driver=nvram.esp32s3.efuse,property=drive,value=efuse \
  -global driver=timer.esp32s3.timg,property=wdt_disable,value=true \
  -nic user,model=open_eth,hostfwd=tcp::8080-:80 -nographic -serial mon:stdio
curl http://127.0.0.1:8080/status
curl -X POST -d 0.5 http://127.0.0.1:8080/volume
curl -X POST -d http://10.0.2.2:8000/demo.ec3 http://127.0.0.1:8080/play
```

`idf.py qemu` makes `qemu_efuse.bin` on its first run. `sdkconfig.ci-http` has an 8 KB ring and a 24 KB decode stack, because this configuration has no PSRAM.

## Playing from a Sendspin server

`sdkconfig.sendspin` makes the board a Sendspin player on Wi-Fi, with the web page on port 80:

```bash
SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.hw;sdkconfig.psram;sdkconfig.psram-4k;sdkconfig.sendspin;sdkconfig.ac4;sdkconfig.truehd;sdkconfig.s3-fast;sdkconfig.s3-dcache" idf.py build
```

| File | Function |
|---|---|
| `sdkconfig.psram-4k` | It puts allocations of 4 KB and more in PSRAM. |
| `sdkconfig.s3-fast` | QIO flash, 64-byte cache lines, and the code and constants in PSRAM. The bootloader sets QIO, so the board needs one `idf.py flash` through USB. |
| `sdkconfig.s3-dcache` | A 64 KB data cache, from 32 KB of the heap. AC-4 needs it for real time. |

To prepare a board, see [An ESP32-S3 sink](../../docs/hearth/sink-esp32-s3.md).

The board plays nothing at its start. It listens on port 8928 at `/sendspin`, and mDNS advertises `_sendspin._tcp`. A server finds the board and connects to it. The board has two roles:

- **`_iclforge_player@v1`.** The server sends AC-3 or E-AC-3 in IEC 61937 bursts, or AC-4 when the image has the decoder. The board decodes the stream and renders it to its layout. The server can also set the layout, the crossover, the options of the decoder and the volume, and play a test tone. Hearth uses this role.
- **`player@v1`.** The server sends stereo PCM at 48 kHz, 24-bit or 16-bit. Music Assistant uses this role. The board does not list FLAC and Opus, because it has no decoders for them.

`POST /play` also plays a URL, to find errors. The board is then not available to its servers until the play ends.

### Joining a network

A board without a network listens for [Improv Wi-Fi](https://www.improv-wifi.com/) on its serial port. Open improv-wifi.com in a browser with Web Serial, and give the board an SSID and a passphrase. The board keeps them and connects. To move a board to a different network, use `PUT /network`.

A board that cannot connect at its start also listens for Improv. If the new network fails, or gives no address in 30 s, the client reports an error and the board continues to listen. After a connection, the board starts the Sendspin player without a restart.

**A board joins the strongest access point of its network.** It listens on all channels first, which takes about 2.5 s. It does not change to a different access point while the connection works. It chooses again when it loses the connection or starts.

These are the results of an ESP32-S3-DevKitC-1-N16R8 with three access points of one network, at -33, -58 and -76 dBm:

| Method | Connections to the strongest | Time to an address |
|---|---|---|
| First access point that answers (1.0.0-rc.2 and earlier) | 3 of 13, and 1 failed | 1.1 to 1.3 s on the two stronger ones, 4.7 to 28.7 s on the weakest |
| Strongest access point | 12 of 12 | 3.5 to 3.6 s |

### Keeping the network

**A board continues to try its network.** First, it tries `CONFIG_ICLFORGE_EXAMPLE_WIFI_RETRIES` times (five by default, about 15 s). It then tries after 1, 2, 4 and 8 s, and after that each 15 s. Thus the board connects again after the access point restarts:

```
network: lost 'kitchen' (reason 200); rejoining
network: back on 'kitchen' after 140 s, address 192.168.1.45
```

The radio can also lose the network and not report it. Thus the board counts the frames that come to it. If it gets no frames, it sends an ARP request to the gateway each 10 s. If nothing comes for 120 s, the board connects again. If the gateway did not answer before on this connection, the time is 300 s, and a broadcast also counts. If the connection does not come back in 120 s, the board restarts its Wi-Fi station. After 120 s more, it restarts itself one time, if it plays nothing:

```
network: nothing came from 'kitchen' for 120 s and the gateway does not answer; connecting again
```

After the first tries, the board reports the failure on the console and to Improv, but it does not stop:

```
error: could not associate with 'kitchen'
network: still trying 'kitchen' in the background
```

While the board has no network:

- mDNS does not answer. It announces the board again when the board has an address.
- Improv reports *ready*, and a client can give the board a different network. The board connects to it immediately.
- The web page and the Sendspin player continue to listen, and do not start again.

These are the results of an ESP32-S3-DevKitC-1-N16R8 with an access point that a test switched off and on:

| Condition | The board found the loss | The board was connected again |
|---|---|---|
| Access point off for 60 s, no play | after 8.5 s | 1.2 s after the access point |
| Access point off for 125 s, as in a power cut | after 9.1 s | 14.7 s after the access point |
| Board started 45 s before the access point | the connection failed 15 s after the start | 12.5 s after the access point |
| Access point off for 35 s during a Sendspin play | after 8.5 s | 8.7 s after the access point |

A play stops when the network stops. The first play after the connection had 9 late chunks and 3 underruns, which is about one second of audio. The next play had no errors.

### Ethernet

The ESP32-P4 also has a wired network (`CONFIG_ICLFORGE_EXAMPLE_NETWORK_ETHERNET`). `CONFIG_ICLFORGE_EXAMPLE_ETH_*` sets the pins, with the defaults for the ESP32-P4X-Function-EV-Board. The code is in `main/net/`: `wired/ethernet.cpp`, `wifi/station.cpp`, and `dual/network.cpp`, which selects between them.

| Preference | Function |
|---|---|
| `auto` (the default) | The board uses Ethernet while the cable gives an address. If you disconnect the cable, it uses Wi-Fi immediately. |
| `ethernet`, `wifi` | The board uses only this interface and stops the other. It keeps the preference only if the interface gets an address. |

Set the preference with `PUT /network-preference`. The board keeps it in NVS (`net_pref`). mDNS, the screen and the address use the active interface. Improv uses only Wi-Fi. `GET /status` gives the state of each interface under `network.interfaces`, but never the passphrase.

### Pairing

Noise encrypts each connection (`KKpsk2`, with ChaChaPoly by default). `CONFIG_ICLFORGE_SENDSPIN_SUITE` can select AES-GCM. A server must pair with the board before it can play. There are two methods:

- **By the token.** The console prints the pairing token at the start, and again after `pair token`:

  ```
  sendspin: pairing token SP:0AO4BQKDC3YEKAULMZ4UMZFDRQGZSLVY9...
  ```

  A server with the token pairs immediately. Keep the token secret, because each person with it can pair. The web page and `/status` do not show it.

- **By a code.** Type `pair open`, or select <!-- ste-off -->*Allow pairing*<!-- ste-on --> on the page or the screen. Then start the pairing on the server. The console prints `sendspin: PAIRING CODE 482-913`, and the web page shows it. Type the code in the server.

  The board accepts a code for five minutes, for one pairing and twenty tries. It does not play or show the data of a server during that time.

The board keeps eight pairings in NVS. A ninth pairing replaces the oldest one that has no open connection ([`pairing_records.hpp`](../../libs/device/include/iclforge/pairing_records.hpp)).

| Console command | Function |
|---|---|
| `pair list` | Print the pairings. |
| `pair token` | Print the token. |
| `pair open`, `pair cancel` | Permit a code for five minutes, or stop this and the pairing in progress. |
| `pair forget <ID>` | Remove one server. Use the first eight or more characters of its ID. |
| `pair forget` | Remove all the servers. The board gets a new identity, and each server must pair again. |
| `sendspin` | Print the state of the player. |

The web page has the same functions. A server without a pairing can play only if `CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_UNPAIRED_ACCESS` is set and its operator accepts the board.

### When a sample plays

The server gives each chunk a play time on its own clock. The player follows that clock with the time filter of Sendspin ([`clock_sync.hpp`](../../libs/sendspin/include/iclforge/sendspin/clock_sync.hpp)):

1. It sends bursts of eight exchanges until the filter converges.
2. One more burst, some time later, must agree to 1 ms. A stream can then start.
3. It sends thirty more bursts, one each second, and then one each ten seconds.

The filter does not use a burst if all its answers are late.

The I2S sink calculates the play time of each buffer from the end-of-frame interrupts ([`iclforge/playout.hpp`](../../libs/device/include/iclforge/playout.hpp)). The player adds silence or skips late frames, so that the first frame plays at the correct time. While the error is more than 250 µs, it drops or repeats one frame in 256.

The player drops an AC-3 or E-AC-3 burst that is too late to play. For AC-4, see [the S3 page](../../docs/platforms/bare-metal/esp32-s3.md#ac-4-from-a-server).

The `capture` and `null` sinks have no interrupts, so they simulate a DMA ring. The `capture` sink does this only with `CONFIG_ICLFORGE_EXAMPLE_CAPTURE_PACED`.

### What it reports

`/status` has a `sendspin` object with these items:

- The server.
- The key of the connection, the active role, and the state of the clock.
- A pairing code, during a pairing.
- For the stream: the bursts, the underruns, and the late, dropped and invalid bursts.
- The error of the play time (`error_us`, `worst_error_us`), and the time of the first frame on the clock of the server (`origin_server_us`).
- The peak and the RMS level of each output in the last 100 ms.

The object is `null` until the player starts. The board also sends the levels and the counters to the server, a maximum of ten times each second.

At the end of a stream, the console prints its results and the RMS level of each output:

```
sendspin.stream=bursts bursts=315 late=0 dropped=0 invalid=0 underruns=0 resyncs=0 silence_frames=256 skipped_frames=0 dropped_frames=0 repeated_frames=0 worst_error_us=0 burst_us=3940 sink_us=182 ring_high=0 heap_free=43700
sendspin.rms[0]=7891
sendspin.rms[1]=7414
```

`heap_free` is the least free internal heap during the stream. `ring_high` is the largest quantity in the ring. `read_ahead`, at the end of the line, is the number of AC-4 chunks that the second core read before their turn. `burst_us` is the average time to decode and render a chunk, and `sink_us` is the time in the sink. `worst_between_us` is the longest delay of the player between two chunks. It does not include the wait for a chunk to arrive.

During a stream, a `sendspin.progress` line comes after each `CONFIG_ICLFORGE_EXAMPLE_REPORT_EVERY_FRAMES` chunks (125, about four seconds):

```
sendspin.progress chunks=18750 late=0 underruns=0 resyncs=0 burst_us=20074 worst_burst_us=41083 sink_us=11410 ring_high=117504 heap_free=723 heap_largest=108 heap_least=43 worst_between_us=212 worst_print_us=4310
```

`worst_print_us` is the longest time to write one of these lines to the console. If a computer is connected to the USB console but does not read it, a write can take 50 ms. For this reason, the main task writes the line, and not the player.

The options for the buffers, the stacks and the ring are under *Sendspin player* in `idf.py menuconfig`.

### On two boards

On 2026-09-16, two ESP32-S3-DevKitC-1-N16R8 boards on the same Wi-Fi network played the E-AC-3 JOC fixture (`testdata/object-fixture/dee_joc_514.ec3`) for ten minutes as one group. `hearth-testserver` was the server, and the boards had no DAC. One board played 2.0 on 32-bit standard I2S. The other played 5.1 on eight 16-bit TDM slots.

| Result | 2.0 board | 5.1 board |
|---|---|---|
| Bursts played | 18,774 of 18,774 | 18,774 of 18,774 |
| Underruns, late, dropped | 0, 0, 0 | 0, 0, 0 |
| Decode and render of a burst, average (worst) | 20.9 ms (40.3 ms) | 24.3 ms (48.8 ms) |

The test server read the two boards 602 times, one time each second. The difference of `origin_server_us` was not more than 549 µs. The levels of the 2.0 board were equal to those of the test sink.

These settings are necessary for this result:

- **Modem sleep is off** (`main/net/wifi/network.cpp`). With it on, the access point holds the packets, and the clock moves by milliseconds.
- **Nagle's algorithm is off** on the sockets of the player. With it on, a delayed acknowledgement stopped the pairing.
- **The lwIP task is on core 0** (`sdkconfig.sendspin`), so that it does not take time from the decoder on core 1.
- **The clock filter does not use late bursts** ([When a sample plays](#when-a-sample-plays)).

That build kept allocations below 16 KB in internal RAM, and had less than 150 bytes free. The release image has a limit of 4 KB (`sdkconfig.psram-4k`), and has more than 44,000 bytes free. See [the S3 page](../../docs/platforms/bare-metal/esp32-s3.md#in-the-sendspin-sink).

### On the ESP32-C6

Use the configuration files in this order. `sdkconfig.hw` puts the console and Improv on the USB port, `sdkconfig.c6` is for the part, and `sdkconfig.sendspin-c6` is for a part without PSRAM.

```bash
. $IDF_PATH/export.sh
idf.py -DIDF_TARGET=esp32c6 \
  "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.hw;sdkconfig.sendspin;sdkconfig.c6;sdkconfig.sendspin-c6" \
  build
idf.py -p <PORT> flash monitor
```

This build is for a module with 4 MB of flash. If `esptool --chip esp32c6 flash-id` reports 16 MB, add `;sdkconfig.flash16mb` at the end of the list ([The flash layout](#the-flash-layout)).

CI builds this configuration, but it cannot run it, because `idf.py qemu` does not support the C6. These settings are only for the C6:

| Setting | Reason |
|---|---|
| Arrival times of clock answers from an lwIP hook (`iclforge/tcp_arrivals.hpp`) | The C6 has one core. A decode of 45 ms delays the server task, and the clock then moved by 13 ms to 31 ms. |
| QIO flash (`sdkconfig.c6`) | A burst takes 20.7 ms, and not 22.4 ms. If the bootloader cannot set this mode, the board uses DIO. |
| A Sendspin ring of 64 KB, a TCP mailbox of 32 and a TCP window of 11,520 bytes (`sdkconfig.sendspin-c6`) | The Wi-Fi link sometimes stops, and PCM has only the time that the ring holds. See [PCM from a server](../../docs/platforms/bare-metal/esp32-c6.md#pcm-from-a-server). |
| A maximum of 2 coded channels (`CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_MAX_CODED_CHANNELS`) | AC-3 and E-AC-3 5.1 did not fit in the memory on 2026-09-22, and the board restarted. |

The player reads the number of channels in the header of each syncframe. If it is more than the maximum, the player refuses the syncframe and prints the reason one time. It counts these bursts as invalid.

The fixed-point decoder now needs less memory: 109,806 bytes for E-AC-3 5.1, and not 164,066. Thus 5.1 can possibly fit now, but there is no recorded run.

On 2026-09-22, this C6 and an ESP32-S3-DevKitC-1-N16R8 played an AC-3 2.0 programme as one group for ten minutes. There were no underruns, and the largest difference in play time was 479 µs. See also [the C6 page](../../docs/platforms/bare-metal/esp32-c6.md#status).

### On the ESP32-P4

The P4 has one I2S controller with a TDM frame of 512 bits, four times that of the S3 and the C6. One line thus has all sixteen slots (`sink/i2s_wide/audio_sink.cpp`).

The P4 has no radio. Its Wi-Fi is an ESP32-C6 on the same board, through `esp_hosted` and SDIO. `main/idf_component.yml` adds the two necessary components for this target.

The default name is `hearth-` and the last six digits of the MAC address. This is the base MAC address of the P4, and not that of the C6 (`board_mac()` in `main/settings.cpp`).

`sdkconfig.p4` has these settings, which the board needs to start:

- `CONFIG_PM_SLEEP_CLK_ICG_ENABLE=n`. This sleep function used memory of the application on chip revision v1.x.
- PSRAM on. Without it, FreeRTOS cannot start its first task together with Wi-Fi, lwIP and TLS.
- `CONFIG_ESP_HOSTED_MEMPOOL_PREFER_SPIRAM=y`, for the SDIO buffers of `esp_hosted`.

The first board was a DFRobot FireBeetle 2 ESP32-P4, with chip revision v1.3. It paired with `hearth-testserver` and played 315 of 315 bursts of an E-AC-3 stream with objects to 2.0. There were no underruns, and the largest timing error was 419 µs. See [the P4 page](../../docs/platforms/bare-metal/esp32-p4.md).

**The TDM frame has 256 bits on chip revision v1.x.** A frame of 512 bits at 48 kHz needs a clock of about 147 MHz. This revision has no such clock for I2S: its audio PLL has a maximum of 125 MHz. Thus the sink opens eight 32-bit slots or sixteen 16-bit slots there. There is no recorded test of this on a board. Chip revision v3.x has a PLL of 160 MHz, and opens the 512-bit frame.

**The DMA queue has only the channels of the layout.** The line always sends all the slots of the frame. The controller sends zeros in the slots that the layout does not use. Thus the queue of 64 ms uses 4 bytes for each channel of a frame ([`sink_plan.hpp`](../../libs/device/include/iclforge/sink_plan.hpp)):

| Layout | Internal RAM |
|---|---:|
| 2.0 (standard I2S) | 24,576 bytes |
| 5.1 | 73,728 bytes |
| 7.1 | 98,304 bytes |
| 9.1.6 | 196,608 bytes |

### On a P4 of chip revision v3.x, and a screen

A chip of revision v3.1 or newer needs a **different image**, with `sdkconfig.p4-rev3` after `sdkconfig.p4`. This sets 400 MHz, revisions v3.1 to v3.99 and the 160 MHz PLL for I2S. Each image refuses to start on the other chip.

On a chip of revision v3.2 on 2026-10-20, a 5.1 stream played in real time through sixteen 32-bit TDM slots. There is no recorded measurement of the clocks on the pins.

`main/panel/` is a screen that shows the lyrics. CMake selects one of these:

| Selection | Function |
|---|---|
| `none` | No screen |
| `lvgl` with `sdkconfig.panel-dsi` | LVGL 9 on a MIPI DSI screen with touch: the 7-inch screen of the ESP32-P4X-Function-EV-Board |
| `lvgl` with `sdkconfig.panel-null` | LVGL 9 into a buffer in PSRAM. `GET :8081/panel.bmp` reads it. |

```
idf.py -DIDF_TARGET=esp32p4 "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.hw;sdkconfig.p4;sdkconfig.sendspin;sdkconfig.panel;sdkconfig.panel-null" build
curl -X POST "http://<board>:8081/panel/demo?mode=2"   # a song loops on the screen, no server needed
curl -o screen.bmp http://<board>:8081/panel.bmp
```

The server on port 8081 has no authentication, so the release profile `p4-rev3` does not start it. For a test board, add the `panel-capture` overlay: `SDKCONFIG_DEFAULTS="$(python tools/hearth/sink_profile.py defaults p4-rev3 --overlay panel-capture)"`. `package_firmware.py` refuses to publish such an image.

`preview/` draws the same screen on a computer. For the screens, the pins and the fonts, see [An ESP32-P4 sink](../../docs/hearth/sink-esp32-p4.md).

### Under QEMU

`sdkconfig.ci-sendspin`, after `sdkconfig.ci-http`, is the player on the emulated Ethernet, with the `capture` sink, a 16 KB ring and no PSRAM. Two scripts test it:

- `tools/checks/run_sendspin_qemu.sh`. `hearth-testserver` pairs with the board and plays the E-AC-3 JOC fixture to it and to a test sink. `tools/checks/check_sendspin_levels.py` then compares the levels. The script also examines the console and the free heap.
- `tools/checks/run_improv_qemu.sh`. The board starts without a network. `tools/checks/improv_qemu.py` gives it a network through Improv, and the board must connect, answer with the address of its page and play. The script also starts `sdkconfig.ci-wifi`, the Wi-Fi player without a network. QEMU has no radio, so this board only answers Improv.

The lengths of the names in the second test are 13 and 10 bytes. These are the codes of CR and LF, so the test finds a console that converts line endings. `sdkconfig.defaults` turns this conversion off.

## AC-4

`sdkconfig.ac4` adds the AC-4 decoder (`CONFIG_ICLFORGE_AC4`). It needs a part with PSRAM. A stream with an AC-4 sync word then plays from each source.

| Part | Result |
|---|---|
| [ESP32-P4](../../docs/platforms/bare-metal/esp32-p4.md#ac-4) | 2.0, 5.1, 5.1.4 and a maximum of 7 objects are in real time, from a file, a URL or a server. |
| [ESP32-S3](../../docs/platforms/bare-metal/esp32-s3.md#playback-speed) | 2.0 is in real time, with `sdkconfig.s3-fast` and `sdkconfig.s3-dcache`. The state of the decoder is in PSRAM. |
| [ESP32-C6](../../docs/platforms/bare-metal/esp32-c6.md#ac-4) | The decoder does not fit together with Wi-Fi. |

The Sendspin player lists `ac4` when `CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_AC4` is 1. This is the default on a P4, and on an S3 with the 64 KB data cache. The board also gives its limits for channels and frame rate ([the P4](../../docs/platforms/bare-metal/esp32-p4.md#ac-4-from-a-server), [the S3](../../docs/platforms/bare-metal/esp32-s3.md#ac-4-from-a-server)). For an image without the decoder, the server decodes AC-4 and sends PCM.

```bash
idf.py -DIDF_TARGET=esp32p4   "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.hw;sdkconfig.p4;sdkconfig.sendspin;sdkconfig.ac4;sdkconfig.truehd"   -DICLFORGE_STAGE_TIMERS=ON build
```

`sdkconfig.ac4` sets a decode stack of 40 KB, and the decoder uses 19 KB to 30 KB of it. `sdkconfig.p4` sets two more important values:

- **QIO flash.** It makes a 5.1 frame 6 ms to 7 ms faster. The bootloader sets it, so the board needs one `idf.py flash` through USB ([Flash mode](../../docs/platforms/bare-metal/esp32-p4.md#flash-mode)).
- **An I2S queue of 64 ms.** A queue shorter than the decode of a frame becomes empty in each frame ([Paced output](../../docs/platforms/bare-metal/esp32-p4.md#paced-output)).

A play ends with `ac4.lap` (the times and the PCM hash) and `ac4.heap` (the memory). With `ICLFORGE_STAGE_TIMERS=ON`, it also prints a `play.stage[...]` line for each stage.

| Option | Function | In the location of a play |
|---|---|---|
| `ICLFORGE_EXAMPLE_AC4_CORE` | Core decoding | `?decoding=core` |
| `ICLFORGE_EXAMPLE_AC4_PCM_HASH` | The hash of the samples, which takes 0.6 ms for each frame at 2.0 | `?hash=off` |
| `ICLFORGE_EXAMPLE_AC4_PARALLEL` | The second core | `?parallel=off`, `?parallel=on` |
| `ICLFORGE_EXAMPLE_AC4_PLAY_MAX_OBJECTS` | The maximum number of objects and channels, if the stream has objects ([Objects](../../docs/platforms/bare-metal/esp32-p4.md#objects)) | `?objects=all` for no maximum |

With the second core, the player decodes a frame when the next frame is there. The decoder reads the syntax of the next frame while it reconstructs this one (`Decoder::decode(frame, next)`).

For a measurement, build with `ICLFORGE_EXAMPLE_SINK_NULL=y`. Set the layout with `PUT /layout`, and then use `POST /play`.

## The sources

`partition` and `fatfs` run on QEMU. `sd` uses the same file code as `fatfs`, but QEMU has no SD host. `http` also runs on QEMU, through an emulated Ethernet. [`main/network.hpp`](main/network.hpp) is the interface, with `net/wifi/` for a board and `net/openeth/` for QEMU:

```bash
python3 -m http.server 8000 --bind 0.0.0.0 --directory apps/demos/wasm/assets &
SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.ci-http" idf.py build
idf.py qemu
```

In the network of QEMU, the board is 10.0.2.15 and the computer is 10.0.2.2. The stream is the demo of the WASM page: E-AC-3 5.1 with JOC objects, 448 kbit/s and 250 access units. CI compares its levels with the host result, which is 60,906 and 52,119. Three `E (esp_eth)` lines about multicast filters come at the start, and they have no effect.

**Streams for a test.** [`www/`](www/README.md) has a set of streams for different layouts, codecs and coding tools. `www/streams.json` gives the level of each slot. CI plays the set to 7.1.4 (`sdkconfig.ci-http714`), and plays a part of it on two cores with PSRAM (`sdkconfig.ci-lane`).

If you write a new source, two properties are important:

- **Length.** A partition does not know the length of its stream. The build gives the length from the size of the file. Without it, the player looks for a sync word in all of the erased flash.
- **Rewind.** `http` cannot go back to the start, so `source_rewind()` returns false and the player stops.

## Layouts, and more than two channels

The layout is that of the room, and not of the stream. `CONFIG_ICLFORGE_EXAMPLE_LAYOUT` and `PUT /layout` use the same text ([`iclforge/render/layout.hpp`](../../libs/render/include/iclforge/render/layout.hpp)), with one item for each slot:

| Text | Example |
|---|---|
| A name | `2.0` (the default), `5.1`, `7.1`, `5.1.4`, `7.1.4`, `9.2.4`, `5.0.4`. The order is that of Table E2.5, with the LFE last. `5.1` is L C R Ls Rs LFE. |
| A list of loudspeakers | `L,R,C,LFE,Ls,Rs`, in the order of the slots |
| Angles | `30/0,-30/0,lfe` |
| An unused slot | `-` |

The maximum is sixteen slots, such as `9.1.6`. The player refuses a longer layout.

| Layout | What the player does |
| --- | --- |
| `2.0`, `1.0` | The decoder folds the stream (§7.8). `CONFIG_ICLFORGE_EXAMPLE_STEREO_FOLD` selects Lo/Ro or Lt/Rt. |
| Wider, without heights | Each coded channel goes to its own loudspeaker. If the room does not have it, `iclforge::spatial::pan_direction` spreads the channel over the adjacent loudspeakers. The LFE goes only to the LFE slots. |
| With heights | The same, for a stream without objects. For a stream with objects, the player places each object by its position, and adds the LFE of the bed. It does not add the other channels of the bed, because they contain the objects. `CONFIG_ICLFORGE_EXAMPLE_OBJECTS` changes this. |

**The player does not upmix.** It never makes a signal for a loudspeaker from other channels. Thus a 5.1 stream on `7.1.4` leaves the rear loudspeakers and the heights silent.

For `2.0` and `1.0`, the fold includes the heights and the rear channels at -3 dB, but not the LFE. `GET /status` shows how a play uses the layout ([Controlling it](#controlling-it)).

The renderer ([`iclforge/render/render.hpp`](../../libs/render/include/iclforge/render/render.hpp)) uses blocks of 256 samples, so a 7.1.4 layout needs only 12 KB. Host tests examine it (`libs/render/tests/`).

The reconstruction of objects needs about 148 KB of heap in the MDCT-band domain, and about 233 KB in the QMF domain (`CONFIG_ICLFORGE_EXAMPLE_JOC_DOMAIN`). Usual streams need the QMF domain. CI renders a stream with five objects to `7.1.4` (`sdkconfig.ci-render`), and compares each slot with the `eac3_atmos_render` row of the probe.

### The I2S sink

`i2s` uses standard I2S for one or two channels, and TDM for three or more. It selects the mode for each play ([`iclforge/sink_plan.hpp`](../../libs/device/include/iclforge/sink_plan.hpp)). A TDM line always sends its full frame, with zeros in the slots that the layout does not use.

**The limits on an ESP32-S3.** One line has a maximum of 128 bits in a frame:

| Configuration | Slots |
|---|---|
| One line, 32-bit slots (24-bit samples) | 4 |
| One line, 16-bit slots | 8 |
| Two lines, 32-bit slots | 8 |
| Two lines, 16-bit slots | 16 |

`CONFIG_ICLFORGE_EXAMPLE_I2S_SLOT_BITS` sets the width. `CONFIG_ICLFORGE_EXAMPLE_I2S_SECOND_LINE` adds the second line, which uses the BCLK and WS signals of the first line. It needs only one more pin for its data (`CONFIG_ICLFORGE_EXAMPLE_I2S_DOUT2_GPIO`).

**The DAC must support the mode.** A PCM3168A and the serial inputs of a SigmaDSP support TDM. The usual MAX98357A and PCM5102 boards support only two channels.

**A fixed frame for a TDM DAC.** With `CONFIG_ICLFORGE_EXAMPLE_I2S_FIXED_FRAME=1`, the sink uses the full TDM frame for each layout, also for mono and stereo (`iclforge::SinkFrame::fixed`). A DAC with a fixed configuration for its slots needs this, such as an ESS ES9080. Keep the option at 0 for a stereo DAC. This firmware does not do the I2C configuration of the DAC. For stereo at 16 bits, the DMA buffers increase from 4 KB to 16 KB.

**An external clock.** `CONFIG_ICLFORGE_EXAMPLE_I2S_SLAVE` makes BCLK and WS inputs, for example for an ADAU1452 that is the clock of the house. There is no recorded test of this option.

**Tests on a board:**

- The change between standard I2S and TDM ran on an ESP32-S3 in the two directions, without a new image.
- The two lines started in TDM mode. But the decode task then had no space for its stack in internal RAM, so the play failed. There is no recorded play on two lines, and no test of their alignment.

**DMA descriptors.** Each descriptor is a divisor of the block of 256 frames ([`main/sink/sink_common.hpp`](main/sink/sink_common.hpp)). If a write ends in the middle of a buffer, ESP-IDF v6.1 can send the remaining part as silence. [`i2s_player`](../esp-idf/iclforge/examples/i2s_player/README.md#what-it-prints) describes this.

**What CI examines.** QEMU has no I2S, so CI only compiles the `i2s` sink. The `capture` sink examines the same conversion with eight, twelve and sixteen slots. `CONFIG_ICLFORGE_EXAMPLE_TDM_SLOTS` sets its number of slots. Host tests examine these parts:

| Header | Test in `libs/device/tests/` |
|---|---|
| [`iclforge/interleave.hpp`](../../libs/device/include/iclforge/interleave.hpp) | `test_interleave.cpp` |
| [`iclforge/sink_plan.hpp`](../../libs/device/include/iclforge/sink_plan.hpp) | `test_sink_plan.cpp` |
| [`iclforge/dac_queue_model.hpp`](../../libs/device/include/iclforge/dac_queue_model.hpp) | `test_dac_queue_model.cpp` |

**Always write zeros to the unused slots.** The DMA uses its buffers again. If you skip a slot, the DAC plays old audio in it.

**The conversion depends on the part.** On a part with an FPU, `iclforge::to_pcm16` and `to_slot_24in32` convert in `float`. On a part without one, such as the C6, `to_pcm16_from_bits` and `to_slot_24in32_from_bits` use integers. The results are the same for all inputs that are numbers. The component selects the functions from `CONFIG_SOC_CPU_HAS_FPU`.

These are the times on an ESP32-C6 at 160 MHz, for one frame:

| Conversion | `float` | Integer |
|---|---:|---:|
| Eight 16-bit slots (`interleave_16in16`) | 12,196 µs | 4,541 µs |
| Four 24-in-32 slots (`interleave_24in32`) | 5,159 µs | 2,092 µs |
| Stereo (`interleave_16`) | 2,879 µs | 770 µs |

## What it costs

These sizes are from `idf.py size` on ESP-IDF v6.1, for the default configuration (`partition`, `i2s`, `2.0`) with the USB console:

| Item | Bytes |
| --- | --- |
| Internal SRAM (DIRAM) of the image | 88,563 |
| The `.bss` part of it | 46,232 |
| Internal SRAM for the heap, estimate of the linker | 253,197 |
| Heap at the start of the player: the blocks, the framing buffer and the gain tables | 23,040 |
| The ring (`CONFIG_ICLFORGE_EXAMPLE_RING_BYTES`), in PSRAM if there is any | 32,768 |
| The stacks of the decode task and the fetch task | 32,768 + 8,192 |
| Interleave buffers (one block, static) | 3,072 |
| I2S DMA queue (8 × 128 frames, stereo, 32-bit) | 8,192 |

The decoder keeps one frame of the coded channels in its own memory. The table does not include it. The objects of a layout with heights need 148 KB to 233 KB more, so a board needs `sdkconfig.psram`.

The `http` source adds the Wi-Fi and TCP/IP code. Without PSRAM, this configuration needs a ring of 8 KB.
