# Crucible

Crucible captures each application separately and puts it in a Dolby Atmos scene. You can set the position of
an application in the room, or send it to the fixed 5.1 bed. You can also split its stereo channels into two
objects. The output agrees with the audio device that you select.

!!! note "Status: Windows and Linux operate on real hardware. macOS builds, but there is no recorded run"
    There are recorded runs on real hardware for Windows and Linux. macOS compiles, and CI runs its tests.
    There is no recorded run of the application on a Mac, and it did not capture or play audio there. The
    process tap is off unless you set `ICLFORGE_MACOS_PROCESS_TAP`. CI builds a macOS archive, but no release
    contains it. See [Where each platform stands](#where-each-platform-stands) and the
    [promotion record](design/promotion.md).

## What it does

1. **Install Crucible.** On Windows, the driver for the silent device is separate. You must build it and
   install it. Linux makes a silent node while Crucible runs. macOS does not use a silent device.
2. **Send the applications to the silent device.** Use Crucible or the sound settings of the system. The
   device stops their direct output.
3. **Crucible captures each application separately.** It shows each one in a room, as an icon with a level
   ring. An application appears when it starts to play, and stays while it runs.
4. **Drag an application to a position**, in the plan and in the elevation. The application is then a dynamic
   object at that position. To put it back in the bed, click **Send to bed**, double-click its marker, or
   press `Delete`.
5. **The output agrees with your hardware.** If you connect or disconnect a device, Crucible changes the mode
   and does not restart.

| Device | What it gets |
|---|---|
| Atmos receiver on HDMI | E-AC-3 JOC with the objects |
| Dolby Digital receiver | AC-3 5.1, with the positions panned into the bed |
| TV | decoded multichannel PCM |
| Headphones | the decoded objects through the renderer of the operating system, if there is one and there is a signing key |

![Crucible's Room page with two applications placed: the application list on the left, the plan and elevation in the centre, and the signal path on the right](screenshots/crucible-room.png)

*Hearth and Microsoft Edge play, and each one has a slot. This computer has no silent device, and the signal
path shows a warning.*

Crucible mixes all other applications into the 5.1 bed. The full-screen application in front also goes to the
bed.

The room can also show the lyrics of the selected application, in time with the song. You can import a lyrics
file (`.lrc`, SubRip, Advanced SubStation Alpha or MIDI karaoke) or the picture of a CD+G disc. See
[The room, Lyrics](room.md#06-lyrics).

## The four things it needs from a system

1. **Enumerate** the applications that play.
2. **Tap** each application separately.
3. **Silence** their direct output, so that you hear only the output of Crucible.
4. **Bitstream** the encoded result to a receiver.

The capture of an application does not stop its usual output. The silent device prevents double sound.
[Install and first run](install.md) explains the differences between the platforms.

## Where each platform stands

| | Windows | Linux | macOS |
|---|---|---|---|
| Enumerate and tap | yes | yes, on real hardware | compiles. Crucible refuses the tap unless you set `ICLFORGE_MACOS_PROCESS_TAP`. There is no recorded capture |
| Silence | a kernel driver that you build from source, test-signed only. [See below](#the-silent-device) | a PipeWire node. You install nothing | the tap mutes the application, and no device is necessary. It compiles, but there is no recorded tap |
| Bitstream to a receiver | `PassthroughSink` operates through `forge` ([see Windows](../platforms/windows.md#audio-backend-wasapi)). There is no test of Crucible with a receiver | yes. The receiver showed 5.1 DD+, and Atmos/DD+ with objects | there is no recorded playback |
| The window | yes | yes, on a Raspberry Pi | CI builds it and runs its tests. There is no recorded run on a Mac |

**Windows** has the longest record: the room, the tray and the driver operate. The silent device is a kernel
driver that is **test-signed only**. The release archive contains only the scripts that install and remove it.
Until Microsoft attestation signs the driver, you must build it from source. Windows loads it only if test
signing is on.

**Linux** has the engine, the console runner, the window and the platform services, on PipeWire. On a real
receiver it played 5.1 E-AC-3 from a test file, and E-AC-3 with Atmos objects from live applications.

- Crucible must have PipeWire, because ALSA cannot capture each application separately. See the
  [promotion record](design/promotion.md#alsa-or-pipewire).
- The application icons come from the icon theme and the `.desktop` files.
- The full-screen rule is on with X11. It is off with Wayland, where no application can find out which window
  is full-screen.
- The tray icon appears if the desktop has a StatusNotifier host. If there is no host, Crucible tells you. See
  [Troubleshooting](troubleshooting.md#there-is-no-tray-icon).

**macOS** uses Core Audio process taps, which mute an application when they capture it. The code compiles, and
the two macOS CI jobs run its tests. On an Apple Silicon CI computer, the first tap did not return from
`AudioDeviceCreateIOProcID`. Thus Crucible refuses the tap unless you set `ICLFORGE_MACOS_PROCESS_TAP`. It
lists the applications that use sound and shows them in the room, but captures none of them.

A test on a Mac is still necessary. It must have a desktop session, an audio device, and a Developer ID
certificate so that the operating system shows the capture consent prompt.

## The silent device

The silent device discards the usual output of the applications while Crucible plays its mix.

**On Windows** it is a virtual audio device with the name "Crucible Silent Output". The release archive
contains only the install and remove scripts. A driver that you build and install stays on the computer until
you remove it.

**On Linux** you install nothing. Crucible makes a PipeWire node with the name "Crucible (silent)" while it
runs. The node goes away when Crucible quits. There is no driver, no signature and no password.

**On macOS** there is no silent device. Crucible makes the tap with `CATapMutedWhenTapped`, which mutes each
application when the tap captures it. Crucible does not change the default output. This is what the code does,
but there is no recorded run of it on a Mac.

## Objects, and what the bed is

The encoder carries a 5.1 bed and a maximum of 15 dynamic objects. The bed uses five of these object slots, at
the L, R, C, Ls and Rs speaker positions. Thus there are **ten slots for the applications that you place**.

Crucible folds each application to one signal, so one application is one object. You can **split** a stereo
application into two objects, one on each side of its position. This uses a second slot. If there are not
sufficient slots, Crucible refuses the split and tells you.

Two things always go to the bed:

- all the applications that you did not place
- the full-screen application in front, because the 7.1 output of a full-screen game *is* the bed.

On Linux with X11, Crucible reads `_NET_WM_STATE` and `_NET_WM_PID` of the active window to apply the
full-screen rule. With Wayland the rule is off. The Room page shows which condition applies.

## Codecs

Crucible sends E-AC-3 or AC-3 to a receiver. For PCM surround, stereo and headphones, it decodes that stream
and plays the result. Atmos is E-AC-3 with a JOC object layer. The stream is a 5.1 E-AC-3 or AC-3 bed if there
is no signing key, or if the receiver accepts only AC-3.

Crucible has no AC-4 mode. It places PCM as Atmos objects for a receiver, and we found no receiver that
accepts AC-4.

Crucible can also encode its 5.1 bed as TrueHD. You must pin this mode. It has no objects, and it is lossless
from the 24-bit values of the mix. These endpoints can get TrueHD:

- ALSA
- a PipeWire sink that has TrueHD in its list of codecs. This list comes from the receiver.
- a WASAPI endpoint that accepts the format in exclusive mode.

On macOS, an endpoint accepts TrueHD if it has an eight-channel, 16-bit PCM format at the necessary rate. Apple
does not document this use, so [read the warning](signal-path.md#what-the-mode-line-means) before you pin the
mode. The tests of the mode use simulated devices, and there is no recorded playback on a receiver. The automatic selection does not use TrueHD until there is a test with a receiver
([the roadmap](https://github.com/iainchesworthlabs/iclforge/blob/main/ROADMAP.md#library--truehd-module-was-im5-partial)).
TrueHD Atmos is not available.

## Objects need a signing key

Some decoders examine the tag of the object container. Such a decoder can refuse an unsigned container and not
play the bed. Thus, without a key, Crucible sends no object metadata, only 5.1. Your positions then pan in the
bed, but the height has no effect. We tried an unsigned container on one Atmos receiver, and it played the 5.1
bed ([Raspberry Pi passthrough](../platforms/raspberry-pi.md#live-hdmi-passthrough-to-a-real-receiver)).

Crucible reads the key at runtime, from a path in Settings or from the environment variables that `forge` also
reads. The key is not in the program or in a package, and Crucible does not write it to a log. The
[diagnostics file](troubleshooting.md#saving-a-diagnostics-file) does not contain the key or its path. See
[Object signing](../concepts/object-signing.md).

## Where to go next

- [Install and first run](install.md): each platform, and the silent device
- [The room](room.md): the rail, the views, the ten slots, and how to place an application with the keyboard
- [The signal path](signal-path.md): the two devices that Crucible uses, and why there are two
- [Settings](settings.md): each block of the Settings page, and the differences between the platforms
- [Keyboard and screen readers](accessibility.md): the keys, the focus order and the announcements
- [Languages](localisation.md): the seven languages of the window, and the right-to-left layout
- [Troubleshooting](troubleshooting.md): no sound, double sound and other problems
- [The promotion plan](design/promotion.md): the design record, and what has no test
- [Crucible QML feature coverage](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/crucible/ui/tests/FEATURE_COVERAGE.md):
  what the QML tests do
