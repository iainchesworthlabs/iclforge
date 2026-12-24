# Hearth Player for Windows

`hearth-player` is a Sendspin player that uses the speakers of the computer. It gets streams from a server such as Music Assistant, Hearth or `hearth-testserver`.

- **AC-3 and E-AC-3, with Dolby Atmos objects,** come with no change through `_iclforge_player@v1`. The player decodes them, and renders the objects to the speakers of the computer. The default is stereo.
- **PCM, FLAC and Opus** come through `player@v1`.

The player uses the same sink code as `hearth-testsink` (`libs/sink`, with the pairing, the stores and the decoder). Its output is a device, and the output of the test sink is a WAV file.

## Running it

```bash
hearth-player --list-devices
hearth-player --device null --address 127.0.0.1 --port 0 --no-mdns
hearth-player
```

With no options, the player advertises `_sendspin._tcp` on port 8928 as `hearth-pc-<computer name>`, and plays to the default output. It shows its `client_id` and a pairing token. To pair with a code, type `window` on the standard input, and then start the pairing on the server. The player shows the code. It accepts a code for five minutes, and plays silence during that time. `cancel` stops this.

| Option | Function |
|---|---|
| `--device ID` | Plays to the output with this id, from `--list-devices` |
| `--device null` | Plays to no output, in real time. The tests use this. |
| `--speakers 5.1`, `--speakers 7.1` | Plays to a surround device. Set the same speakers for the device in the sound settings of the computer. |
| `--pair static --static-code DIGITS` | Uses a fixed code. Type `window` on the standard input to permit a pairing. |
| `--pair none --unpaired-access` | Accepts all servers |
| `--state` | Sets a different folder for the identity and the pairing key |
| `--help` | Lists the other options |

The player keeps its identity and its pairing key in `%LOCALAPPDATA%\hearth-player`. Thus a paired server can connect again without a code. It also keeps the name that a paired server gives it, until you give a different name with `--name`.

## What it lists

| Role | Formats |
| --- | --- |
| `_iclforge_player@v1` | `ac3` and `eac3`. It reconstructs the objects and renders them to the speakers. |
| `player@v1` | `pcm`, `flac` and `opus`, in stereo at 48 kHz and 16 bits. PCM and FLAC also at 44.1 kHz and 24 bits, and with six or eight channels if you use `--speakers`. |

The player does not list AC-4. The extension role gives the layout and the number of outputs, and thus a server knows what to send. The channels have the order of a sound device: `L,R,C,LFE,Ls,Rs` for 5.1, and `L,R,C,LFE,Lrs,Rrs,Ls,Rs` for 7.1.

## How it keeps time

Each burst has the time at which it must play, on the clock of the player. The player keeps the decoded frames until 150 ms before that time, and then puts them in the queue of the device.

When a burst must play, the player asks the device when the sound will come out. This includes the queue of the device and the delay of the platform. The difference is the **sync error**. The player corrects it as follows:

- **At the start of a stream,** the first burst sets the alignment, with silence if it is early.
- **During the stream,** the player calculates an average of the error for about sixteen bursts. If the average is more than one millisecond, the player removes or adds some frames (`trimmed`). Thus a sound card that is 300 ppm slow stays within some milliseconds.
- **If the error is more than 25 ms,** the player corrects it immediately, and counts it (`corrected`). It removes frames if the sound is late, or plays silence if it is early. This limit is one and a half periods of the shared mode of WASAPI. The position from the platform is not more accurate than that.

`stream/clear` removes the frames that wait, and flushes the device.

The console shows a status line each two seconds during a stream, and when the state changes. It has these values:

- the state, the codec and the number of channels
- the objects, and whether they were placed. `not-placed` is correct for this player, because it folds them into the mix.
- the frames that wait, the underruns and the invalid chunks
- the last sync error, the largest one, and the corrections.

## The firewall

A server connects to TCP port 8928, and finds the player with mDNS (UDP 5353). Windows asks about these the first time that a program listens on a network.

The first time that `hearth-player` starts on an address that is not a loopback address, it starts again one time with administrator rights. It then adds an inbound rule for its own executable. The User Account Control prompt asks you for this. If you refuse, the player operates on this computer only, and other computers cannot connect to it. `--address 127.0.0.1` never asks. The player makes no other change to the settings of Windows.

## How Music Assistant sees it

The player shows as a Sendspin player with the name `hearth-pc-<computer name>`. It lists `player@v1` and `_iclforge_player@v1`, with its layout (`2.0` by default), its outputs, `ac3` and `eac3`. A server that knows the extension role can send the coded stream, with its Atmos objects. All other servers send PCM.
