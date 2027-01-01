# Hearth

Hearth plays AC-3, E-AC-3, E-AC-3 with Atmos objects, AC-4, TrueHD and MLP. It can play to the outputs of this computer, to an HDMI or S/PDIF receiver, or to network sinks that play together.

Hearth has three parts:

- **The desktop player, `hearth`.** It decodes a stream for the outputs of the computer. It can also send AC-3, E-AC-3 and TrueHD to a receiver with no change. It plays to a group of network sinks with Sendspin, a protocol for synchronised network audio.
- **The sink firmware, `hearth_sink`.** It is for ESP32 boards that join a group.
- **[hearth-player](player.md).** It is a sink with no window for Windows, Linux and macOS.
- **[Hearth for Android](android.md).** It is a sink for Android TV. It sends the stream to an AV receiver, or decodes it.

[Using the desktop player](desktop-player.md) shows each page of the window with a picture. This page is the reference.

!!! note "TrueHD and MLP"
    The desktop player decodes TrueHD and MLP to PCM, for the outputs of this computer and for a network group. The decode is lossless and 24 bits wide. The output is float32 through the mixer of the operating system, and thus the path is not bit-exact.

    It can also send TrueHD (not MLP) to a receiver as MAT bursts, on a link with eight channels:

    | Platform | TrueHD to a receiver |
    |---|---|
    | Linux (ALSA, PipeWire) | Automatic. Tested on 2026-11-01 with a Raspberry Pi and an Onkyo TX-RZ740, which showed TrueHD. |
    | Windows (WASAPI) | Only when you select Bitstream in the output picker. There is no recorded test. |
    | macOS (Core Audio) | The same as Windows |

    The output picker shows "TrueHD (MAT) ✓" for a platform with a recorded test, and "TrueHD (MAT) opens, not run" for one without. The receiver needs some seconds to find the first burst, and thus the start of an item is silent.

    If an output cannot take TrueHD, the player decodes it. There is no transcode of TrueHD. The player decodes the presentation that is the best for the width of the output, unless you select one on the Decoder page.

    For a network sink that lists `truehd`, Hearth sends the access units, 24 in each chunk, and the sink decodes them. The images for the ESP32-P4 (up to 5.1) and the ESP32-S3 (2.0) list it. Other sinks get PCM or Opus. [Hearth for Android](android.md) sends TrueHD to the receiver if the output accepts it. The released images for these two boards have the TrueHD decoder since v0.13.0-beta.1. In your own build, set `CONFIG_ICLFORGE_TRUEHD`.

    For the library, see [TrueHD and MLP](../library/truehd.md). For the plan, see the [roadmap](https://github.com/iainchesworthlabs/iclforge/blob/main/ROADMAP.md#library--truehd-module-was-im5-partial).

## The desktop player

`hearth` operates on Windows, Linux and macOS. It needs Qt 6.8 or later to build, and the package is `iclforge-hearth`. It reads:

- elementary streams: `.ac3`, `.ec3`, `.ac4`, `.thd` and `.mlp`
- the first AC-3, E-AC-3, AC-4 or TrueHD track of an MP4, Matroska or MPEG-TS file (`.mp4`, `.mkv`, `.ts`).

If you have the keys of a [protected file](../concepts/protected-files.md), select your file of keys in Settings > Playback.

Hearth finds the type of a container from its first bytes, and not from its name. For an MP4 file, it uses the edit list to remove the priming and the padding of the encoder. For a Matroska file, it uses the codec delay of the track to remove the priming.

**Add folder…** adds the files with these eight extensions. You can add or drop any file. If Hearth cannot read a file, it marks it as not playable, with the reason, when it comes to it. It then goes to the next file or stops, as you set in Settings > Playback > **An item fails**.

### Files with more than one track

A Blu-ray remux has a TrueHD track first and an AC-3 or E-AC-3 track after it. The **Track** card on the TrueHD and MLP tab of the Decoder page selects one of them:

| Value | Which track plays |
|---|---|
| **Automatic** (the default) | The AC-3, E-AC-3 or AC-4 track, if the output accepts it as a bitstream. If not, the first track that Hearth can play, which is the TrueHD track. |
| **TrueHD** | Always the TrueHD track |
| **Compressed** | Always the AC-3, E-AC-3 or AC-4 track |

A change applies from the next item. The Media page shows the other track of the file.

### TrueHD and MLP playback

Hearth decodes TrueHD and MLP to the channels and the rate of the stream: 44.1 to 192 kHz, and a maximum of 8 channels. It then puts them on the speaker layout. If the layout has the speaker of a channel, that speaker plays it with no change. If not, Hearth pans the channel between the speakers that are there.

Hearth does not read a full file into memory, with one exception: a Transport Stream. This is the same for AC-3, E-AC-3 and AC-4. When it opens the file, it reads it one time to make an index, and then reads the data as it plays. Thus a film of tens of gigabytes does not need that memory, but the first read takes as long as the disk needs. Do not change or remove a file while it plays. Hearth refuses a Transport Stream of more than 1 GiB.

A damaged unit is silent until the next restart header. The **This frame** card shows the counts, and the diagnostics file also has them.

**Seeks.** A TrueHD decoder can start only at a unit with a major sync. The encoder sets how frequently they occur:

| Encoder | Units between major syncs | Time |
|---|---|---|
| FFmpeg | 16 | 13 ms |
| This project (default) | 128 | 107 ms |
| Maximum | 4,096 | 3.4 s |

A seek goes back to the last major sync before the position. It decodes from there and discards the audio before the position. Thus the audio starts less than one unit (0.83 ms) from the position. At the longest interval, this decode takes 45 ms.

A receiver or a network sink that decodes TrueHD itself must get the stream from a major sync. For these outputs, the audio starts at the last major sync in the index of Hearth before the position. The index keeps major syncs that are 256 units or more apart. With the default of this project, the start is thus a maximum of 0.21 s before the position. The other sinks of the group start at the same place.

**Gapless playback.** Two TrueHD items with the same rate play with no gap. The join is at the exact length of the first item, without the padding of its last unit.

### The pages

The window has seven pages. Select one in the header or with `Ctrl+1` to `Ctrl+7`.

| Page | What it contains |
|---|---|
| **Play** | The queue, the transport bar and the signal path from the decoder to the output. For the current item, also the levels, the BS.1770-4 loudness, the frame metadata, and the Objects card (E-AC-3 with Atmos objects, and AC-4 with objects). |
| **Media** | What the decoder reads from an item in the queue: the stream, the bitstream or presentation information, and the metadata, with **Copy** and **Export JSON…** |
| **Speakers** | The speaker layout and the crossover of the bass management. For each speaker, the output of the device, the size, the trim, the delay and an identify tone. |
| **Decoder** | The controls of the decoder, on an AC-3 and E-AC-3 tab, an AC-4 tab and a TrueHD and MLP tab |
| **Network** | The Sendspin players on the network, the pairing, the groups and their volumes, and the settings and the firmware of each paired Hearth sink |
| **Settings** | Playback, the network name and discovery, pairing records, appearance, language and diagnostics |
| **Karaoke** | What a karaoke stream contains, how to reproduce it, which part each speaker plays, and the lyrics (see [Karaoke](#karaoke)) |

For a TrueHD item, some pages show different data:

- **Play:** the substream, the dialogue normalisation word as sent, the number of restarts, the units that waited for one, and the failed lossless checks.
- **Media:** a Stream card with the rate, the substreams and their channels, the access units, the bit rate and how frequently a decoder can join.
- **Decoder:** the presentation (best, or the 2, 6 or 8 channel one), what to do when a check fails, and the track. **Strict** discards the unit, and **Lenient** counts the failure and decodes the unit. There is no control for dialogue normalisation or dynamic range, because no decoder in this project applies them for TrueHD.

The Decoder page opens the tab of the current item. A change applies at the next access unit or frame, and for TrueHD at the next restart.

### Where it plays

The header shows where the sound goes. Click it, or click **Choose…** in the signal path, to open the output picker. The picker lists the outputs of this computer for decoded audio, the outputs that accept a bitstream, and the network groups. Select a row and click **Play here**.

Hearth keeps your selection for the next start. Before you select a row, it decodes to the default output of the computer. If you select an output in the passthrough section, Hearth uses it as a receiver (see [Passthrough to a receiver](#passthrough-to-a-receiver)). If that receiver is not there at a start, Hearth decodes to the default output.

If a different server has a network sink, such as Music Assistant, the sink shows as in use by another server. Click **Take it back** to get it. You can update the firmware of a paired ESP32 sink from its settings page.

CI tests the engine and the Sendspin protocol with `hearth-testsink` and with the server library aiosendspin 14.0.0, which Music Assistant uses. There is no recorded test with Music Assistant itself.

### Passthrough to a receiver

If you select a passthrough output, Hearth sends an AC-3 or E-AC-3 item to it as IEC 61937 bursts, if the output accepts the format. The bursts contain the access units of the file with no change, and the receiver decodes them. For E-AC-3 with Atmos objects, the object layer is included. The header shows what Hearth does with each item, and why.

Hearth has exclusive control of the output while it sends a bitstream. Thus no other program on the computer can play through it.

Hearth decodes these items and plays them to the same output as PCM:

- an AC-4 item, because we did not find a receiver that accepts it
- a programme that is not the first one of an E-AC-3 stream, because a receiver plays the first
- a karaoke stream with **Aware** or **Capable** on the Karaoke page, because the decoder makes that reproduction (see [Karaoke](#karaoke))
- all items, if the output shows that it accepts neither format. On Linux, this is also so for a receiver that is off or on a different input, because it then gives no descriptor.

If a receiver accepts AC-3 but not E-AC-3, Hearth transcodes an E-AC-3 item to 5.1 AC-3. It keeps the metadata of the stream for the receiver. The object layer is not in the result, and the receiver gets the bed, which contains the mix of the objects.

With **Gapless** on, items with the same format and sample rate play with no gap. Between a bitstream and a decoded item, the output closes and opens again, and the receiver needs a short time to lock.

While Hearth sends a bitstream, the receiver decodes and renders it. Thus these controls have no effect:

- the controls on the Decoder page, which tells you so
- the setup on the Speakers page
- the volume in the transport bar, which is disabled.

The levels, the loudness and the frame metadata on the Play page come from a second decode in Hearth. For a transcode, they are of the AC-3 stream.

`forge play` uses the same code. These are the tests of the passthrough:

| Test | Result |
|---|---|
| `forge play` on Windows to an Onkyo TX-RZ740 | The receiver locks AC-3, E-AC-3 and signed Atmos ([Windows](../platforms/windows.md#audio-backend-wasapi)) |
| `forge play` on a Raspberry Pi to a receiver | The same types of stream play ([Where it runs](#where-it-runs)) |
| The Hearth window in CI | A test link reads the bursts back as a receiver does |
| The Hearth window to a real receiver | There is no recorded test |

### Karaoke

The [Karaoke guide](../karaoke/index.md) tells you about the page, the lyrics and the singer view. This section is a summary.

A karaoke stream is an AC-3 stream with `bsmod` 7 and a layout wider than mono (ETSI TS 102 366 Annex C). An E-AC-3 stream can have the same flag. L and R contain the music.

A guide melody M is in the position of the centre. One or two vocals, V1 and V2, are in the positions of the surrounds. If you play the stream as coded, the vocals come from the surround speakers. The Karaoke page sets how the decoder reproduces it:

| Value | Reproduction |
|---|---|
| **As coded** | The channels as they are in the stream |
| **Aware** (the default) | L, C and R, with the vocals at the level of the programme (Table C.2.2). On two speakers, it is the Lo/Ro fold, which Annex C says is the same. |
| **Capable** | You select the vocals: none, V1, V2 or both (Table C.2.3). One vocal goes to the centre, with the melody. Two vocals go to the left and the right. You can also set a **level** for the melody and for each vocal, from 24 dB below the table (off) to 12 dB above it. |

The page tells you when the selection cannot apply:

- The stream is not karaoke. AC-4 has no karaoke mode.
- An E-AC-3 stream has the karaoke flag, but also a dependent substream or an object layer. It plays as coded.
- The stream plays **As coded** to a passthrough receiver, which then does the decode.
- The stereo fold is Lt/Rt, for which Annex C has no reproduction.

With **Aware** or **Capable**, Hearth decodes a karaoke stream and sends PCM to the receiver. Hearth keeps the selection and the levels for the next start. The other decoder settings are not kept. The Decoder page shows the selection, with a button that opens the Karaoke page.

The tests use the tables of Annex C. For AC-3 and E-AC-3, they also use the reference decoder of Dolby, which reproduces both ([how it is checked](../karaoke/index.md#how-it-is-checked)).

**On a network group,** the reproduction is the same on each sink:

- If a sink lists the `karaoke` setting (and `karaoke_vocals` for Capable), it gets the stream with no change. It gets the selection before the stream starts, and again if you change it. It decodes for its own speakers, with the layout of the reproduction (L, C, R and the LFE).
- If a sink does not list them, such as a board with old firmware, it gets PCM from Hearth with the reproduction. Thus all the members play the same.
- If such a sink also does not accept PCM, it plays the stream as coded, and the Network page tells you.

The selection goes to a sink as settings, and replaces all the settings of that sink. Thus a value that you set on the page of the sink is not kept.

A sink also lists the codecs for which it reproduces karaoke (`karaoke_codecs`). If it does not have this list, it reproduces AC-3 only. Hearth decodes an E-AC-3 karaoke stream and sends PCM in these conditions:

- The sink does not list `eac3`.
- The sink decodes fewer channels than the stream has. For example, an ESP32-C6 decodes two channels, and a stream can have five channels and an LFE.

For the boards, see [An ESP32-S3 sink](sink-esp32-s3.md#karaoke), [An ESP32-C6 sink](sink-esp32-c6.md#karaoke-streams) and [An ESP32-P4 sink](sink-esp32-p4.md#karaoke-on-the-v1x-board).

The levels of **Capable** go to a sink as `karaoke_melody_db`, `karaoke_vocal1_db` and `karaoke_vocal2_db`. Hearth sends only the levels that change the sound. It does not send a level of 0 dB, or the level of a vocal that you did not select. If a sink does not list the key of a level, it gets PCM when you change that level. A change during an item applies immediately to the sinks that decode. A sink without the key does not change until you play the item again.

#### Lyrics

Hearth looks for a lyrics file with the same name as the stream, in this sequence:

1. `name.lrc` (an LRC file)
2. `name.srt` (a SubRip file). It has times for lines, but not for words.
3. `name.ass` (an Advanced SubStation Alpha script). Its karaoke tags give the time of each syllable.
4. `name.kar` (a MIDI karaoke file). Its tempo map gives the time of each syllable.

If there is no such file, Hearth reads the words from a text track in the item: SubRip, ASS or WebVTT in a Matroska file, and 3GPP timed text (`tx3g`) or WebVTT in an MP4 file. It uses the first track that has text. Karaoke tags, WebVTT timestamps and the karaoke box of `tx3g` give the times of the words. It does not read a track with compressed blocks, or a fragmented MP4 file.

The extension can have capital or small letters. The Karaoke page shows the current line, and the lines before and after it:

- **If the file has times for words:** a word that is complete has the accent colour, and a subsequent word is muted. The current word is underlined and fills with the accent colour from left to right.
- **If the file has times for lines only:** the full current line is emphasised. Hearth does not invent times for words.
- **If the file has no times:** the page shows all the text and does not follow the music.
- **If there is no file:** the page shows the name that it looks for. Hearth does not show a file that is not UTF-8 or UTF-16. This has no effect on the playback.

If there is no lyrics file, Hearth shows `name.cdg`, the picture data of a karaoke disc (see [A CD+G disc](../karaoke/index.md#a-cdg-disc)). The words are a part of the picture, and thus Hearth does not read them as text. The picture uses the same position and the same lyric delay. If the two files are there, Hearth shows the words. The **Show** control (Words or Picture) on the Lyrics card and in the singer view changes this until you close Hearth.

The LRC format has `[mm:ss.xx]` for a line and `<mm:ss.xx>` before a word. It also has the tags `[offset:]`, `[ti:]`, `[ar:]`, `[al:]`, `[by:]` and `[length:]`. The text is UTF-8, or UTF-16 with a byte-order mark (an editor can call this "Unicode"). Hearth does not read a file in an 8-bit code page such as Windows-1255. Save it as UTF-8 or UTF-16.

**Duets.** A line that starts with `V1:`, `V2:` or `V1+V2:` after its time is for the first singer, the second, or both. Hearth does not show the marker. The names of the singers are in the file as `[v1:Shantyman]` and `[v2:Crew]`.

If the file has these markers, the Karaoke page shows two name fields. Hearth uses a name that you type first, then the name in the file, and then "V1" or "V2". It does not keep a typed name after you close it. Each line shows who sings it with the name, the colour and the position (the lines of the second singer have an indent). On a karaoke stream, a line also shows **guide** if the vocal for that line plays, and **you** if it does not. A sentence below the names tells you what you must sing.

**Lyric delay.** This setting (Settings > Playback) moves the words from −1,000 to +1,000 ms, in steps of 10. A positive value shows the words later. Use it for a Bluetooth speaker or a receiver with a long delay, because Hearth uses the position that the output gives.

**Full screen.** Press `F11`, or click the button on the page. The singer view has a dark background, larger text and more lines. At the bottom, it has a position bar, Previous, Play/Pause, Next, **Queue** and the vocals control. If you select a vocal there, the reproduction changes to **Capable**. The top of the view shows the name of the next item.

| Key or action | Function |
|---|---|
| `Space` | Pause or play |
| `Left`, `Right` | Move five seconds back or forward |
| Press or drag the position bar | Move the item. The words and the clock show the new position, and the item moves when you release the bar. |
| `Q` or **Queue** | Show the queue. Press an item to play it. |
| `Esc` | Close the view |

**On the Play page,** an item with lyrics or a CD+G picture has a **Lyrics** card with the same view and a **Full screen** button. If the window is 1,580 pixels wide or more, the card has its own column adjacent to the queue. In a narrower window, it is the first card of the monitor column. Other items have no card.

#### Timing the lyrics

Use **Time the lyrics…** on the Lyrics card if the words of an item have no times, or have times for the lines only. It opens a window above the page, and the item plays as usual:

![The timing window over the Karaoke page: the Lines and Words passes, Play and the position, four lines each with its time and its words, and under them Stamp again, the 10 ms nudges, the singer of a line and the reaction time](../karaoke/screenshots/hearth-timing-window.png)

*The file of the karaoke example, which already has its times: `hearth --smoke-shot timing.png --page timing --setting "microphone/takesFolder=C:/Users/you/Documents/Hearth takes" --open examples/karaoke/auld-lang-syne/auld-lang-syne.ac3 --seek 5200`.*

If the item has no words, the window asks for a text file with one line of the words on each line. The file is UTF-8 or UTF-16, and can be an `.lrc` file without times.

**To time the lines:**

1. Select the **Lines** pass and play the item.
2. Press `Space`, or click the button, when each line starts.
3. To correct a line, select it. You can then play from it, stamp it again, or move it by 10 ms.

Hearth subtracts the **reaction time** from each press, and thus stores the time of the sound. The initial value is 120 ms. You can change it in the window, and Hearth keeps it.

**To time the words:**

1. Select the **Words** pass. Hearth puts the words of each line at estimated times, from the number of letters. An estimated word is slanted and muted.
2. Play the item and press `Space` when each word starts. The word becomes solid and keeps its time.

**To correct one word:**

1. Click the word, in the two passes. The word gets an outline, and the item goes to 1.5 s before it. The window shows the word and its start time.
2. Press `Space` in the Words pass when the word starts, or click **Stamp again**.
3. To move the word by a small time, click **-10 ms** or **+10 ms**.
4. Click the line to use the buttons for the line again.

A word must stay between the words before and after it. If it must go past one of them, move that word first.

If a file already has times for its words, for example from a forced aligner, Hearth shows the words as solid. Use the steps above to correct them. See [Timing a song with a forced aligner](../karaoke/forced-alignment.md).

**For a duet,** select a line and set its **Singer**: not marked, V1, V2 or both. The two **Name** fields are the names in the file (`[v1:]` and `[v2:]`), and Hearth saves them with the file. A name cannot contain brackets or line breaks.

**Save** writes the `.lrc` file of the item, or makes one. The first time, it also keeps the initial file as `.lrc.bak`. Hearth does not use the estimated times in the lyric view until you save. If there are changes that you did not save, `Esc` does not close the window. Click **Discard and close** to discard them. The format keeps times to one hundredth of a second.

### AC-4

The desktop player decodes AC-4 with channels, immersive layouts and objects (A-JOC and direct-coded) for all the local outputs. No local output accepts AC-4 as a bitstream. If the decoder cannot decode a presentation of the stream, Hearth marks the item as not playable, with the reason. It then goes to the next item.

The AC-4 tab of the Decoder page has six cards.

**Presentation.** Select **Automatic** or one presentation of the stream. Hearth keeps the selection by its `presentation_id`, or by its position if the stream has no id. With **Automatic**, the decoder selects the presentation that is nearest to your preferences:

- the first one in the language of the computer
- one with audio description, if **Mix in audio description** is on
- one for headphones, if the dynamic range device is Portable headphones.

The table shows the language, the number of channels, the content and the substream groups of each presentation. The current one is bold.

**Dialogue.**

| Control | Range | Function |
|---|---|---|
| **Enhancement** | 0 to 12 dB | Raises the dialogue, if the stream has dialogue enhancement data. The stream can set a lower limit. |
| **Dialogue level** | −12 to +12 dB | The level of the dialogue against the music and effects, if the presentation has them separately. The stream sets the maximum. |
| **Mix in audio description** | On or off | Selects a presentation with an associated programme and mixes it |
| **Its level** | −12 to 0 dB | The level of the associated programme |

**Dynamic range** (AC-4 only).

- **Device** selects the compression curve of the stream: Automatic, Home theatre, Flat panel TV, Portable speakers, Portable headphones or No compression. Automatic uses the output level. It selects home theatre up to −27 dBFS, flat panel TV up to −17, and portable above that.
- **Output level** is −31 to 0 dBFS. **Dialogue normalisation** moves the dialogue of the stream to this level. If you set it to off, the two controls are disabled, and the stream plays at its coded level with no compression.

**Stereo and mono** (also for AC-3 and E-AC-3).

- **Downmix** is Lo/Ro or Lt/Rt, for the speaker layout 2.0. The layout 1.0 folds to mono. For a wider layout, Hearth renders the stream and does not fold it.
- **Follow the stream's preferred downmix** uses the method of the stream for a stereo layout. If the stream prefers the Pro Logic II form of Lt/Rt, Hearth uses it. The page has no separate control for Pro Logic II.
- **Mix the LFE in** is on for AC-4 until you change it on this tab or on the AC-3 and E-AC-3 tab.

**Errors** (also for AC-3 and E-AC-3). **Bad frame** is Stop, Repeat and fade, or Mute. AC-4 plays correctly again from its next I-frame.

**Immersive and objects** (AC-4 only).

- **Layout** folds an immersive element to 5.1.2, 5.1.4, 7.1, 7.1.2 or 7.1.4. As coded keeps the layout of the stream. It has no effect if the speaker layout folds to stereo or mono.
- **Core decoding** decodes a simpler form of the immersive element and its objects, and renders only the core layout. Off decodes the full element.
- Hearth renders the objects to the speaker layout together with the channels.

**The Media page** shows these cards for an AC-4 item:

- Stream: the bitstream version, the frame rate, the sync frames and CRC failures, the bit rate, the I-frames, the splices and the substreams
- the presentations and the substream groups
- Immersive, if the stream has A-JOC
- the metadata of the default presentation: the dialogue level, the loudness, the dynamic range, the dialogue enhancement and the downmix.

**Seeks and gapless playback.** For a seek, the decoder starts at an I-frame that is 6,144 samples or more before the position. It discards the audio before the position. If two items have the same sample rate and speaker layout, the output stays open between them. An AC-4 item can also follow an E-AC-3 item in this way.

Hearth removes the delay of the AC-4 decoder at the start of an item, and plays the samples that the decoder holds at its end. Thus there is no gap between two AC-4 items. The delay is 1,313 samples at frame rate index 13 (27 ms at 48 kHz). In a network group, the PCM keeps the delay, because the sinks that decode the stream also keep it.

**On a network group,** a Hearth sink gets the stream as IEC 61937 bursts, and an ordinary Sendspin player gets PCM. If the next item goes to the members in a different form, the group starts again with a gap.

A Hearth sink gets an AC-4 item as IEC 61937-14 bursts only if it lists `ac4`:

| Board | AC-4 limit |
|---|---|
| ESP32-P4 | 5.1.4, or 7 objects |
| ESP32-S3 with the 64 KB data cache | 2.0, 25 frames a second, no objects |

The released images for these two boards have the AC-4 decoder. If a sink does not list `ac4`, Hearth sends PCM to it. If it also does not accept PCM, it gets nothing for the item.

A sink also gets no bursts if you select a presentation that is not the default of the stream. Hearth then decodes the presentation, and only the members that accept PCM play it.

### What a network sink gets

A Hearth sink cannot always take a stream as it is, for example because it has too many channels. Hearth then sends PCM at the layout of the sink. The group editor shows what each member gets, and why.

**ESP32-C6.** Its buffer contains less than a fifth of a second of PCM, and Hearth sends the PCM in units of 10 ms. On a busy WiFi network, the audio can stop for a short time, and the group editor tells you.

For such a board, set **Audio decoded here** to Opus on the Decoder tab of its page. Opus is lossy, but uses a twelfth of the data. The change applies the next time that the group plays. Hearth keeps the setting with the pairing of the board. Only a board that decodes Opus has this control, and the C6 does.

**Objects.** A sink can give the number of objects that it can place (`max_objects`). If an item has more, Hearth places the objects and sends PCM at the layout of the sink. For AC-4, Hearth reads the number of objects from the first I-frame, without the LFE. An AC-4 presentation with objects only has no channels for the sink to use, and thus the limit always applies. If the presentation also has channels, the sink plays them as the bed, the same as for E-AC-3.

### Languages

The window has English, German, Spanish, French, Arabic, Hebrew and Yiddish. Select one in Settings. The language changes the words of each page, the typeface and the direction of the layout (Arabic, Hebrew and Yiddish go from right to left).

The catalogues are `apps/hearth/ui/assets/translations/hearth_<code>.ts`. Each has all 1215 strings of the window, with a translation for each one. If a catalogue does not have a string, Qt shows it in English. The English file, `hearth_en.ts`, contains only the messages with a count (see below).

![Hearth's Karaoke page in German](screenshots/karaoke-de.png)

*The Karaoke page in German, 6.3 s into the duet example: `ICLFORGE_GUI_LOCALE=de hearth --smoke-shot de.png --page karaoke --open examples/karaoke/leave-her-johnny/leave-her-johnny.ac3 --seek 6300`. The lyrics and the file name come from the file. The picture is older than the other translations, and thus the page names in its header are English.*

![Hearth's Karaoke page in Arabic, mirrored](screenshots/karaoke-ar.png)

*The same page in Arabic (`ICLFORGE_GUI_LOCALE=ar`), with a mirrored layout and the Noto Sans Arabic typeface, which is included. The two pictures are of 2026-10-12, before the page had its Microphone card.*

**A machine made the translations, and no speaker of the six languages read them.** Settings tells you this below the language control. The Forge GUI and Crucible do the same.

The translations use the same words as those two apps for the terms that they share. The glossary is on the [languages page of Crucible](../crucible/localisation.md). The forms of address are also the same: *Sie* in German, *tú* in Spanish, *vous* in French, the masculine singular imperative in Arabic, the plural in Hebrew, and *איר* in Yiddish.

These names are not translated: Hearth, Sendspin, ICL Forge, Dolby, Atmos, AC-3, E-AC-3, AC-4, JOC, PCM, Opus, IEC 61937, MP4, Matroska, MPEG-TS, mDNS and WiFi.

A speaker of each language must examine these terms:

<!-- ste-off -->

| Term | de | es | fr | ar | he | yi |
|---|---|---|---|---|---|---|
| lyrics | Liedtext | letra | paroles | الكلمات | מילות השיר | ווערטער |
| vocals | Gesang | voces | voix | الأصوات الغنائية | שירה | געזאַנג |
| melody guide | Leitmelodie | melodía guía | mélodie guide | اللحن الإرشادي | מנגינת הנחיה | גיד־מעלאָדיע |
| aware, capable | Karaoke-fähig, Karaoke-tauglich | consciente, capaz | aware, capable | واعٍ، قادر | מודע, בעל יכולת | באַוווּסט, פֿעיִק |
| time the lyrics | synchronisieren | sincronizar | synchroniser | مزامنة | סנכרון | סינכראָניזירן |
| stamp (a line's time) | setzen | marcar | horodater | حدّد الزمن | קבעו | שטעלט |
| singer | Stimme | cantante | chanteur | المغنّي | זמר | זינגער |
| queue | Warteschlange | cola | file d'attente | قائمة الانتظار | תור | ריי |
| speakers (surround) | Surround-Lautsprecher | altavoces envolventes | haut-parleurs surround | مكبرات الصوت المحيطية | רמקולים היקפיים | סראַונד־הילכערס |
| sink (a Hearth sink, any Sendspin player) | Wiedergabegerät | reproductor | lecteur | مشغّل | נגן | שפּילער |
| pair, pairing | koppeln, Kopplung | emparejar, emparejamiento | appairer, appairage | إقران | צימוד | פּאָרן, פּאָרונג |
| passthrough | Passthrough | paso directo | transmission directe | تمرير مباشر | מעבר ישיר | דורכלאָז |
| bitstream | Bitstream | flujo de bits | bitstream | تدفّق بتّات | זרם סיביות | ביטסטרים |
| burst (an IEC 61937 burst) | Burst | burst | burst | دفعة | פרץ | בורסט |
| take (a recording of your singing) | Aufnahme | toma | prise | تسجيل | הקלטה | אויפֿנאַמע |
| pitch (how near the tune) | Tonhöhe | afinación | justesse | طبقة الصوت | גובה צליל | טאָן־הייך |

<!-- ste-on -->

These points are open:

- In German, *fähig* and *tauglich* are the words of the Forge GUI for aware and capable. A German speaker can possibly read them the opposite way.
- In French, *aware* stays in English.
- Yiddish has two words for a loudspeaker in the three apps. *הילכערס* is the word that Crucible uses.
- No language has one word for "stamp", which gives a line its time.
- The Karaoke page calls a sink a *player*, and the newer pages do the same. Thus a Hearth sink and a Sendspin player have the same word, with a different name before it.
- *Close* in Hebrew is *סגירה* here and in the Forge GUI, but *סגור* in Crucible.
- *Speakers* in Yiddish is *הילכער* here. The wizard of the Forge GUI has *רעדער*, which is also the plural of *ראָד* (a wheel).

**A string with a count is a plural message.** The languages have different plural forms. Arabic has six (none, one, two, 3 to 10, 11 to 99, and 100 or more). French uses the singular for 0 and 1. The other languages have one form for 1 and one for all other numbers.

Qt gives Hebrew and Yiddish no other forms, and thus the Hebrew text cannot show the difference between two and *many*. For this reason, use the plural function of Qt for a count:

```qml
text: qsTr("%n items", "", queue.length)
```

In C++, use `QObject::tr("%n bursts", "", n)`. These rules apply:

- `hearth_lupdate` writes one `<numerusform>` for each form of the language. A translator must fill all of them.
- If a message has two counts, one is `%n` and the other is an ordinary `%1`.
- **English also needs its forms,** because the source contains only one. They are in `hearth_en.ts`, which `hearth_lupdate` updates (the `PLURALS_TS_FILE` of Qt). `main.cpp` installs it below the selected language. Write the two English forms yourself.

**To add a string:**

1. Run `hearth_lupdate`. It adds the string to the six catalogues as an empty `type="unfinished"` entry. If a different page has the same source string, it copies that translation, also as `unfinished`.
2. Write the translation in Qt Linguist or in a text editor.
3. Remove the `type` attribute when the translation is ready to release.
4. Run `hearth_lupdate` again and commit the files. CI runs the same target and fails if it changes a file.

**What makes the tests fail.** The `[hearth][translations]` tests in `apps/crucible/ui/tests/test_translations.cpp` read the six files. They fail for each of these:

- an entry that is unfinished, `vanished` or `obsolete`
- an empty translation, or an empty plural form
- a placeholder (`%1` to `%9`, `%n`) that is missing or added
- a missing name from the list above
- a string that is not in all the languages
- a plural message that is missing or unfinished in `hearth_en.ts`.

Thus, if you add or change a `qsTr()` string, write the six translations and the English plural forms in the same pull request. The [languages page of Crucible](../crucible/localisation.md#what-the-gate-checks) has the same rules.

### Diagnostics

Settings > Diagnostics has three buttons. Each one gives the same text report. The report lists the outputs that Hearth opened, the items that it played, the sinks that it found and paired, and each error.

| Button | Function |
|---|---|
| **Save diagnostics…** | Writes the report to a file |
| **View live…** | Shows the report in a window that updates two times a second |
| **Copy diagnostics** | Puts the report on the clipboard |

The report does not contain pairing keys, codes or file paths. Hearth does not send it to a server.

You can also read the report at `http://127.0.0.1:<port>/diagnostics`. To do this, set `ICLFORGE_HEARTH_DIAGNOSTICS_PORT` to a port number before you start Hearth. Only this computer can connect to that address. The function is off if the variable is not set, or if the port is not available. On Windows, each line of the report also goes to the debugger output (`OutputDebugString`), and you can read it with DebugView.

**Let a Tracy profiler connect** is for a performance problem. It applies until Hearth closes. See [Profiling with Tracy](../profiling.md).

### Command line

`hearth` accepts files and options. You do not need them for usual operation. They open files at the start, and make screenshots without a person at the computer.

| Option | What it does |
|---|---|
| `<file>` | Opens the file: `hearth song.ac3`. It goes after the items of the queue and starts. If you give more than one file, the first one starts. |
| `--` | Ends the options. All that follows is a file. Thus `hearth -- --page` opens a file with the name `--page`. |
| `--open <file>` | Opens a file. Use this form in a script, because Hearth cannot read it as an option. Give it one time for each file. |
| `--seek <ms>` | Starts the first file at that position and pauses it there. It plays a short sound at the output. It needs a file. |
| `--page <name>` | Opens a page: `play`, `media`, `speakers`, `decoder`, `network`, `settings` or `karaoke`. It can also open a dialog or a view (see below). |
| `--sing <file.wav>` | Captures a performance, with the file in place of the microphone (see below) |
| `--finish-singing` | With `--sing`: ends the performance at the `--seek` position, the same as **Turn off**. The Microphone card then shows its **Last performance**. |
| `--decoder-format <eac3\|ac4>` | The tab that the Decoder page opens |
| `--open-output-picker` | Opens the output picker |
| `--size <width>x<height>` | The size of the window in pixels, for example `--size 1280x1400`. The window cannot be taller than the screen. |
| `--setting <key>=<value>` | Sets a setting for a capture only (see below) |
| `--smoke-shot <png>` | Saves a picture of the window to a PNG file and stops, **with network discovery off**. Use this in a script, because there is no firewall prompt and no sink in the picture. |
| `--shot <png>` | The same with network discovery on. Windows then asks for a firewall rule, and a person must answer it. |

A file that you give waits at its start, and does not play, in these conditions: the first run, `--seek`, `--shot` and `--smoke-shot`.

`--page` also accepts these names:

| Name | What opens |
|---|---|
| `firstrun`, `shortcuts`, `about`, `licences` | That dialog above the Play page |
| `singer` | The Karaoke page with the singer view. A capture shows it at the size of the window. |
| `timing` | The Karaoke page with the timing window, when a file is loaded |

`--setting` accepts these keys, among others. Give it one time for each setting. It operates only with `--smoke-shot` or `--shot`, and thus it does not change your settings:

| Key | Setting |
|---|---|
| `microphone/takesFolder=<folder>` | The folder for the takes |
| `appearance/textScale=150` | The text size |
| `window/geometry=100,100,1100,700` | The position and the size of the window |

**`--sing`.** The first file plays from its start to the `--seek` position in real time, with the Microphone card on. The picture then shows the pitch ribbon, the marks below the lines and the score. The recording follows the song as the output plays it, and thus the delay of the output has no effect.

**This option does not open a microphone and plays no sound.** The song goes to an output that is silent (the window calls it "Speakers"). Thus the capture operates on a computer without a sound device. The headphones question has the answer yes. The option needs `--smoke-shot` or `--shot`, a file, `--seek`, and `--page karaoke` or `--page singer`. Without them, Hearth does not use it, and the log tells you which one is missing.

On Windows, the installer of Hearth sets `.ac3` and `.ec3` files to open in Hearth. On Linux, the launcher runs `hearth %F`.

**Only one Hearth plays.** If Hearth is already open for the same account, a new start gives it the files and the `--page`. The open window puts the files after its queue, starts the first one and comes to the front. The second process then stops. On Windows, the taskbar button possibly flashes and the window does not come to the front.

This uses a local socket (a named pipe on Windows) that only the same account can open. A start operates on its own in these conditions:

- It has no file.
- It has `--seek`, `--shot` or `--smoke-shot`.
- The open Hearth does not answer.

**Captures.** A capture has its own temporary settings. It does not read or change your queue, devices or pairings. It shows the first-run dialog only with `--page firstrun`. The Microphone card shows a folder that belongs to no person (`C:/Users/you/Documents/Hearth takes` on Windows). Thus the picture does not contain the name of your account.

| Exit code | Meaning |
|---|---|
| `0` | The picture is saved |
| `2` | The picture could not be saved |
| `3` | An `--open` file did not load or did not come to its `--seek` position in fifteen seconds. With `--sing`, the time to play the song is added. |
| `3` with `--sing` | The file is not a WAV file, or the song has no melody for the score. The picture is saved. |

```sh
QT_QPA_PLATFORM=offscreen QT_QPA_FONTDIR=C:\Windows\Fonts \
  hearth --smoke-shot karaoke.png --page karaoke \
         --open examples/karaoke/auld-lang-syne/auld-lang-syne.ac3 --seek 5000
```

With `QT_QPA_PLATFORM=offscreen`, no window appears. `QT_QPA_FONTDIR` gives the fonts for that platform. Without it, the text is boxes. The capture also finds the lyrics file adjacent to the item. `ICLFORGE_GUI_LOCALE=de` (or `fr`, `es`, `ar`, `he`, `yi`) sets the language of the picture only.

## ESP32 sinks

`hearth_sink` uses Improv Wi-Fi for the first network setup. It uses Sendspin to pair with a server and to play in a group. It decodes AC-3, E-AC-3 and Atmos objects for its speaker layout. The ESP32-C6 build plays stereo only.

Boards with an ESP32-S3, and an ESP32-C6 together with an ESP32-S3, played AC-3 and E-AC-3 in Sendspin groups. Each test was ten minutes without an underrun. No DAC was connected to the boards. For the tests, see the [S3 sink guide](sink-esp32-s3.md) and the [C6 sink guide](sink-esp32-c6.md).

Each release from v0.11.0-beta.1 has sink firmware for the ESP32-S3, the ESP32-C6 and the ESP32-P4. The P4 has one image for each of its two silicon generations, and the newer one can have a screen. [Sink firmware](sink-firmware.md) tells you how to install an image and how to update a board through its network.

**AC-4 on the sinks.** The released images for the ESP32-P4 and the ESP32-S3 have the AC-4 decoder and list `ac4`. In your own build, add `sdkconfig.ac4`.

| Board | AC-4 in real time | What it tells the server |
|---|---|---|
| ESP32-P4 at 360 MHz | 2.0, 5.1, 5.1.4, and 7 objects | 10 channels and 7 objects ([AC-4 from a server, on the P4](../platforms/bare-metal/esp32-p4.md#ac-4-from-a-server)) |
| ESP32-S3 with the 64 KB data cache | 2.0 | 2 channels and 25 frames a second ([on the S3](../platforms/bare-metal/esp32-s3.md#ac-4-from-a-server)) |
| ESP32-C6 | No. There is not sufficient memory for the decoder and Wi-Fi together. | It gets PCM |

An ESP32-P4 also places the objects of a presentation ([Objects](../platforms/bare-metal/esp32-p4.md#objects)). An ESP32-S3 does not decode them. If a stream is above the limits of a sink, the desktop player decodes it and sends PCM.

**TrueHD on the sinks.** The images for the ESP32-P4 and the ESP32-S3 list `truehd`. A P4 gives a limit of 6 channels, and an S3 a limit of 2. The server sends the presentation that fits, or PCM. The S3 does not decode 5.1 in real time ([on the S3](../platforms/bare-metal/esp32-s3.md#truehd)). The C6 has no memory for the decoder, and gets PCM.

## Where it runs

| Target | What runs there | Tests |
|---|---|---|
| [ESP32-S3](../platforms/bare-metal/esp32-s3.md) | `hearth_sink`, a Sendspin sink ([setup guide](sink-esp32-s3.md)), and `i2s_player`, which plays a fixed test stream again and again | Two boards played in a Wi-Fi group for ten minutes without an underrun. All the decode tests run in real time on a board. In CI, the sink pairs and plays in QEMU. |
| [ESP32-P4](../platforms/bare-metal/esp32-p4.md) | The AC-3, E-AC-3 and [AC-4](../platforms/bare-metal/esp32-p4.md#ac-4) decoders, and `hearth_sink`. The board uses its ESP32-C6 for Wi-Fi ([firmware image](sink-firmware.md#which-image)). | All the AC-3 and E-AC-3 decode tests run in real time on a board at 360 MHz. CI builds the firmware. |
| [ESP32-C3](../platforms/bare-metal/esp32-c3.md) | The fixed-point decoder | Correct in `qemu-riscv32`. There is no recorded test on a board. |
| [ESP32-C6](../platforms/bare-metal/esp32-c6.md) | The fixed-point decoder and `hearth_sink`, stereo only | All the decode tests run on a board. A stereo group with an ESP32-S3 played for ten minutes without an underrun ([setup guide](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md#on-the-esp32-c6)). CI builds the 4 MB and 16 MB versions, but cannot run them, because QEMU does not have this part. |
| [ESPHome](../platforms/bare-metal/esphome.md) | An external component with the decoder of the ESP32 parts | It plays AC-3 and E-AC-3 through the media player of ESPHome. On one ESP32-C6 board, stereo files played. 5.1 and Atmos files are too slow for that chip. For the ESP32-S3 it compiles, but there is no recorded play. |
| Windows, Linux and macOS | `hearth` (Qt 6.8 or later), and the development tools `hearth-testsink`, `hearth-testserver` and `hearth-render` | CI builds the window on the three platforms, and runs the engine and Sendspin tests. Each AC-4 test stream that the decoder accepts gives the same samples in the engine as in the library. |
| Windows, Linux and macOS | [hearth-player](player.md), a Sendspin sink with no window. It plays each format that Hearth sends to a speaker layout, and shows the words of a karaoke item in the terminal. | In CI, tests on each platform play each format to a model of a sound device. |
| A web browser | [The player page](web-player.md), which plays PCM to 7.1 in a group | CI plays to the page in Chromium. There is no recorded run on a phone, or in Safari or Firefox. |
| Android TV | [Hearth for Android](android.md), a Sendspin sink that sends AC-3, E-AC-3 and TrueHD to the receiver on its HDMI output. It decodes what the receiver does not accept. | From the test server, an NVIDIA Shield TV (2019) and an Onkyo TX-RZ740 played AC-3 5.1 and E-AC-3 5.1. Each test was two minutes without an underrun. There is no run of the decode on a TV box. CI builds a debug APK and runs its tests on an emulator. |

The passthrough of the desktop player uses the same code as `forge play`. With that command, a Raspberry Pi 4B played AC-3, E-AC-3 and signed Atmos to a receiver without an underrun ([Raspberry Pi passthrough](../platforms/raspberry-pi.md#live-hdmi-passthrough-to-a-real-receiver)). For the tests of the window, see [Passthrough to a receiver](#passthrough-to-a-receiver).

## Hearth for Android

Hearth for Android is a Sendspin sink for Android TV. It pairs with the desktop player and sends the stream that it gets to the AV receiver on its HDMI output. If the receiver does not accept the format, the app decodes the stream. It also shows the lyrics of a karaoke item in time. Each release from v0.13.0-beta.1 has its APK. For the build, the pairing, the screens and the tests, see [Hearth for Android](android.md).

## What it does not do

- **Send AC-4 to an ESP32-C6.** This board has no AC-4 decoder, and gets PCM. The P4 and the S3 get the stream (see [ESP32 sinks](#esp32-sinks)).
- **Download lyrics, or find their times from the audio.** Hearth reads lyrics files, and you can set the times yourself ([Timing the lyrics](#timing-the-lyrics)).
- **Play to a group immediately after the start.** Hearth starts its network after the window opens. If you click play before the group is ready, Hearth waits a maximum of 15 seconds for it, and then plays. If the group is not ready after that time, Hearth gives the reason. It does not play on this computer in place of the group.
- **Send AC-4 or MLP to a receiver as a bitstream.** Hearth decodes them (see [Passthrough to a receiver](#passthrough-to-a-receiver)).
- **See a new state of the output that plays PCM now.** Hearth sees automatically that you set a receiver to on or connect an output, but it does not ask an output that it holds. Stop the playback, and Hearth reads the output again. With ALSA, it sees a new sound card only when you open the output picker.

## Where to go next

- [Using the desktop player](desktop-player.md): the window, page by page, with pictures
- [Hearth for Android](android.md): the sink for Android TV
- [hearth-player](player.md): a computer as a sink, with no window
- [Karaoke](../karaoke/index.md): how to play, time, sing and make karaoke streams
- [An ESP32-S3 sink](sink-esp32-s3.md): build, flash, configure and pair a board
- [An ESP32-C6 sink](sink-esp32-c6.md): the stereo player for a part with no PSRAM
- [An ESP32-P4 sink](sink-esp32-p4.md): the most capable board, its two images, and the lyric screen
- [Speaker levels, distances and the test tone](sink-speakers.md): what a sink does to each speaker, and how to find which speaker an output uses
- [Play in a web browser](web-player.md): use a phone, a tablet or a different computer as a player
- [Sink firmware](sink-firmware.md): install an image, update a board and go back to an older image, or [install from the browser](sink-installer.md)
- [Choosing the speaker layout of a sink](sink-layouts.md): which layouts a board accepts, and why
- [ESP32-S3](../platforms/bare-metal/esp32-s3.md): the time and memory measurements of the decoder
- [AC-4](../concepts/ac4.md) and [AC-4 decoding and encoding](../library/ac4.md): the format and the decoder of the library
- [The design record](design/player-appliance.md): decisions and implementation status
- [Hearth QML feature coverage](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/hearth/ui/tests/FEATURE_COVERAGE.md): what the QML tests include
- [Roadmap](../roadmap.md): planned work
