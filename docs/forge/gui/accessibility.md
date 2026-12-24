# Keyboard, text size and diagnostics

This page explains how to use Forge without a mouse, how to make the text larger, and how to save data for a bug report. It also lists what is not complete.

Crucible has a similar page, [Keyboard and screen readers](../../crucible/accessibility.md). The two windows use the same `Theme.qml`, `SegmentedControl.qml` and `FocusRing.qml`,
so the text sizes, the palettes and the focus ring are the same.

## Text size

**Settings > Appearance > Text size** is 100%, 125%, 150%, 175% or System.

100% is the default. System uses the point size of the platform theme, where 9 pt is 100%. On Windows, 9 pt is the base size, and the Text size setting of Windows changes it.
Many Linux desktops use 10 or 11 pt, so System makes the window 11 to 22% larger there. If you do not want this, select a percentage.

All the text sizes in the window change with this setting. The heights of these controls also change:

- the bed and low-frequency buttons on the Format tab
- the tab bar and the run strip
- the command line and the Encode button
- all the standard controls: buttons, checkboxes, lists and number boxes.

These areas have some fixed heights, so large text can be cut off:

- Guided
- the Objects and Live session tabs
- the assignment table and the channel meters
- the QC, Inspect objects, Open stream, About and Settings dialogs.

## What can be done without a mouse

Use `Tab` to go to a control, and `Space` or `Return` to press it:

| Area | What you can reach with `Tab` |
| --- | --- |
| Header | The tier switch, and the QC, Inspect, Open stream, Settings and About buttons. |
| Input rail | The File / Live capture switch, Choose WAV, Assign, and the Remove button and Start offset of each source. |
| Format tab | The presets, the codec, rate and container controls, the bed buttons, the low-frequency buttons and the extras. |
| Tab bar | Format, AC-4, Objects, Live session, Coding tools and Metadata, if the tier and the codec show them. |
| Command bar | The `forge` command line (`Esc` closes its window) and the Encode button. |
| Run strip | Each run, and its Cancel, Play, Show in folder, Details and More… buttons. |

In a segmented control, use `Left`, `Right`, `Home` and `End`. `Left` on the first item goes to the last item. These controls are segmented: the tier switch, File / Live capture,
Coded / Rendered, and Theme, Text size and Meters in Settings.

The control that has the focus has a two-pixel ring around it. When you click a button, the focus does not go to it. `Tab` skips a control that is locked. For example, object mode locks
the bed and the low-frequency buttons.

## What a screen reader is told

Each control has a role and a name. If there is more than one of the same control, the name tells you which one it is: "Remove stems.wav", "Play run 4 to the receiver".

The name of a control usually comes from the same data as its label, so the two agree. This applies to the controls for each source and each run, the extras, the bed buttons, and the room
questions in Guided. Controls without a label have a short name of their own: File / Live capture, and Coded / Rendered.

## Saving a diagnostics file

**Settings > Diagnostics > Save diagnostics…** writes a text file. Forge does not send it. Read it before you attach it to an issue.

The file contains:

- the versions
- the platform: the operating system, the kernel, the CPU, Qt, the QPA plugin and the locale
- the number of capture and output devices, but not their names
- the names of the sources, without their folders, and the encode plan
- the settings (twenty-two `workbench/` keys)
- the runs: the number, the file name, the status, the rate, the duration and the error
- the last errors and the last messages of the window.

The file does not contain:

- the signing key. The file tells if `ICLFORGE_SIGNING_KEY_FILE` and `ICLFORGE_SIGNING_KEY` are set, but not their values. A setting below `signing/` is `<withheld>`.
- the value of any other environment variable
- audio, or a part of a file that you loaded.

!!! note "The file can contain your account name"
    The `outputFolder` setting is the full `file:///…` address of a folder, which frequently contains your account name. The `namePattern` setting is your own text. A new message in a later
    version could also contain a folder.

For developers: the rule is in `apps/forge/gui/src/gui_diagnostics.hpp`. The fields of the report are fixed, and none of them is for a key or for audio. A last step replaces each form of the two signing
values with `<withheld>`. `apps/forge/gui/tests/test_gui_diagnostics.cpp` examines this in each CI job. `tst_diagnostics.qml` makes sure that the fields agree with the window.

## Motion

**Settings > Appearance > Motion** is System, Reduced or Full. System uses the setting of the operating system. Reduced and Full ignore it. Forge keeps your selection in `workbench/motion`, and applies it
when you click **Save**.

With Reduced:

- Three squares that do not move replace the spinner in the QC, Inspect objects and Open stream dialogs.
- The movement preview in Guided stops, with each object at the start of its path. The text below it does not change.

The progress bars, the meters and the positions of the objects follow the signal, so they do not change. The scroll bars continue to fade. The
[page of Crucible](../../crucible/accessibility.md#motion) tells you how each platform gives its setting.

## Colour and contrast

Forge and Crucible have the same palettes (`Theme.qml`), and the tests measure their contrast. The [page of Crucible](../../crucible/accessibility.md#colour-and-contrast) gives the values.

These items use `Theme.accentFill` with `Theme.accentText`:

- the primary card of the first-run screen
- the dot of the current step in Guided and Karaoke
- the number on a tab, the CLIP box and the selection colour.

## What is still mouse-only

You cannot reach these with `Tab`:

- **In Guided:** the step dots, and the cards for the source, the rate and the destination. You can reach Back, Next, the four room questions and the standard controls.
- **On the Objects tab and in a live session:** the rows of the object list, the room views and the timeline.
- **In Live capture:** the **Remove** button of each device.
- **On a meter:** the CLIP box, which clears the CLIP mark.
- **On the first-run screen:** the three cards.
- **On the Format tab in Advanced:** the link "Coding tools and broadcast metadata →".

Each of these has a role and a name, so a screen reader can describe it.

## What has not been checked

**There is no manual test with a screen reader.** NVDA on Windows and Orca on Linux still need a test. There is also no test of the full window with only the keyboard at 175%. Until then, the text about
screen readers on this page is the design, and not a test result.

The Qt Quick tests examine only part of this page. They run on the offscreen platform, which has no accessibility bridge:

| Test | What it examines |
| --- | --- |
| `tst_keyboard.qml` | Six controls: two bed buttons, two low-frequency buttons, the Format tab and the command line. Each one must have a tab stop, a focus ring and a name. Object mode must lock the bed and low-frequency buttons. The names of two extras and a bed button must agree with their data. Six segmented controls must have different names |
| `tst_accessibility.qml` | The channel meter, the QC meter, a segmented control and a card, outside the window: their names, descriptions and conditions |
| `tst_main_shell.qml` | The names of the three tier items, and the role of the first one |
| `tst_qc_panel.qml` | The pass and fail text of the QC meter |
| `tst_localisation_pipeline.qml`, `tst_e2e_settings.qml` | The name of the Guided item changes with the language |
| `tst_e2e_inspect.qml` | The description of the first object starts with its `x`, `y` and `z` |

Some end-to-end tests also find controls by their names: Codec, Container, Channel coupling begin band, DRC profile and the LFE send. If you rename one of these controls, a test fails.

No test examines the tab stops of the other controls in the table above, or the names of the controls for each source and run.
