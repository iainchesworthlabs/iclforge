# Using the desktop player

`hearth` is the desktop player. Its window plays AC-3, E-AC-3, E-AC-3 with Atmos objects, AC-4, TrueHD and MLP files. It plays through the speakers of this computer, through a receiver, or to a group of network sinks.

This page shows each page of the window. [Hearth](index.md) is the reference for each function and its limits, and [Karaoke](../karaoke/index.md) is the guide to the Karaoke page.

The pictures are of a build of `main` on Windows. It plays three test files: an E-AC-3 stream with six Atmos objects, a 5.1 AC-4 stream and the karaoke example.

## First run

![Hearth's first-run dialog, "Before you play anything", with its three points and the Not now and Open Speakers buttons](screenshots/hearth-first-run.png)

*The first-run dialog above an empty Play page.*

The first time that it starts, Hearth tells you three things:

- **It plays to the default output of this computer.** The strip at the top of the window shows the name of the output. Click it to see the other outputs.
- **Each output has its own speaker settings.** The Speakers page contains the routing, the levels, the delays and the bass management of each output. Hearth does not change the sound settings of the operating system.
- **Network sinks must be in a group to play.** Hearth lists the Sendspin players that it finds on the network. Pair one, then add it to a group on the Network page. A group can have only one sink.

**Open Speakers** opens the Speakers page, and **Not now** closes the dialog. Hearth does not show it again.

## The window

All the pages have the same header and transport bar.

- The header contains the output strip, the seven page buttons (`Ctrl+1` to `Ctrl+7`), and **?**, which opens the keyboard reference.
- The transport bar contains previous, play or pause, stop and next. It also contains the position bar, the length of the item, the **Gapless** control and the volume.

Hearth keeps the size and the position of the window, and whether it was maximised (`window/geometry` and `window/maximised`). The first start opens at 1280×800, and the minimum size is 960×620. If the position is on a screen that is not connected, the system selects the position. Hearth does not keep the full screen state of the lyrics.

## Play

![The Play page with three files in the queue: the queue on the left, the item playing with its levels, loudness and frame metadata in the middle, and the Objects card and the signal path on the right](screenshots/hearth-play.png)

*The Play page, 9 seconds into an E-AC-3 stream with objects, on a stereo output.*

**Queue.** Click **Add files…** or **Add folder…**, or drop files or a folder on the page. From a folder, Hearth adds the `.ac3`, `.ec3`, `.ac4`, `.thd`, `.mlp`, `.mp4`, `.mkv` and `.ts` files. Each row shows the codec, the number of channels, the sample rate, the bit rate and the length. The row of the current item also shows its progress. The **×** at the end of a row removes the item.

If Hearth cannot read a file, it marks it as not playable, with the reason, when it comes to it.

You can also open a file from a command line, with `hearth song.ac3`. On Windows, after the installer of Hearth runs, you can double-click an `.ac3` or `.ec3` file. If Hearth is already open, the file goes into its queue and starts ([Command line](index.md#command-line)).

**Now playing** shows the name of the item, the codec, the coded layout, the objects, the rate and the container. It also shows the next item, and whether there is a gap before it.

**Levels · at play time** has a meter in dBFS for each output of the device, with its number, its name and a **CLIP** light. The meters, the loudness and the frame metadata are of the sound that comes from the speakers now. They are not of the audio that is decoded but not played.

**Loudness · BS.1770-4** shows the momentary, short-term and integrated loudness, the loudness range and the true peak. The integrated value starts again with each item.

**This frame** shows the metadata of the current access unit: `dialnorm`, the heavy compression and dynamic range words, whether it has short blocks, and its bit rate.

**Objects** shows the room from above, with the speakers and each object of an E-AC-3 stream at its position. An object above the listener is an outline. The card does not show the objects of an AC-4 item.

**Signal path** shows three steps: the decoder and its dynamic range mode, the fold or the render, and the output. **Choose…** opens the output picker.

For an item with lyrics, there is also a **Lyrics** card with the words in time and a **Full screen** button ([Karaoke](../karaoke/index.md#play-it-in-hearth)).

## Where it plays

![The output picker, "Where Hearth plays", with a section for this computer's PCM outputs, one for passthrough and one for network groups](screenshots/hearth-output-picker.png)

*The output picker on a computer with one stereo output, no receiver and no paired sinks.*

The strip in the header shows where the sound goes, and why. Click it to open the output picker, which has three sections:

| Section | What it contains |
|---|---|
| **This computer · PCM** | Each output of the computer, with its channels and sample rates. Hearth decodes the stream and sends PCM. |
| **Passthrough · the receiver decodes** | The outputs that accept a bitstream, each with a mark for its formats. Hearth sends an item in one of these formats with no change, and the receiver decodes it. Hearth decodes other items and sends PCM to the same output. |
| **Network · Sendspin** | The groups that you made on the Network page |

Select a row and click **Play here**. The current row shows *playing here*. Hearth keeps your selection for the next start. Before you select a row, Hearth decodes to the default output of the computer.

If the output or the group is not there when the window opens, Hearth keeps your selection and does this:

| Your selection | What Hearth does |
|---|---|
| A **passthrough** row, for example a receiver that is off | It decodes to the default output, and does not send a bitstream to a different output. When the computer lists the receiver again, Hearth uses it, unless you selected a different output. |
| A **This computer · PCM** row | It decodes to the default output |
| A **network group** | It waits until the group is ready, and the header tells you so. If you click play, it starts when the group is ready, with a maximum of 15 seconds. It does not play on this computer. If you removed the group, select a different row. |

While Hearth sends a bitstream, the receiver decodes it with its own settings and speakers:

- The signal path shows *sent as it is* and *Not rendered here*.
- The Decoder page tells you that its controls change only the meters.
- The Speakers page tells you that its setup is not applied.
- The volume in the transport bar is disabled. Use the volume of the receiver.
- The levels and the loudness on the Play page come from a second decode in Hearth.
- Hearth has exclusive control of the output, and thus other programs are silent on it.

For the full rules, see [Passthrough to a receiver](index.md#passthrough-to-a-receiver).

## Media

![The Media page for an E-AC-3 stream with objects: the Stream, Bitstream information, Objects · OAMD and Probe summary cards](screenshots/hearth-media.png)

*The Media page for the stream with objects.*

The Media page shows what the decoder reads from a file. The file does not play. **Showing** selects an item in the queue. **Copy** puts the text on the clipboard, and **Export JSON…** saves it as JSON.

| Card | Contents |
|---|---|
| **Stream** | The codec, the sample rate, the measured bit rate, the length, the objects and the container |
| **Container** (MP4, Matroska and MPEG-TS) | The format, the track that plays and, for MP4, the edit list. If the file has more than one audio track, **Audio track** selects the one that plays. |
| **Bitstream information** (AC-3 and E-AC-3) | The service, the dialogue level, the surround mode, the downmix levels and the copyright bits |
| **Objects · OAMD** (streams with objects) | The number of objects, with the position, the gain and the state of each one |
| **Probe summary** | The dynamic range control, the heavy compression, the number of blocks with short transforms, the CRC count and the EMDF payloads |

An AC-4 item has cards for its table of contents and its presentations ([AC-4](index.md#ac-4)). A TrueHD item has a card for its substreams.

## Speakers

![The Speakers page: the layout chooser, the layout as text, the height speakers' kind, a plan of the room, and the start of the routing grid](screenshots/hearth-speakers.png)

*The top of the Speakers page for a stereo output.*

The Speakers page contains the settings of the speakers on the current output. Hearth keeps them for that output.

- **Speaker layout.** Select a layout from 2.0 to 7.1.4, or **List** to write one as text. The text is a name such as `7.1.4`, or one token for each output of the device. A token is a location, an angle such as `30/0`, or a dash for an output with no speaker. **Heights** sets whether the height speakers are on the wall, in the ceiling or up-firing.
- **Routing · speaker to device output.** The grid has a row for each speaker and a column for each output of the device. Click a cell to send a speaker to an output, or use the arrow keys to move in the grid. **Use the device's order** sets the initial routing again, and **Clear** removes it.
- **Levels and delays.** Each speaker has a size (large or small), a trim in dB, a delay, and a button that plays the identify noise on it.
- **Bass management.** There is one crossover frequency, from 40 to 250 Hz. The audio of a small speaker below that frequency goes to the LFE output.
- **Identify.** This plays pink noise on one output at a time, at -30, -20 or -12 dB. Use it to find which speaker is connected to the output.

A change applies immediately to the current item. Hearth does not measure the room, and has no equalisation.

## Decoder

![The Decoder page's AC-3 and E-AC-3 tab: dynamic range, stereo and mono, this stream, programme and objects](screenshots/hearth-decoder.png)

*The AC-3 and E-AC-3 tab.*

The Decoder page has a tab for AC-3 and E-AC-3, a tab for AC-4, and a tab for TrueHD and MLP. It opens the tab of the current item. A change applies at the next access unit or frame. The pictures show an older version with two tabs.

The **AC-3 and E-AC-3** tab has these cards:

| Card | Controls |
|---|---|
| **Dynamic range** | Line mode, RF mode, or Custom with a scale for the cut and a scale for the boost. Also heavy compression, dialogue normalisation, and the maximum level of the output in RF mode. |
| **Stereo and mono** | For the layout 2.0: a Lo/Ro or Lt/Rt downmix, the phase shift of the surround sum, and the LFE in the mix |
| **This stream** | The values that the current stream has for these controls |
| **Programme** | The independent programme of an E-AC-3 stream. For a 1+1 stream, channel 1, channel 2 or both. **Mix in** adds an associated service of the stream, such as an audio description, with its level. While Hearth mixes a service, it decodes the stream here and does not render its objects. |
| **Objects** | Whether the decoder reconstructs the object layer, and in which domain. Auto does this when the layout has heights. |
| **Errors and transform** | What plays in place of a frame that has an error (stop, repeat and fade, or mute), and the fast inverse transform |

![The Decoder page's AC-4 tab: presentation, dialogue, dynamic range, stereo and mono, and errors](screenshots/hearth-decoder-ac4.png)

*The AC-4 tab, with a 5.1 AC-4 item.*

The **AC-4** tab has these cards ([AC-4](index.md#ac-4) gives the ranges):

| Card | Controls |
|---|---|
| **Presentation** | The presentation that plays. Automatic selects the first one in your language. |
| **Dialogue** | The dialogue enhancement, the level of the dialogue against the music and effects, and the audio description with its level |
| **Dynamic range** | The device whose compression curve applies, the output level and the dialogue normalisation |
| **Stereo and mono** | The downmix (Lo/Ro, Lt/Rt or Pro Logic II), the preferred downmix of the stream, and the LFE in the mix |
| **Errors** | What plays in place of a frame that has an error |
| **Immersive and objects** | The layout for the fold of an immersive stream, and core decoding, which decodes a simpler form of the immersive element and its objects |

The **TrueHD and MLP** tab has these cards:

| Card | Controls |
|---|---|
| **Presentation** | The best presentation, or the one with 2, 6 or 8 channels |
| **Checks** | What the decoder does when a check fails: Strict discards the unit, and Lenient decodes it |
| **Track** | Which track plays from a file that has a TrueHD track and a compressed track ([rules](index.md#files-with-more-than-one-track)) |
| **Level** | The dialogue level in the stream. Hearth does not apply it. |
| **This stream** | The structure of the current stream |

The **Karaoke page** button at the top right opens the controls for the karaoke reproduction. They are also decoder settings, but have their own page.

## Network

![The Network page before any sink has been found: New group and Look again, and an empty list](screenshots/hearth-network.png)

*The Network page with no sinks. The pictures on this page were made with network discovery off.*

The Network page lists the Sendspin players that Hearth finds on the network. A Hearth sink gets the coded stream. All other Sendspin players get PCM that Hearth decoded. A phone or a tablet can also play, with [a web page](web-player.md).

If you clear **Look for Sendspin players on this network** in the settings, Hearth does not use mDNS. The list then has only the paired players, and Hearth connects to each at its last address. If a player gets a new address, select the setting again to find it.

To play to a sink:

1. Find the sink in the list. If it is not there, click **Look again**.
2. On the sink, select <!-- ste-off -->**Allow pairing**<!-- ste-on -->: on its screen, its web page or its console.
3. In Hearth, select the sink and click **Pair with this computer**. The sink shows a code of six digits. The code is new each time.
4. Type the code. Do not use a code that shows when you did not permit pairing on the sink. Hearth and the sink keep a key, and thus you do this one time only.
5. Click **New group…**, or **Create a group** immediately after you pair. A group can have only one sink.
6. Select the group in the [output picker](#where-it-plays).

A sink can be an ESP32 board with `hearth_sink`, an Android TV box with [Hearth for Android](android.md), or a different Sendspin player.

The group editor shows what each member gets, and why: the coded stream, PCM at its own layout, or Opus. It also has the volume and the mute control of the group.

To rename a paired sink, use the **Name** field on its page. The sink keeps the name, and each server shows it. The field shows only if the sink permits a new name, and all Hearth sinks permit it.

The settings view of a paired Hearth sink has three tabs:

| Tab | Contents |
|---|---|
| **Speakers** | The layout and the trims of the sink |
| **Decoder** | The decoder settings of the sink, and whether it gets PCM or Opus for audio that Hearth decodes |
| **Firmware** | The image that is on the sink, and the update through the network |

For more data, see the sink guides: [ESP32-S3](sink-esp32-s3.md), [ESP32-C6](sink-esp32-c6.md), [ESP32-P4](sink-esp32-p4.md) and [sink firmware](sink-firmware.md).

If a different server has a sink, such as Music Assistant, the sink shows as in use by another server. Click **Take it back** to get it.

## Settings

![The Settings page: playback, network, appearance, language, diagnostics and About](screenshots/hearth-settings.png)

*The Settings page.*

| Card | Contents |
|---|---|
| **Playback** | Gapless playback, whether Hearth keeps the queue and the position for the next start, what it does when an item fails, and the lyric delay. Also the file with your decryption keys for [protected files](../concepts/protected-files.md). |
| **Network** | The name of this computer on the network, the discovery of Sendspin players and the pairing records, each with **Forget**. It also has the switch for [players in a web browser](web-player.md) |
| **Appearance** | The theme, the palette, the text size and the motion |
| **Language** | English, German, Spanish, French, Arabic, Hebrew or Yiddish. A machine made the translations, and no speaker read them ([Languages](index.md#languages)). |
| **Diagnostics** | A text report of what Hearth did, which you can save, copy or view live ([Diagnostics](index.md#diagnostics)). It contains no pairing keys, codes or file paths. |
| **About** | **About Hearth…** opens the version, the build, the licence and the repository. Its **Licences…** button lists the software from other projects in this build. |

Motion is System, Reduced or Full. System uses the setting of the desktop. Reduced shows three squares that do not move in place of the spinner that turns. [Motion](../crucible/accessibility.md#motion) tells you how Hearth reads the setting on each platform.

## Keyboard

![The keyboard shortcuts reference: Ctrl+1 to Ctrl+7 for the pages, F1 and F11, and the singer view's keys](screenshots/hearth-shortcuts.png)

*The keyboard reference. To open it, press `F1` or click **?**.*

| Key | What it does |
|---|---|
| `Ctrl+1` to `Ctrl+7` | Opens Play, Media, Speakers, Decoder, Network, Settings or Karaoke |
| `F1` | Opens the keyboard reference |
| `F11` | Shows the lyrics in full screen. `Esc` closes the view. |
| `Space` | In the singer view: pauses or plays |
| `Left`, `Right` | In the singer view: moves back or forward five seconds |
| `Q` | In the singer view: shows or hides the queue |

`Tab` goes to each control in sequence, and `Space` or `Return` operates the control with the focus. The **About…** button of the reference opens the same window as the **About** card in [Settings](#settings).

## How the pictures were taken

`hearth --smoke-shot <png> --page <name>` saves a picture of a page. It uses temporary settings, with network discovery off ([Command line](index.md#command-line)). `--open` gave the three files, and `--seek` gave the position. These variables were set on Windows:

| Variable | Effect |
|---|---|
| `QT_QPA_PLATFORM=windows:darkmode=0` | Uses the light theme for all desktop settings |
| `QSG_DISTANCEFIELD_ANTIALIASING=gray` | Keeps coloured edges out of the text |
