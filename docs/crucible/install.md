# Install and first run

Crucible plays the combined mix and stops the usual output of each application. Each platform does this in
a different way. Windows uses a silent virtual audio device. Linux makes a temporary PipeWire node. macOS
process taps mute the applications that Crucible captures.

## Windows

### Get it

Download one of these files from the
[releases page](https://github.com/iainchesworthlabs/iclforge/releases). For a computer with an Arm
processor, use the files with `windows-arm64` in the name. There is no test of those files on a computer
with sound.

- **The installer**, `iclforge-crucible-<version>-windows-x86_64.exe`. Start it, and then start Crucible from
  the Start Menu. The installer has no signature, so Windows can show a warning. Releases up to `v1.0.0-rc.1`
  do not have this file.
- **The archive**, `iclforge-crucible-<version>-windows-x86_64.zip`. Extract it to a folder and start
  `crucible.exe`. Releases up to `v1.0.0-rc.1` have `win64` or `win-arm64` in the name.

Each file contains:

- the window (`crucible.exe`) and the console runner
- the Qt runtime
- the scripts that install and remove the driver
- the third-party notices (`NOTICES.txt`) and the licence (`LICENSE.txt`).

The files do not contain the driver. The next section tells you why. Read it before you change a security
setting. In the window, **About > Licences…** shows the same notices.

Crucible has its own download. The main `iclforge` package does not contain it.

### The silent device

Crucible must have a virtual output device that discards its audio. On Windows this device is a kernel
driver, and **the download does not contain it**. The driver is **test-signed**, so a normal computer does
not load it. The project can supply the driver only after it gets an EV certificate and Microsoft
attestation signs the driver.

If you use the download, there is no driver to install. The **Install driver** button is not available, and
a note tells you that the driver folder has no driver package. Test signing does not change this. Do not
change the two security settings below unless you built the driver.

To build the driver, you must have a checkout and the WDK. The sources, the solution and the scripts are in
`apps/crucible/windows/driver`, and the build writes the package below that folder.

1. Build the driver for the processor of your computer (x64 or ARM64). There is no test
   that loads the ARM64 driver.
2. If you use the download, set **Settings > Advanced > Driver folder** to that folder. Crucible in the
   same checkout finds it automatically.
3. Click **Install driver**. This runs the install script as an administrator.

Windows loads a test-signed driver only if test signing is on and memory integrity is off. To set test
signing to on, run this command and then restart the computer:

```
bcdedit /set testsigning on
```

Memory integrity is in **Windows Security > Device security > Core isolation**.

!!! warning "These settings decrease the security of the full computer"
    Change them only on a development computer. Do not change them on a computer that must be safe. After
    Microsoft signs the driver, the package will contain it, and these settings will not be necessary.

After you install the driver, "Speakers (Crucible Silent Output)" is in the sound settings of Windows. The
Settings page of Crucible then shows that the silent device is present.

### Without the driver

The download starts in this condition. Crucible operates correctly: you can use the taps, the positions and
all the output modes. But you also hear the direct sound of the applications, because they play to a device
that you can hear. If you do not want to build the driver, do one of these:

- Set the default output to a device that you cannot hear, for example a monitor without speakers or a
  muted device. Then set the silent-device filter in **Settings > Advanced** to the name of that device.
- Accept the double sound while you try Crucible.

The window shows which of these conditions applies.

## Linux

### Requirements

- **PipeWire.** Crucible captures each application separately, and ALSA cannot do this. If you configure a
  build with ALSA, CMake stops and tells you why.
- `libpipewire-0.3-dev` to build. `pipewire` and a session manager (WirePlumber) to run.
- `libxcb1-dev` for the full-screen rule on X11. This is optional. Without it the rule is off, and the Room
  page tells you why.
- `qt6-svg-dev` to build and `libqt6svg6` to run. This is optional. Some applications have only an SVG icon
  (`org.gnome.*` applications and most Flatpaks). Without Qt SVG, these applications show a letter.

### Get it

Download one of these files from the
[releases page](https://github.com/iainchesworthlabs/iclforge/releases). Release `v0.11.0-beta.1` is the
first one with these files. Releases up to `v1.0.0-rc.1` have `Linux-x86_64` or `Linux-aarch64` in the names of
the archives.

| Computer | Archive | Debian package |
|---|---|---|
| 64-bit Intel or AMD | `iclforge-crucible-<version>-linux-x86_64.tar.gz` | `iclforge-crucible_<version>_amd64.deb` |
| 64-bit ARM, for example a Raspberry Pi 4 or 5 | `iclforge-crucible-<version>-linux-arm64.tar.gz` | `iclforge-crucible_<version>_arm64.deb` |

These packages do not contain Qt. They use the Qt of the system. CI builds them against PipeWire, and
[Releasing](../releasing.md#what-gets-published) explains how they go into a release.

A release can be without the x86_64 files. If the Qt on the build computer is older than 6.8, CI does not
build the window, shows a warning, and continues with the release. For arm64, CI stops with an error if the
window is missing.

### Build it

Build Crucible from a checkout if you changed the source. Also do this if the Qt or PipeWire of your system
is older than the version that CI uses. To make the same packages as a release, run `cpack -D
CPACK_COMPONENTS_ALL=crucible` in the build directory. To build only the programs:

```bash
cmake --preset config-linux-gcc -B build/crucible -DICLFORGE_BUILD_CRUCIBLE=ON -DICLFORGE_WITH_ALSA=OFF -DICLFORGE_WITH_PIPEWIRE=ON
```

```bash
cmake --build build/crucible --target crucible crucible-run
```

You must set `-DICLFORGE_WITH_ALSA=OFF`. If the ALSA headers are present, the library selects ALSA, and
Crucible does not build against it.

The packages put the notices in `share/doc/iclforge-crucible/`. `NOTICES.txt` lists the software in the
build and its licences. `LICENSE.txt` is the licence of Crucible. `copyright` is a copy of the notices with
the name that Debian tools use. **About > Licences…** shows the same text.

### The silent device

You do not install a device on Linux. Crucible makes a PipeWire node with the name **"Crucible (silent)"**,
and removes it when you quit. There is no driver and no password. On Linux, the button on the Settings page
is **Create device**, and there is no driver folder in **Advanced**.

If the node does not exist when you send applications to Crucible, Crucible makes it. You can send
applications from the first-run dialog, the Room page or the Signal path page. **Create device** in Settings
makes the node before that.

Crucible sets the node as your default output through the `default.audio.sink` metadata of PipeWire. This is
the same key that `wpctl set-default` writes. When you quit, Crucible sets the previous default output
again.

### What you get, and what you do not

There are two programs on Linux: the window (`crucible`) and a console runner (`crucible-run`). The runner
uses the same engine. It lists the applications, sets their positions, and reports the output that it
selected and the reason.

To build the window, you must have Qt 6.8 or newer with Quick, Quick Controls 2, Widgets and Linguist Tools.
Quick 3D is optional and adds the 3D room. Qt SVG is optional and adds the SVG icons.

The icons come from the icon theme. An application has an icon in these conditions:

- it gives an icon name through PipeWire (`application.icon-name`)
- a `.desktop` file agrees with it, by its Flatpak application ID or by `Exec`, `TryExec`,
  `StartupWMClass` or `Name`
- the theme has an icon with the same name as the program.

A script or a command-line player (`python3`, `sh`, `aplay`) has none of these, and shows a letter.

```
crucible-run [--null-sink SUBSTR] [--key PATH] [--pin MODE] [--low-latency]
                [--bitrate KBPS] [--set-default SUBSTR]

Options:
  --null-sink SUBSTR       silent endpoint applications render into
  --key PATH               signing key file; otherwise use ICLFORGE_SIGNING_KEY*
  --pin MODE               start in atmos, ddplus, dd, truehd, pcm, headphones, or stereo
  --low-latency            use one-block frames and the smallest PCM sink period
  --bitrate KBPS           fixed bit rate; default 448, or 1536 with --low-latency
  --set-default SUBSTR     move the default output before starting; restore it on quit

Commands:
  list                     list applications and the IDs used by <app>
  pos <app> <x> <y> <z>   position one application (x,y in [0,1], z in [-1,1])
  side <app> l|r <x> <y> <z>
                           position one side of a split stereo application
  pair <app> reset         restore a split pair's standard spread
  bed <app>                send an application back to the bed
  pin <mode>|off           pin an output mode, or return to policy selection
  key <path>|none          load or clear the signing key
  bypass on|off            use the engine mix directly in PCM-side modes
  split <app> on|off       represent stereo as two objects or one mono fold
  size <app> <0..1>        set object extent from a point to the whole room
  default <substr>|restore move the default output, or restore the previous one
  probe                    re-run the output probe
  status                   print one line of engine state
  quit | exit              stop the runner
```

Before you start, read these two notes:

- **The full-screen rule is off on Wayland.** This rule makes the full-screen application the bed. On X11,
  Crucible reads `_NET_WM_STATE` and `_NET_WM_PID` of the active window through libxcb. On Wayland, no
  application can find out which window is full-screen, because of the security model. The Room page shows the
  reason that applies: Wayland, no display, or a build without libxcb.
- **There is a test of the bitstream output on only one computer and one receiver.** WirePlumber reads the
  codecs from the EDID of the receiver (the `iec958.codecs` property). Crucible shows a bitstream mode only
  for a sink that has these codecs, so you do not have to configure them. The test was on 2026-09-05, on a
  Raspberry Pi 4B. The receiver showed **5.1 DD+** for a pre-encoded file. With a key and one application in
  the scene, it showed **Atmos/DD+** at 7.1.

## macOS

Download `iclforge-crucible-<version>-macos-universal.dmg`, for Apple Silicon and Intel. Open it, and drag
Crucible to the Applications folder. Releases from v0.12.0-beta.1 to v1.0.0-rc.1 have a `.zip` as an alternative. There is no recorded run on a real Mac. The Core Audio
process tap, the device watcher and the macOS parts of Crucible are in the source, and they build. The two
macOS CI jobs build them and run the tests, and `tools/ci/check_crucible_package.py` checks the package.

On the Apple Silicon CI computer, the first process tap did not return from `AudioDeviceCreateIOProcID`. Thus
the default setting refuses the tap. Crucible on macOS lists the applications that use sound but does not
capture them. To try the tap, set `ICLFORGE_MACOS_PROCESS_TAP` in the environment.

Until that release, build Crucible for macOS from source with `-DICLFORGE_BUILD_CRUCIBLE=ON`.

A driver is not necessary on macOS. A process tap mutes the application when it captures it, so there is no
silent device and Crucible does not change the default output. A test on a Mac with a desktop and an audio
device is still necessary. It must also show if the consent prompt needs a Developer ID certificate. On the
CI computer, an unsigned program got a tap without a prompt.

[The plan](design/promotion.md) gives the details.

## First run

![The first-run dialog, "What Crucible does to your sound settings", with its three points, the "Do this every time Crucible starts" tick and the Open Settings, Not now and send buttons](screenshots/crucible-first-run.png)

*The dialog on a computer with no silent device, where the last button reads "No silent device yet".*

When you open Crucible for the first time, a dialog tells you what it will do to your sound settings. The
dialog gives these facts:

- the name of the silent device: "Crucible Silent Output" on Windows, "Crucible (silent)" on Linux
- your default output will change to that device. All applications then play to it, and Crucible captures
  each one there.
- Crucible sets the previous default output again when you quit.

If there is no silent device, the dialog tells you how to get one. On Windows it also tells you why the
driver cannot load.

There are three buttons:

- **Send applications to …** changes the default output now. On Linux it also makes the node, if necessary.
- **Not now** changes nothing. You can use the same button later on the Room page and the Signal path page.
- **Open Settings** opens the Settings page. It shows the condition of the silent device and has the install
  tools.

**Do this every time Crucible starts** is the same as the setting *Move the default output to the silent
device on launch*. You can change it in Settings at any time. Each user sees the dialog only one time, and it
does not matter how you close it. If your settings came from the Desktop Atmos demo, you also see the dialog
one time.

After that, the top of the window shows the signal path in one line. For example, `APPS → STEREO · YOUR
RECEIVER · 5.1 BED ONLY`. If the default output is a device that you can hear, the line is `⚠ APPS HEARD
DIRECT → …`. The button to correct this is on the Room page.

When you quit, Crucible sets the previous default output again. If you changed the default output yourself,
Crucible does not change it.

To quit, use the tray icon. You can also close the window if **Keep running in the tray** is off. If that
setting is on, the window closes but Crucible continues, and the applications stay on the silent device. Some
sessions have no tray. In that condition the setting is not there, and Crucible quits when you close the
window. See [Troubleshooting](troubleshooting.md#there-is-no-tray-icon).

On macOS, Crucible does not change the default output. The dialog tells you this and has no **Send** button.
The tests check this text, but there is no recorded run of the dialog on a Mac.

## A signing key, on any platform

Without a key, Crucible sends 5.1. Your positions move the sound in the bed, but the height has no effect.
With a key, you get Atmos objects.

In Settings, select a key file. As an alternative, set the environment variable that `forge` also reads:

```bash
export ICLFORGE_SIGNING_KEY_FILE=/path/to/key
```

Crucible keeps the *path* of the file, not the key. It does not write the key to a settings file, a log or a
crash dump. The diagnostics file does not contain the key or its path (see
[Saving a diagnostics file](troubleshooting.md#saving-a-diagnostics-file)).
