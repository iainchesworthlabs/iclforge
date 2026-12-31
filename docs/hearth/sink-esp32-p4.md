# An ESP32-P4 sink

The ESP32-P4 is the most capable board that `hearth_sink` operates on. It decodes E-AC-3 7.1.4 with its tools on, and AC-4 to 5.1, in real time. It has one I2S controller with a TDM frame of 512 bits. Thus one line can carry sixteen 32-bit channels to the two DACs of the planned pair. A board with a panel also shows the words of a karaoke song in time.

!!! note "Status on 2026-10-20"
    **The v1.x board** (a DFRobot FireBeetle 2, chip revision v1.3) plays in stereo through Wi-Fi. It uses the ESP32-C6 on the board as its radio.

    **The v3.x kit** (chip revision v3.2, 400 MHz) operates with the v3.x image:

    - It joins Wi-Fi, and Music Assistant finds it.
    - It shows the idle screen and the lyric screen, and each button of the controls sheet accepts a tap.
    - It plays a 5.1 stream through the full sixteen 32-bit TDM slots in real time, without an underrun.
    - It played a karaoke song with word times for 99 s, without an underrun or a late chunk. The owner watched it and said that it looked fine.
    - Its RJ45 port operates together with the Wi-Fi ([wired](#wired-and-wi-fi)).

    **The screen uses decode time.** Its scan-out adds 1.3% (AC-3), 6% (E-AC-3) and about 10% (AC-4 5.1) to the time of the decoder. A song that fills the screen adds 5 to 12% more for AC-3 and E-AC-3. This is less than 1% of a frame.

    **Late starts are corrected.** In the first tests, one play in five lost the start of its first second. The TCP receive mailbox of lwIP had six entries and refused the first segments. PR #1610 made it 32, and none of 40 plays then had a late first chunk.

    **There is no recorded test** of the TDM clocks on the pins, of tearing on the screen, or of a PoE splitter. The clock test needs an oscilloscope.

Pairing, groups and firmware updates are the same as on the S3. See [An ESP32-S3 sink](sink-esp32-s3.md) and [Sink firmware](sink-firmware.md). This page tells you what is different on the P4.

## Two chips, two images

The P4 has two silicon generations. **You cannot use the firmware image of one on the other** (section 1.1 of the v3.x user guide from Espressif). The wrong image does not start. A release has one image for each.

| | Chip revision v1.x | Chip revision v3.x ("P4X", v3.1 and later) |
|---|---|---|
| Image | `hearth-sink-esp32p4-rev1` | `hearth-sink-esp32p4-rev3` |
| Example board | DFRobot FireBeetle 2 (v1.3) | ESP32-P4X-Function-EV-Board, 7-inch panel |
| CPU | 360 MHz (at 400 MHz, its boot stops with an assert) | 400 MHz |
| I2S clock source | APLL, 125 MHz maximum: TDM at 8 × 32 or 16 × 16 bits | The 160 MHz PLL: TDM at the full 16 × 32 bits |
| Screen | None | The 7-inch panel of 1024 by 600, with touch |
| Tests | On a board | On a v3.2 kit, 2026-10-20: the screen, the touch, TDM with 16 slots in real time, a karaoke play with lyrics, and AC-4 5.1. **There is no measurement of the clocks on the TDM pins.** |

`GET /hardware` tells you which chip a board has. `ota.py` uses it to select the correct image ([Sink firmware](sink-firmware.md#which-image)).

## Build and flash

Use an ESP-IDF v6.1.1 terminal in `firmware/hearth-sink`. For a P4, `set-target` with the usual defaults is not sufficient. Give the target and the overlays.

**Chip revision v1.x** (the FireBeetle 2, no screen):

```bash
idf.py -DIDF_TARGET=esp32p4 "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.hw;sdkconfig.p4;sdkconfig.sendspin;sdkconfig.ac4;sdkconfig.truehd" build
idf.py -p PORT flash monitor
```

**Chip revision v3.x with the 7-inch panel** (the image that CI publishes as `hearth-sink-esp32p4-rev3`):

```bash
idf.py -DIDF_TARGET=esp32p4 "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.hw;sdkconfig.p4;sdkconfig.p4-rev3;sdkconfig.sendspin;sdkconfig.ac4;sdkconfig.truehd;sdkconfig.panel;sdkconfig.panel-dsi" build
```

**A board with no panel, to see the screen** (all P4 boards). You read the picture through HTTP ([below](#developing-the-screen-without-a-panel)):

```bash
idf.py -DIDF_TARGET=esp32p4 "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.hw;sdkconfig.p4;sdkconfig.sendspin;sdkconfig.panel;sdkconfig.panel-null" build
```

| File | What it sets |
|---|---|
| `sdkconfig.p4` | The P4: the wide I2S sink, PSRAM, the code that runs from PSRAM, the Wi-Fi buffers and the DMA queue, with the reason for each. Its values are for v1.x silicon. |
| `sdkconfig.p4-rev3` | Use it after `sdkconfig.p4`. It sets chip revisions v3.1 to v3.99, 400 MHz, and the bootloader log level Warn. At Info, a v3.x bootloader is 25,152 bytes, but the window is 24,576 bytes. At Warn, it is 22,448 bytes. |
| `sdkconfig.ac4` | The AC-4 decoder. The two release profiles have it. |
| `sdkconfig.panel` | The LVGL heap in PSRAM, TrueType fonts and right-to-left text |
| `sdkconfig.panel-null` / `sdkconfig.panel-dsi` | The frame buffer with no panel, or the 7-inch MIPI DSI panel |

The released images of the two revisions decode AC-3, E-AC-3 and AC-4 (`p4-rev3` since 2026-10-29). In the v3.x image, the stacks of the two decode tasks (an HTTP play and a Sendspin stream) are in PSRAM. The screen leaves only 74 KB of internal RAM at the start of a play. An AC-4 5.1 play then leaves a minimum of 8 to 10 KB ([ESP32-P4 platform page](../platforms/bare-metal/esp32-p4.md#ac-4)).

## On the v1.x board

This board plays AC-3 and E-AC-3 at 2.0 in a paired Sendspin session. It decodes AC-4 to 5.1.4 in real time ([ESP32-P4](../platforms/bare-metal/esp32-p4.md)).

Its TDM frame has 256 bits: eight 32-bit slots or sixteen 16-bit slots (`PUT /slot-width`). Before v3, the controller has no PLL clock source and uses the audio PLL. The audio PLL has a maximum of 125 MHz, but the 512-bit frame of a v3.x chip needs about 147 MHz at 48 kHz. `GET /hardware` tells you so. Set a TDM DAC on this board for the 256-bit frame. On a v1.3 board (2026-12-24), AC-3 5.1 and E-AC-3 2.0 played at 5.1 and 7.1 with 32-bit slots, and at 7.1.4 and 9.1.6 with 16-bit slots. Each played three times without an underrun. There is no measurement of the clocks on the pins.

### Karaoke on the v1.x board

The board reproduces AC-3 and E-AC-3 karaoke at 2.0, which is the only layout with a recorded test.

The live karaoke tests of Hearth ran on a v1.3 board on 2026-10-13, with `ICLFORGE_HEARTH_LIVE_KARAOKE_LAYOUT=2.0`. The output levels were within 0.2 dB of the decode on the host for AC-3, and within 0.7 dB for E-AC-3. The tests included as coded, aware, and capable with a vocal, with none, and with changed levels. They also sent the layout, routing, trim, delay and crossover settings.

At 2.0, the aware reproduction and as coded are the same Lo/Ro fold, and thus have the same levels. The default layout of the tests, 3.0, needs three slots and cannot open on this board. There is no recorded test of it on a v3.x chip.

**A fault that did not occur again.** One earlier run started from the second slot, immediately after an update. It played nothing and logged `burst player: a stream control message did not fit the ring`. Eight runs after a clean start from the first slot were correct. The cause is not known.

## On the v3.x kit

!!! warning "The clocks on the pins are not measured"
    We made this image from the headers of ESP-IDF, the v3.x user guide and the values in the vendor drivers. The first run on the kit (2026-10-20) found four errors, which are now corrected. One was a crash in the DSI code. The others were in the touch controller: its address (0x14), its axes, and how frequently to read it.

### What changes for the audio

**The clock is 400 MHz,** and the PSRAM is at 200 MHz (the default of ESP-IDF for this chip). The clock is 11% faster than on the v1.3 board, but the decoders do not become faster by the same quantity:

| Measurement, against the v1.3 board | Time |
|---|---|
| The AC-3 decoder only, no panel | 10% less |
| The AC-4 decoder only, no panel | 17% less |
| A Sendspin burst at the same layout (2.0) | 3 to 6% less |

**The player processes only the outputs that carry audio,** and sends zeros to the DAC for the others. Before, each output of the layout added about 176 µs to a burst. The kit starts at 9.1.6 (sixteen outputs), and thus its first measurements were 13% to 100% above those of the v1.3 board.

| Stream | Before | Now |
|---|---|---|
| AC-3 2.0, at 2.0 / 5.1 / 9.1.6 | 2.6 / 3.3 / 5.2 ms a burst | 2.4 ms at each layout |
| AC-4 5.1, at 9.1.6 | 33.4 ms | 29.9 ms |

[Memory and time](#memory-and-time) has more measurements.

**TDM opens.** The `i2s_wide` sink uses the 160 MHz PLL (`I2S_CLK_SRC_PLL_160M`) as its clock source, because a frame of 16 × 32 bits needs 147 MHz or more. The build sets the source, because the two revisions have different images.

On the kit, a 5.1 stream at the layout `9.1.6` opened sixteen 32-bit slots and played for 30 s without an underrun. It played 30,336 ms of audio in 30,185 ms. The six coded channels were in their slots, and the other ten were zero. The correct clocks are 24.576 MHz (BCLK) and 48 kHz (WS). **There is no measurement of them on the pins.**

**The DACs** are not connected, and no firmware sets an ES9080 through I2C. The board sends zeros in the slots that it does not use, which the ES9080 needs.

### The screen

![The panel's screens on one sheet: singing, a duet, an instrumental break, a file timed by line, Hebrew, Russian and Greek, a script the fonts lack, idle with no server, with a pairing code and connected, held and not started, no lyrics with the screen off, plain text, the controls, and the speakers while a song has no lyrics, dimmed, and the clock](screenshots/p4-panel-sheet.png)

The board shows the lyrics of the current item, in time with the sound that **the board** plays. The server sends the document and the position of the sound. The board then uses its own clock, which includes its own output delay. The lyrics file and the stream are the same as for Hearth on a desktop ([Karaoke](../karaoke/index.md)).

![The line being sung: words before it sung in the accent colour, the word being sung filled from the left as it is sung and underlined, the rest muted, and the lines before and after it](screenshots/p4-panel-singing.png)

The colours are the same as on the desktop. There is one for a complete word, one that fills the current word, and one for a subsequent word. The current word also has an underline, and thus you do not have to see the difference between the colours.

A tool on a computer made the pictures on this page with the screen code of the firmware (`firmware/hearth-sink/main/panel/lvgl/lyric_screen.cpp`). See [below](#developing-the-screen-without-a-panel).

| Screen | When it shows |
|---|---|
| ![Idle](screenshots/p4-panel-idle-pairing.png) | **Nothing plays.** The name of the board, its address and network, and what it waits for. During pairing, also the code. |
| ![Waiting](screenshots/p4-panel-waiting.png) | **The song is on hold before its start.** The first lines, for the singer to read |
| ![Duet](screenshots/p4-panel-duet.png) | **A duet.** The lines of the first singer are at the left. The lines of the second have an indent. Each has the name from the file. |
| ![Instrumental break](screenshots/p4-panel-gap.png) | **An instrumental break** of four seconds or more. Four dots go out, one each second, before the line starts. |
| ![A file timed by line](screenshots/p4-panel-line-timed.png) | **A file with times for lines only.** The full line is emphasised. |
| ![Right to left](screenshots/p4-panel-right-to-left.png) | **Hebrew or Yiddish.** The words go from right to left, and the fill starts at the right edge of a word. |
| ![Russian and Greek](screenshots/p4-panel-cyrillic-greek.png) | **Cyrillic or Greek.** The same as Latin, in Noto Sans |
| ![A script the fonts lack](screenshots/p4-panel-script.png) | **A script that the fonts do not have** (Arabic here). One sentence replaces the line. The screen does not show a title in that script, and removes a music note. |
| ![Plain text](screenshots/p4-panel-plain.png) | **A file with no times.** You scroll the text by touch. |
| ![The speakers](screenshots/p4-panel-speakers-5-1.png) | **An item with no lyrics** ([below](#a-song-with-no-lyrics)). Each speaker of the current layout, with its level |
| ![The title card](screenshots/p4-panel-title-card.png) | **An item with no lyrics, and the title card selected** ([below](#a-song-with-no-lyrics)). The title, the artist, the album and year, the time and a progress line |
| ![The clock](screenshots/p4-panel-clock.png) | **An item with no lyrics, and the clock selected** ([below](#the-clock)). The time and the date, after a time server answers |
| ![No lyrics](screenshots/p4-panel-no-lyrics.png) | **An item with no lyrics, and that screen set to off.** One sentence |
| ![Adjust](screenshots/p4-panel-adjust.png) | **Adjust.** The lyric delay in steps of 50 ms, and the text size. It closes after eight seconds without a touch. |
| ![Preferences](screenshots/p4-panel-prefs.png) | **Preferences.** The settings that you select one time ([below](#adjust-and-preferences)). If the board cannot use one, it is grey, with the reason. |

**Controls.** You can change by touch only what belongs to the board. The server sets the vocals and the reproduction. The screen shows them, but you cannot change them there, because the role has no message to send a request back.

#### Adjust and Preferences

The footer has two buttons, **Preferences** and **Adjust**.

**Adjust** is for changes during a song. It has the lyric delay and the text size (Smaller, Normal or Larger). The delay has steps of 50 ms, to a maximum of 1,000 ms earlier or later. The sheet is 250 px high on the panel of the kit, and closes after eight seconds without a touch.

![Adjust: the lyric delay and the text size](screenshots/p4-panel-adjust.png)

**Preferences** is for settings that you select one time. It is a full-screen list that you can scroll, with *Close* at the top right. While it is open, the screen stays lit. It closes after one minute without a touch. It has these groups, and does not show an empty one:

| Group | Contents |
|---|---|
| Display | The screen for a song without lyrics, when it dims, the brightness, the format of the clock and the night schedule |
| Sound | The speaker layout, the test tone, and the level and distance of each speaker ([the Speakers sheet](sink-speakers.md#setting-them)) |
| Network | Wired or Wi-Fi, and the name of the player |
| Time | The time zone |
| Updates, System | About, the paired servers, Restart, Reset preferences and Factory reset ([On the screen](#on-the-screen)) |

The technical settings (the slot width, the second I2S line, the time server) are in the [developer view](#the-developer-view) and the routes.

![Preferences: brightness, the clock's hours and seconds, and the night schedule](screenshots/p4-panel-prefs-display.png)

**A value from a list, or a pair of times, has a button that opens an editor above the sheet.** Click *Done* to close it.

![The night schedule's two times: a quarter of an hour a step, and a button held goes on stepping](screenshots/p4-panel-prefs-night-times.png)

In the editor of the night schedule, each press moves a time by 15 minutes, past midnight if necessary. If you hold a button, it steps ten times a second, and after eight steps by one hour. The board writes the pair one time, half a second after the last step. The editor tells you what the two times do, and when the schedule is off. It also tells you if the two times are the same, because the screen is then never dark.

![The time zone: the regions, then the places in one](screenshots/p4-panel-prefs-zone-regions.png)

The time zone has the same picker as the web page. It shows the regions first (Africa to Pacific, with *No zone (UTC)* above them), then the places in one. It opens at the region of the current zone. A tap on a place selects it immediately. The editor then shows, for example, *Now: Melbourne (Australia)*. 

*Regions* goes back.

![The places of Australia, with Melbourne chosen](screenshots/p4-panel-prefs-zone.png)

![Preferences on the kit](screenshots/p4-panel-prefs.png)

**One product base for many boards.** The functions of a board are data, and not an `#ifdef`. `iclforge::BoardCaps` (`libs/device/include/iclforge/board_caps.hpp`) describes them:

- the display: how it is connected, its size, and whether it has touch and a backlight
- the sink: the bits in a TDM frame, the slot width, a second line, and whether the chip can open a TDM frame
- the networks, the clock and the maximum number of objects
- the data of the chip (`HardwareFacts`, which `GET /hardware` shows).

The firmware fills it from the build and the hardware (`main/board_caps.cpp`). For the host tests, `board_variants.hpp` has each board that the product knows. It also has some that it does not, such as an ESP32-S3 with a 320 by 240 SPI panel.

**The preference registry** (`libs/device/include/iclforge/preferences.hpp`) is the list that the screen, `GET /preferences` and the web page use. Each entry has these fields:

- an id, a group and a label
- a kind: choice, stepper, toggle, text, action, info, list or sheet
- when a change applies: immediately, at the next play or after a restart
- the route that sets the same value, and the choices
- `on_reset`: what **Reset preferences** does with it. A host test fails if an entry does not have it.
- **`availability(caps)`**, for the entry and for each choice: whether this board can do it and, if not, why.

A typed `Backend` reads and sets the values. The firmware implements it one time (`main/preferences.cpp`), and thus the screen, the routes and the host tests use the same code.

**The screen does not hide a preference that the board cannot use.** It shows it in grey, with the reason. For example, a screen without touch cannot use the Dark view or the dim time, because a touch lights the screen again:

![Preferences on a board whose screen has no touch: Dark and Dim after greyed, with the reason under each](screenshots/p4-panel-prefs-greyed.png)

A tap on a grey control has no effect, and `prefs::set_value()` refuses the change. The host tests (`libs/device/tests/test_preferences.cpp`) examine each entry against each known board. Each grey control must have a reason, and a default must be a choice that the board can use.

| Preference | Id | Route | Available when |
|---|---|---|---|
| Screen without lyrics: speakers, title, clock, meters, dark, off | `now-view` | `/now-playing` | The board has a screen. *Clock* needs a clock, *meters* needs a screen of 240 x 240 or more and the Sendspin player, and *dark* needs touch. |
| Dim after: 1, 5, 15, 30 minutes, 1, 2, 4 hours, never | `dim-after` | `/dim-after` | The board has a screen with touch |
| <!-- ste-off -->When nothing is playing<!-- ste-on -->: stay lit, dim, clock, dark | `idle-view` | `/idle-view` | The board has a screen with touch (*clock* needs a clock) |
| Speakers style: glow, pulse | `speakers-style` | `/speakers-style` | The board has a screen. It is grey while the selected view does not show the speakers. |
| Brightness: 10% to 100%, in steps of ten | `brightness` | `/brightness` | The board controls the backlight of its screen |
| Clock hours: 24 or 12 | `clock-hours` | `/clock-format` | The board has a screen and keeps the time |
| Clock seconds: on or off | `clock-seconds` | `/clock-format` | The board has a screen and keeps the time |
| Night schedule: on or off | `night-schedule` | `/night-schedule` | The board has a screen with touch, and a clock |
| Night from and to: a pair of times (editor) | `night-times` | `/night-schedule` | The same |
| Night covers idle screen: on or off | `night-idle` | `/night-idle` | The same |
| Time zone: a place in a region (editor) | `time-zone` | `/timezone` | The board keeps the time |
| Speaker layout (editor) | `speaker-layout` | `/layout` | The board has a sink. Each layout has its own condition ([Choosing the speaker layout](sink-layouts.md)). |
| Identify speakers: opens the Speakers sheet and plays the tone through each speaker | `identify-speakers` | `/identify` | The build has a Sendspin player. While a song plays, the row tells you so. |
| Speaker levels and distances: the Speakers sheet, with a level and a distance for each speaker | `speaker-trim` | `/trim` | The build has a Sendspin player. The distance needs delay lines (PSRAM). |
| Late night: standard or late night, from the next stream ([Late night](sink-esp32-s3.md#late-night)) | `late-night` | `/dynamic-range` | The build has a Sendspin player |
| Wired or Wi-Fi: automatic, wired, Wi-Fi | `network-preference` | `/network-preference` | The board has a wired network and Wi-Fi |
| Name of this player | `name` | `/name` | Always |
| About | `about` | `/hardware` | Always |
| <!-- ste-off -->Allow pairing: for five<!-- ste-on --> minutes, a server can pair with the code that the board shows | `allow-pairing` | `/pairing` | The board has the Sendspin player |
| Paired servers | `paired-servers` | `/pairing` | The board has the Sendspin player |
| Restart | `restart` | `/restart` | There is no update in progress, and no new image on trial |
| Reset preferences | `reset-preferences` | `/reset-preferences` | There is no update in progress |
| Factory reset | `factory-reset` | `/factory-reset` | The same as Restart |

**`GET /preferences`** lists each entry as this board sees it: the fields above, the value, and whether it is available. All boards have this route. A board with no screen lists the Display entries as not available, with *This board has no screen.* The route only reads. To make a change, use the route of the entry.

```json
{"profile":"p4-rev3","display":"dsi","preferences":[{"id":"now-view","group":"Display","label":"Screen without lyrics","kind":"choice","apply":"live","route":"/now-playing","value":"speakers","available":true,"reason":"","choices":[{"id":"speakers","label":"Speakers","available":true,"reason":""}]}]}
```

**All sizes of screen.** `libs/device/include/iclforge/screen_metrics.hpp` calculates the margins, the gaps, the type and the height of a button from the shorter side of the display:

| Display | Margin | Type | Button (Adjust / list) | Adjust sheet |
|---|---|---|---|---|
| 1024 by 600 | 32 | 24 | 72 / 64 | 250 px |
| 800 by 480 | 24 | 22 | 64 / 56 | 222 px |
| 480 by 320 | 16 | 18 | 56 / 52 | 194 px |
| 320 by 240 | 10 | 16 | 48 / 48 | 170 px |

![Preferences on a 320 by 240 screen](screenshots/p4-panel-prefs-small.png)

**The size of a control.** A control that you touch is **48 px** or more on the two sides, with 6 px or more to the next one. This is 7.2 mm on the panel of the kit, and 7.4 mm on a 2.4-inch module of 320 by 240. Apple and Google give 7 mm as the minimum for a finger (44 pt, 48 dp).

The preview tool ([below](#developing-the-screen-without-a-panel)) draws Adjust and Preferences at these four sizes and does a check of them. There is no display code for a chip other than the P4. A new display implements `panel/lvgl/display.hpp`, and all the other code gets its size from there.

**To add a preference:**

1. Add an entry to the registry, with its choices and its availability rules.
2. Add a getter and a setter to `Backend`. They are pure virtual functions, and thus a firmware without them does not build.
3. Add the same pair to the fake in the host tests.
4. Implement them in the firmware.
5. If no kind of control is applicable, name an editor (`Pref::editor`) and draw it in `panel/lvgl/prefs_editors.cpp`.

**A setter must not lock the panel.** The setter for a tap runs on the task of the panel, which holds the lock of the panel (a `std::mutex`, not recursive). Thus **no `panel_set_*` function can take that lock** or use the display. On 2026-10-26, a tap on Brightness stopped the screen permanently, because the setter did the two things.

The screen now follows `iclforge::panelfollow::PanelFollow` (`libs/device/include/iclforge/panel_follow.hpp`), which contains only atomics. The loop of the panel sets the backlight in its next cycle, in a tenth of a second or less. `test_panel_follow.cpp` holds a lock across each setter. It also reads `panel.cpp`, and fails if a `panel_set_*` function uses a lock, a wait or the display.

#### A song with no lyrics

Most items have no lyrics. For these, the panel shows the **speakers**: the room of the current layout, from above, with the front at the top.

- A circle is a speaker at ear level, a rounded square is a height speaker, and the wide box at the bottom is the LFE.
- Each speaker glows with its own level, which the board measures for the last 100 ms.
- A speaker with no signal is an outline, and thus you can see an output that does not operate.
- The line above shows what arrives and the layout that it plays on (*Dolby Digital Plus 5.1 to 7.1.4*, *PCM to 2.0*).

![The speakers in a 7.1.4 room](screenshots/p4-panel-speakers-7-1-4.png)

You can keep it on for hours in a dark room. The glow moves in a small number of steps, and has a maximum of 55% of the accent colour. **After five minutes without a touch,** the backlight goes to 4%, and the screen is black with one line. A tap shows the speakers again, and does not press the control below it. To change the time, use Preferences or `PUT /dim-after`. The lyric screens do not dim.

![The dimmed screen](screenshots/p4-panel-dimmed.png)

**How the speakers follow the sound.** The screen reads the level of each 100 ms window from the player (`BurstPlayer::levels()`). It compares the level with **the loudest recent level of the room**. That value goes up immediately and goes down 2 dB a second, to a minimum of -48 dB of full scale. Thus the same music looks the same at each volume.

| Constant | Value |
|---|---|
| Centre of a speaker | Six steps in 30 dB (6 dB a step) |
| Halo (from the peak) | Two steps |
| Rise and fall of the level | Immediately up, 60 dB a second down |
| Hysteresis | 0.4 of a step (0.7 for the halo), to prevent flicker |

The constants are in `libs/render/include/iclforge/render/room_plan.hpp`. We selected them with a synthetic rhythm in 2.0, 5.1 and 7.1.4 (`firmware/hearth-sink/preview/speakers_options/tune.cpp`):

- 72% of the onsets of 5 dB or more showed as a step up in the same window. The earlier design (5 Hz) showed 3 to 26%.
- 3 to 5% of the steady windows moved by a step.
- The view sent 18,000 pixels a second at 2.0, 56,000 at 5.1, 82,000 at 7.1.4 and 101,000 at 9.1.6. The lyric screen sends 192,000 when a song fills it.

There is no measurement on the kit of what these constants add to the decode time. The first design sent about 45,000 pixels a second at 5.1, and added 0.4% to a burst.

**The style of the speakers.** `glow` is the default. With `pulse`, the circle of each speaker also changes its size with the level. There are eight sizes from 88% to 112%, with a maximum of three steps in one window. A speaker that is 18 dB or more below the loudest one stays at its minimum size. The halo does not change its size.

Set the style in Preferences or with `PUT /speakers-style`. The board keeps it as `np_style` (0 glow, 1 pulse).

![The speakers in the pulse style, 5.1: the louder a speaker, the larger its circle](screenshots/p4-panel-speakers-pulse-5-1.png)
![The speakers in the pulse style, 2.0](screenshots/p4-panel-speakers-pulse-2-0.png)

You can select a different screen: `speakers` (the default), `title`, `clock` ([below](#the-clock)), `meters`, `dark`, or `off`, which shows one sentence.

**The title card.** A board with a screen lists `metadata@v1` in its hello. A server with that role then sends the title, the artist, the album and its year, and the position in the song. The card shows only what the server sent:

- the title at 34 to 72 px, from its length and the text size, in a maximum of two rows. If the title is longer, three dots follow it.
- the artist at 36 px, and the album and year at 24 px
- the time at the top right and a progress line, if the server gave a position and the clock of the board is synchronised.

![The title card](screenshots/p4-panel-title-card.png)
![A long title, cut at two rows](screenshots/p4-panel-title-card-long.png)

**The Meters view** (`meters`, kept as `np_view` 5) has two parts:

- At the top is a third-octave spectrum of the main mix, with 31 bands from 20 Hz to 20 kHz. 0 dB is a full-scale sine, and the range is 60 dB. A peak mark holds for one second and then goes down. The colours are green, then amber from -30 dB and red from -15 dB.
- Below it are the channels of the room. The colours are green, amber from -18 dB and red from -6 dB, with a peak mark that holds for 1.5 s.

The size of the screen and the number of outputs set how the channels show (`representation_for` in `iclforge/meters_view.hpp`):

| Screen width | A 2.0 room | More than two outputs | Spectrum |
| --- | --- | --- | --- |
| Less than 400 px | The pair, L and R | The pair (the stereo downmix of the room) | One bar for each three bands (an octave) |
| 400 to 799 px | The pair | One meter each for L, C, R, LFE, Ls and Rs (the surround sum) | One bar for each two bands |
| 800 px and more | The pair | Each output, in groups: Front, Surround, Rear, Height, LFE | One bar for each band |

**The Meters view needs a screen of 240 by 240 or more, and the Sendspin player.** If the board does not have them, the choice is grey with the reason, and `PUT /now-playing` answers 409. While Meters shows, *Speakers style* is also grey.

The data comes from the player, after the output stage sets its gain:

1. `BurstPlayer` gives each block to a `BlockTap` (`iclforge/block_tap.hpp`) immediately before it plays. If nothing listens, this is one read of a pointer.
2. `MeterTap` (`iclforge/meters_tap.hpp`) keeps a mono mix of the outputs in a ring of 340 ms. It also keeps the largest sample of each output in each 50 ms.
3. The screen analyses the mix (`iclforge/dsp/spectrum.hpp`). A transform of 2,048 points at 12 kHz gives the 17 bands up to 800 Hz. One of 1,024 points at 48 kHz gives the others.
4. The screen averages the power for 80 ms. The bars go down at 30 dB a second, and the meters at 24.

The screen draws again only the bars and marks that moved, in a small number of rectangles. An earlier design used one rectangle for each part of each bar, and a refresh then took 80 to 290 ms on the kit. When the screen dims or shows a different view, the tap is removed and uses no time. The tables of the analysis (about 63 KB, in PSRAM) are only in an image with a panel.

![The Meters view, a 2.0 room: the spectrum, and the pair of meters under it](screenshots/p4-panel-meters-2-0.png)
![The Meters view, 5.1: every output a bar, grouped in space](screenshots/p4-panel-meters-5-1.png)
![The Meters view, 7.1.4](screenshots/p4-panel-meters-7-1-4.png)
![The Meters view, a 5.1 stream on a 9.1.6 room: sixteen bars](screenshots/p4-panel-meters-9-1-6.png)
![On a 480 by 320 screen: the surround sum, six bars, and half the spectrum's bars](screenshots/p4-panel-meters-sum-480x320.png)
![On a 240 by 240 screen: the pair, whatever the room](screenshots/p4-panel-meters-pair-240x240.png)

**The rate of the Meters view.** The view updates **twenty times a second when the task of the panel is fast enough, and ten times when it is not** (`iclforge/meters_governor.hpp`):

- It goes to ten if, in the last 20 updates, the average time is more than 70% of the 50 ms step. It also goes to ten if 4 updates start more than 15 ms late.
- It goes back to twenty after 10 s with the time below 60% and no late update.
- It does not use the first two seconds of a view for this decision.

**The audio has priority.** The view stays at ten while the decoder is busy, which is a mean burst of 14 ms or more of its 32 ms. Examples are a 7.1.4 object stream and AC-4, but not a 5.1 E-AC-3 stream. In those conditions, the drawing and the analysis add 1.5 to 2 ms to a burst. `ICLFORGE_EXAMPLE_PANEL_YIELD` controls this: 1 is the default, 2 also keeps the task of the panel on the decode core, and 0 sets the function to off.

**`GET /panel-stats`** (port 80, on a board with a screen) shows what the panel uses:

- the time of the LVGL refreshes, including the flush to the display
- the minimum free stack of the panel task, and the PSRAM and internal heap now and at their minimum
- for the Meters view: its rate and its late or missed updates since it opened
- the time (last, mean and maximum) of its analysis, its widgets and its render
- the time that the tap adds to a burst of 1,536 frames.

The developer view shows the same data in its PERFORMANCE section.

**The stream, in the footer.** With the speakers, the card, the meters or the "no lyrics" sentence, the footer shows the stream, its bit rate and the server. It shows as much as there is space for:

1. *Dolby TrueHD 7.1 - 5200 kb/s - from Music Assistant*
2. *Dolby TrueHD 7.1 - 5200 kb/s*
3. *Dolby TrueHD 7.1*
4. *Dolby TrueHD*

The name has the codec, the coded layout and the objects (*Dolby Digital Plus 5.1 + 15 objects*). The coding mode of A/52 has no name for some layouts, such as TrueHD 7.1. Their name comes from the channel count of the decoder. For PCM, the line is *PCM from Music Assistant*.

On the panel of the kit, there are 369 px for this line. That is sufficient for the second form, and the developer view shows the server. With lyrics on the screen, the footer of the kit has no space for the line. A panel of 800 px shows it after the name of the board.

The bit rate is a measurement: the coded bytes that played, divided by their time, in windows of one second. Thus it does not show in the first second. The name of the server is from `/status`, without the id in brackets.

![A 7.1.4 Atmos stream from Music Assistant](screenshots/p4-panel-stream-details.png)
![A PCM stream from Music Assistant](screenshots/p4-panel-stream-pcm.png)

**The layout, when a server does not send one.** Hearth sends a layout for the stream, but Music Assistant does not. The board then uses the layout of its image (`CONFIG_ICLFORGE_EXAMPLE_LAYOUT`, `2.0` on the kit). Thus a 5.1 stream shows two speakers. To set a different layout, use `PUT /layout`. The board keeps it in NVS and uses it after a restart:

```
curl -X PUT -d 7.1.4 http://<board address>/layout
```

If the sink cannot carry the stored layout, the console tells you, and the board uses the layout of the image. The settings message of a server has priority for its stream, and the board does not store it.

**If there is no title, there is no card.** The speakers show if `title` is selected but the server did not send a title, or if the fonts do not have its script. When a title is known, the header of the speakers also shows it: *Title - Artist* at the left, the time at the right and the progress line. The dark screen then shows what arrives and the layout.

![The speakers with a title in the header](screenshots/p4-panel-speakers-title.png)

The card dims the same as the speakers. Its dark screen shows the name of the song (*Playing - Blue in Green - Miles Davis*). The board keeps a title of 256 bytes, and an artist and an album of 160 bytes each, cut at a character. These strings keep their capacity, and thus an update takes no memory from the internal heap.

These rules apply to the data of the server:

- The metadata object is the full state. The board removes a field that is not there. Thus a song without an artist does not keep the artist of the last song.
- A state can have a time in the future (aiosendspin can send one 20 s before). The board applies it when it arrives.

**Dark** is for a person who wants no light while music plays. The backlight is **off** from the start of a song with no lyrics. **A tap shows the speakers for 30 seconds after the last touch,** and then the screen is dark again. That tap does not press the control below it.

The developer view and Preferences keep the screen lit while they are open. The dim time does not apply, and thus its row is grey. The lyric screens and the idle screen do not go dark.

![Preferences with Dark chosen](screenshots/p4-panel-prefs-dark.png)

| Route | Takes | Default |
|---|---|---|
| `GET` and `PUT /now-playing` | `speakers`, `title`, `clock`, `meters`, `off` or `dark` | `speakers` |
| `GET` and `PUT /dim-after` | `never`, or minutes from 1 to 240 | `5` |
| `GET` and `PUT /idle-view` | `lit`, `dim`, `clock` or `dark`: what the idle screen does after the dim time | `dim` |
| `GET` and `PUT /speakers-style` | `glow` or `pulse` | `glow` |
| `GET` and `PUT /brightness` | A whole number from 10 to 100: the percentage of the backlight while the screen is lit | `80` |
| `GET` and `PUT /clock-format` | `24`, `12`, `24 seconds` or `12 seconds` | `24` |
| `GET` and `PUT /night-schedule` | Two times and a state: `22:00-07:00 on`. `PUT` also takes only the times (which sets it to on), `on` or `off`. | `22:00-07:00 off` |
| `GET` and `PUT /night-idle` | `on` or `off` | `off` |

The board stores all of them, and a change applies immediately. A board with no panel answers 404. The dimmed screen is at 4%, or at the brightness if that is lower. If the backlight cannot dim (a board with no panel), `PUT /brightness` answers 409.

`GET :8081/panel` shows the state of the screen:

| Field | Meaning |
|---|---|
| `view` | The selected view |
| `dimmed` | Whether the black cover shows (dimmed or dark) |
| `backlight` | The percentage: 80 or the brightness when lit, 4 when dimmed, 0 when dark |
| `prefs_view` | Whether Preferences is open |
| `prefs_builds`, `prefs_build_us_max` | How many times Preferences was built, and the longest time |

It also shows the state of the [time of day](#the-time-of-day).

#### The clock

The clock shows **the time at 200 px, with the date below it**. The colours are muted: about 80% for the time, and 60% for the date. The line above shows the stream (*Dolby Digital Plus 5.1 to 5.1*). The default is 24 hours with no seconds, and thus the screen draws the time again one time a minute (224,000 pixels).

**You can select 12 hours and the seconds.** `PUT /clock-format` takes `24`, `12`, `24 seconds` or `12 seconds`. For 12 hours, a small *AM* or *PM* follows the time, and midnight is 12:05 AM. The seconds are also small, and thus each second draws about 9,600 pixels and not the 300,000 of the digits.

![The clock in 12 hours with the seconds: 9:05, :07 AM](screenshots/p4-panel-clock-12h-seconds.png)

![The clock: 21:47 and Tuesday 20 October](screenshots/p4-panel-clock.png)

The time comes from [the clock of the board](#the-time-of-day), which uses a time server. **Before the first answer, the view shows the heading only, and never an incorrect time.** The board also refuses an answer before 2026, because the clock of that server is wrong.

![Before a time server has answered: the line over the screen and nothing in it](screenshots/p4-panel-clock-waiting.png)

**If there is no time zone, the clock shows UTC, and tells you so:**

![The clock with no time zone set: UTC, and a sentence that says so](screenshots/p4-panel-clock-utc.png)

**A dimmed clock stays on the screen.** The backlight goes to its minimum, but there is no black cover. The time continues to change, and a tap makes the screen bright again.

#### The night schedule

The night schedule makes the screen **dark between two times**, in the time zone of the board. It is off by default, and its initial times are 22:00 to 07:00. While it applies, the screen for a song with no lyrics operates as the [dark view](#a-song-with-no-lyrics):

- A song that starts at 23:00 is dark immediately. A song that plays at 22:00 goes dark 30 seconds after the last touch.
- A tap lights the screen for 30 seconds after the last touch, and does not press the control below it.
- If the end is before the start, the period includes midnight. If the two times are the same, the screen is never dark.
- If the board does not have the time, the screen is lit.
- The period follows daylight saving time. Thus it is eight hours when the clocks go forward, and ten when they go back.
- With the view Dark or Off, the schedule has no effect, and its rows tell you so.

**The idle screen has its own control** (`night-idle`, *Night covers idle screen*), which is off by default. With it on, the idle screen is also dark for the full night, with the same touch. It has no effect while the schedule is off.

**One number contains the full schedule,** and thus a power failure cannot leave a part of it. NVS `night` has the start (bits 0 to 10), the end (bits 11 to 21), on (bit 22) and the idle screen (bit 23). If the number is not valid, the console tells you, and the board uses the Kconfig defaults (`ICLFORGE_EXAMPLE_NIGHT_SCHEDULE` and `ICLFORGE_EXAMPLE_NIGHT_IDLE`). Reset preferences sets the defaults, but keeps the time zone.

The panel gets the schedule and the local minute of the day, and `lyric_screen.cpp` gives them to `dim_state()`. The host tests (`test_now_view.cpp`) examine the rule, its text and the daylight saving changes. The preview tool also does a check of it on the screen.

**Tests of the title card on the kit** (2026-10-21). `hearth-testserver` sent the songs with `--title`, `--artist`, `--album`, `--year`, `--track-seconds` and `--then-after`:

- The card showed the first song, and then the second one with nothing from the first. After the play, the speakers showed again.
- A play with no title showed the speakers.
- A title of 119 characters ended in three dots after two rows.
- There was no late burst, underrun or resynchronisation (three plays of each).

| Burst time | View off | Speakers | Card |
|---|---|---|---|
| E-AC-3 5.1, at 5.1 | 5,325 µs | 5,341 µs | 5,333 µs |
| Stereo programme, at 2.0 | 2,614 µs | 2,628 µs | 2,633 µs |
| At 7.1.4 | 6,475 µs | 6,478 µs | 6,491 µs |

There is no recorded test of this role with Music Assistant. What we know of its messages is from the source of aiosendspin.

**Tests of the speakers on the kit** (2026-10-21), with three plays of 60 s each and no late burst, underrun or resynchronisation:

| Burst time | View off | Speakers |
|---|---|---|
| E-AC-3 5.1 | 4,555 µs | 4,573 µs |
| Stereo music, at 2.0 | 2,114 µs | 2,099 µs |

With `dim-after` at one minute, the screen dimmed 60.4 s after the speakers showed, and a tap lit it again. The **dark view** was dark when the song showed. A tap on *Adjust* lit it in 0.8 s and did not open the sheet, and it was dark again 30.1 s after the tap. These tests used injected taps and the read-back of the picture. There is no recorded test with a finger, or of the brightness of the display.

**Tests of the clock on the kit** (2026-10-21). The clock showed the same time as the PC. A burst took 4,566 µs with the clock and 4,564 µs with the view off. The board stopped its requests immediately after `PUT /time-sync off`. It kept its zone, server and sync after a restart. It read correctly all 42 zones in the list of the page at that time, and 15 others.

**Fonts.** The image contains these fonts (473 KB of flash, two weights of each), under the SIL Open Font License:

| Font | Scripts |
|---|---|
| Archivo | Latin: Basic, Latin-1, Extended-A, most of Extended-B, the Vietnamese block, punctuation and currency signs |
| Noto Sans | Modern Greek, and Cyrillic with its supplement |
| Noto Sans Hebrew | Hebrew |

**These are not in the build:** polytonic Greek, the Cyrillic Extended blocks, CJK, Arabic, and the Indic and Thai scripts. A CJK font is 5 to 16 MB, but an application slot is 4 MB. LVGL does not do the shaping for Arabic.

If a line has a script that the screen cannot show, this sentence replaces it: "This line is in a script this screen cannot show." The screen does not show a title in such a script, and removes a music note from a line.

### The developer view

**Tap the name of the board three times** (`hearth-e753f9`, at the left of the footer) to show data for developers. **Tap a different place to close it.** Only an image with a panel has this view. It closes after five minutes without a touch.

![The developer view: the network, the configuration, the stream and the board's performance in two columns, the network preference as three buttons, and the console's last five lines](screenshots/p4-panel-dev-view.png)

The view has two columns of 18 px text, with the last five lines of the console below. It updates one time a second, and each two seconds while a stream plays. This keeps its drawing and its radio requests away from the audio.

| Section | What it shows |
|---|---|
| **Network** | The interface **in use**. For the wired network and the radio: the link, the address and the MAC. The link of the wired network has its speed and duplex, and the link of the radio has its network and its signal in dBm. Also the name of the board, its mDNS name and the address of the web page. |
| **Configuration** | The profile and its hash (`/hardware`), the firmware version and its slot, and the ESP-IDF version. The chip and its revision, the cores, and the CPU and PSRAM clocks. The output layout, the slots and their width, and the sink. The time since the start, the reason for the last reset, and whether there is a core dump. |
| **Streaming** | The server and the connections, the state of the clock and its error, and the stream. The number of bursts played, underruns, late and dropped chunks, resynchronisations and invalid chunks. The offset of the playout and the burst time, each with its worst value, and a meter for each output. After a `POST /play`, also its values (`us_per_frame`, `worst_frame_us`, `sink_us_per_frame`, `render_us_per_frame`). |
| **Performance** | The internal heap and the PSRAM, now and at their minimum. The render time and the late cycles of the panel. The reads, failures and touches of the touch controller. |
| **Console** | The last five lines of the 16 KB ring that `GET /log` gives, without their colour codes |

**The accent colour shows a problem:**

- a counter that is not zero
- a radio signal below -75 dBm
- a clock that is not synchronised while an item plays
- a reset from a panic, a watchdog or a brownout (`wdt` is not one, because the board uses it to restart)
- a core dump, or an internal heap that went below 16 KB.

![The same view of a board in trouble: no wired link, a weak radio, underruns, late and dropped chunks, a panic reset and a core dump, in the accent colour](screenshots/p4-panel-dev-trouble.png)

**The network preference.** The three buttons Automatic, Wired and Wi-Fi set the [network preference](#wired-and-wi-fi) of the board. The current one has the accent colour. A tap on a different one **asks you first**, because the change can disconnect the board:

![Use Wi-Fi only? Wired is switched off. The board is on wired now: this page's address changes to 192.168.1.251. Cancel, Switch](screenshots/p4-panel-dev-confirm.png)

Cancel, a tap in a different place, or eight seconds without a touch changes nothing. If the interface has no address, or there is no stored Wi-Fi network, the board refuses the change. The view then tells you so, and Switch is not available.

**Switch** makes the same change as `PUT /network-preference`. The view shows "Switching..." until the board keeps the preference, and then "Done.". After 45 seconds without a change, it shows "The board refused the change."

**The view never shows** the Wi-Fi passphrase or the Sendspin pairing token. Its data structure has no field for them. A sentence replaces a console line that contains a passphrase, a password or a pairing token. The view also does not show how full the ring is, because the burst player does not measure it. After a `POST /play`, `GET /status` has the `ring_low` of the HTTP source.

The rows of the view are in `libs/device/include/iclforge/dev_view.hpp`. The host tests examine the three taps, the numbers, the colours, the text and the log lines. The [preview](#developing-the-screen-without-a-panel) makes its pictures with the same code as the board.

### The time of day

**Each ESP board with a network gets the time from a time server** by default, when it has an address. It uses the SNTP client of lwIP (`firmware/hearth-sink/main/clock/sntp/`). The board sends a request and gets an answer, and thus no port is open. In QEMU, or in a build with no network, the board keeps no time, and the routes below answer 404.

The [clock view](#the-clock) of the panel uses this time. On a board with no screen, the web page, `GET /status` and the console show it.

**The board selects the server in this sequence:**

1. **The server that you named** (`PUT /ntp-server`, a host name or an IPv4 address). The board then uses this one and the one from the router, and not the pool.
2. **The server from the router, through DHCP** (option 42). This is the default. A new lease can change it.
3. **`pool.ntp.org`**, if you did not name a server.

A DHCP lease writes the server table of lwIP again. Thus the board examines the table one time a second, and corrects it. The first request goes after a random delay of 0 to 5 seconds (RFC 4330), and the subsequent ones each hour. If no server answered yet, a new address starts the requests again immediately.

| Route | Takes | Default |
|---|---|---|
| `GET` and `PUT /time-sync` | `on` or `off` | `on` |
| `GET` and `PUT /ntp-server` | A host name or an IPv4 address, or `none` | `none`: the router's, then the pool |
| `GET` and `PUT /timezone` | A name from `GET /time-zones` (`Australia/Melbourne`), a POSIX time zone, or `none` | `none`: UTC |
| `GET /time-zones` | The names that `PUT /timezone` takes, one on each line | 420 of them |

The board stores the first three (NVS `time_sync`, `ntp_server`, `time_zone`, and `tz_name` for the name of the zone). A change applies immediately. **The web page of the board also has them**, in the Time section of Settings. It shows the time and its source, and has:

- a checkbox for the time server
- a region and a city, with a field for a different zone
- a field for the server, with the servers that lwIP uses below it.

`GET /status` has a `time` object with `sync`, `asking`, `synced`, `local`, `zone`, `zone_name`, `zone_place`, `zone_label`, `server`, `servers` and `answers`. The console shows when the requests start (*wall clock: asking for the time: 192.168.1.5 (from DHCP), pool.ntp.org*), each answer, and when they stop.

**Use `off` for a board that must not connect to a time server.** The board stops its requests and removes the time, because a clock without correction is not reliable. The clock view then shows its heading only.

**The board keeps the time zone as a POSIX string,** because the firmware has no zone database. For example, `AEST-10AEDT,M10.1.0,M4.1.0/3` is Sydney, Melbourne and Hobart. The offset is the hours *west* of UTC, and thus an Australian zone has a minus sign. `none` removes the zone, and the time is then UTC.

**You do not have to type a string.** The board has a table of **420 zones in 11,578 bytes of flash**, by region and city, with all the Australian zones. `tools/hearth/gen_time_zones.py` makes it from the tzdata of IANA (2026e). `PUT /timezone Australia/Melbourne` stores the string **and the name**, and thus the screen can show *Melbourne*. If a government changes its rules, a release with a new table changes the boards that selected that city.

The board refuses an incorrect zone:

| Answer | Reason |
|---|---|
| 400 | The name is not in the table, the string is not a zone, or the string has daylight saving with no rules |
| 409 | The C library of the board did not read the string as written, on a day in January and a day in July |

**A screen or a page never shows the string.** `GET /timezone`, the `zone` of `GET /status` and the `value` of the Preferences entry give it, for tools. A person sees a place (`iclforge::wallclock::zone_readable`):

- If you selected a name, it is that name.
- If there is a string and no name, it is the place that the table has for that string. Some cities have the same string (51 strings), and the table then gives the city with the most people (`PREFERRED` in the generator). Thus `AEST-10AEDT,M10.1.0,M4.1.0/3` shows as *Melbourne (Australia)*. The board does not store this result, because it is not your selection.
- If the table does not have the string, it is the offset: *UTC+09:45 (custom)* or *UTC+09:30 (custom, with daylight saving)*.

In `GET /status`, `zone_place` is the name in the table or `none`, and `zone_label` is the text for a person. The page shows this text in *Now* and below the time zone. If you click Save with an empty field for a different zone, the page asks for a selection and sends nothing. For UTC, select Other, then UTC.

These tests examine the zones:

- `test_wall_clock.cpp`: the grammar and the text in `libs/device/include/iclforge/wall_clock.hpp`
- `test_time_zones.cpp`: each string in the table, all the Australian zones, and the daylight saving changes of Melbourne and 15 other zones
- `apps/demos/wasm/tests/device-ui/contract.spec.js`: the same lists for the test server of the device page
- `gen_time_zones.py --verify`: each string against tzdata, with 4,500 changes from 2026 to 2036 and no difference.

### Wiring

All of these are in Kconfig (`ICLFORGE_EXAMPLE_PANEL_*`). The defaults are for the [ESP32-P4X-Function-EV-Board](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32p4/esp32-p4x-function-ev-board/user_guide.html), from its user guide and the support header of the older board. **Compare them with the schematic of your board.**

| Signal | Default | Source |
|---|---|---|
| Panel | EK79007, 1024 by 600, two DSI lanes at 900 Mbit/s | The driver from Espressif |
| DSI PHY supply | LDO channel 3 at 2.5 V | The driver from Espressif |
| Backlight (PWM), panel reset | GPIO26, GPIO27 | The user guide: J1 pins 31 and 38, to the LCD adapter |
| Touch (GT911) | I2C SDA GPIO7, SCL GPIO8, address 0x5D, then 0x14, polled | The board header |
| TDM BCLK, WS, DOUT | GPIO20, 21, 22, the FireBeetle defaults | On J1 (pins 13, 11, 12), which are free in the table of the user guide. **There is no recorded test.** |
| Ethernet (`ICLFORGE_EXAMPLE_ETH_*`) | IP101GR on RMII. SMI: MDC 31, MDIO 52. PHY: reset 51, address 1, and the 50 MHz reference clock comes in on 50. Data: TX_EN 49, TXD0 34, TXD1 35, CRS_DV 28, RXD0 29, RXD1 30. | `examples/ethernet/basic` of ESP-IDF v6.1 for the P4, and the devicetree of Zephyr for this board. **On the kit, the PHY answers at address 1 with ID 0243 0c54.** |

The user guide is not clear about the driver IC of the screen, because it has a link to two datasheets (EK73217BCGA and EK79007AD). This image has the driver of the EK79007, and the kit shows a picture with it. **A v3.1 chip does not have Secure Download, and the image never sets it to on.**

### Wired, and Wi-Fi

The RJ45 port of the kit is a network of the sink, the same as the Wi-Fi. It uses the Ethernet MAC of the chip and an IP101GR PHY on RMII, at 10 or 100 Mbit/s. Thus a PoE splitter can supply the kit, without a USB cable.

Connect the Ethernet connector of the splitter to the RJ45 port, and its USB-C connector to the **power** input of the kit. Do not use the connector with the label JTAG, which is the console and the flash port.

All that answers on Wi-Fi also answers on wired:

- the control routes and the web page on port 80, `GET /log` and `PUT /firmware` ([Sink firmware](sink-firmware.md))
- mDNS (`_sendspin._tcp` on 8928 and `hearth-<mac tail>.local`)
- the Sendspin player and its pairing.

The idle screen shows the address and then `Wired` or `Wi-Fi <network>`.

**Which network it uses.** The board gets an address through DHCP on each network that has a link, with the name `hearth-<mac tail>`. The two networks can operate at the same time. The wired one then has the higher route priority: 200 against 100 for the Wi-Fi. (The default of ESP-IDF for Ethernet is 50, which selects the Wi-Fi.)

A board with an Ethernet cable and **no stored Wi-Fi network** uses the wired network only.

The `network preference` sets what the board does:

| Preference | Wired | The Wi-Fi station |
|---|---|---|
| `auto` (the default) | The board uses it while it has an address | Connected as the second network. The board uses it when only it has an address. |
| `ethernet` | The only network | Off: no radio |
| `wifi` | Off | The only network |

With `auto`, the board goes back to wired when it returns, without a restart. The board keeps the preference in NVS after a restart and an update. You can change it with a request:

```bash
curl http://192.168.1.251/network-preference                     # auto
curl -X PUT -d ethernet http://192.168.1.251/network-preference  # ok; takes effect in a moment, ...
```

With `ethernet` or `wifi`, the board has no second network. Thus it does a check before it keeps the change:

- For `ethernet`, it starts the wired network and waits for a link and an address. Then it stores the preference and sets the Wi-Fi to off.
- For `wifi`, it joins the stored network first. Then it stores the preference and stops the wired network.
- If the new interface does not start, the board **does not keep the change**. The console tells you so (`network: no wired link answered, so the WiFi station is not switched off`).

The answer (`200`) comes before this check, through the interface that the change can set to off. Read `GET /network-preference` some seconds later to see the result. If there is no stored Wi-Fi network, `PUT /network-preference wifi` answers `409`.

Improv on USB and `PUT /network` also store a Wi-Fi network. A board with the wired network only shows the *ready* state of Improv, and thus a client shows its Wi-Fi form. The new Wi-Fi network joins while the wired one stays in use.

**What `GET /status` shows.** The four fields `kind`, `ssid`, `rssi_dbm` and `address` of the `network` object describe the interface **in use**. `kind` is `"ethernet"` or `"wifi"`. If there is no address, it is the interface that the board waits for. `preference` and `interfaces` are `null` on a board with one network. The object never contains the passphrase.

```json
"network": {
  "kind": "ethernet", "ssid": "", "rssi_dbm": null, "address": "192.168.1.163",
  "preference": "auto",
  "interfaces": {
    "ethernet": {"enabled": true, "link": true, "address": "192.168.1.163",
                 "mac": "e8:f6:0a:e7:53:f9", "speed_mbps": 100, "full_duplex": true},
    "wifi":     {"enabled": true, "link": true, "address": "192.168.1.251",
                 "mac": "98:88:e0:72:59:b0", "configured": true, "ssid": "...", "rssi_dbm": -40}
  }
}
```

| Field | Meaning |
|---|---|
| `enabled` | The preference did not set the interface to off |
| `link` | There is a device on the Ethernet port, or the Wi-Fi is connected to the access point |
| `configured` | There is a stored Wi-Fi network |
| `mac` | The address of the interface, for a DHCP reservation. For wired, it is the base MAC of the chip, which also gives the name of the board. For Wi-Fi, it is the MAC of the C6. |

!!! warning "Before you move a kit to PoE"
    On a PoE splitter, the kit has no USB console and no USB flash. If an image is bad, there are only two ways to correct it. The first is the rollback of the update. The second is to connect the USB cable again.

    The new image must start the network, the HTTP server and the Sendspin player in five minutes. If it does not, the board goes back to the earlier image. It also goes back if the new image panics on its first boot. The kit passed a test of each.

    Keep the Wi-Fi network stored, because the board then has a second network. Do the first move to PoE with the USB cable near you. See [What was tested](#what-was-tested-on-wired).

#### What was tested on wired

These tests are of 2026-10-20 on the v3.2 kit. The Ethernet cable went to the router of the owner (100 Mbit/s, full duplex), and the Wi-Fi and the USB cable were also connected.

| Test | Result |
|---|---|
| Updates before wired: ten `ota.py push` runs, one `PUT` rollback, eight `POST /restart`, and four USB flashes with an update 20 s later | The link to the C6 came back each time, 7 to 10 s after the restart. The board accepted eight of the ten images. It rolled back one that was never healthy at its limit of 300 s, and one that panicked in about 25 s. |
| The PHY | It answers on the default pins at SMI address 1, at 100 Mbit/s full duplex |
| Boot with the Ethernet cable | Wired answers 10 s after the reset, and the Wi-Fi joins at 14 s |
| Boot without the cable | The board waits 4 s for a link, and is on Wi-Fi at about 16 s |
| Boot with the cable and **no stored Wi-Fi network** | The board uses the wired network, with the page, mDNS and the Sendspin player. Improv on USB then gives it a Wi-Fi network, which joins while wired stays in use. |
| Cable connected while the board operates | The board uses it in about 6 s, without a restart |
| Cable removed (four times, one during a play) | The board uses the Wi-Fi in half a second, without a restart. Wired returns 4 to 5 s after the cable. The play stopped (926 bursts, no underrun before that), and the next play was complete. |
| All the functions on wired: the page, `/api`, `/hardware`, `GET /log`, `PUT /firmware`, mDNS and Sendspin | Correct. Four AC-3 streams of 30 s played all 938 bursts without an underrun. One had a late burst and a resynchronisation at its start. |
| Each preference, with the cable | As in the table above, also after a restart |
| `ethernet` without the cable | The board did not keep it, and the Wi-Fi stayed on |
| An update with `ethernet` set and the radio off | The board came back on wired and passed its trial |
| Two bad images on wired | The board rolled them back (about 25 s, and 300 s) and came back on wired |
| Memory | The image is 51 KB larger (2,518,416 bytes). The internal heap at boot is 15 to 25 KB smaller: about 281 KB free, with a largest block of about 256 KB. |

**There is no recorded test** of a PoE splitter, 10 Mbit/s, half duplex, a static address, IPv6 or a play of many hours. If the DHCP server is slow, the board waits 15 s for the wired network at boot, and then also joins the Wi-Fi.

### Name, restart and reset

The routes to name, restart and reset a board are the same on each Hearth board. [Name, restart and reset](sink-esp32-s3.md#name-restart-and-reset) has the rules. These points are different on the kit:

- **A restart resets the full system** through the RTC watchdog (`system_reset.cpp`). A reset of the CPU only sometimes left the radio on the ESP32-C6 with a link that did not operate. The restart takes one second more, and the USB console disconnects for one or two seconds.
- **After a factory reset, the kit answers on wired,** because the wired network needs no stored data. It has no Wi-Fi network until you give it one. Use the *Wi-Fi network* field of the page, or Improv on the USB-C connector with the label JTAG. **If there is no Ethernet cable, the board has no network after the reset.** The question on the screen tells you which condition applies.
- **The radio has a copy of the network.** The Wi-Fi driver of ESP-IDF keeps the SSID and the passphrase in NVS, and on the kit the driver is on the ESP32-C6. The factory reset tells the radio to remove them (`esp_wifi_restore`), but only if the Wi-Fi operated in this run. *There is no recorded test of this on the kit.*
- **The board refuses a restart for about 30 seconds after an update.** The new image is then on trial, and a restart goes back to the earlier image.

#### On the screen

The **Network** and **System** groups of the **Preferences** sheet use the same routes. Each entry is in the registry (`libs/device/include/iclforge/preferences.hpp`), and thus a board with no screen has the same choices through REST. If the board cannot use a choice, it is grey, with the reason. For example, a board with Wi-Fi only shows "This board has Wi-Fi only, so there is nothing to choose between."

![The end of the System group of the Preferences sheet: Paired servers, Restart, Reset preferences and Factory reset, each with the button that opens or runs it, under Allow pairing](screenshots/p4-panel-prefs-system.png)

| Entry | What a tap does |
|---|---|
| **Wired or Wi-Fi** | Selects Automatic, Wired or Wi-Fi, on a board that has the two networks. It asks you first. |
| **Name of this player** | Opens the keyboard |
| **About** | Opens the version, the slot, the name, the chip, the layout and the number of paired servers. Also the address and MAC of each interface, and the address of the page. |
| <!-- ste-off -->**Allow pairing**<!-- ste-on --> | Permits a server to pair with a code for five minutes ([Pair a server](sink-esp32-s3.md#pair-a-server)). The player does not play during that time. |
| **Paired servers** | Opens the list of servers, each with a Forget button |
| **Restart** | Asks you, and restarts as `POST /restart` does |
| **Reset preferences** | Asks you, with a list of the changes, and sets those choices to their defaults |
| **Factory reset** | Asks you two times. The second time, you hold a button for three seconds. |

**Wired or Wi-Fi** is the same control as in the developer view. The board keeps the preference only when the interface has an address ([Wired, and Wi-Fi](#wired-and-wi-fi)).

![Use Wi-Fi only? Wired is switched off. The board is on wired now: this page's address changes to 192.168.1.251. Cancel, Switch](screenshots/p4-panel-prefs-network.png)

**The name** has its own keyboard: small letters, a shift for one capital, digits, the characters `- _ . , ' & ( ) # + !`, and two pages of letters with accents. It has only the characters that a name can contain and that the fonts can show. The name has a maximum of 64 bytes, and an accented letter is two bytes. Save is available only for a valid name, and the screen tells you what is incorrect. A new name applies immediately.

![The keyboard with "Study" typed: 5 of 64 bytes used, the lower-case page, a page tab for digits, accents and the Latin Extended-A letters, a shift, and Space](screenshots/p4-panel-prefs-name.png)

This is the same keyboard on a 480 by 320 panel, where the keys scroll below the name:

![The keyboard on a 480 by 320 panel, with the name above the keys](screenshots/p4-panel-prefs-name-small.png)

**About** has a part of the data of the developer view. It never shows the Wi-Fi passphrase or the pairing token.

![About: the version, the slot, the name, the wired and the radio's addresses and MACs, the page, the chip, the layout and the paired servers](screenshots/p4-panel-prefs-about.png)

**The paired servers** show by name, with their state: "playing now", "connected", "played here last" or "not seen since the player started". Forget asks you first. That server must then pair with the player again, and must first remove the player from its list. **You can also forget the server that plays now**, and the music then stops.

This list has no control to forget all the servers and make a new identity. For that, use `pair forget` on the console, or *Forget every server* on the page.

![Paired servers: Music Assistant, playing now, and Hearth on STUDIO-PC, each with Forget](screenshots/p4-panel-prefs-servers.png)

![Forget Music Assistant? It is playing to this player now: the music stops. This player stops listening to it and erases its pairing. Cancel, Forget](screenshots/p4-panel-prefs-forget.png)

**Reset preferences** sets the entries with `on_reset` to their defaults:

- the screen without lyrics, its dim time and the idle screen
- the style of the speakers and the brightness
- the hours and the seconds of the clock
- the night schedule
- the late night setting.

It keeps the name, the Wi-Fi network and the choice of wired or Wi-Fi. It also keeps the wiring, the speaker layout, the levels, the time zone and the pairings.

**Factory reset** can leave a board without a network, and thus it asks you two times. The first card shows what you lose:

- the name, and the network with its password
- the paired servers, and how many must pair again
- the layout, the DAC wiring and all the preferences.

It also shows whether the board keeps a network. With a wired link, it shows "The wired network stays in use". If not, it shows "After the reset it has NO network", and how to correct this. You then use Improv on the USB cable, at improv-wifi.com in Chrome or Edge.

![Erase everything? What is lost, that two servers have to pair again, and that the wired network stays in use. Cancel, Continue](screenshots/p4-panel-prefs-factory.png)

The second card has a button that you must hold for three seconds. If you release it, the reset does not occur.

![Hold to erase: Keep your finger on the button for 3 seconds. Letting go cancels. The button half filled](screenshots/p4-panel-prefs-hold.png)

On a 320 by 240 panel, the text of the card scrolls and its buttons do not move:

![The factory reset's first card on a 320 by 240 panel: its text scrolls above Cancel and Continue](screenshots/p4-panel-prefs-factory-small.png)

### Memory and time

The memory of the screen is in PSRAM, because the AC-4 decoder leaves only 1 to 11 KB of internal RAM. The largest parts are the frame buffer (1.2 MB at 16 bits) and two render buffers (80 KB each). The others are the LVGL heap, the glyph caches, the text and the stack of the task. The task has priority 2, which is below the decoder and the I2S writer.

**Measurements on the v1.3 board with no panel.** The board is a FireBeetle 2 at 360 MHz. A synthetic karaoke AC-3 programme played at 2.0 through Wi-Fi for 60 s, and a looping song filled the screen at 30 fps:

| | Screen idle | Song on the screen |
|---|---|---|
| Underruns, late chunks, dropped chunks | 0, 0, 0 | 0, 0, 0 |
| Decode and render of a burst, mean | 4.50 ms | 4.58 ms (+1.6 %) |
| A burst, worst | 5.7 to 6.0 ms | 5.8 to 6.2 ms |
| Refreshes a minute | 60 | About 960, 1.7 ms each (2.7 % of one core) |
| New rows for a line | | 28 to 48 ms, one time for each line |

One of five runs with the song on the screen failed after 15 to 20 seconds, with underruns and then late chunks. The three runs after it were correct. A run with the idle screen had a smaller fault of the same type. The cause is not known.

These measurements do not include the reads of PSRAM by the DSI engine (74 MB/s at 60 Hz), or AC-4 5.1.

**Measurements on the v3.2 kit** (2026-10-20, 400 MHz, with the display). For AC-3 and E-AC-3, the values are the decode time of a frame with `POST /play`, and the median of six plays:

| | AC-3 2.0 | E-AC-3 2.0 | AC-4 5.1 (Sendspin burst, layout 9.1.6) |
|---|---|---|---|
| No scan-out (`panel-null`), idle | 1,746 µs | 1,132 µs | 28.72 ms |
| The display, idle | 1,768 µs (+1.3%) | 1,199 µs (+5.9%) | 31.7 to 32.0 ms (+10 to +11%) |
| The display, with a song | 1,862 µs (+6.6%) | 1,339 µs (+18.3%) | 32.03 ms (+11.5%) |

- **There was no underrun or resynchronised byte** in the 52 AC-3 and E-AC-3 plays. A karaoke play of 99 s, with the song on the screen and touches on the Adjust sheet, had no late chunk.
- **A refresh of the screen** took 2.3 ms on average in that play, and 1.6 ms for the demo song only. New rows for a line took a maximum of 48.9 ms, which is more than the 30 ms of the plan.
- **The drawing and the scan-out have different effects.** For AC-3 and E-AC-3, most of the increase with a song is the drawing (4.6% and 11.7% on `panel-null`). For AC-4 5.1, it is the scan-out, and the song adds only 0.1%.
- **The limit in the plan was 5%.** AC-3 and E-AC-3 are above it with a song, by 0.3 to 0.65% of a frame. AC-4 5.1 is always above it.

**AC-4 5.1 on the kit.** The PCM is the same as on the v1.3 board, bit for bit. The frame is 42.7 ms:

| Layout | Display | Sendspin burst |
|---|---|---|
| 9.1.6 | On | 74% of the frame |
| 9.1.6 | No panel | 66% of the frame |
| 5.1 | On, 60 Hz | 27.65 ms (65% of the frame) |
| 5.1 | On, 40 Hz | 26.91 ms |
| 5.1 | No scan-out | 25.27 ms |

The scan-out adds 2.4 ms to a burst at 60 Hz, which is 0.04 ms for each hertz. No AXI priority setting changes this. The minimum free internal heap is 11 to 15 KB (27.7 KB on the v1.3 board). Before PR #1607, the TDM DMA queue used 124 KB more at 5.1.

**The TDM DMA queue contains only the channels of the layout.** The sink always clocks sixteen slots. Before PR #1607, its queue of 64 ms had all of them. It used 196,608 bytes of internal RAM for each layout of three channels or more (24,576 at 2.0). Now it uses 4 bytes a frame for each channel, which is 73,728 bytes at 5.1. The minimum internal heap in a 5.1 karaoke play was 46,139 bytes, and is now 171,151 bytes. At 9.1.6 with 32-bit slots on the kit, an E-AC-3 2.0 play from a server had 20 to 23 KB free, and 8.9 KB for a moment in its first four seconds (2026-12-24). With 16-bit slots, the queue is half as large.

## Developing the screen without a panel

Two tools show the screen without the kit.

**On a computer.** `firmware/hearth-sink/preview` builds the lyric screen of the firmware with the software renderer of LVGL. In some seconds, it writes one picture for each screen above and for the [developer view](#the-developer-view):

```bash
cmake -S firmware/hearth-sink/preview -B build-preview -DLVGL_DIR=<firmware/hearth-sink/managed_components/lvgl__lvgl>
cmake --build build-preview
build-preview/panel_preview <output directory>
```

`managed_components/lvgl__lvgl` is there after a P4 build of `firmware/hearth-sink`. The tool reads the example songs in `examples/karaoke` and writes 24-bit BMP files.

It also draws [Adjust and Preferences](#adjust-and-preferences) at 1024 by 600, 800 by 480, 480 by 320 and 320 by 240. It does this for the kit and for a board whose screen has no touch (`iclforge/board_variants.hpp`). It stops with exit code 3 for each of these errors:

- Text is cut off.
- A control is smaller than 48 px, is less than 6 px from the next one, or is not fully in its sheet.
- A tap has no effect, or a grey choice accepts a tap.
- A list is longer than the screen but does not scroll.

**On a P4 with no panel** (`sdkconfig.panel-null`). LVGL draws into a frame buffer in PSRAM. A second small HTTP server gives the picture, on port 8081 (`ICLFORGE_EXAMPLE_PANEL_CAPTURE_PORT`, 0 for none).

**That server has no authentication.** Any person on the network can read the screen and press its buttons. Thus **a released image does not start it**:

- The port is 0 in the release profiles and in the Kconfig default, and `p4-rev3` locks it.
- `package_firmware.py` refuses a build with a different value.

For an image on a bench, use the `panel-capture` overlay (`sink_profile.py defaults p4-rev3 --overlay panel-capture`). `panel-null` has the server on.

| Request | Answer |
|---|---|
| `GET /panel.bmp` | The picture, as a 24-bit BMP |
| `GET /panel` | The drawing data: refreshes, pixels, microseconds for each refresh, the longest rebuild, late cycles and the free stack of the task. The selected `view`, and whether the screen is `dimmed`. The state of the [time of day](#the-time-of-day) (`clock_enabled`, `clock_asking`, `clock_synced` and `clock_syncs`). Whether the [developer view](#the-developer-view) is open (`dev_view`), and the time of its refreshes. |
| `POST /panel/tap?x=..&y=..` | A tap, for a board with no touch controller. Three taps in 600 ms at `x=100&y=568` open the developer view. A tap on it half a second later closes it. |

The same screen code operates on the two tools and on the kit. Only the display itself is not there.

## Licences

The image with a screen contains **LVGL** 9.5 (MIT licence, from the component registry) and three typefaces with the SIL Open Font License 1.1:

- **Archivo** and **Noto Sans Hebrew**, which the apps also contain
- **Noto Sans Greek and Cyrillic**, which only this image has.

The licence texts are in `firmware/hearth-sink/main/panel/fonts/` (`OFL.txt`, `NotoSansHebrew-OFL.txt` and `NotoSansGreekCyrillic-OFL.txt`). The Hebrew file and the Greek and Cyrillic file are static instances of a variable font. The licence permits this for a font with no reserved name.

**To read the licences,** open **About Hearth…**, then **Licences…** in Hearth. The window shows the generated `NOTICES.txt`, which is also in each package. It has these fragments:

| Fragment | Contents |
|---|---|
| `notices/fragments/hearth-lvgl.txt` | LVGL |
| `notices/fragments/hearth-fonts.txt` | The three typefaces, with their copyright lines and licences |
| `notices/fragments/hearth-firmware.txt` | ESP-IDF and the components in the ESP32 images: FreeRTOS, lwIP, Mbed TLS, picolibc, HTTP Parser, argtable3, TLSF, wpa_supplicant and the Xtensa headers. Also the contents of LVGL: stb_truetype, and the Montserrat font with the symbols of Font Awesome. |

The texts for ESP-IDF are in `notices/licences/ESP-IDF-components.txt`. `tools/generators/gen_esp_idf_notices.py` makes that file from an ESP-IDF checkout. Run it again for a new ESP-IDF, because a test fails until you do. `tools/ci/check_hearth_package.py` refuses a package that does not have all these notices.

Forge and Crucible do not contain this firmware or these typefaces. The firmware images do not contain a notices file, because Hearth has the notices.

## Related pages

- [ESP32-P4 platform](../platforms/bare-metal/esp32-p4.md): the chip revision, the decode time and memory, and AC-4
- [Karaoke](../karaoke/index.md): the stream and the lyrics files that the screen shows
- [Sink firmware](sink-firmware.md): which image to use, and updates through the network
