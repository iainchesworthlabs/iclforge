# Karaoke

A karaoke stream is an AC-3 programme whose channels are **parts** and not speakers: the backing music, a guide melody, and one or two vocals. ETSI TS 102 366 Annex C defines it for AC-3. E-AC-3 has the same service type, and iclforge reproduces it in the same way ([E-AC-3 and AC-4](#e-ac-3-and-ac-4)). You can use karaoke in three places:

| You want to | Use |
|---|---|
| **Play** a stream, select the vocals, and sing with its words | [Hearth](#play-it-in-hearth) |
| **Make** a stream from a backing, a guide melody and one or two vocals | [The Forge GUI](#make-one-in-the-forge-gui) |
| Encode, probe and decode a stream in a script | [`forge`](#from-the-command-line) |

There is no separate karaoke program. Hearth has a Karaoke page, and the Forge GUI has Karaoke in its Controls switch.

## Try it

[`examples/karaoke/auld-lang-syne/`](https://github.com/iainchesworthlabs/iclforge/tree/main/examples/karaoke/auld-lang-syne) has a karaoke stream and all its parts. It is one verse of "Auld Lang Syne" (16.5 s), which a script makes. It is not a recording.

- **The parts** are WAV files: a stereo backing, a melody guide and two vocals. A Forge GUI project opens them in the Karaoke flow. Open the project and go to **Hear** to listen to the stream as coded, aware and capable. You can change a part or a level, and use **Save** to encode the stream again.
- **The stream and its words** are `auld-lang-syne.ac3` and `auld-lang-syne.lrc`. Open the stream in Hearth, and the words follow the song, one syllable at a time.

The README of the example gives each step, and the `forge encode` command for the same stream.

[`examples/karaoke/leave-her-johnny/`](https://github.com/iainchesworthlabs/iclforge/tree/main/examples/karaoke/leave-her-johnny) is an example of a **duet**. It is one verse of a traditional shanty (19.2 s). The two singers have *different* lines, and each is silent while the other sings. Thus "V1 only", "V2 only" and "both" sound different. Its project gives the names of the four parts, and the Karaoke flow and `forge project` find the layout.

## What a karaoke stream is

A karaoke stream is a main service with `bsmod` 7 and a coding mode above 1/0. L and R contain the backing. The channel of the centre contains a **guide melody** (M). The channels of the surrounds contain **one or two vocals** (V1 and V2):

| Mode | Parts, in coded order |
|---|---|
| 3/0 | L M R |
| 2/1 | L R V1 |
| 3/1 | L M R V1 |
| 2/2 | L R V1 V2 |
| 3/2 | L M R V1 V2 |

A player without karaoke functions plays the channels as coded, and thus the vocals come from the surround speakers. Annex C defines two types of decoder that do better:

- A **karaoke-aware** decoder (Table C.2.2) plays L, C and R. The melody guide is in the centre, and the vocals are in the mix at the surround level of the stream.
- A **karaoke-capable** decoder (Table C.2.3) also lets the listener select the vocals: none, V1, V2 or both. With none, you hear the backing and the guide melody, and sing the vocals yourself. Annex C also lets this decoder change the level of each part, and the decoder of iclforge does this.

### E-AC-3 and AC-4

**E-AC-3** has the same service type. Its `bsmod` is in the `infomdat` group (Annex E, Table E1.2), and Annex G (Table G.2) gives a karaoke service type to the E-AC-3 descriptor. Annex E does not define a reproduction.

iclforge reproduces such a stream in the same way as an AC-3 stream, and the decoder of Dolby does the same ([How it is checked](#how-it-is-checked)). The programme must be one independent substream with no object layer. A programme with a dependent substream or an object layer plays as coded, because Annex C has no vocals for it.

The levels come from the Lo/Ro mixing group of the stream (`lorocmixlev` and `lorosurmixlev`). If the stream does not have the group, they are -3 dB each. `forge eac3-encode` writes the group if `bsmod` is 7 and the layout has a centre or a surround. A player without the reproduction plays the vocals from the surround speakers.

**AC-4** has no karaoke mode, because its specification has no `bsmod` value for it. `forge` ignores the karaoke option on an AC-4 stream, with a warning. iclforge does not put karaoke into the presentations or the objects of AC-4.

## Play it in Hearth

Open a karaoke stream in Hearth and select the **Karaoke** page (`Ctrl+7`). The stream can be an `.ac3` or `.ec3` file, or an AC-3 or E-AC-3 track in an MP4, Matroska or MPEG-TS file.

![Hearth's Karaoke page: the stream, its reproduction, the words, and what each speaker plays](screenshots/hearth-karaoke-page.png)

*The "Auld Lang Syne" example, stopped at 1.8 s. The current word is partly full. `hearth --smoke-shot karaoke.png --page karaoke --open examples/karaoke/auld-lang-syne/auld-lang-syne.ac3 --seek 1800` ([command line of Hearth](../hearth/index.md#command-line)). The picture is of 2026-10-12, before the page had its [Microphone card](#sing-into-a-microphone). That card is now the first one in the right column.*

**Reproduction** sets what the decoder does. Hearth keeps your selection:

| Choice | What you hear |
|---|---|
| **As coded** | The channels as they are in the stream. The vocals come from the surround speakers. |
| **Aware** (the default) | L, C and R, with the vocals at the level of the stream. On two speakers, this is the usual Lo/Ro fold, which Annex C says is the same. |
| **Capable** | The same, with **Vocals** set to None, V1, V2 or Both. One vocal plays in the centre with the melody. With Both, V1 is on the left and V2 on the right. Thus a stream with V1 only plays it on the left. A **level** for the melody and for each vocal goes from 24 dB below the table (off) to 12 dB above it. |

The levels are for the capable decoder only, and 0 dB is the level in the table. Hearth keeps them. If you increase the level of a part by much, the others decrease a little, and thus no speaker goes above full scale. **Reset levels** sets the three to 0 dB. A part at the minimum is off, and the page shows it as muted. You cannot change the level of a vocal that does not play.

The page shows which part each speaker plays. It tells you when your selection does not apply:

| Condition | What occurs |
|---|---|
| The stream is **not karaoke**, is AC-4, or is E-AC-3 with a dependent substream or an object layer | It plays as coded, and the page tells you why |
| The stream goes to a receiver as a **bitstream** | This occurs only with **As coded** and a passthrough output. The receiver decodes the stream, and V1 and V2 come from its surround speakers if it is not karaoke-capable. With **Aware** or **Capable**, Hearth decodes the stream and sends PCM. The page has a button to select a different output. |
| The output is a **network group** | If a sink has the karaoke settings, the codec and sufficient channels, it gets the stream and your selection, and decodes it. If not (for example, an ESP32-C6 decodes two channels), it gets PCM with the reproduction. All the members play the same reproduction, at the same levels ([Hearth](../hearth/index.md#karaoke)). |
| The stereo fold is **Lt/Rt** | Annex C has no reproduction for it. The page has a button to use Lo/Ro. |

## Lyrics

Hearth shows the words from a file with the same name as the stream, in the same folder. For `Auld Lang Syne.ac3`, this is `Auld Lang Syne.lrc`. The extension can have capital or small letters. Hearth looks for these files in sequence:

1. an **LRC** file, `.lrc`
2. a **SubRip** file, `.srt` ([below](#subrip))
3. an **Advanced SubStation Alpha** file, `.ass` ([below](#advanced-substation-alpha))
4. a **MIDI karaoke** file, `.kar` ([below](#midi-karaoke)).

### The file

LRC is an informal format. Hearth reads this form:

```text
[ti:Auld Lang Syne]
[ar:Traditional]
[offset:0]
[00:12.00]<00:12.00>Should <00:12.60>auld <00:13.10>acquaintance <00:14.20>be <00:14.60>forgot,
[00:16.00]And never brought to mind?
```

| Part | Meaning |
|---|---|
| `[mm:ss.xx]` | A line, and the time when it shows. `.xx` is hundredths, `.x` is tenths and `.xxx` is milliseconds. A text with more than one tag shows at each of those times (a chorus). |
| `<mm:ss.xx>` before a word | The time when the word starts. The word ends at the tag of the next word, and the last word ends at the next line. |
| `[offset:+/-ms]` | Moves all the times. With a positive value, the lyrics show earlier. |
| `[ti:]` `[ar:]` `[al:]` `[by:]` `[length:mm:ss]` | Data for display |
| `V1:` `V2:` `V1+V2:` at the start of a line | A **duet**: which vocal sings the line (see below). Hearth does not show it as text. |
| `[v1:name]` `[v2:name]` | The names of the two singers |

The text is **UTF-8**, or UTF-16 with a byte-order mark. Hearth does not show a file with a different encoding, and the page tells you so. The playback continues.

### A duet

The lines of a duet can show which vocal sings them:

```text
[v1:Shantyman]
[v2:Crew]
[00:12.00]V1: Oh, the times are hard and the wages low
[00:16.00]V2: Leave her, Johnny, leave her
[00:20.00]V1+V2: It's time for us to leave her
```

The marker comes immediately after the time, and before the first `<mm:ss.xx>` tag. It can have capital or small letters, with spaces around the `+` and after the colon. A line without a marker is for no specified singer. A file without times can also have the markers. The timing window of Hearth sets the singer of each line and the two names, and saves them in the file ([Timing the lyrics](../hearth/index.md#timing-the-lyrics)).

If a file has markers, the Karaoke page has two name fields. Hearth uses a name that you type first, then the names in the file, and then "V1" and "V2". It does not keep a typed name after you close it.

Each line shows its singer in three ways: the **name** above it, the **position** and the **colour**. The lines of the second singer have an indent. On a karaoke stream, the name also has one of these words:

| Word | Meaning |
|---|---|
| **guide** | The vocal that plays sings this line |
| **you** | The vocal for this line does not play, and thus you sing it |
| **shared** | The line is for the two singers, but only one of them plays |

A sentence below the names tells you the same for the full file: "The vocal of Shantyman plays: you sing the lines of Crew." It changes with the vocals that you select in Capable.

![Hearth's Karaoke page for the duet example: each line is tagged with who sings it and whether the playing vocal guides it](screenshots/hearth-karaoke-duet.png)

*"Leave Her, Johnny" at 6.3 s. The line of the crew has an indent and the word **guide**, because the two vocals play. `hearth --smoke-shot duet.png --page karaoke --open examples/karaoke/leave-her-johnny/leave-her-johnny.ac3 --seek 6300`. The picture is of 2026-10-12.*

### SubRip

Subtitle tools write `.srt` files:

```text
1
00:00:12,000 --> 00:00:15,500
Should auld acquaintance
be forgot

2
00:00:20,250 --> 00:00:22,000
And never brought to mind?
```

Each cue is a line, and ends at the end time of the cue. Thus there can be a time between two cues with no line, which an LRC file cannot show. A SubRip file has no words with times, and thus the full line is emphasised. Hearth reads the file as follows:

- It joins the text lines of a cue with a space.
- It ignores styles (`<i>`, `<b>`, `<font ...>`), `{...}` blocks, and a position after the end time.
- It does not need the number above a cue. It accepts `.` in place of `,` in a time, and sorts the cues by time.
- The encoding is UTF-8, or UTF-16 with a byte-order mark.

### Advanced SubStation Alpha

Karaoke subtitle tools write `.ass` scripts. Their karaoke tags give the **times of the words**:

```text
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:12.00,0:00:15.50,Default,,0,0,0,,{\k50}Should {\k30}auld {\k80}acquaint{\k20}ance
```

Each `Dialogue:` event is a line, from its start to its end. Each `{\k50}` starts a **syllable** that lasts for that number of hundredths of a second. `\kf`, `\K` and `\ko` have the same function. The fill moves one syllable at a time.

Hearth ignores the other override tags (`{\an8}`, `{\pos(...)}`), the fonts, colours and positions, an event that draws (`{\p1}`), and a `Comment:`. `\N` is a space. The columns come from the `Format:` line of the script, or have the v4+ sequence if there is none. An event without karaoke tags is a line without word times.

Hearth uses two columns for their meaning:

- **The singer.** If the lines with karaoke tags have exactly two different **actors** (the `Name` column), these are the two singers. The first one to appear is the first vocal, and Hearth shows their names. If not, but the lines have exactly two different **styles**, the styles give the two singers, without names. With one, three or none, no line has a singer. The [duet view](#a-duet) uses this data.
- **The line, when there is more than one at the same time.** A line on two layers (an outline and a fill) is one line. Lines in different styles can have the same start and end. Hearth then reads the line with karaoke tags, and not a translation or a romanisation in a different style. If none has karaoke tags, it reads the most frequent style of the file.
- **Lines of one style at the same time.** Hearth reads all of them. A line with a different end time is a separate line.

**Scripts from the karaoke templater of Aegisub.** The templater keeps the initial karaoke as a `Comment:` event with the Effect `karaoke`. It writes the visual effects as `Dialogue:` events with the Effect `fx`. If a script has a line with `karaoke` in its Effect, Hearth reads those lines, also in a comment, and ignores the `fx` lines. It never reads the definitions of the templater (a comment whose Effect starts with `template`, `code` or `mixin`).

### MIDI karaoke

A `.kar` file is a Standard MIDI File that has syllables as meta events. Hearth reads the words only, and does not play the music:

- **The words** come from the track with the name `Words`. If there is none, they come from the Lyric events, and then from the Text events.
- **The title and the artist** are the first and the second `@T` line. The other `@` lines (`@K`, `@L`, `@I`, `@V`) are not words.
- **A new line** starts at a `/`, at a backslash (a new verse) or at a line end in the text. A line ends when the next one starts.
- **Each syllable** has its own start time, from its tick and the **tempo map** of the file. The tempo changes of all the tracks apply. A space at the start of a syllable starts a new word.
- **A file with SMPTE frames** has ticks of a fixed length, and its tempo events have no effect. Hearth reads the four rates of the format: 24, 25, 29.97 and 30 frames a second.

If a file has no words, is not complete, or has a different SMPTE rate, Hearth tells you so.

**Encoding.** A MIDI file does not give its encoding, and Hearth reads it as UTF-8. Plain ASCII is also UTF-8, and most files are ASCII. Hearth refuses a file with accented letters in Latin-1, or Hebrew in Windows-1255, and shows the reason. To convert it, use `forge encode ... lyrics=<file> lyrics-encoding=<page>` ([`lyrics-encoding=`](../forge/cli/commands.md#lyrics-beside-the-stream-lyrics)). Only the title, the artist and the words must be correct, and not the other `@` lines.

### What is shown

- **A file with times for words:** a word that is **complete** has the accent colour, and a **subsequent** word is muted. The **current** word is underlined and fills with the accent colour from left to right.
- **A file with times for lines only:** the full current line is emphasised. Hearth does not invent times for words.
- **A file with no times:** the page shows all the text, and does not follow the song.
- **No file:** the page shows the name that it looks for.

The words follow the sound that you *hear*, which is the clock of the output less the delay of its path. Thus they stay with the sound on a Bluetooth speaker or a receiver with a long delay.

The words show on the Karaoke page, in full screen ([the singer view](#the-singer-view)) and on the Play page. There, an item with lyrics or a CD+G picture has a **Lyrics** card. In a window of 1,580 pixels or more, it is adjacent to the queue. In a narrower one, it is at the top of the monitor column. Other items have no card.

![Hearth's Play page for a karaoke stream: the queue, and a Lyrics card above what is playing](screenshots/hearth-play-lyrics.png)

*The Play page at its default size, 1.8 s into the example. `hearth --smoke-shot play.png --page play --open examples/karaoke/auld-lang-syne/auld-lang-syne.ac3 --seek 1800`.*

### A CD+G disc

A **`.cdg` file with the same name** contains the pictures of a karaoke disc. It is one half of an "MP3+G" pair: `Song.mp3` and `Song.cdg`. If there is **no lyrics file**, Hearth shows this picture in place of the words. It keeps the proportions of the disc (300 by 216), and enlarges the picture in full steps to keep small type sharp. The picture follows the sound that you *hear*, and the lyric delay applies.

The words of a disc are **a part of the picture**. Hearth does not read them as text. Thus there is no fill, no current line, and no text to copy, and the page tells you so.

**If there is also a lyrics file,** Hearth shows the words. A **Show** control (Words or Picture) on the Lyrics card and in the singer view selects the disc. It applies to all the songs until you close Hearth. The lyrics file stays loaded, and thus the timing window, the duet and the lyrics for a board do not change. If Hearth cannot read the `.cdg` file, it shows the words and no message.

Hearth draws the same picture as a disc player:

- the screen preset, the border preset, and the tile blocks with their XOR form
- the scrolls by a tile (preset and copy), and the smooth scrolls in a tile, up to 5 pixels to the left and 11 up
- the table of 16 colours with 12 bits
- the transparent colour, which is black because there is no video.

A packet that is not CD+G keeps its position in time, but Hearth does not draw it. Hearth refuses a file with no CD+G packet, or whose length is not a multiple of 24 bytes, and shows the reason. The playback continues. It does not do a parity check, because the drive corrected the errors when it read the disc.

### Keeping the words in sync

**Settings, Playback, Lyric delay** moves the words later (positive) or earlier (negative), to a maximum of one second in steps of 10 ms. It adds to the `[offset:]` of the file. Hearth keeps it. Use it if the times of a file are not correct for your output.

### Timing a file by hand

**Time the lyrics…** on the Lyrics card opens a window in which you set the times of a file while the song plays. Press `Space` when each line starts, and then when each word starts. Hearth subtracts your reaction time from each press.

You can also correct one line or one word of a file that has times. Select it, then stamp it again or move it by 10 ms. **Save** writes the `.lrc` file adjacent to the song, and keeps the initial file as `.lrc.bak`. [Timing the lyrics](../hearth/index.md#timing-the-lyrics) gives each step.

![The timing window over the Karaoke page: the Lines and Words passes, Play and the position, the example's four lines each with its time and its words, and under them Stamp again, the 10 ms nudges, the singer of a line and the reaction time](screenshots/hearth-timing-window.png)

*The file of the example in the timing window, at 5.2 s. Each line has a time, and the words are solid because the file has their times. `hearth --smoke-shot timing.png --page timing --setting "microphone/takesFolder=C:/Users/you/Documents/Hearth takes" --open examples/karaoke/auld-lang-syne/auld-lang-syne.ac3 --seek 5200`.*

### The singer view

Press `F11`, or click **Full screen** on the Karaoke page or the Play page. The view shows only the words, large, on a dark screen. `Esc` closes it, and `Space` pauses the song.

![The singer view: the line being sung large between the line before it and the two after, the song that comes next named at the top right, and the position bar, Previous, Play, Next, Queue and the Vocals chooser at the bottom](screenshots/hearth-singer-view.png)

*The example at 5.2 s, with the duet next in the queue. `hearth --smoke-shot singer.png --page singer --open examples/karaoke/auld-lang-syne/auld-lang-syne.ac3 --open examples/karaoke/leave-her-johnny/leave-her-johnny.ac3 --seek 5200`. A capture shows the view in the window, but `F11` uses the full screen.*

The bottom of the view has a position bar, Previous, Play/Pause, Next, **Queue** and the **Vocals** control. If you select a vocal there, the reproduction changes to Capable.

**To move in the song,** press or drag the position bar. The words and the clock show the new position, and the song moves when you release the bar. `Left` and `Right` move it by five seconds.

**To use the queue,** click **Queue** or press `Q`. The view shows the queue adjacent to the words, with a mark on the current song. Press a different song to play it from its start. The strip at the top always shows the next song.

### In another player, in Crucible

[Crucible](../crucible/index.md) reads the same `.lrc` file, and shows the current line on its Room page for a different application. This can be a player without lyrics, or a browser. If the application gives its position to the media controls of the system, Crucible follows that. If it does not, click **Start** when the song starts. Hearth is an example of the second type. [The room](../crucible/room.md#06-lyrics) has a picture and the full data.

## Sing into a microphone

The **Microphone** card on the Karaoke page shows how near your pitch is to the tune while you sing. It can also keep a recording of your voice, which is a take. It records nothing until you click **Record a take**, and it sends nothing from your computer.

- **The microphone is off until you set it to on.** The selection of an input does not open it. It closes when you set it to off, when you go to a different page, and when the item ends or changes. While it is on, the card shows **Microphone on**, and the operating system also shows its own sign.
- **Select the input** in the list, or use the default of the computer. After you connect a microphone, click **Refresh**.
- **Tell Hearth whether you use headphones.** With speakers, the microphone also hears the backing, and the score is then high without a singer. Thus Hearth shows the score only if you use headphones.
- **The level** shows what the microphone hears. **Too loud** means that a sample was at full scale. If there is no sound, the card tells you that the microphone is possibly muted, or that the input is possibly incorrect.

### What it scores against

The card shows the part that it compares you with:

- If the stream has a **melody guide (M)**, this is the part.
- If you removed a vocal with Capable, you replace that vocal, and it is the part.
- Possibly the part has no clear tune, or the stream is not karaoke. There is then **no melody to score against**, and the card tells you so. It then shows only your pitch, and how sharp or flat it is.

### What the score is

**The score is the part of the time of the tune in which your pitch was within a semitone of it, in any octave.** It uses pitch only, and not the words or the timing. A singer with a correct pitch at the wrong time can get a high score. The card also tells you if you are always behind or ahead of the tune. This is usually a delay of the microphone.

Two controls change the score, and the card tells you when you use one:

- **How close counts** is a semitone by default. **Close** is half a semitone (50 cents), and **loose** is a whole tone (200 cents). Hearth keeps it. It applies to the marks, the summary and the score.
- **Score against my key** is for a singer who is a little sharp or flat for the full song. Hearth finds your key from about twenty notes at the start, and compares only the shape of your melody. The card and the summary show the difference to the key of the tune. This control is **off each time that Hearth starts**, because the score is then not the same type of score.

### What you see while you sing

- **The pitch ribbon** is below the pitch line on the card, and below the words in the singer view (`F11`). It shows the notes of the tune, which move past a mark for the current time, and your voice as a line above them. The line is thick and solid when your pitch is correct, and thin and dashed when it is not. A voice in a different octave shows in the octave of the tune. When you do not sing, the ribbon shows **Listening…**.
- **A mark below each line** shows three dots and a percentage. Three dots is 75% or more, two is 45% or more, and one is less.
    - A line in which the tune has no notes has **no mark**, which is not a score of zero.
    - If you sang less than a fifth of the notes of a line, it shows **not sung**, without a number.
    - If you did not tell Hearth that you use headphones, there are no marks.
- **Last performance** is a summary at the end. It shows:
    - the pitch score, and for how much of the time you sang
    - how sharp or flat you were on average, and whether you were behind or ahead
    - the part and the tolerance.

The summary stays until you set the microphone to on again or select a different song. Hearth does not store it or send it.

![The singer view part way through the last word of the example's last line, sung along to: the two lines before it each marked with three dots and a percentage, the line being sung large with its word part way through its fill, and under the words the pitch ribbon, the tune as bars and the singer's line over them on the same notes, with a mark for now](screenshots/hearth-singer-view-singing.png)

*The singer view 14.9 s into the example, during a performance. `hearth --smoke-shot singing.png --page singer --open examples/karaoke/auld-lang-syne/auld-lang-syne.ac3 --sing examples/karaoke/auld-lang-syne/parts/vocal-1-lead.wav --seek 14900` ([command line of Hearth](../hearth/index.md#command-line)). There is no singer: the lead vocal of the example replaces the microphone. The song goes to a silent output. Thus no microphone opened, and there was no sound.*

If you sing only a part of a song, the full score is low, because it is for all the time of the tune. The marks show the score of each line.

### The delay

The sound of a microphone comes to the program some time after you sing. This can be a tenth of a second or more. A webcam had about 130 ms for the full path, in the Windows shared mode that Hearth uses. Set this time with the **Microphone delay** slider. Increase it if Hearth tells you that you are behind the tune but you are not. **Move your timing** corrects the remaining difference.

### A take

With the microphone on, click **Record a take** to keep your voice. The card shows **Recording** and its duration. **Stop recording** ends the take and keeps it. The take also ends if you set the microphone to off, go to a different page, or the item ends.

- **It contains your voice only.** It is a mono FLAC file of 24 bits, at the rate of the microphone. You can mix it with a copy of the backing. If you use speakers and not headphones, it also contains the backing.
- **It has a small data file,** such as `Song - 2026-10-12 211500.take.json`. This gives the item, the position in the item of the first sample, and the alignment. Hearth calculates the position from the song, the delay of the microphone and the timing that you moved. Thus an editor can put the take in the correct position.
- **The card shows the folder.** The default is "Hearth takes" in your documents, and **Choose…** changes it. Hearth makes the folder at the first take. It never puts a take adjacent to the song file.
- **The last take** has **Show in folder** and **Delete this take**, which removes the two files.
- **Your takes** lists the five newest takes in the folder, and how many more there are. **Delete** asks you again (**Delete for good** or **Keep**), because you cannot get a take back. The list has only the takes that Hearth made, which have a data file.

### Make a karaoke stream with your voice in it

Click **Save as a karaoke stream** for a take. Hearth makes an AC-3 karaoke stream in the takes folder, with the name of the take, and puts the lyrics of the song adjacent to it. **Play it** plays the result. Hearth does this:

- It puts your voice at the position where you sang it, and adds silence before and after it.
- It replaces the vocal that you were scored against: vocal 2, or vocal 1 for all other parts. The other vocal, the backing and the melody guide stay.
- If the song is not an AC-3 karaoke stream, it mixes the song to stereo for the backing. Your voice is then vocal 1. The vocals of an E-AC-3 karaoke stream are not in the mix.
- It changes the level of your voice to the level of the vocal that it replaces, with a maximum of 24 dB more. If there is no vocal, the level is 3 dB below the backing.

The song must be at the same location as when you sang. The take must have its data file, with the position. The backing gets a second generation of AC-3. If you have the initial files, or if you want to set the levels yourself, use the Forge.

#### In the Forge

A take is a vocal part. The [Karaoke flow](../forge/gui/karaoke.md) of the Forge accepts a mono file as **Vocal 1** or **Vocal 2**. First, correct these four points:

| Point | What to do |
|---|---|
| The take is FLAC, but the Forge reads WAV | Convert it. The commands below use ffmpeg. |
| It has the rate of the microphone, frequently 44.1 kHz | The Forge GUI resamples a part to the rate of the backing. `forge encode` refuses a source with a different rate, and thus you must convert it. |
| It starts after the start of the song | `item_start_ms` in the `.take.json` file gives the position in milliseconds (12340 is 12.34 s). It includes the delay and the timing that you moved. If it is `null`, find the position by ear. |
| It is shorter than the song | The Forge repeats the last sample of a part after its end, and this is not silence. Add silence to make the take as long as the backing. |

**In the Forge GUI:**

1. Set the backing and the melody guide as their parts.
2. Set the WAV file of the take as **Vocal 1**.
3. Set its **Start offset** to `item_start_ms` divided by 1000.
4. Save the stream.

**From the command line,** with a take and the 3/2 stream that you sang to (`forge probe` shows the layout):

```text
forge decode song.ac3 parts.wav
ffmpeg -i "Song - 2026-10-12 211500.flac" -af "adelay=12340,apad=whole_dur=213.5" -ar 48000 -c:a pcm_s24le take.wav
forge encode parts.wav mine.ac3 320 L,C,R,Cs src=take.wav map=0.0:L,0.1:R,0.2:C,0.3:none,0.4:none,1.0:Cs bsmod=voiceover
```

- `adelay` is `item_start_ms`, and `apad=whole_dur` is the length of the song in seconds (the duration in `forge probe`). `-ar` is the rate of the backing.
- `parts.wav` is source 0. Its channels 0, 1 and 2 are L, R and the melody guide. Its channels 3 and 4 are the vocals of the stream, and go to `none`.
- The take is source 1 and goes to the surround. One vocal makes a 3/1 stream (`L,C,R,Cs`, 320 kbit/s).
- If the stream has one vocal, it has no channel 4. Then remove `0.4:none`.

This decodes the stream and encodes it again, and thus the backing gets a second generation of AC-3. If you have the initial files, use them in the Karaoke flow.

A take through speakers also contains the backing, which is the work of a different person. Keep it for yourself.

### What it does not do

- It does not play your voice back to you. The audio path of the operating system adds a tenth of a second on usual equipment, which is too late for a singer. If your headset has its own monitor function, use that.
- It does not send your voice to other speakers or devices.
- It cannot hear the difference between a singer and a loud speaker. Thus the headphones question is important.

## Make one in the Forge GUI

Select **Karaoke** in the Controls switch. Four steps make the stream from its recordings. The pictures show the [project of the example](#try-it), which **Project…** in the title strip opens.

**1 · Parts.** Give each part its own file: a **stereo backing**, and optionally a **mono melody guide**, **Vocal 1**, **Vocal 2** and an **LFE**. As an alternative, give **one multichannel file** whose WAV speakers have names. The page shows the coding mode, the reason for it, and the problem with a file that you cannot use.

![The Forge GUI's Karaoke flow at the Parts step: a backing, a melody guide and two vocals, each its own file, an LFE row with nothing chosen, and under them the coding mode 3/2 with its checks](screenshots/forge-karaoke-parts.png)

*`forge-gui --smoke-shot parts.png project=examples/karaoke/auld-lang-syne/auld-lang-syne.forgeproj karaokeStep=parts height=1100`*

**2 · Levels.** Set the centre level (the melody guide in a stereo fold) and the surround level (the vocals). An aware decoder uses them.

![The Levels step: the centre level and the surround level, each with what an aware decoder does with it](screenshots/forge-karaoke-levels.png)

*`forge-gui --smoke-shot levels.png project=examples/karaoke/auld-lang-syne/auld-lang-syne.forgeproj karaokeStep=levels`*

**3 · Hear.** The Forge encodes the stream and plays it as a karaoke player does. Select as coded, aware, or capable with your vocals and levels. It plays the encoded stream, and not your source files.

![The Hear step: the stream built and ready to play as an aware decoder plays it, the vocals and the part levels closed until Capable is chosen, and which parts reach which speaker](screenshots/forge-karaoke-hear.png)

*`forge-gui --smoke-shot hear.png project=examples/karaoke/auld-lang-syne/auld-lang-syne.forgeproj karaokeStep=hear`. The capture waits for the encode, and plays nothing.*

**4 · Save.** Set the format (AC-3, the default, or E-AC-3), the file type (the raw stream, Matroska, MP4 or MPEG-TS), the bit rate and the lyrics file. The step also shows the equivalent `forge encode` or `forge eac3-encode` command.

![The Save step: the format, the file type, the bit rate, the Lyrics row with no file chosen, and the same encode as a forge command line](screenshots/forge-karaoke-save.png)

*`forge-gui --smoke-shot save.png project=examples/karaoke/auld-lang-syne/auld-lang-syne.forgeproj karaokeStep=save`*

The other tiers of the Controls switch use the same draft. Thus, if you change to Expert, you see the same bed, `bsmod` and assignments. For each step and the rules for a part, see [Forge GUI, Karaoke](../forge/gui/karaoke.md).

## From the command line

**Encode.** This command encodes a stereo backing, a melody guide and two vocals as five channels, with `bsmod` 7. The token is `voiceover`, which is the karaoke main service at a layout above 1/0. `src=` and `map=` put the sources in the bed:

```text
forge encode backing.wav out.ac3 384 L,C,R,Ls,Rs src=melody.wav src=lead.wav src=harmony.wav \
      map=0.0:L,0.1:R,1.0:C,2.0:Ls,3.0:Rs bsmod=voiceover
```

A multichannel WAV file with speaker names does not need `map=`.

E-AC-3 has the same sources, `map=` and `bsmod`. `forge eac3-encode` has its coding tools before the layout (`none` here). It writes the Lo/Ro mixing group, from which a decoder reads the levels:

```text
forge eac3-encode backing.wav out.ec3 384 none L,C,R,Ls,Rs src=melody.wav src=lead.wav src=harmony.wav \
      map=0.0:L,0.1:R,1.0:C,2.0:Ls,3.0:Rs bsmod=voiceover
```

**Probe:**

```text
$ forge probe out.ac3
...
bsmod           7 (karaoke)
layout          3/2 (acmod 7, lfeon 0)
renders         5 channel(s): L C R Ls Rs
```

**Decode.** `karaoke` decodes to L, C and R as an aware decoder does. `karaoke=none`, `karaoke=v1`, `karaoke=v2` and `karaoke=v1+v2` decode as a capable decoder does:

```text
forge decode out.ac3 aware.wav karaoke
forge decode out.ac3 melody-and-v1.wav karaoke=v1
```

- `channels=2` or `channels=1` gives the 2/0 or 1/0 reproduction.
- `forge` refuses `downmix=ltrt` with `karaoke`, because Annex C has no Lt/Rt reproduction.
- If a stream is not karaoke, `forge` decodes it as coded, and the report tells you so.
- An E-AC-3 karaoke stream decodes in the same way (`forge decode out.ec3 aware.wav karaoke`). The report tells you that this follows the decoder of Dolby.

In the library, use `OutputConfig::karaoke` and `OutputConfig::karaoke_vocals` ([Decoding](../library/decoding.md)).

**Monitor.** `forge monitor` has the same options, and plays the reproduction on the output:

```text
forge monitor out.ac3 karaoke=none      # L, C, R: the backing and the melody, for singing along
forge monitor out.ac3 karaoke=v1+v2     # V1 left, V2 right
```

**Levels.** `karaoke-melody=<dB>`, `karaoke-v1=<dB>` and `karaoke-v2=<dB>` set the levels of the capable decoder for the two commands. 0 dB is the level in Table C.2.3, 12 is the maximum, and `-24` or `off` is the minimum:

```text
forge decode out.ac3 sing.wav karaoke=none karaoke-melody=-6
forge monitor out.ac3 karaoke=v1 karaoke-v1=-12 karaoke-melody=3
```

The levels have no effect in the aware reproduction. Thus `forge` refuses a level without `karaoke=none`, `v1`, `v2` or `v1+v2`.

**Other commands:**

| Command | What it does with `karaoke` |
|---|---|
| `forge monitor`, on an output narrower than the stream | Plays the 2/0 reproduction |
| `forge play`, when it decodes to PCM | Applies the reproduction |
| `forge spdif`, and `forge play` with a bitstream | Accepts the option and tells you that it does not apply, because the receiver decodes the stream |
| `forge spatial` | Ignores it with a warning, because it places the objects of an E-AC-3 stream and has no karaoke bed |
| All of these, with an AC-4 stream | Ignores it with a warning |

## From a program

The reproduction and the lyrics reader are in the libraries, and your own program can use them:

| You use | The reproduction | The lyrics |
|---|---|---|
| C or C++ through the C API | `iclforge_decoder_create_with_karaoke()`, [C API](../library/c-api.md#karaoke-streams-annex-c) | `iclforge_lyrics_parse()` and its cursor, [C API](../library/c-api.md#lyrics) |
| Python | `DecoderConfig(karaoke=...)`, [Python](../library/python-api.md#karaoke-streams-and-lyrics) | `iclforge.lyrics` |
| Rust | `Decoder::with_karaoke`, [Rust](../library/rust-api.md#karaoke-and-lyrics) | `iclforge::lyrics::Lyrics` |
| A browser or Node (WebAssembly) | `FoldOptions.karaoke`, [the npm package](../platforms/wasm.md) | `parseLyrics` in the module of the demo, which the Words panel of the [decode demo](../wasm-demo.md) uses |
| C++ | `OutputConfig::karaoke` and its levels, [Decoding](../library/decoding.md) | `iclforge::lyrics`, `libs/lyrics` |

All of them have the same options: as coded, aware or capable, the vocals, and the three levels from -24 (off) to +12 dB. They read the same lyrics files. They give the same samples and the same lines as `forge decode` and Hearth.

## What it does not do

- **Align words with the sound.** In the timing window of Hearth ([Timing the lyrics](../hearth/index.md#timing-the-lyrics)), you give the times. The estimated times are only a start. For a forced aligner, which is separate software, see [Timing a song with a forced aligner](forced-alignment.md).
- **Read a lyrics file in a code page, in Hearth and Crucible.** They read UTF-8 and UTF-16, and tell you when a file has a different encoding. The Forge reads a code page if you name it, with `lyrics-encoding=` or with the Code page list on the Lyrics row. It then writes the words as UTF-8.
- **Read text from a CD+G disc.** Its words are pixels.
- **Use a microphone on a board or on Android.** The microphone, the pitch score and the takes are only in the desktop player and the browser demo. An ESP32-P4 with a panel shows the lyrics in time with the song ([An ESP32-P4 sink](../hearth/sink-esp32-p4.md#the-screen)), but has no microphone.
- **Reproduce karaoke in AC-4.** Its specification has no karaoke mode.
- **Tell you what a receiver does with E-AC-3 karaoke.** Annex E has no reproduction, and there is no recorded test with a TV or a receiver. A player without the reproduction plays the vocals from the surround speakers.

## How it is checked

**Against the standard.** The tests use the tables of the annex, which we copied independently of the code. They encode each mode with a tone in each part. They decode it with each reproduction and each selection of vocals, and compare the tones on each output with the table.

**Against a different decoder.** The reference decoder of Dolby reproduces karaoke for AC-3 and E-AC-3. `tools/checks/verify_karaoke_oracle.py` encodes a stream with one tone in each channel. It decodes the stream with `forge decode` and with `dlbac3dec` from the Reference Player, and compares the level ratios of each output channel. That player has a licence, and thus the script runs on a local computer and not in CI. The ratios are constants in the tests of the library (`libs/ac3/tests/decoder/test_eac3_karaoke.cpp`).

We have no karaoke stream from a different encoder, because the encoder of Dolby (DEE) cannot write `bsmod` 7. See [Verification](../verification.md).
