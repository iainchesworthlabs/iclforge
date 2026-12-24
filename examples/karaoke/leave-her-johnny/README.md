# Karaoke example: Leave Her, Johnny (a duet)

This is a karaoke stream with its parts and its words. It is a **duet**: the two vocals sing different lines, and each one is silent while the other sings. Thus "V1 only", "V2 only" and "both" give different results. You do not have to build anything first.

The song is a capstan shanty: a shantyman sings a line, and the crew answers. The tune and the verse are traditional and in the public domain. They are from Joanna C. Colcord, *Roll and Go: Songs of American Sailormen* (1924, page 58), whose copyright also ended.

The audio is not a recording. The script [`tools/generators/gen_karaoke_duet_example.py`](../../../tools/generators/gen_karaoke_duet_example.py) calculates each sample.

## Who sings what

<!-- ste-off -->
| Line | Sung by | Part | Starts |
|---|---|---|---|
| 1 | The shantyman, solo | Vocal 1 | "I thought I heard the Old Man say," |
| 2 | The crew | Vocal 2 | "Leave her, Johnny, leave her!" |
| 3 | The shantyman, solo | Vocal 1 | "You can go ashore and draw your pay," |
| 4 | The crew | Vocal 2 | "It's time for us to leave her!" |
<!-- ste-on -->

`leave-her-johnny.lrc` has the words, with a time for each syllable. It also tells who sings each line:

| Marker | Meaning |
|---|---|
| `V1:` or `V2:`, after the time of the line | The shantyman or the crew sings the line. |
| `V1+V2:` | The two sing the line together. This verse has no such line. |
| `[v1:Shantyman]` and `[v2:Crew]`, at the top | The names of the singers |

A player that does not know the markers shows them as part of the line.

## What is here

| File | What it is |
|---|---|
| `parts/backing.wav` | The backing, in stereo: a bass and a chord on the beat |
| `parts/melody-guide.wav` | The melody guide, mono: the full tune, with a tone like a clarinet |
| `parts/vocal-1-shantyman.wav` | Vocal 1, mono: the lines of the shantyman, on "ah", an octave below the written tune. It is silent in lines 2 and 4. |
| `parts/vocal-2-crew.wav` | Vocal 2, mono: the lines of the crew, on a darker "oo", an octave below the written tune. It is silent in lines 1 and 3. |
| `leave-her-johnny.forgeproj` | The Forge GUI project, with the four parts. It does not give their positions. |
| `leave-her-johnny.ac3` | The encoded stream: AC-3, 3/2, `bsmod` 7 (karaoke), 384 kbit/s, 19.2 s |
| `leave-her-johnny.lrc` | The words, with a time for each syllable. Hearth reads it because it has the name of the stream. |
| `leave-her-johnny-lines-only.lrc` | The same words, with a time for each line |

The channels agree with Annex C (Table C.2.1). The backing is in L and R, the melody guide is in the centre, and the vocals are in the two surrounds.

## Hear the duet

In the Forge GUI, **Hear** plays the stream as a karaoke player does. With a decoder that is capable of karaoke, the singer selects the vocals:

| Vocals | What you hear | What you can sing |
|---|---|---|
| **None** | The backing and the melody guide | The two parts |
| **V1** | The shantyman, with the melody guide | The lines of the crew |
| **V2** | The crew, with the melody guide | The lines of the shantyman |
| **Both** | The shantyman on the left and the crew on the right | Nothing. The song is complete. |

On the command line:

```text
forge decode leave-her-johnny.ac3 crew-only.wav karaoke=v2
forge decode leave-her-johnny.ac3 shantyman-only.wav karaoke=v1
forge decode leave-her-johnny.ac3 both.wav karaoke=both
```

To play it in Hearth, open `leave-her-johnny.ac3` on the **Karaoke** page (`Ctrl+7`). Hearth finds `leave-her-johnny.lrc` next to the stream.

## Open it in the Forge GUI

```text
forge-gui examples/karaoke/leave-her-johnny/leave-her-johnny.forgeproj
```

You can also select **Project…**, **Open project…**. The **Parts** step shows the four files and their coding mode, 3/2 (`L M R V1 V2`). The project tells only which file is which part. The window calculates the positions from the parts, and `forge project` does the same ([the format](../../../docs/forge/gui/projects.md#parts-that-name-themselves)).

## Make the stream again

In this folder, from the project:

```text
forge project leave-her-johnny.forgeproj out.ac3
```

Or with all the arguments:

```text
forge encode parts/backing.wav leave-her-johnny.ac3 384 L,C,R,Ls,Rs src=parts/melody-guide.wav src=parts/vocal-1-shantyman.wav src=parts/vocal-2-crew.wav map=0.0:L,0.1:R,1.0:C,2.0:Ls,3.0:Rs bsmod=voiceover
```

The backing is source 0. `src=` adds the melody guide and the two vocals as sources 1, 2 and 3. `map=` puts the backing in L and R, the melody guide in C, and the vocals in Ls and Rs. `bsmod=voiceover` is `bsmod` 7, which is karaoke in a layout above 1/0.

The two commands write the same bytes as `leave-her-johnny.ac3`. **Save** in the Forge GUI does so too.

## How it is made

The generator writes the four parts, the two files with words and the project. With `--forge`, it also writes the stream:

```text
python tools/generators/gen_karaoke_duet_example.py --forge build/bin/forge
```

- **One verse, 19.2 s.** It has eight bars of 4/4 at 100 beats each minute, with one beat before them. This is exactly 600 AC-3 frames. The parts have 9.2 MB.
- **The tune is the tune of the book.** It is in D mixolydian, with 32 notes. `tools/checks/test_gen_karaoke_duet_example.py` examines the pitches and the lengths.
- **The silence is exact.** The test makes sure that each vocal is zero while the other one sings.
- **The voices** come from [`tools/generators/karaoke_synth.py`](../../../tools/generators/karaoke_synth.py), which [Auld Lang Syne](../auld-lang-syne/README.md) uses too. The script uses only `+ - * /` on doubles, so each platform writes the same files.

These tests use the files:

| Test | What it does |
|---|---|
| `tools/checks/test_gen_karaoke_duet_example.py` | It runs the generator and compares each file. |
| `iclforge-forge-cli-tests` | It examines the stream, and encodes the parts again with the two commands. |
| `iclforge-hearth-tests` | It reads the words. |
| The Qt Quick tests of the Forge GUI | They open the project and encode it. |

If a change to the encoder changes this stream, `iclforge-forge-cli-tests` fails. Make the stream again with the command above.
