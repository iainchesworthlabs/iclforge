# Karaoke example: Auld Lang Syne

This is a karaoke stream with its parts and its words. You can open it in the Forge GUI to see how it is made and to change it. You can also play it in Hearth, which shows the words at the correct time. You do not have to build anything first.

The tune is traditional, and Robert Burns wrote the words (1788). The two are in the public domain. The audio is not a recording. The script [`tools/generators/gen_karaoke_example.py`](../../../tools/generators/gen_karaoke_example.py) calculates each sample.

## What is here

| File | What it is |
|---|---|
| `parts/backing.wav` | The backing, in stereo: a bass in the middle, with chords on the left and the right |
| `parts/melody-guide.wav` | The melody guide, mono: the tune, with a tone like a clarinet |
| `parts/vocal-1-lead.wav` | Vocal 1, mono: the tune on "ah", with a small vibrato |
| `parts/vocal-2-harmony.wav` | Vocal 2, mono: a harmony a third below the tune, on a darker "oo" |
| `auld-lang-syne.forgeproj` | The Forge GUI project, which opens the four parts on the Karaoke pages |
| `auld-lang-syne.ac3` | The encoded stream: AC-3, 3/2, `bsmod` 7 (karaoke), 384 kbit/s, 16.5 s |
| `auld-lang-syne.lrc` | The words, with a time for each syllable. Hearth reads it because it has the name of the stream. |
| `auld-lang-syne-lines-only.lrc` | The same words, with a time for each line, for the comparison in [Play it in Hearth](#play-it-in-hearth) |

Each part has a different tone, so you can identify it when you listen. The channels agree with Annex C (Table C.2.1). The backing is in L and R, the melody guide is in the centre, and the vocals are in the two surrounds.

## Open it in the Forge GUI

Start `forge-gui` with the project:

```text
forge-gui examples/karaoke/auld-lang-syne/auld-lang-syne.forgeproj
```

You can also select **Project…**, **Open project…**, or drop the file on the window. **Controls** changes to **Karaoke**. The **Parts** step shows the four files, their coding mode, 3/2 (`L M R V1 V2`), and a check for each possible error.

The project tells which file is which part, the position of each channel, and the encoder settings ([the format](../../../docs/forge/gui/projects.md)). To do the same without the project, select **Controls**, **Karaoke**, and then **Choose…** for each part in **Parts**:

| Part | File |
|---|---|
| Backing | `parts/backing.wav` |
| Melody guide | `parts/melody-guide.wav` |
| Vocal 1 | `parts/vocal-1-lead.wav` |
| Vocal 2 | `parts/vocal-2-harmony.wav` |

### Change something

- Remove **Vocal 2** with **Remove**. The mode changes to 3/1, with `V1` in the surround. If you remove the **Melody guide** instead, the mode is 2/2.
- **Levels** sets the centre level and the surround level in the stream. A karaoke-aware decoder uses them for the melody guide and the vocals in a stereo fold.
- **Save** sets the bit rate and the file type. It shows the `forge encode` command that writes the same bytes.

### Hear it under each reproduction

**Hear** encodes the stream to a temporary file and plays that file, in the mode that you select:

| Choice | What you hear |
|---|---|
| **As coded** | The five channels at their coded positions. The vocals come from the rear speakers. |
| **Aware** | L, C and R: the backing, the melody guide in the centre, and the vocals at the surround level |
| **Capable**, vocals **None** | Only the backing and the melody guide. A singer sings with this. |
| **Capable**, vocals **V1** or **V2** | One vocal in the centre with the melody guide |
| **Capable**, vocals **Both** | V1 on the left and V2 on the right |

The **What plays** table shows which part goes to which speaker.

### Keep your changes

**Project…**, **Save project…** writes your settings to a `.forgeproj` file, with relative paths. If you save it next to the parts, you can move the folder or send it.

## Make the stream again

In this folder:

```text
forge encode parts/backing.wav auld-lang-syne.ac3 384 L,C,R,Ls,Rs src=parts/melody-guide.wav src=parts/vocal-1-lead.wav src=parts/vocal-2-harmony.wav map=0.0:L,0.1:R,1.0:C,2.0:Ls,3.0:Rs bsmod=voiceover
```

The backing is source 0. `src=` adds the melody guide and the two vocals as sources 1, 2 and 3. `map=` puts the backing in L and R, the melody guide in C, and the vocals in Ls and Rs. `bsmod=voiceover` is `bsmod` 7, which is karaoke in a layout above 1/0. This writes the same bytes as `auld-lang-syne.ac3`, and **Save** in the Forge GUI does so too.

`forge` can also read the project:

```text
forge project auld-lang-syne.forgeproj out.ac3
forge project auld-lang-syne.forgeproj print
```

The first command writes the stream again. The second one shows the full command above and does not run it.

```text
$ forge probe auld-lang-syne.ac3
codec           AC-3 (bsid 8)
sample rate     48000 Hz
bsmod           7 (karaoke)
layout          3/2 (acmod 7, lfeon 0)
renders         5 channel(s): L C R Ls Rs
...
duration        16.512 s
```

To decode it as a karaoke-aware decoder does, or as a capable decoder with your selection of the vocals:

```text
forge decode auld-lang-syne.ac3 aware.wav karaoke
forge decode auld-lang-syne.ac3 melody-and-v1.wav karaoke=v1
forge decode auld-lang-syne.ac3 backing-and-melody.wav karaoke=none
```

## Play it in Hearth

Open `auld-lang-syne.ac3` in Hearth and select the **Karaoke** page (`Ctrl+7`). Hearth finds `auld-lang-syne.lrc` next to the stream and shows the words. Each syllable has a time, so the current word fills while you sing it, and the colour of the words before it changes.

- **Reproduction** and **Vocals** are the same as in **Hear** above.
- `F11` shows only the words, in large type. `Esc` goes back.
- If the words are too early or too late, change **Settings**, **Playback**, **Lyric delay**.

To compare this with a time for each line only, do these steps:

1. Copy `auld-lang-syne.ac3` and `auld-lang-syne-lines-only.lrc` to a new folder.
2. Change the name of the second file to `auld-lang-syne.lrc`.
3. Open the stream. Hearth now shows the full line in a different style, and not each word.

## How it is made

The generator writes the four parts, the two files with words and the project. With `--forge`, it also writes the stream:

```text
python tools/generators/gen_karaoke_example.py --forge build/bin/forge
```

- **One verse, 16.5 s.** It has eight bars of 4/4 at 120 beats each minute, with one beat before them.
- **16-bit PCM at 48 kHz.** The parts have 7.9 MB, and the stream has 0.8 MB. To make a longer song, use the script. Do not put more audio in this folder.
- **Full frames.** Each part has silence at its end, to a length of 516 AC-3 frames (792,576 samples). Thus the Forge GUI and `forge encode` write the same bytes.
- **The same bytes on each platform.** The script uses only `+ - * /` on doubles. The encoder is bit-exact for all the compilers and architectures of the project.

These tests use the files:

| Test | What it does |
|---|---|
| `tools/checks/test_gen_karaoke_example.py` | It runs the generator and compares each file. |
| `iclforge-forge-cli-tests` | It examines the stream, and encodes the parts again with the two commands. |
| `iclforge-hearth-tests` | It reads the words. |
| The Qt Quick tests of the Forge GUI | They open the project and encode it. |

If a change to the encoder changes this stream, `iclforge-forge-cli-tests` fails. Make the stream again with the command above.
