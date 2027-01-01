# Troubleshooting

The most frequent problems are first. Most of them are about the two devices in
[the signal path](signal-path.md).

## I hear everything twice

The applications play to a device that you can hear. Thus you hear their direct sound *and* the mix from
Crucible.

Station 1 of the path must be a silent device. If it is not, the header shows `⚠ APPS HEARD DIRECT → …`. To
correct this, use the button in the right rail of the Room page.

If there is no silent device:

- **Windows:** the driver is not installed, or Windows does not load it. See
  [Install](install.md#the-silent-device). The Settings page shows if this computer can load a test-signed
  driver.
- **Linux:** Crucible makes its own node, so PipeWire possibly refused it. Run `wpctl status` to make sure
  that a session runs. Then look for "Crucible (silent)" in the list of sinks.

## I hear nothing at all

Examine the three stations in this order:

1. **Look at the condition of the engine.** The Start/Stop button is adjacent to it.
2. **Make sure that station 3 is an endpoint that you can hear.** If there is more than one endpoint, Crucible
   selects one. To select a different one, click "Hear it here" on its row. To let Crucible select again, click
   "Automatic".
3. **Find out if Crucible could not open the endpoint.** Crucible cannot open an output exclusively while other
   applications play to it. Send the applications to the silent device first. See
   [the one rule](signal-path.md#the-one-rule-that-is-not-obvious).
4. **Click Re-probe on the Signal path page** if you disconnected the output device and connected it again.
   Crucible then finds the output and starts it again. It also does this automatically when a device changes.
5. **Make sure that the receiver is on the correct input.** Crucible cannot find this problem.

## Placements pan, but height does nothing

There is no signing key, so there are no objects, and Crucible sends 5.1. Your positions pan in the bed, but the
bed cannot carry height.

Some decoders refuse an unsigned object container and do not play the bed. Thus Crucible sends no object
metadata when there is no key. We tried one Atmos receiver, and it played the bed
([Raspberry Pi passthrough](../platforms/raspberry-pi.md#live-hdmi-passthrough-to-a-real-receiver)). The Room
page tells you about this condition and dims the elevation view.

[Load a key](install.md#a-signing-key-on-any-platform). The mode line then changes from DD+ 5.1 to Atmos.

## An application is not in the list

- **On Linux, it does not play.** This is usually the reason, and it is not a fault. PipeWire has only streams,
  so Crucible cannot find an application that makes no sound. Start the playback, and the application appears in
  half a second. After you place it, it stays in the room while its process runs.
- **On Windows, it does not play.** Crucible lists each application that has a window, but it can tap only those
  with an audio session. An application without a session is grey and shows "no audio". A player that you pause
  keeps its session, so it stays in the list.
- **It is a background process.** Crucible hides a process that has no window, unless you change the setting in
  Behaviour. The process is in the bed in the two conditions. This applies only to Windows. With Wayland, there is
  no way to find out which processes have a window, so the Linux build hides nothing.
- **On Linux, Crucible cannot identify its process.** The process of a stream comes from the Client object of
  PipeWire. If PipeWire does not know the process, Crucible ignores the stream.

The Room page shows the rule for your build.

## A placed application snapped back to the bed

It is in full-screen mode. The full-screen application in front is always the bed, because the 7.1 output of a
full-screen game *is* the bed. The icon shows a lock.

On Linux with X11, the rule is on: Crucible reads `_NET_WM_STATE` and `_NET_WM_PID` of the active window. With
Wayland, the rule is off, because no application can find out which window is full-screen. It is also off in a
build without libxcb. The note on the Room page shows which condition applies.

## The two dots for one application will not move apart

That application is **split**: a stereo application as two objects, one for each channel. You can drag each dot
separately. The centre of the pair moves the two dots. "Standard stereo" puts them back.

A split uses a second object slot. There are ten slots for the applications that you place. If there are not
sufficient slots, Crucible refuses the split and tells you.

## Sound is behind the picture

We estimate that the sound is 150 to 200 ms behind the picture after a receiver decodes it. You
can see this error on video. This is an estimate, because there is no measurement of the full chain.

**Low-latency mode** uses a frame of one block, with a higher bitrate and less headroom. It needs 1.5 Mb/s
or more. At a lower bitrate, the object metadata does not fit in one block, and the encoder refuses it.

The pinned **TrueHD 5.1** mode has no low-latency form. Its encoder waits for 128 access units (107 ms). Crucible then collects a minimum of 150 ms of audio before it sends the first burst. See
[What the TrueHD mode costs](signal-path.md#what-the-truehd-mode-costs).

## Linux: it configured against ALSA and refused to build

This is correct. Crucible cannot use ALSA, because ALSA has no tap for each application. If the headers of ALSA
and PipeWire are both present, the build selects ALSA. Configure again with this command:

```bash
cmake --preset config-linux-gcc -B build/crucible -DICLFORGE_BUILD_CRUCIBLE=ON -DICLFORGE_WITH_ALSA=OFF -DICLFORGE_WITH_PIPEWIRE=ON
```

The `iec958` passthrough of ALSA was the first path that we tested with a real receiver. The PipeWire
passthrough also has a test with a receiver, on one computer
([Install](install.md#what-you-get-and-what-you-do-not)). See [the plan](design/promotion.md#alsa-or-pipewire).

## Linux: the receiver is plugged in and on, but there is no HDMI sink

The kernel finds the receiver, but PipeWire does not. You see these signs:

- `wpctl status` lists only the headphone output.
- The HDMI card has the profiles `off` and `pro-audio`, and neither of them makes a sink.
- `journalctl --user -u wireplumber` has a line such as *"Failed to create alsa_output…hdmi…: Object activation
  aborted: PipeWire proxy destroyed"*.

This is a failure of WirePlumber when you connect a device after a long time. It occurred on our Raspberry Pi
after three weeks. Restart the user services:

```bash
systemctl --user restart pipewire pipewire-pulse wireplumber
```

The `hdmi-stereo` profile then appears. The sink has the `iec958.codecs` property, which WirePlumber reads from
the EDID of the receiver. For an Atmos receiver, it is `[PCM, DTS, AC3, EAC3, TrueHD, DTS-HD]`. If the receiver
gives its codecs, you do not have to write an `iec958Codecs` rule.

If this list contains TrueHD, you can pin the TrueHD 5.1 mode on that sink. On Windows, the driver must accept the
MAT format in exclusive mode. On macOS, the endpoint must have an eight-channel, 16-bit PCM format at the
necessary rate. If you pin the mode and no endpoint accepts it, Crucible selects a different mode and shows the
reason. There is no recorded playback of this mode on a receiver.

## Linux: an endpoint that cannot carry a bitstream is offered one

This is a fault. Crucible must show AC-3 or E-AC-3 only for a sink that has the codec in its `iec958.codecs`
property. A successful connection is not sufficient, because PipeWire accepts an IEC 958 stream on an analogue
output and plays it as noise. If you see a bitstream mode on a headphone output, report it.

## There is no tray icon

Crucible shows a tray icon if the desktop has a StatusNotifier host, which is a panel for tray icons. If there
is no host, the setting "Keep running in the tray when the window is closed" is grey. A note tells you why.
Crucible then quits when you close the window.

Most Linux panels are hosts, but some small window managers are not. To find out, run `busctl --user list | grep
StatusNotifier`.

The tray menu has no submenus. On Linux, a Qt bug stops the window if there is a menu in the tray menu.
[The promotion record](design/promotion.md) gives the details.

## Saving a diagnostics file

In Settings, block 07 (DIAGNOSTICS), click **Save diagnostics…** to write a text file for a bug report. The
dialog suggests `crucible-diagnostics-<date>-<time>.txt` in your Documents folder. The page then shows where the
file is.

The file contains, in this order:

- the version and the build
- the platform: the operating system, kernel, CPU, Qt, the functions of the audio backend, and if the full-screen
  rule can operate
- how Crucible got the signing key, but not where it is
- the counters of the engine, and some that the window does not show: the catch-ups, the tap backlog and the sink
  queue
- the endpoints that the last probe found, and what each one accepts
- the name and the description of each application in the list
- the two devices of [the signal path](signal-path.md), and the last action on the silent device
- the settings of Crucible
- the last 512 messages of the application and the engine, with the oldest first. The times are in seconds from
  the start of the log.

The file does not contain:

- the signing key
- the path of the key file, from Settings or from `ICLFORGE_SIGNING_KEY_FILE`
- the value of `ICLFORGE_SIGNING_KEY` or of any other environment variable
- the paths of the programs in the list.

Crucible makes the report from a fixed list of fields, and the key and its path are not in that list. It writes
the settings below `signing/` as `<withheld>`. Then it removes each form of the key path and of the key from the
full text, because a message could contain one. Two tests examine this rule.

The file does contain the names and IDs of your audio devices, the applications that run, and the version of the
operating system. On Windows it also contains the folder of the driver package. Read the file before you attach
it to an issue.

The file has these limits:

- It has only the last 512 messages. Save the file immediately after the fault.
- If the key path is very short, Crucible removes that text in all the places where it occurs. The report is then
  less useful, but it is safe.
- It does not contain the output of the audio service, for example the PipeWire log on Linux.

## Linux: an application shows a monogram

Crucible found no icon for the application. It looks in this order:

1. the icon name that the application gave to PipeWire
2. the `.desktop` file that agrees with the application
3. the icon theme, with the name of the program.

These facts can help you to find the cause:

- `pw-dump | grep -E '"application\.(name|icon-name|process\.binary)"'` shows what the application gave to
  PipeWire. `application.icon-name` is the name of a theme icon. Most applications give only `application.name`
  and `application.process.binary`.
- Crucible compares the `.desktop` file by application ID (Flatpak), then `TryExec`, `Exec`, `StartupWMClass` and
  `Name`. If a script starts the application, only `StartupWMClass` or `Name` can agree.
- An icon that is only SVG needs Qt SVG (`libqt6svg6`).
- A script, an interpreter or a command-line player (`python3`, `sh`, `aplay`) has no icon. The letter is correct
  for it.

To show the theme, and which of the three steps gave each icon, run
`QT_LOGGING_RULES="crucible.icons.debug=true" crucible`.

## Getting more out of it

The `status` line of the console runner gives the time of the frame and the interval of the loop. It also gives
the underruns, the tap backlog and the sink depth. The window shows the same data. To see the time of each stage of the frame loop,
connect the Tracy profiler ([Profiling](../profiling.md)).
