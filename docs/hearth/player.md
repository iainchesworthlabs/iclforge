# hearth-player: a sink with no window

`hearth-player` makes a computer a network sink. It gets a stream from a server such as [Hearth](index.md), Music Assistant or `hearth-testserver`. It plays the stream through the speakers of the computer, at the same time as the other sinks of the group. It operates in a terminal on Windows, Linux and macOS, and does not need Qt.

- **AC-3, E-AC-3, AC-4 and TrueHD** come with no change through `_iclforge_player@v1`. The player decodes them, and renders the objects to the speaker layout.
- **PCM, FLAC and Opus** come through `player@v1`.

The player uses the same sink code as Hearth for Android and `hearth-testsink` (`libs/sink`, with the pairing, the stores, the decoder and the timing). The output of `hearth-testsink` is a WAV file. It is a development tool.

!!! note "Status on 2026-12-24"
    The tests run the player on Linux, with a model of a sound device and with the null device. There is no run on a Mac. There is no recorded run of a wide layout through a multichannel receiver.

## Install

| System | Package |
|---|---|
| Windows x64 | `iclforge-hearth-player-<version>-win64.zip` |
| Linux x86_64 and aarch64 | `iclforge-hearth-player_<version>_<arch>.deb`, an `.rpm`, or `iclforge-hearth-player-<version>-Linux-<arch>.tar.gz` |
| macOS, Apple Silicon and Intel | `iclforge-hearth-player-<version>-Darwin.zip` |

The release workflow makes these packages, but no release has them at this time. Until then, build the target `hearth-player` from the source with `ICLFORGE_BUILD_HEARTH` on ([Building](../building.md)). The macOS program has no Developer ID signature. Thus macOS asks you before it runs a copy that you downloaded.

!!! note "Status as of 2026-12-24"
    The tests run the player on Linux, over the loopback, against a model of a sound device and the
    null device. It has not been run on a Mac. A run of the wide layouts through a multichannel
    receiver has not been recorded.

## Install

| System | Package |
|---|---|
| Windows x64 | `iclforge-hearth-player-<version>-win64.zip` |
| Linux x86_64 and aarch64 | `iclforge-hearth-player_<version>_<arch>.deb`, an `.rpm`, or `iclforge-hearth-player-<version>-Linux-<arch>.tar.gz` |
| macOS, Apple silicon and Intel | `iclforge-hearth-player-<version>-Darwin.zip` |

The release workflow makes these packages. No release has carried them yet, so build from source until
one does: the target is `hearth-player`, in any build with `ICLFORGE_BUILD_HEARTH` on
([Building](../building.md)). The macOS program has no Developer ID signature, so macOS asks before it
runs a downloaded copy.

## Run it

```bash
hearth-player                                  # the default output, in stereo
hearth-player --list-devices
hearth-player --device <id> --layout auto      # the speakers the device says it has
hearth-player --layout 5.1 --lyrics live
hearth-player --device null --address 127.0.0.1 --port 0 --no-mdns
```

With no options, the player advertises `_sendspin._tcp` on port 8928 as `hearth-pc-<computer name>`, and plays to the default output. It shows its `client_id` and a pairing token. When a server asks to pair, it also shows the code.

| Option | Function |
|---|---|
| `--device ID` | Plays to the output with this id, from `--list-devices` |
| `--device null` | Plays to no output, in real time. The tests use this. |
| `--layout` | Sets [the speaker layout](#the-speaker-layout). The default is `2.0`. |
| `--lyrics lines`, `live` or `off` | Sets how it shows [the words of a song](#the-words-of-a-song) |
| `--pair static --static-code DIGITS` | Uses a fixed code. Type `window` on the standard input to permit a pairing. |
| `--pair none --unpaired-access` | Accepts all servers |
| `--state` | Sets a different folder for the identity and the pairing key |
| `--help` | Lists the other options |

The player keeps its identity and its pairing key. Thus a paired server can connect again without a code.

| System | Folder |
|---|---|
| Windows | `%LOCALAPPDATA%\hearth-player` |
| Linux | `$XDG_DATA_HOME/hearth-player`, or `~/.local/share/hearth-player` |
| macOS | `~/Library/Application Support/hearth-player` |

| System | Where they are kept |
|---|---|
| Windows | `%LOCALAPPDATA%\hearth-player` |
| Linux | `$XDG_DATA_HOME/hearth-player`, or `~/.local/share/hearth-player` |
| macOS | `~/Library/Application Support/hearth-player` |

## What it plays

| Role | Formats |
| --- | --- |
| `_iclforge_player@v1` | `ac3`, `eac3`, `ac4` and `truehd`. The player decodes them, and puts the objects on the speakers of the layout. |
| `player@v1` | `pcm`, `flac` and `opus`, in stereo at 48 kHz and 16 bits. PCM and FLAC also at 44.1 kHz and 24 bits. If the layout is 5.1 or 7.1, PCM and FLAC also have that number of channels. |

For AC-3 and E-AC-3, the player obeys the karaoke vocals that the server selects. It also applies the volume and the mute of the server, with a short ramp.

## The speaker layout

`--layout` sets the speakers that the player renders to. The default is `2.0`. The value can be a name (`5.1`, `7.1.4`), a list of speakers (`"L R C lfe Ls Rs"`), or `auto`, which asks the device. The player tells each server the layout and the number of outputs. Thus the server knows what to send.

The samples of each speaker go to the device channel that has that speaker. The sequence comes from the platform:

- **Windows:** the channel mask
- **ALSA:** the channel map. If there is none, the player uses the sequence of the channel mask.
- **PipeWire:** the named positions
- **macOS:** the preferred layout of the device

The player reads a multichannel PCM stream in the sequence of the layout. For 5.1, this is L, C, R, Ls, Rs, LFE. It reads a multichannel FLAC stream in the sequence of the FLAC specification (RFC 9639, section 9.1.3).

## The words of a song

If a karaoke item has a lyrics file, the player shows the words in time, on its own clock.

- `--lyrics lines` prints each line when it starts. This is the default.
- `--lyrics live` shows the lines in the terminal, and marks the word at that time.
- `--lyrics off` shows no words.

## How it keeps time

Each burst has the time at which it must play, on the clock of the player. The player keeps the decoded frames until 150 ms before that time, and then puts them in the queue of the device.

When a burst must play, the player asks the device when the sound will come out. This includes the queue of the device and the delay of the platform. The difference is the **sync error**. The player corrects it as follows:

- **At the start of a stream,** the first burst sets the alignment, with silence if it is early.
- **During the stream,** the player calculates an average of the error for about sixteen bursts. If the average is more than one millisecond, the player removes or adds some frames (`trimmed`). Thus a sound card that is 300 ppm slow stays within some milliseconds.
- **If the error is more than 25 ms,** the player corrects it immediately, and counts it (`corrected`). It removes frames if the sound is late, or plays silence if it is early. This limit is one and a half periods of the shared mode of WASAPI. The position from the platform is not more accurate than that.

`stream/clear` removes the frames that wait, and flushes the device.

If the device goes away during a stream, the player tries to open it again each second. It then continues at the correct position of the stream.

The console shows a status line each two seconds during a stream, and when the state changes. It has these values:

- the state, the codec and the number of channels
- the objects, and whether they were placed
- the frames that wait, the underruns and the invalid chunks
- the last sync error, the largest one, and the corrections.

## The firewall

A server connects to TCP port 8928, and finds the player with mDNS (UDP 5353).

**Linux** does not ask. If the firewall is on, open the two ports. **macOS** can ask about connections and about devices on the local network. Permit the two.

**Windows** asks the first time that a program listens on a network. The first time that `hearth-player` starts on an address that is not a loopback address, it starts again one time with administrator rights. It then adds an inbound rule for its own executable. The User Account Control prompt asks you for this. If you refuse, the player operates on this computer only, and other computers cannot connect to it. `--address 127.0.0.1` never asks. The player makes no other change to the settings of Windows.

## How Music Assistant sees it

The player shows as a Sendspin player with the name `hearth-pc-<computer name>`. It lists `player@v1` and `_iclforge_player@v1`. A server that knows the second role can send the coded stream, with its Atmos objects. All other servers send PCM.
