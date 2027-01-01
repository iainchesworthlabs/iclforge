# Window layout

`forge-gui` is the graphical interface of Forge. The bottom of the window shows the equivalent [`forge`](../cli/index.md) command.

The screenshots use the default theme, Signal light. To change the theme or the text size, see [Settings](#settings). To install Forge, see
[Install Forge](../index.md#installing).

## First run

When you open Forge for the first time, you see this screen:

![The first-run screen](screenshots/firstrun.png)

You can start with a WAV file, a capture device, or a 5.1 test signal that Forge makes.

You can also drag a file onto the window, or start `forge-gui path/to/file` from a shell. The result depends on the extension of the file:

| File | What Forge does |
|---|---|
| `.wav` | uses it as a source |
| `.ac3`, `.ec3`, `.thd`, `.mlp` | opens it in the [stream player](open-stream.md) |
| `.forgeproj` | opens it as a [project](projects.md) |
| `.ac4` | refuses it. Use **Open stream…**, which has an AC-4 filter |

For TrueHD and MLP, Forge can play a stream, [check it](qc.md), and [encode a WAV file](truehd-encode.md). For the other operations, use the
[command line](../cli/commands.md#truehd-and-mlp).

If you double-click an encoded file on the desktop, Forge does not open it. [Hearth](../../hearth/index.md) opens `.ac3` and `.ec3` files on the
three platforms, and no program opens `.ac4` files. These are the details:

- **Linux:** `com.iainchesworthlabs.forge-gui.desktop` has no `MimeType=` line. The package installs `forge-gui-mime.xml`, which only declares the
  types `audio/ac3` and `audio/eac3`.
- **macOS:** `Info.plist` has no document types.
- **Windows:** the installer of Hearth connects `.ac3` and `.ec3` to Hearth. The installer of Forge only adds `forge-gui.exe` to the **Open with** list.

See [Loading a source](loading-a-source.md#01-input).

## The window

The minimum size is 1280×900, which is also the size at the first start. Forge keeps the size and the position of the window
(`window/geometry` and `window/maximised`, for the organisation `iclforge` and the application `forge-gui`). It uses them at the next start. If
that position is on a screen that is not connected, the system selects a new position.

![The workbench: a 5.1 source loaded, Advanced tier](screenshots/overview-default.png)

The window has these areas:

- **The title strip** has the **Project…** menu, with **Open project…** and **Save project…**. See [Projects](projects.md).
- **The header** has the tier control and the buttons.
- **The left rail, "the signal"**, shows the audio that comes in. It has the blocks **01 Input**, **02 Levels** and **03 Soundfield**, and it is the
  same in each tier. See [Loading a source](loading-a-source.md).
- **The right panel, "the stream"**, shows the output.
- **The run strip**, at the bottom, shows the runs and the Encode button.

### The header

| Control | What it does |
|---|---|
| **Guided / Advanced / Expert / Karaoke** | selects the [tier](#guided-advanced-expert) |
| **QC a stream…** | measures an encoded file ([QC a stream](qc.md)) |
| **Inspect objects…** | shows the Atmos objects of an encoded file ([Inspect objects](inspect-objects.md)) |
| **Open stream…** | plays an encoded file and exports its decode ([Open stream](open-stream.md)) |
| **Settings** | opens the [settings](#settings) |
| **About** | shows the version, the licence and the repository. **Licences…** lists the other software in the build |

### The right panel

The strip at the top gives the output in one line: `<codec> · <shape> · <bitrate> kbps · .<suffix>`. In VBR mode, it shows `quality <n>`. In object
mode, it shows `5.1 bed + <n> objects` for E-AC-3, and `<n> objects` for AC-4. The next line gives the number of speakers, coded channels and
dependent substreams. A label shows the Annex E tools.

Below the strip are the tabs. The number on a tab is the number of settings that are different from the default. Guided has steps and no tabs.

### The run strip

Each run has an item in this strip: an encode, a recording or a live session. The strip also shows the **`forge` command line** for the current setup.

- Click the command line to see all of it and to copy it. It is a reference, because Forge does the encode in its own process.
- The command line is complete. It has the other sources (`src=`), the assignment (`map=`), the metadata and the quotation marks.
- A live source uses the `live` command, also for Matroska (`container=mkv`). See [Live capture & session](live-session.md). For a file and Matroska,
  there are two commands: `… && forge mkv …`.

A completed run has these controls:

- **Show in folder** opens the folder of the file.
- **Play** sends the file to a receiver as a bitstream (IEC 61937). It is grey if no output can carry the file. See
  [Format & channels](format-and-channels.md#loudness-and-passthrough). It is for AC-3 and E-AC-3 only. On an AC-4 run, the button is available if the
  device accepts AC-3, but it gives an error.
- **More…** opens the file in QC or in Inspect objects.
- Click the text of the run to see its details. They include the status, the rate, the size, the error, and the `forge` command line at its start.

If a run fails or you cancel it, the item tells you and shows the frame count. A message gives the cause, with **Choose another device** or **Retry as
file**. Forge also uses this message when it refuses to start, for example if an assignment is not complete.

Forge keeps the last thirty completed runs for the next start.

## Guided, Advanced, Expert

Each tier changes the same data. You can change the tier at any time, and you lose nothing.

### Guided

This is the default. It has five steps, and explains each selection in simple language:

![Guided step 1 — Audio, with "What each sound does"](screenshots/guided-wizard-source.png)

1. **Audio.** **What each sound does** gives each channel a destination, as the [assignment table](source-assignment.md) does.
2. **Speakers.** Select a speaker layout. You can also open the **room picker** and select the speakers that you have.
3. **Quality.** **Good / Better / Best** sets a bit rate of 192, 448 or 768 kbps. If the rate mode is variable, it sets a VBR quality of 40, 75 or 90.
4. **Movement.** Set [object mode](objects-and-motion.md) to on and select a movement. *Everything moves* makes each channel an object. *Keep the bed, add
   movers* makes objects only from the channels without an assignment.
5. **Where it goes.** Select a file or **Play it on my receiver**. Forge then selects the first output that can carry the stream as a bitstream. To use a
   different one, click **Choose a different device →**. There is no save dialog, and **Play** on the completed run uses the same device.

If a selection changes a different setting, Guided tells you. For example, movement sets the bed to 5.1.

### Advanced

This tier shows the [Format](format-and-channels.md) and [Objects](objects-and-motion.md) tabs. If the codec is AC-4, there is also an
[AC-4](format-and-channels.md#ac-4) tab. If the source is live, there is a [Live session](live-session.md) tab, which shows `live` during a session.

### Expert

This tier adds the [Coding tools](coding-tools.md) and [Metadata](metadata.md) tabs to Advanced. The loudness controls move to the Metadata tab. If the
codec is AC-4, the AC-4 tab replaces these two.

### Karaoke

This tier has four steps: **Parts**, **Levels**, **Hear** and **Save**. It makes a karaoke file from a backing track, an optional melody guide, and one or
two vocals. The file is AC-3 (ETSI TS 102 366 Annex C), or E-AC-3 if you select it. You can hear the result as a karaoke player decodes it. See
[Karaoke](karaoke.md).

## The loudness contract

The defaults of Forge are neutral: dialnorm 31, no DRC, and no measurement. Guided uses better defaults: it measures the loudness and sets the DRC profile
to `film-standard`. It does this when you get to the "What you are about to make" summary.

Guided does not change a value that you set. If you change a loudness or metadata field in any tier, Guided does not change these fields again in that
session.

For dual mono (`1+1`), Guided does this separately for each programme. See [Dual mono](format-and-channels.md#dual-mono).

## Settings

Click **Settings** in the header. Forge keeps these settings for the next start (QSettings). The dialog has three columns.

**Appearance:**

- **Theme** is Light, Dark or System.
- **Text size** is 100%, 125%, 150%, 175% or System. See [Text size](accessibility.md#text-size).
- **Palette** is Signal, Ink, Console or System. System uses the accent colour of the desktop, if the platform gives it.
- **Motion** is System, Reduced or Full. See [Motion](accessibility.md#motion).
- **Language** is System, English, Français, Deutsch, Español, العربية, עברית or יידיש. The change applies immediately. Arabic, Hebrew and Yiddish also mirror
  the window from right to left. See [Localisation](localisation.md).
- The meters to show: [Coded or Rendered](loading-a-source.md#02-levels).
- **Explanations** shows the notes adjacent to the controls. It can also show a warning before a selection changes the codec.

**When ICL Forge opens:**

- The tier at the start, or the last one that you used.
- Open the sources and the assignments of the last session again. If a file is not there, Forge tells you and loads the others.
- Start on the last screen.
- **Files and runs:** the output folder, the pattern for file names (`{source}.{ext}`), and an option to keep partial output. The default folder is that of the
  first source. With this option, a run that fails or stops leaves `<name>.partial.<ext>`.
- **Decryption keys**, in the same part: a text file with your keys for [protected files](../../concepts/protected-files.md). It applies immediately, and does not wait
  for **Save**. **Reset** stops the use of the file.
- **Profiling:** **Let a Tracy profiler connect** also applies immediately, and only until Forge closes. See [Profiling with Tracy](../../profiling.md).

**Defaults for a new encode:**

- The container, rate mode, bit rate, VBR quality, DRC profile and loudness measurement. There is no default codec, because the codec comes from the channels
  ([Format & channels](format-and-channels.md)).
- **Capture:** start to monitor when you select a device, and ask for a file name when you record.
- **Command line:** show the `forge` command line.
- **Diagnostics:** **Save diagnostics…** writes a text file for a bug report. It contains no audio and no signing key, and Forge does not send it. See
  [Saving a diagnostics file](accessibility.md#saving-a-diagnostics-file).

When you click **Save**, a new default also applies to the current encode. It does not change the fields that you changed in this session.

At the bottom of the dialog are **About Forge…**, **Cancel** and **Save**. **About Forge…** opens the same window as **About** in the header, and does not change
your settings. Its **Licences…** button shows the `NOTICES.txt` of the package.

For developers: one source file makes all the application icons
([`apps/shared/theme/assets/icons/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/shared/theme/assets/icons/README.md)). The list of the QML
tests is in [`apps/forge/gui/tests/FEATURE_COVERAGE.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/forge/gui/tests/FEATURE_COVERAGE.md).

### Why Settings has Save and Cancel

In Crucible and Hearth, each setting applies immediately. In Forge, you must click **Save**. There are three reasons:

- **Cancel must change nothing.** The dialog changes a copy of the values. **Cancel** and Esc discard the copy
  (`TiersAndFlows::test_preferencesDialogSavesOnSaveAndDiscardsOnCancel`).
- **Save also changes the current encode.** It applies each new default one time, to the fields that you did not change
  (`test_preferencesDefaultsApplyOnSaveOnlyToUntouchedFields`). Without **Save**, this would occur at each step of a slider and at each key press.
- **Only some controls act immediately.** **Language** changes the full window and keeps its own setting. **Save diagnostics…** and **About Forge…** do not
  change a setting.

## Next

Read the guide in this order:

1. [Loading a source](loading-a-source.md): WAV files, live capture and the meters
2. [Format & channels](format-and-channels.md): the layout, dual mono, bit rate, container and assignments
3. [Objects & motion](objects-and-motion.md): Dolby Atmos objects
4. [Live capture & session](live-session.md): capture, encode, and play to a receiver
5. [Multi-source & assignment](source-assignment.md): more than one source, with a destination for each channel
6. [Coding tools](coding-tools.md): the Annex E tools (Expert, E-AC-3 only)
7. [Metadata](metadata.md): loudness, downmix and heavy compression (Expert)
8. [QC a stream](qc.md): measure an encoded file
9. [Inspect objects](inspect-objects.md): see and hear the objects of an encoded file
10. [Open stream](open-stream.md): play an encoded file and export its decode
11. [Encode TrueHD](truehd-encode.md): encode a WAV file without loss
12. [Projects](projects.md): save the setup to a file, and the format of that file
13. [Localisation](localisation.md): the languages, and how to add one
14. [Keyboard & text size](accessibility.md): the keyboard, screen readers and the diagnostics file

If you do not know a term, for example "dependent substream" or "JOC", start with [Concepts](../../concepts/index.md).
