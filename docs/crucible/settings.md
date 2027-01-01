# Settings

To open this page, press `Ctrl+3`, use the page switch in the header, or click **Settings…** in the tray menu. The
page has nine blocks with numbers. If the window is wide, the page has two columns. If not, it has one.

There is no Apply button. Each control writes its setting immediately. Crucible keeps the settings for each user
in the settings store of Qt, with the organisation `iclforge` and the application `Crucible`:

- Windows: the registry
- Linux: an INI file in `~/.config/iclforge/`.

If the computer has settings from the Desktop Atmos demo, Crucible copies them at the first start. It does not
delete the settings of the demo.

Crucible also keeps the size and the position of the window (`window/geometry` and `window/maximised`), and uses
them at the next start. If that position is on a screen that is not connected, the system selects a new position.
The minimum size is 960×620, and the size at the first start is 1480×820.

**Four settings start the stream again:** the latency, the bitrate, the split default, and the name of the silent
device. The sound stops for a short time, and the status strip shows the new condition.

![The Settings page: the silent device block with its warnings, the signing key, latency, codec, appearance and behaviour](screenshots/crucible-settings.png)

*The page with no silent device. The signing key comes from the environment.*

## 01 Silent device: where applications play

This block is different on each platform. [The signal path](signal-path.md) explains the silent device, and why
there are two devices. [Install and first run](install.md) tells you what to do on your platform.

The card shows three facts, each with a tick or a warning:

1. **If the silent device is there.** This is an endpoint with a name that agrees with the filter.
2. **If the applications play to it.** The card shows if it is the default output, and if not, which device is.
3. **What prevents it.** You see this only if there is no silent device.

If there is no silent device, there is a button: **Install driver** on Windows, or **Create device** on Linux.
**Check again** reads the condition of the computer again and changes nothing.

**On Windows** the silent device is a kernel driver, because Windows has no other way to make a render endpoint.
The release archive contains only the scripts that install and remove it. Until Microsoft attestation signs the
driver, build it from source, and set the folder of its package in Advanced. The install button runs the script as
an administrator. Windows loads a test-signed driver only if test signing is on and memory integrity is off.

**On Linux** you install nothing. Crucible makes a PipeWire `support.null-audio-sink` node with the name
"Crucible (silent)" while it runs. It is not necessary to be an administrator.

**On macOS** you install nothing. A process tap mutes each application when it captures it, so Crucible does not
change the default output. Thus the page does not show this card on macOS
(`apps/crucible/engine/src/platform/macos/virtual_device.cpp`). There is no recorded run on a Mac
([Install](install.md#macos)).

### Advanced

This section is closed by default. It is for a build from source, and for an unusual computer.

- **Driver folder** is the folder of `install.ps1`, `remove.ps1` and a driver package that you built. The default is
  the folder of the scripts adjacent to the application. In a checkout, it is `apps/crucible/windows/driver`. This
  row is only for Windows.
- **Remove driver** / **Remove device** removes what the button above installed or made. On Linux, the button is
  grey after the node exists, so you must quit Crucible to remove the node. The source shows this, but there is no
  recorded test of it.
- **Silent device** is the name filter. Crucible uses each endpoint that has this text in its name as a silent
  device, and does not select it for its output. The default is "Crucible Silent Output" on Windows and "Crucible
  (silent)" on Linux. If there is no driver, you can enter the name of a different endpoint that you cannot hear
  ([Install](install.md#without-the-driver)). A change starts the stream again.

## 02 Signing key

Objects need a signing key. Without a key, the stream is only the 5.1 bed, and your positions pan in it.
[The room page](room.md#what-height-and-depth-do-and-what-they-do-not) explains the effect on height and size.

**Browse…** selects a key file, and **Clear** removes the selection. A dot with a colour and one sentence show the
result. A restart is not necessary, because Crucible makes a new encoder and probes the output again.

Crucible keeps only the **path** of the file, below `signing/` in the settings. If you select no file, Crucible uses
the environment, as `forge` does: `ICLFORGE_SIGNING_KEY_FILE` is the name of a key file, and `ICLFORGE_SIGNING_KEY`
is the key. Crucible does not write the key or its path to a log or to the diagnostics file. See
[Saving a diagnostics file](troubleshooting.md#saving-a-diagnostics-file).

## 03 Latency

The setting is **Normal · 32 ms frames** or **Low · 5.3 ms frames**. A change starts the stream again.

Low latency makes the E-AC-3 frame one block long. The bitrate increases to 1.5 Mb/s, so that the metadata of fifteen
objects fits in the short frame. It does not change the decode delay of the receiver. AC-3 has no short frame. On a
Dolby Digital 5.1 output, Crucible collects six blocks for each AC-3 frame, so the frame stays at 32 ms.

We measured the full chain on one Windows computer with a stereo output. It took about 108 ms with normal latency, and about
91 ms with low latency ([the measurement](../platforms/windows-demo.md#low-latency-mode)). There is no measurement through a receiver.
[Troubleshooting](troubleshooting.md#sound-is-behind-the-picture) gives an estimate.

The setting has no effect on the pinned **TrueHD 5.1** mode, and the page tells you this. See
[What the TrueHD mode costs](signal-path.md#what-the-truehd-mode-costs).

## 04 Codec

**Bitrate** is automatic, or one of seven fixed rates from 256 kb/s to 2048 kb/s. Automatic is 448 kb/s, or 1536 kb/s
in low latency. A change starts the stream again. The setting has no effect on the pinned **TrueHD 5.1** mode, which
is lossless and has a variable rate. Its encoder declares a peak of 18 Mb/s. The 24-bit PCM of the bed at 48 kHz is
6.9 Mb/s.

**Split stereo applications into two objects** is the default for the applications that Crucible finds from now on.
For one application, the **Split** button on its card on the Room page overrides this default. A split uses a second
slot. If there are not two free slots, the application stays in the bed until there are. A change starts the stream
again, and thus also applies to the applications in the list.

## 05 Appearance

**Theme** is System, Light or Dark. System follows the colour scheme of the platform, also while the window is open.

**Palette** is System, Signal, Ink or Console. Signal is red, Ink is blue, and Console is amber. System gets its accent
from the desktop and uses the neutral colours of Ink. The tests measure the contrast of the palettes. See
[Colour and contrast](accessibility.md#colour-and-contrast).

**Language** is System, English, French, German, Spanish, Arabic, Hebrew or Yiddish. A change applies immediately, and
also changes the font and the direction of the layout if necessary. System uses the language of the desktop.

All the text of the window has a translation in the six languages. A machine made the translations, and there is no recorded
review by a speaker of the languages. The window has a note about this. See [Languages](localisation.md).

**Text size** is 100%, 125%, 150%, 175% or System. See [Text size](accessibility.md#text-size).

**Motion** is System, Reduced or Full. See [Motion](accessibility.md#motion).

**3D layout** is the speaker layout that the [3D room](room.md#the-3d-view) draws: Auto, 5.1, 7.1 or 7.1.4. Auto
shows 5.1 when the stream is only the bed, and 7.1.4 when there are objects. It does not change the stream.

## 06 Behaviour

**Move the default output to the silent device on launch.** The default is off. If it is on, Crucible changes your
default output when it starts, and sets the previous one again when you quit. This is the same setting as the tick in
the [first-run dialog](install.md#first-run).

**Keep running in the tray when the window is closed.** The default is on, if there is a tray. When you close the
window, the engine continues, and the applications stay on the silent device. Use the tray icon to show the window
again. When you quit from the tray, Crucible sets your previous default output again.

If the session has no tray, you cannot use this setting, and Crucible quits when you close the window. A note shows
the reason. See [Troubleshooting](troubleshooting.md#there-is-no-tray-icon).

The tray menu has no submenus. It shows the signal path as a heading with a maximum of seven items. On Linux, a menu in
the tray menu stopped the window in nine or ten of ten starts, because of a Qt bug
(`apps/crucible/ui/src/platform/linux/tray_support.cpp`).

**Show applications with no audio.** The default is on. It shows the applications that have a window but no audio
session, in grey. If it is off, you see them only if you place them. This applies to Windows. On Linux, an application
without a stream is not in the list
([An application is not in the list](troubleshooting.md#an-application-is-not-in-the-list)).

**Show background processes in the room.** The default is off. These processes have sound but no window, for example
the process of a virtual machine. They stay in the bed in the two conditions.

This setting also applies only to Windows. On
Linux, there is no general way to find out if a process has a window. Thus Crucible shows all the processes that
have an audio stream.

## 07 Diagnostics

**Save diagnostics…** writes a text file for a bug report, and the page then shows where the file is. The dialog
suggests a name with the date, in your Documents folder. The file contains the names of your audio devices and of the
applications that run. It does not contain the signing key, its path, or the value of an environment variable. Read
the note above the button, and the file, before you attach the file.
[Saving a diagnostics file](troubleshooting.md#saving-a-diagnostics-file) gives the full contents.

**Let a Tracy profiler connect** is for a performance problem. It applies until Crucible closes. See
[Profiling with Tracy](../profiling.md).

## 08 Lyric events out

Crucible can send the position of the [lyrics](room.md#06-lyrics) through OSC, for example to a lighting console or a
show-control system. **It is off by default.** It sends only these events. It sends no audio, and it receives nothing.

- **Send the lyric strip's events over OSC** is the switch. When it is off, no socket is open.
- **Send to** is an IPv4 address. For this computer, enter `127.0.0.1` or `localhost`. Crucible does not look up a host
  name, and the page tells you if you enter one.
- **Port** is the UDP port, from 1 to 65535. The default is 9000.
- **Lines**, **Words** and **Position, ten times a second** select the messages. Lines and Words are on, and Position is
  off.

Each message starts with the name of the application. The times are in milliseconds from the start of the song. The
text is UTF-8, with a maximum of 480 bytes.

| Address | Arguments | When Crucible sends it |
|---|---|---|
| `/crucible/lyrics/state` | `s` app, `s` state | the strip starts to follow the song (`following`), stops (`stopped`), or you clear the lyrics (`cleared`) |
| `/crucible/lyrics/line` | `s` app, `i` line, `s` text, `i` start, `i` end | the line changes. Between two lines, the line is `-1` and there is no text |
| `/crucible/lyrics/word` | `s` app, `i` line, `i` word, `s` text, `i` start, `i` end | the word changes (only in a file with times for the words) |
| `/crucible/lyrics/position` | `s` app, `i` position | ten times each second, if **Position** is on |

Each message is one OSC 1.0 message in one UDP datagram, without bundles or time tags. UDP does not confirm that a
message arrives, so the page cannot tell you if the system receives it. The events use the position of the strip, from a
media session or from Start.

## 09 About

**About Crucible…** opens the About window. You can also open it with the **?** in the header, `F1`, or **About…** in the
tray menu. It shows the version, the build, the licence and the repository. **Licences…** lists the other software in this
build with its licences. The Settings pages of Forge and Hearth open their About windows in the same way.
