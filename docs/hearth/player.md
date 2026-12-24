# hearth-player: a sink with no window

`hearth-player` makes a computer a network sink. A server that lists it ([Hearth](index.md), Music
Assistant, `hearth-testserver`) sends it a stream, and it plays the stream through the computer's
speakers at the same moment as the other sinks of the group. It runs on Windows, Linux and macOS, in a
terminal, and it does not need Qt.

It is built on the same sink as the test sink and Hearth for Android (`libs/sink`): the pairing, the
stores, the decoder and the timing. `hearth-testsink` writes a WAV file and stays a development tool.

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

With no options it advertises `_sendspin._tcp` on port 8928 as `hearth-pc-<computer name>`, plays to
the default output, and prints its `client_id`, a pairing token and, when a server asks to pair, the
pairing code. `--device` takes an id from `--list-devices`. `--device null` plays to nowhere in real
time, which is what the tests use. `--pair static --static-code DIGITS` offers a fixed code
(`window` on standard input opens it), and `--pair none --unpaired-access` admits any server.
`--help` lists the rest.

The identity and the pairing key are kept between runs, so a server that has paired once needs no
second code. `--state` chooses another place.

| System | Where they are kept |
|---|---|
| Windows | `%LOCALAPPDATA%\hearth-player` |
| Linux | `$XDG_DATA_HOME/hearth-player`, or `~/.local/share/hearth-player` |
| macOS | `~/Library/Application Support/hearth-player` |

## What it plays

| Role | Formats |
| --- | --- |
| `_iclforge_player@v1` | `ac3`, `eac3`, `ac4` and `truehd`, sent as they are coded and decoded here. Objects are placed on the speakers of the layout |
| `player@v1` | `pcm`, `flac` and `opus`, 48 kHz 16-bit (PCM and FLAC also 44.1 kHz and 24-bit). PCM and FLAC also at the width of the layout, when that is 5.1 or 7.1 |

A server's choice of karaoke vocals is followed for AC-3 and E-AC-3. A server's volume and mute are
applied in the player, with a short ramp.

## The speaker layout

`--layout` says which speakers the player renders to. The default is `2.0`. It takes a name (`5.1`,
`7.1.4`), a list of speakers (`"L R C lfe Ls Rs"`), or `auto`, which asks the device. The player states
the layout and its number of outputs to each server, so a server that renders for its sinks knows what
is wanted.

Each speaker's samples go to the device channel that has that speaker. The order comes from the
platform: the channel mask on Windows, the channel map on ALSA, the named positions on PipeWire and the
device's preferred layout on macOS. An ALSA device with no channel map is given the samples in the
order of the channel mask.

A multichannel PCM stream is read in the order of the layout's speakers (5.1 is L, C, R, Ls, Rs, LFE).
A multichannel FLAC stream is read in the order FLAC defines (RFC 9639 section 9.1.3).

## The words of a song

When a karaoke item comes with a lyrics file, the player follows the words on its own clock.
`--lyrics lines` prints each line as it is sung, and is the default. `--lyrics live` redraws one view
in a terminal, with the word that is being sung marked. `--lyrics off` prints none.

## How it keeps time

Every burst carries the time, on the player's clock, it is due. The player holds decoded frames
until they are within 150 ms of that time, then queues them on the device. When a burst is due it
asks the device when the frame would be heard (the device's queue and the delay the platform adds)
and compares: the difference is the **sync error**. The first burst of a stream sets its alignment,
with silence if it is early. After that the device's clock, which is not the player's, is followed a
frame or a few at a time: the error is smoothed over about sixteen bursts, and when the smoothed error
is above a millisecond, bursts drop or gain frames (`trimmed`). A sound card that runs 300 ppm slow
thus stays within a few milliseconds. An error beyond 25 ms is corrected at once, by dropping frames
if it is late and by playing silence if it is early, and is counted (`corrected`). That limit is a
period and a half of WASAPI's shared mode, which is as fine as the platform's position is.
`stream/clear` drops what is waiting and flushes the device.

When the device goes away in the middle of a stream, the player tries to open it again once a second
and takes up the stream where it then is.

The status line, printed every two seconds while a stream plays and when the state changes, shows the
state, codec, channel count, objects and whether they were placed, frames waiting, underruns, invalid
chunks, the newest sync error, the worst, and the corrections made.

## The firewall

A server reaches the player at TCP port 8928, and finds it by mDNS (UDP 5353).

- **Windows** asks about both the first time a program listens on a real interface. When it is first
  started on a non-loopback address, `hearth-player` starts itself again elevated, once, to add an
  inbound rule for its own executable, and the User Account Control prompt is the question. If you
  decline, the player works on this computer only. `--address 127.0.0.1` never asks.
- **Linux** has no prompt. If the distribution's firewall is on, open the two ports.
- **macOS** may ask whether the program can accept incoming connections and find devices on the local
  network. Allow both.

## How Music Assistant sees it

It is a Sendspin player named `hearth-pc-<computer name>`, with `player@v1` and `_iclforge_player@v1`
listed. A server that knows the second role sends the coded stream. A server that does not sends PCM,
as for any player.
