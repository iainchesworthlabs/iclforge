# Player performance

This page gives the memory, processor time, frame time and output delay of the players: `hearth-player`, the Hearth window and Hearth for Android. It also tells you how to measure them again. CI does not measure the players, and no build passes or fails because of these numbers. For the codecs, see [Performance trend](performance-trend.md).

!!! note "What we ran"
    We measured on 2026-12-31. The Linux computer is a cloud virtual machine with 4 logical processors, no graphics processor and no sound card. `hearth-player` is the released 0.15.0-beta.1. Hearth and Hearth for Android are builds of `main` at `dc240c966`.

    The Windows computer has a Ryzen 9 5950X, an RTX 4090 and Windows 11 Pro for Workstations (build 26200). It ran the released 0.15.0-beta.1 of `hearth-player` and Hearth. In each run the load of the full computer, with the measured program, had a mean of 7% to 21%.

    There are no measurements on a real Android device. The [Android numbers](#hearth-for-android) come from an emulator.

The streams are 120 s long, at 48 kHz: AC-3 5.1 at 448 kbit/s, E-AC-3 with 8 objects at 768 kbit/s, AC-4 5.1 at 192 kbit/s, AC-4 5.1.4 at 256 kbit/s, and TrueHD 5.1. The numbers do not include the first 15 s of each run.

**Private memory** is the memory that only this process uses. The resident memory also includes shared pages, such as those of Qt. The processor time is a percentage of one core.

## hearth-player

`hearth-testserver` sent each stream to a new player, with the `null` output and the 5.1 layout.

Linux:

| Stream | Private memory | Resident memory | Processor time |
|---|---|---|---|
| AC-3 5.1 | 7.2 MiB | 15.0 MiB | 0.8% |
| E-AC-3, 8 objects | 7.3 MiB | 15.1 MiB | 0.7% |
| AC-4 5.1 | 8.4 MiB | 16.6 MiB | 1.3% |
| AC-4 5.1.4 | 8.7 MiB | 17.2 MiB | 2.0% |
| TrueHD 5.1 | 7.4 MiB | 14.4 MiB | 1.2% |

Windows:

| Stream | Private memory | Resident memory | Processor time |
|---|---|---|---|
| AC-3 5.1 | 12.1 MiB | 16.2 MiB | 1.1% |
| E-AC-3, 8 objects | 12.1 MiB | 16.4 MiB | 1.3% |
| AC-4 5.1 | 13.2 MiB | 18.0 MiB | 3.1% |
| AC-4 5.1.4 | 13.9 MiB | 18.2 MiB | 3.4% |
| TrueHD 5.1 | 13.6 MiB | 16.3 MiB | 1.8% |

The player has no window, so it has no frame time. Its equivalent is the time error of the sound: a maximum of 0.1 ms, with no underruns and no invalid frames.

On Windows we also played the object stream to a real output, which is a virtual device with a stereo signal. There were no underruns, and the maximum time error was 16 ms.

In a run of 15 minutes on Linux with the object stream, the private memory stayed at 10.6 MiB. There were no underruns, and the maximum time error was 2.1 ms.

## The Hearth window

Hearth showed the Play page and played to a silent output.

**Linux.** Qt drew the window with the processor, because the computer has no graphics processor. Thus the processor time is higher than on a usual computer.

| Stream | Private memory | Resident memory | Processor time |
|---|---|---|---|
| AC-3 5.1 | 109 MiB | 238 MiB | 36% |
| E-AC-3, 8 objects | 112 MiB | 244 MiB | 39% |
| AC-4 5.1 | 105 MiB | 234 MiB | 36% |
| AC-4 5.1.4 | 110 MiB | 243 MiB | 37% |
| TrueHD 5.1 | 105 MiB | 232 MiB | 39% |

The window drew 32 frames each second. In these runs, the work for each frame was 4 ms or less. With the time to show it, 95% of the frames needed 10 ms or less. No frame needed more than 16 ms.

**Windows.** Qt drew the window with the graphics processor.

| Stream | Private memory | Resident memory | Processor time |
|---|---|---|---|
| AC-3 5.1 | 199 MiB | 226 MiB | 7.4% |
| E-AC-3, 8 objects | 206 MiB | 232 MiB | 8.4% |
| AC-4 5.1 | 195 MiB | 224 MiB | 6.1% |
| AC-4 5.1.4 | 197 MiB | 225 MiB | 9.2% |
| TrueHD 5.1 | 194 MiB | 221 MiB | 7.5% |

The window drew 22 frames each second, and the work for each frame was 3 ms or less.

**Long runs.** These runs are from before 1.0.0. The private memory did not increase continuously in any of them:

| Computer | Stream | Time | Private memory |
|---|---|---|---|
| Linux | E-AC-3, 8 objects, 127 MB | 18 minutes | 225 to 226 MiB |
| Linux | AC-4 5.1 | 18 minutes | 137 MiB from minute 6 to the end |
| Windows | E-AC-3, 8 objects, 12 minutes of audio | 10 minutes | 262 to 264 MiB |

**Large files.** Version 0.15.0-beta.1 reads an AC-3, E-AC-3 or AC-4 track fully into memory, also from a Matroska or MP4 file. From version 1.0.0, Hearth reads the track from the disk as it plays, as it does for TrueHD. This table shows the peak while Hearth opens an E-AC-3 file of 127 MB. The two runs were on the same Linux computer, but not on the computer of the tables above:

| Version | Peak of the private memory |
|---|---|
| Before the change | 589 MiB |
| 1.0.0 | 205 MiB |

With a small file, the peak is 200 MiB on that computer. Hearth 1.0.0 continues to read a Transport Stream fully into memory, and refuses one of more than 1 GiB.

## Output delay

These are the times from a click in Hearth to the change in the sound, at a stereo output. Each is the median of three, but the time to the first sound is from one run. On Linux the output was a silent PipeWire output, and Hearth was the build of `main` from before 1.0.0.

| Operation | Linux | Windows, 0.15.0-beta.1 |
|---|---|---|
| Start Hearth with a file, to the first sound | 460 ms | 1530 ms |
| Decrease the volume | 1480 ms | 1500 ms |
| Increase the volume | 1490 ms | 1480 ms |
| Pause | 23 ms | 98 ms |
| Play | 12 ms | 47 ms |

These versions apply the volume before the sound goes into the queue for the output. The queue holds 1.37 s in stereo at 48 kHz. Version 1.0.0 applies the volume as the output takes the sound from the queue. We measured the two on one Linux computer:

| Operation | Before the change | 1.0.0 |
|---|---|---|
| Decrease the volume | 1494 ms | 28 ms |
| Increase the volume | 1473 ms | 20 ms |

A group of network players that gets PCM hears a change of the volume after its buffer, also in 1.0.0. We did not measure 1.0.0 on Windows. The times do not include the delay of a sound card or a receiver.

## Hearth for Android

!!! warning "An emulator, and not a device"
    These numbers are a guide only. They tell you nothing about the frame time or the timing of the sound on a TV box.

The app decoded an AC-3 5.0 karaoke stream and showed the lyrics. We made this build for x86-64, and used two emulators. The first ran on the Linux computer and drew with the processor. The second ran on the Windows computer, with hardware acceleration and its graphics processor.

| Item | Android 11, no acceleration | Android 16, with acceleration |
|---|---|---|
| Memory (total PSS) | 35.7 MiB | 35.0 MiB |
| Native heap | 21.2 MiB | 15.6 MiB |
| Java heap | 3.0 MiB | 4.2 MiB |
| Change of the memory in the run | 1.3 MiB | 3.8 MiB |
| Processor time | 102% | 15% |
| Frame time, median | 77 ms | 17 ms |
| Frame time, 95% of the frames | 150 ms | 18 ms |

The runs were 60 to 75 s, which is too short to find a leak.

**The time of the sound.** Version 0.15.0-beta.1 does not keep the sound in time in the second emulator, which has an output delay of 180 ms. The app corrected the time of most of the bursts, and its queue was short in most of the writes. Version 1.0.0 includes the delay of the output, and the time at which Android measured its play position. These are the results of 80 s of each stream:

| Stream | Item | Before the change | 1.0.0 |
|---|---|---|---|
| AC-3 5.0, karaoke | Bursts corrected | 2,284 of 2,580 | 0 of 2,580 |
| AC-3 5.0, karaoke | Underruns | 7,752 | 0 |
| AC-3 5.1, 448 kbit/s | Bursts corrected | 2,254 of 2,528 | 0 of 2,528 |
| AC-3 5.1, 448 kbit/s | Underruns | 7,552 | 0 |

In 1.0.0 the maximum time error was 20 ms and 2 ms. The app corrects an error of more than 25 ms. Each result is from one run.

There is no recorded test on a TV box where the app decodes the stream. The recorded test on a Shield sent the stream to a receiver.

## How to measure again

`tools/hearth/measure_players.py` needs only Python. It prints tables, and `--json` also writes the samples. Close Hearth first.

```bash
python3 tools/hearth/measure_players.py player \
    --player hearth-player --testserver build/bin/hearth-testserver film.ec3 film.ac4
python3 tools/hearth/measure_players.py window --hearth build/bin/hearth film.ec3 film.ac4
```

The `window` command plays sound on the default output of the computer. Turn the volume down first, or select a silent output.

**Output delay** (Linux only) needs `xdotool`, `parec` and a silent output that no other program uses. The stream must have a constant level:

```bash
pactl load-module module-null-sink sink_name=quiet
pactl set-default-sink quiet
python3 tools/hearth/measure_players.py delay --hearth build/bin/hearth --monitor quiet.monitor tone.ac3
```

`pactl load-module` prints a number. At the end, set your usual output again, and remove the silent one with `pactl unload-module` and that number.

**Android** needs `adb`, and the app must be open and playing. Pair it with Hearth and start an item with lyrics, because the lyrics screen draws all the time:

```bash
python3 tools/hearth/measure_players.py android --serial 192.0.2.10:5555
```

To look for a leak, use a stream of 15 minutes or more, and set `--seconds 900`. In the first minutes the memory can increase while the player fills its buffers.
