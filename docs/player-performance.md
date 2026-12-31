# Player performance

This page gives the memory, processor time, frame time and output delay of the players: `hearth-player`, the Hearth window and Hearth for Android. It also tells you how to measure them again. CI does not measure the players, and no build passes or fails because of these numbers. For the codecs, see [Performance trend](performance-trend.md).

!!! note "What we ran"
    We measured on 2026-12-31. The Linux computer is a cloud virtual machine with 4 logical processors, no graphics processor and no sound card. `hearth-player` is the released 0.15.0-beta.1. Hearth and Hearth for Android are builds of `main` at `dc240c966`.

    There are no measurements on a real Android device. The [Android numbers](#hearth-for-android) come from an emulator.

The streams are 120 s long, at 48 kHz: AC-3 5.1 at 448 kbit/s, E-AC-3 with 8 objects at 768 kbit/s, AC-4 5.1 at 192 kbit/s, AC-4 5.1.4 at 256 kbit/s, and TrueHD 5.1. The numbers do not include the first 15 s of each run.

**Private memory** is the memory that only this process uses. The resident memory also includes shared pages, such as those of Qt. The processor time is a percentage of one core.

## hearth-player

`hearth-testserver` sent each stream to a new player, with the `null` output and the 5.1 layout.

| Stream | Private memory | Resident memory | Processor time |
|---|---|---|---|
| AC-3 5.1 | 7.2 MiB | 15.0 MiB | 0.8% |
| E-AC-3, 8 objects | 7.3 MiB | 15.1 MiB | 0.7% |
| AC-4 5.1 | 8.4 MiB | 16.6 MiB | 1.3% |
| AC-4 5.1.4 | 8.7 MiB | 17.2 MiB | 2.0% |
| TrueHD 5.1 | 7.4 MiB | 14.4 MiB | 1.2% |

The player has no window, so it has no frame time. Its equivalent is the time error of the sound: a maximum of 0.1 ms, with no underruns and no invalid frames.

In a run of 15 minutes with the object stream, the private memory stayed at 10.6 MiB. There were no underruns, and the maximum time error was 2.1 ms.

## The Hearth window

Hearth showed the Play page and played to a silent PipeWire output. Qt drew the window with the processor, because the computer has no graphics processor. Thus the processor time is higher than on a usual computer.

| Stream | Private memory | Resident memory | Processor time |
|---|---|---|---|
| AC-3 5.1 | 109 MiB | 238 MiB | 36% |
| E-AC-3, 8 objects | 112 MiB | 244 MiB | 39% |
| AC-4 5.1 | 105 MiB | 234 MiB | 36% |
| AC-4 5.1.4 | 110 MiB | 243 MiB | 37% |
| TrueHD 5.1 | 105 MiB | 232 MiB | 39% |

The window drew 32 frames each second. In these runs, the work for each frame was 4 ms or less. With the time to show it, 95% of the frames needed 10 ms or less. No frame needed more than 16 ms.

**Long runs.** The private memory did not increase in two runs of 18 minutes. With an E-AC-3 file of 127 MB, it was 225 to 226 MiB. With an AC-4 file, it was 137 MiB from minute 6 to the end.

**Large files.** Hearth reads an AC-3, E-AC-3 or AC-4 track fully into memory, also from a Matroska or MP4 file. Thus the memory increases with the size of the track. With the 127 MB file, it had a peak of 543 MiB while Hearth opened the file. Hearth reads TrueHD from the disk as it plays.

## Output delay

These are the times from a click in Hearth to the change in the sound, at a stereo PipeWire output. Each is the median of three, but the time to open a file is from one run.

| Operation | Time |
|---|---|
| Open a file (from the start of the program to the first sound) | 460 ms |
| Decrease the volume | 1480 ms |
| Increase the volume | 1490 ms |
| Pause | 23 ms |
| Play | 12 ms |

A change of the volume is late because Hearth applies it before the sound goes into the queue for the output. The queue holds 1.37 s in stereo at 48 kHz. A pause stops the output immediately, and does not wait for the queue. The times do not include the delay of a sound card or a receiver.

## Hearth for Android

!!! warning "An emulator, and not a device"
    The emulator had no hardware acceleration, and drew with the processor. The memory is a guide. The frame times show the emulator, and tell you nothing about a TV box.

The app decoded an AC-3 5.0 karaoke stream and showed the lyrics for 74 s on Android 11 at 1080p. We made this build for x86-64.

| Item | Emulator |
|---|---|
| Memory (total PSS) | 35.7 MiB |
| Native heap | 21.2 MiB |
| Java heap | 3.0 MiB |
| Change of the memory in the run | 1.3 MiB |
| Frame time, median | 77 ms |
| Frame time, 95% of the frames | 150 ms |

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
