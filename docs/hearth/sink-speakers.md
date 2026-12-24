# Speaker levels, distances and the test tone

A sink has two values for each speaker of the room, a **level** and a **distance**. It can also play a quiet **test tone** from one speaker. With the tone, you can find which speaker an output uses, and make the speakers equally loud.

These functions are the same on each sink that has a Sendspin player (the S3, the C6 and the P4). They apply to all that the sink plays: PCM from Music Assistant, and AC-3, E-AC-3, AC-4 and objects from Hearth.

## What the two numbers do

| | Range | Function |
|---|---|---|
| **Level** | -12 to +12 dB, in steps of 0.5 | Makes the speaker louder or quieter than the others. 0 dB is the level in the stream. |
| **Distance** | 0.1 to 10 metres, in steps of a centimetre | The distance from the speaker to your seat. The sink delays the nearer speakers, and thus the sound of all of them arrives at the same time. |

Each value belongs to the **role** of the speaker in the layout, and not to its output. The roles are the names in the layout: `L`, `C`, `R`, `Ls`, `Rs`, `Lrs`, `Rrs`, `Vhl`, `Vhr`, `Lts`, `Rts`, `LFE` and the others in [Layouts](sink-esp32-s3.md#layouts). A slot that has an angle in the list is `S1` to `S16`.

Thus the left surround keeps its level and distance when the layout changes from 5.1 to 7.1.4. The sink also keeps the values of a speaker that is not in the current layout. The initial values are 0 dB and no distance.

**How the delay is calculated:**

- The **farthest speaker has no delay**. Each other speaker has a delay for the difference in distance, at the speed of sound (343 m/s).
- A speaker with **no distance** counts as the farthest one, and thus has no delay. One distance only has no effect. With two, the nearer speaker has a delay.
- The sink plays a frame from the farthest speaker at the time that the server gave. Thus a group of sinks stays together.

A level above 0 dB can clip a loud part. The sink clips at full scale and has no limiter.

## Setting them

**On the screen of the sink.** A board with a touch panel (the P4X kit) has these controls in *Preferences*, in the *Sound* group:

![Preferences, scrolled to the Sound group: Identify speakers and Speaker levels and distances](screenshots/p4-panel-prefs-sound.png)

*Identify speakers* and *Speaker levels and distances* open the *Speakers* sheet. *Identify* also plays the test tone through each speaker, one time.

![The Speakers sheet on the kit, in a 9.1.6 room: every speaker has its ID, the one the tone is on is lit, and the buttons are at the foot](screenshots/p4-panel-speakers.png)

The sheet shows the room of the current layout, with **the ID of each speaker**. **The speaker that plays the tone is lit.** Tap a speaker to select it and play the tone through it. Then set its values:

- *Level* moves by 0.5 dB for each tap.
- *Distance* moves by 0.1 m, or by one metre with *-1 m* and *+1 m*. If the speaker has no distance, the first *+* gives it the farthest distance of the others, which changes nothing.

The line above the controls shows the values that apply. A 2.0 room has the same sheet with two speakers:

![The Speakers sheet in a 2.0 room, the right speaker lit](screenshots/p4-panel-speakers-2-0.png)

**A bar at the bottom has five buttons, which are always on the screen:**

| Button | Function |
|---|---|
| *Play* | Plays the tone through the selected speaker one time |
| *Repeat* | Plays it again and again, while you set the level |
| *Play each* | Plays it through each speaker in sequence |
| *Stop* | Stops the tone |
| *Reset* | Sets the selected speaker to 0 dB and no distance |

**The tone also stops when you close the sheet** and when Preferences closes. If the room is larger than the screen, the room and the controls scroll between the title and the bar. On a small screen, the speakers are a row of buttons, and the bar has two rows with shorter words (*Loop* and *All*):

![The Speakers sheet on a 480 by 320 screen](screenshots/p4-panel-speakers-small.png)

If the board cannot do something, the sheet tells you why. One example is a song that plays. Others are a board with no memory for the delay (only the distance is grey), and a Sendspin server that sets the levels. The sheet also tells you if the nearest and the farthest speaker are too far apart.

**On the web page of the sink,** the section *Levels and distances* lists the speakers of the current layout. Each has a level field, a distance field, the delay and a *Play* button for the tone. The page sends a field when you go out of it. *Reset levels and distances* asks you first.

**With the routes of the sink.** This request lists the speakers as JSON, with the stored values, the values that apply, and what the board can do:

```bash
curl http://hearth-a1b2c3.local/trim
```

This request changes them:

```bash
curl -X PUT http://hearth-a1b2c3.local/trim -d 'L level=-1.5 distance=2.4; R level=-1.5 distance=2.4; Ls distance=1.9'
```

The body has statements, with semicolons or line ends between them. A statement is a role, and then `level=<dB>`, `distance=<metres>` (or `distance=none`), or `reset`. `reset` without a role sets all the speakers. If one statement is incorrect, the sink changes nothing, and the answer tells you the type of error. A change applies at the next chunk of the stream, and the sink keeps it after a restart.

During a song, a new level applies in one block of 256 frames (5 ms), without a click. A new distance makes that one speaker silent for the length of its new delay (20 ms maximum).

## The test tone

```bash
curl -X POST http://hearth-a1b2c3.local/identify -d all       # each speaker in turn
curl -X POST http://hearth-a1b2c3.local/identify -d Ls        # one speaker, once
curl -X POST http://hearth-a1b2c3.local/identify -d 'Ls loop' # that speaker again and again
curl -X POST http://hearth-a1b2c3.local/identify -d off
```

The tone is pink noise, and a subwoofer or an LFE output gets the same noise from 30 to 80 Hz. It goes through the same output stage as the music. Thus it tests the full path from the slot to the DAC channel and the speaker, with the level of the speaker. The volume of the sink applies.

These limits keep the tone safe in a room. They are in the code, and a request cannot change them:

- **The maximum is -24 dB of full scale** (RMS), and the default is -30 dB. A request for more plays at -24.
- **Each speaker plays for 1.5 seconds**, with a fade of 20 ms at the start and the end. There is half a second between two speakers.
- **Each request plays for a maximum of 60 seconds**, also with `loop`.

The sink refuses the tone (409, with the reason) in these conditions:

- a stream plays
- a play from the control routes or an update uses the speakers
- the tone of a server plays.

The tone stops immediately when a stream starts, or when a play or an update needs the player. `off` stops it with a fade of 20 ms. The web page also stops the tone when you close the page.

## What a board can do

The delay for a distance needs a delay line for each output, and the sink keeps these in PSRAM. A sink with no PSRAM has levels only.

| Sink | Level | Distance |
|---|---|---|
| ESP32-S3 with PSRAM | Yes | Yes, with a maximum of 6.86 m between the nearest and the farthest speaker |
| ESP32-P4 (v1.x board, v3.x kit) | Yes | Yes, with the same maximum |
| ESP32-C6, or a build without PSRAM | Yes | No. The board has no memory for delay lines. |

The `delay` object of `GET /trim` shows this (`available`, `reason`, `max_span_m`). If the board has no delay lines, it refuses a distance with that reason.

Each distance can be from 0.1 to 10 m, but **the difference between the nearest and the farthest speaker has a limit**. The delay line is 20 ms, which is 6.86 m (`CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_MAX_DELAY_MS`, 20 in the published images). The sink refuses a request above that limit (409), with the maximum in the answer. If a build with longer lines left a larger difference, you can make it smaller, and you can set the levels.

## When a server sets them

A Sendspin server can send a trim and a delay for each output (`trim_db` and `delay_ms` in its settings). These **replace** the values of the sink while the settings of the server apply. Each key is independent. Thus, if a server sends trims but no delays, the delays of the sink apply.

`GET /trim` then shows `server_level` or `server_delay`. The table still shows your values, and `applied_level_db` and `delay_samples` are the values that apply. The tone of a server also has priority over the tone of the sink.

## Related pages

- [An ESP32-P4 sink](sink-esp32-p4.md), with its screen and [Adjust and Preferences](sink-esp32-p4.md#adjust-and-preferences)
- [An ESP32-S3 sink](sink-esp32-s3.md)
- [An ESP32-C6 sink](sink-esp32-c6.md)
