# An ESP32-S3 sink

`hearth_sink` makes an ESP32-S3 board a network audio player. It uses Sendspin to get synchronised audio from a compatible server. The board plays stereo PCM. It also decodes AC-3, E-AC-3 (with Atmos objects) and 2.0 AC-4 for its speaker layout.

This guide tells you how to build, flash, connect, pair and group a board. The example [README](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md) and the [ESP-IDF component overview](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/esp-idf/iclforge/README.md) have the implementation data and the measurements. For the stereo ESP32-C6 player, see [An ESP32-C6 sink](sink-esp32-c6.md).

!!! note "What the board plays"
    The desktop app finds sinks, pairs with them, plays to groups and updates the firmware through the network ([Hearth index](index.md)).

    Since 2026-10-29, the release image for the S3 lists `ac3`, `eac3` and `ac4`. For AC-4, the limit is 2 channels and 25 frames a second, which it decodes in real time from a group ([ESP32-S3](../platforms/bare-metal/esp32-s3.md#ac-4-from-a-server)). An ESP32-P4 decodes AC-4 to 5.1.4 ([ESP32-P4](../platforms/bare-metal/esp32-p4.md#ac-4-from-a-server)). An ESP32-C6 does not have sufficient memory for AC-4 and Wi-Fi together, and gets PCM.

    To develop without Hearth, use `hearth-testserver` ([Play AC-3 and E-AC-3](#play-ac-3-and-e-ac-3)).

## What you need

- **An ESP32-S3 board with 8 MB of octal PSRAM.** We built and measured this firmware on the ESP32-S3-DevKitC-1-N16R8. The network build needs PSRAM, because Wi-Fi and the E-AC-3 decoder together need more than the internal RAM ([Memory](#memory)). For quad PSRAM, set `CONFIG_SPIRAM_MODE_QUAD` in place of the octal mode in `sdkconfig.psram`. There is no recorded test of such a board.
- **A USB cable** to the USB connector of the S3 (the one with the label USB on a DevKitC-1). The flash, the console and the network setup use it.
- **ESP-IDF v6.1.1** ([installation guide](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32s3/get-started/index.html)) and a checkout of this repository, if you build the firmware.
- **A 2.4 GHz Wi-Fi network** that passes mDNS between the board and the server. The S3 has no 5 GHz radio.
- **For sound, a DAC** on the I2S pins ([Wiring](#wiring)). A board without a DAC also plays, and shows its levels.

## Build and flash

**To use a release image,** write `hearth-sink-esp32s3` with [the browser installer](sink-installer.md), which also gives the board its network. [Sink firmware](sink-firmware.md) tells you how to do this with `esptool`, and how to update the board through its network. Then continue at [The page](#the-page).

**To build the firmware,** use an ESP-IDF v6.1.1 terminal in `firmware/hearth-sink`:

```bash
export SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.hw;sdkconfig.psram;sdkconfig.psram-4k;sdkconfig.sendspin;sdkconfig.ac4;sdkconfig.truehd;sdkconfig.s3-fast;sdkconfig.s3-dcache"
idf.py set-target esp32s3
idf.py build
idf.py -p PORT flash monitor
```

In PowerShell, write the first line as `$env:SDKCONFIG_DEFAULTS = "..."`. `PORT` is the serial port of the board, for example `COM5` or `/dev/ttyACM0`. The files after the defaults do this:

| File | What it sets |
|---|---|
| `sdkconfig.hw` | The console on the USB connector of the S3, so that you need one cable only |
| `sdkconfig.psram` | Octal PSRAM for the large allocations of the decoder and the ring of the player. Also a longer I2S queue and a 32 KB instruction cache. |
| `sdkconfig.sendspin` | The Sendspin player on Wi-Fi, and the page and the REST routes on port 80. Nothing plays at boot. The task of lwIP runs on core 0 with the network. |
| `sdkconfig.psram-4k` | PSRAM first for each allocation of 4 KB and more. An E-AC-3 stream then leaves a minimum of 44 KB of internal RAM. With 16 KB, it left some hundreds of bytes. |
| `sdkconfig.ac4` | The AC-4 decoder, the two decode stacks at 40,960 bytes (in PSRAM on this part), and the stages of each channel on the two cores |
| `sdkconfig.s3-fast` | The flash at four bits a clock (QIO), 64-byte lines in the data cache, and the code and constants of the firmware in PSRAM |
| `sdkconfig.s3-dcache` | A 64 KB data cache, which takes 32 KB of the heap |

The published image has all of these files since 2026-10-29. The bootloader sets the QIO mode. Thus a board gets it from a USB flash that includes the bootloader (`idf.py flash` does), but not from a network update. If the bootloader cannot set the quad-enable bit of the flash chip, the mode stays DIO.

**Memory with all the files.** The board starts with 75 KB of free internal RAM (110 KB without the 64 KB data cache). At the end of a test, an E-AC-3 stream left 44 KB. An E-AC-3 JOC play at 7.1.4, 9.1.6 or 5.1.4 left 60 KB. An E-AC-3 2.0 play from a server at 5.1.2 with 16-bit slots left 16.5 KB (2026-12-24), because the DMA queue is 49,152 bytes there and 24,576 at 2.0.

**Decode time with all the files,** as a part of the duration of a frame (less than 1.00 is real time):

| Stream | Part of the frame |
|---|---|
| AC-4 2.0, SIMPLE mode | 0.40 |
| AC-4 2.0, A-SPX | 0.50 (with the second core) |
| AC-4 2.0 with the frame-rate converter, at each rate | 0.67 to 0.87 |
| E-AC-3 7.1.4 | 0.75 |
| AC-4 5.1, SIMPLE mode | 0.99 |
| Other AC-4 5.1 | 1.25 to 1.44 |
| AC-4 5.1.4 | 2.28 to 2.69 |

The [ESP32-S3 page](../platforms/bare-metal/esp32-s3.md#playback-speed) shows the effect of each file.

`idf.py set-target` writes a new `sdkconfig` from these files. Then use `idf.py menuconfig` to change one build. The pins, the slot width and the layout are in *iclforge hearth sink*, and the buffers of the player are in *Sendspin player*. If you have more than one build, give each its own `-B <build directory>` and `-DSDKCONFIG=<build directory>/sdkconfig`. If you do not, the second build uses the settings of the first.

After a flash through the USB connector of the S3, the chip can stay in its download mode, with `boot:0x0 (DOWNLOAD)` on the console. Press RESET. The port goes away and comes back at each reset. To go back to the console, use `idf.py monitor --no-reset`.

`idf.py flash` does not change the NVS partition. Thus the board keeps its network, its name, its keys and its pairings. `idf.py -p PORT erase-flash` removes all of them.

## Join a network

A board with no network listens for [Improv Wi-Fi](https://www.improv-wifi.com/) on its console port. A new board has none. (For a build that is flashed to many boards, you can set a network in *iclforge hearth sink* with `idf.py menuconfig`.)

1. Close the serial monitor (`Ctrl+]`) to release the port.
2. Open [improv-wifi.com](https://www.improv-wifi.com/) in a browser with Web Serial (Chrome or Edge on a computer).
3. Connect to the serial port of the board. The board shows as a *Hearth sink*, with its name.
4. Type the name of the network and its passphrase. The board does not look for networks.

The board stores the network, joins it, and starts its player. Improv then shows a link to the page of the board, `http://<address>/`. If the board cannot join, Improv tells you so, and you can send the network again. If the network gives no address in 30 s, that is also a failure.

The initial name of a board is `hearth-` and the last six hexadecimal digits of its MAC address. The board advertises `_sendspin._tcp` with its name through mDNS, and servers find it with this. It also answers as `<name>.local`.

To move a board to a different network, use the *Wi-Fi network* field of the page. You can also use `PUT /network`, with the SSID and the passphrase on two lines. The board joins that network at its next restart. If a board cannot join its network when it starts, it listens for Improv again.

## The page

`http://<name>.local/`, or the address of the board, shows these sections:

| Section | Contents |
|---|---|
| **Sendspin** | The connected server, its clock, the timing of the stream and the underruns. A meter for each output (the last 100 ms), and the number of paired servers. During pairing, the code of six digits is at the top. |
| **Now** | The local player, for a location that you send to `POST /play`: its state, and the path from the source to the output |
| **Settings** | *Speakers*: the wiring, the slot width and the layout. *Network*: the current network, the name and the network to join. *Time*: the time, the time server (on by default), the time zone and the server ([the time of day](sink-esp32-p4.md#the-time-of-day)). |
| **Levels and distances** | A level and a distance for each speaker, and a test tone ([Speaker levels, distances and the test tone](sink-speakers.md)) |
| **Real time**, **Hardware**, **Counters** | The time for each frame, the data of the board (chip, memory, the limit of the sink, firmware), and the counters of the player |

The page sends a selection immediately. For a name, a typed layout, a network, a zone or a server, click its button.

A script can use the same routes, and `GET /api` lists them:

| Route | Function |
|---|---|
| `GET /status` | The state of the board |
| `PUT /name`, `/layout`, `/slot-width`, `/wiring` and `/network` | Change the settings |
| `GET` and `PUT /trim`, `POST /identify` | The levels of the speakers, and the test tone |

The page and the routes have no password ([Security](#security)).

## Name, restart and reset

**The name.** To change it, use the *Name* field of the page or `PUT /name`. A name has 1 to 64 bytes of text, and a letter with an accent is two bytes. It cannot have a control character, or a space at the start or the end. For an incorrect name, the board answers `409` and keeps the old one.

A paired Sendspin server can also rename the board. In Hearth, use the page of the sink.

**A new name applies immediately, without a restart:**

| What | What a new name does |
|---|---|
| mDNS | The host name, the instance name and the `_sendspin._tcp` record change. The host name is `<name>.local` in lower case, with a hyphen between words and without accents. Thus "Café" is `cafe`. |
| The servers | They get the new name immediately, and the sound continues. |
| The page, the footer of the screen, Improv | They show it at the next update |
| The pairings | **Nothing.** A pairing uses the keys and not the name. |
| The client list of the router | The name for DHCP changes at the next boot |

The name that you gave the player on a server, such as Music Assistant, does not change.

**Restart.** `POST /restart` tells the servers, and then restarts the board with the current image. The board refuses it (`409`) during an update. It also refuses it while the current image is on trial, because a restart then goes back to the earlier image. On the ESP32-P4, it resets the full system ([An ESP32-P4 sink](sink-esp32-p4.md#name-restart-and-reset)).

**Reset preferences.** `POST /reset-preferences` sets the preferences to their defaults immediately, without a restart. These are the settings of the screen, the clock, the night schedule and late night. **It keeps** the name, the network settings, the DAC wiring, the speaker layout, the levels, the time zone, the time server and the pairings. On a board with a screen, this is *Reset preferences* on the sheet ([An ESP32-P4 sink](sink-esp32-p4.md#on-the-screen)).

**Factory reset.** `POST /factory-reset` with the body `erase everything` does this:

1. It removes the paired servers and gives the board a new identity. Each server must then remove the board from its list and pair again.
2. It removes all the settings: the name, the network and its passphrase, the wiring, the layout and the preferences.
3. It removes the copy of the network in the Wi-Fi driver, and restarts the board.

The board accepts this request only if it names the board by its own address or name.

**A board with Wi-Fi only has no network after a factory reset,** and you cannot connect to it through the network. Connect it to a computer with a USB cable, and use Improv ([Join a network](#join-a-network)). A board with a wired network (the ESP32-P4X kit) keeps that network. A development build that contains a Wi-Fi network joins that network again. No published image contains one.

```bash
curl -X POST http://hearth-1a2b3c.local/reset-preferences
curl -X POST -d "erase everything" http://hearth-1a2b3c.local/factory-reset
```

## Pair a server

Noise encrypts each connection to the player. A server can play to the board only after you pair the two. There are two methods.

**With the token.** The console shows the pairing token of the board at each start, and when you type `pair token`:

```
sendspin: pairing token SP:0AO4BQKDC3YEKAULMZ4UMZFDRQGZSLVY9...
```

A server with the token pairs immediately. Each person who has the token can pair, and thus only the console shows it.

**With a code.** Select <!-- ste-off -->*Allow pairing*<!-- ste-on --> in the Sendspin section of the page, or type `pair open`. Then start the pairing on the server. The board shows six digits during the pairing, on the console (`sendspin: PAIRING CODE 482-913`) and at the top of the Sendspin section of the page. Type them on the server. Do not use a code that shows when you did not select <!-- ste-off -->*Allow pairing*<!-- ste-on -->.

The board accepts a code for five minutes, for one pairing and for a maximum of twenty tries. It does not play during that time. If a server asks at a different time, it waits until you select <!-- ste-off -->*Allow pairing*<!-- ste-on -->.

The board keeps eight pairings, each with the name of the server. The page and `pair list` show them, with the most recent first. A ninth pairing replaces the oldest one that is not connected. A pairing from an old build shows no name until its server uses the board again.

Type these commands on the console:

| Command | What it does |
|---|---|
| `pair list` | Shows the pairings: the ID of each server (the first eight characters), its name, and whether it is connected |
| `pair token` | Shows the pairing token |
| `pair open` | Permits pairing with a code for five minutes |
| `pair cancel` | Stops the current pairing, and does not permit a new one |
| `pair forget ID` | Removes the pairing of one server, and closes its connection. The other pairings and the identity stay. *Forget* adjacent to a server on the page does the same. |
| `pair forget` | Removes all the pairings, and gives the board a new identity and token. *Forget every server* on the page does the same. |
| `sendspin` | Shows the state of the player: the server, the role, the clock and the counters of the stream |

## Music Assistant compatibility

CI tests the sink with a scripted server on aiosendspin 14.0.0, the library that Music Assistant uses. The server finds the board through mDNS, pairs with it, and plays stereo PCM at 48 kHz, 16 or 24 bits, through the `player@v1` role. There is no recorded test of Music Assistant itself with an S3 board.

The board plays left and right on the front speakers of the layout, and the other speakers are silent. A layout with one speaker mixes the two channels. This sink does not accept FLAC or Opus.

A board plays for one server at a time. A server that asks to play takes the board from the current server, as the Sendspin specification tells it to. It cannot interrupt a pairing.

## Play AC-3 and E-AC-3

Coded streams go to the board through the role of Hearth, `_iclforge_player@v1`. The board decodes the stream and renders it for its layout. It applies the settings of the server: the layout, the routing, the trims, the delays and the decoder settings.

`hearth`, the desktop app, sends these streams. Its Network page pairs with the board and makes groups, and its output picker plays to a group ([Hearth](index.md)).

`hearth-testserver` is a tool for developers that plays one file to one board or a group. To build it, use the `hearth` feature:

```bash
cmake --preset config-linux-gcc -DVCPKG_MANIFEST_FEATURES=hearth -DICLFORGE_BUILD_HEARTH=ON -DICLFORGE_BUILD_EXAMPLES=OFF
cmake --build --preset build-linux-gcc --target hearth-testserver
```

Then give it the address of the board, and the token from its console:

```bash
build/config-linux-gcc/bin/hearth-testserver --play programme.ec3 \
  --player ws://192.168.1.40:8928/sendspin --token SP:0... --layout 5.1 \
  --status http://192.168.1.40/status
```

The server pairs with the board, sends the layout, plays the file, and shows the report of the board. With `--code-log FILE`, it pairs with a code, which it reads from a file that contains the console output. `--help` lists the other options.

## Karaoke

A karaoke stream is an AC-3 or E-AC-3 stream with `bsmod` 7 and a layout wider than 1/0. The board gets it with no change, and reproduces it with the karaoke setting of Hearth ([Karaoke](../karaoke/index.md)). The setting is as coded, aware, or capable with the selected vocals and three levels. The board lists the codecs for this (`karaoke_codecs`): AC-3 and E-AC-3.

The live karaoke tests of Hearth ran on an S3 through Wi-Fi on 2026-10-12. They play a 3/2 stream, with a tone in each channel, at a 3.0 layout. They compare the output levels of the board with a decode on the host. All the reproductions were within 0.25 dB. One of three E-AC-3 runs failed the test of the levels, and the cause is not known.

To run these tests, set `ICLFORGE_HEARTH_LIVE_KARAOKE_SINK=<the board's mDNS name>`. Their names are `network sinks live: ... karaoke stream is reproduced by the board that decodes it`.

## Late night

In a film, the difference between the loud and the quiet parts can be large. At night, the loud parts can be too loud for other persons, and you possibly cannot hear the quiet ones. The coded streams contain data from the mixer to decrease this difference. `GET` and `PUT /dynamic-range` select whether the board uses it:

- **`standard`** (the default). The board decodes AC-3 and E-AC-3 in the mode of the build, which is line mode. The dialogue is at −31 dBFS, and the `dynrng` words apply. It decodes AC-4 as coded. The decoder settings of a server apply.
- **`late-night`**. The board applies the heavy compression of the stream: the `compr` words of AC-3 and E-AC-3, or the speaker DRC modes of AC-4. The level of the dialogue does not change. This is *not* RF mode, which is 11 dB louder. It has priority over the mode and the compression settings of a server.

A change applies to the next stream, and the board keeps it after a restart. A stream without `compr` words sounds the same in the two modes. PCM from Music Assistant has no such data.

In the tests, the difference between loud and quiet changed as follows:

| Stream | `standard` | `late-night` |
|---|---|---|
| AC-3 and E-AC-3 | 31.3 dB | 23.9 dB |
| AC-4 | 26.0 dB | 17.6 dB |

On a board with a screen, this is *Late night* in the Sound group of *Preferences*. *Reset preferences* sets it to `standard`. All boards with a Sendspin player have the route. A board without an AC-4 decoder (the C6) gets PCM for AC-4, and thus the setting has no effect on AC-4 there.

## Groups

A group is all the players that a server plays one programme to. Each board decodes and renders the programme for its own layout, and plays each sample at the time that the server gives. Thus boards with different layouts stay together.

Each board follows the clock of the server with the time filter of Sendspin. On a home Wi-Fi network, the play times that two boards reported stayed in 549 µs of each other for ten minutes. These are the times from the software. There is no recorded measurement of two DAC outputs together.

With the test server, give a `--player` and its options for each board:

```bash
hearth-testserver --play programme.ec3 \
  --player ws://192.168.1.40:8928/sendspin --token SP:0... --layout 2.0 \
  --player ws://192.168.1.41:8928/sendspin --token SP:0... --layout 5.1
```

There is no recorded test of a Music Assistant group.

## Wiring

| Signal | Default GPIO | Kconfig |
|---|---|---|
| Bit clock (BCLK) | 5 | `CONFIG_ICLFORGE_EXAMPLE_I2S_BCLK_GPIO` |
| Word select (WS, LRCK) | 6 | `CONFIG_ICLFORGE_EXAMPLE_I2S_WS_GPIO` |
| Data out (DOUT) | 7 | `CONFIG_ICLFORGE_EXAMPLE_I2S_DOUT_GPIO` |
| Data out of the second line | 8 | `CONFIG_ICLFORGE_EXAMPLE_I2S_DOUT2_GPIO` |

These defaults do not use the strapping pins, the USB pins or the console UART of the S3. You can use all free GPIOs. The signals are 3.3 V. The board sends no MCLK, and thus a DAC that needs MCLK must get it from a different source.

- **A stereo I2S DAC**, such as a PCM5102 or MAX98357A, plays a `2.0` or `1.0` layout with standard I2S.
- **A TDM DAC** plays three or more channels. If its frame shape is fixed through I2C (for example an ESS ES9080), set `CONFIG_ICLFORGE_EXAMPLE_I2S_FIXED_FRAME=1`. The full TDM frame then opens for each layout, also for stereo. The firmware does not set the DAC through I2C. The setup of the DAC must agree with the slot width below.
- **A second line** is for a second DAC. Connect its data pin, and select *A second I2S line is wired to a DAC* on the page (or `PUT /wiring` with `1`). It uses the bit clock and the word select of the first line. There is no recorded test that the two lines stay aligned with a DAC on each.
- **A DSP that supplies the clocks**, such as an ADAU1452, needs `CONFIG_ICLFORGE_EXAMPLE_I2S_SLAVE=1`. There is no recorded test.

## Slot widths

An I2S line of an S3 carries a maximum of 128 bits a frame. Thus the slot width sets how many channels a line takes:

| Slot width | Samples | Channels on one line | With a second line |
|---|---|---|---|
| 32 bits (the default) | 24-bit, left-justified | 4 | 8 |
| 16 bits | 16-bit | 8 | 16 |

A `5.1` or `7.1` layout needs 16-bit slots, or 32-bit slots on two lines. `7.1.4` and `9.1.6` need 16-bit slots on two lines.

Set the same width as the DAC has, with *Slot width* on the page or `PUT /slot-width` with `16` or `32`. It applies at the next play, and the board refuses a change during a play. If the layout then has too many channels, the next play fails, and the page tells you why.

## Layouts

The layout is the speakers of the board, one for each output slot. It is a name such as `2.0`, `5.1`, `5.1.4` or `7.1.4`, or a list such as `L,R,C,LFE,Ls,Rs` in the sequence of the DAC outputs. Set it on the page or with `PUT /layout`. It applies from the next chunk that the board plays. The settings of a server replace it for the stream.

- At `2.0` and `1.0`, the decoder folds the programme down.
- On a wider layout, each channel plays at its own location, and there is no upmix.
- If the layout has height speakers, the positions of the objects set where they play.

[Choosing the speaker layout](sink-layouts.md) shows which layouts a board accepts. The [README](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md#layouts-and-more-than-two-channels) has the grammar and the rules.

## Memory

This build has little internal RAM. Wi-Fi, lwIP, two HTTP servers, the Sendspin session and the decoder use the same memory. About 300 KB is free before they start (304,680 bytes in the footprint probe on QEMU).

The minimum in the ten-minute group test of 2026-09-16 was 139 bytes on the 2.0 board and 23 bytes on the 5.1 board. That build put allocations of up to 16 KB in internal RAM first. The current limit is 4 KB (`sdkconfig.psram-4k`). In an earlier test of one minute, an allocation of 108 bytes failed, without an effect on the stream. The `sendspin.progress` lines of the console show the value as `heap_least`, each four seconds.

## Security

- **The page and its routes have no password.** Each person on the network can play a URL on the board, change its settings and its network, and remove its pairings. During a pairing, they can also read the code and pair a different server. Keep the boards on a network that you trust.
- **The token is the credential.** With it, a server pairs without a code. Only the console shows it.
- **The keys are not encrypted.** The identity of the board, its pairing token, its pairings and the Wi-Fi passphrase are in NVS. These builds do not encrypt NVS, and thus a person with the board can read them.

For more data, see [the threat model](../threat-model.md#sendspin-hearths-server-and-its-sinks).

## When something goes wrong

| Problem | What to do |
|---|---|
| The server does not list the board | Read the `mdns:` line on the console, which shows whether the board advertised itself. Make sure that mDNS passes between the two networks. Client isolation on an access point, or a second VLAN, stops it. `http://<address>/status` shows whether the board operates. |
| Improv tells you that the board could not connect | Examine the name and the passphrase of the network, and make sure that it is a 2.4 GHz network. Then send them again. The board continues to listen. |
| Pairing fails | Type `sendspin` on the console to see the state of the player. If it says that pairing waits, type `pair open`. After `pair forget`, a server must pair again. |
| Underruns | The Sendspin section of the page counts them. The last console line of each stream shows them with `burst_us`, the average time to decode and render a chunk. A chunk is 32 ms of audio. If `burst_us` is near 32,000, the board is too slow for the programme on its layout. If it is not, examine the Wi-Fi between the board and the server. |
| The board refuses a layout | The layout has too many channels for the slot width and the wiring ([Slot widths](#slot-widths)) |
| The console shows `boot:0x0 (DOWNLOAD)` after a flash | Press RESET |

## Where to go next

- [The README of the example](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md): all the settings, the REST routes and the measurements
- [ESP32-S3](../platforms/bare-metal/esp32-s3.md): the decoder on this part, with its time and memory
