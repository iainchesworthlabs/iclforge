# The documentation's pictures

Each picture in `docs/` and `README.md` has an entry in [`pictures.json`](pictures.json). The entry has the program that drew the picture, its command line, and its build. With it, you can make the picture again when the program changes.

| File | What it is |
|---|---|
| `pictures.json` | The list, with one entry for each picture |
| `take_pictures.py` | It runs the commands with a build, and puts the pictures into the documentation. |
| `make_media.py` | It makes the audio for the pictures: sines, moving objects, and streams from `forge` |
| `hidden_desktop.py` | It runs a program on a Windows desktop that you do not see. |
| `tools/checks/check_doc_pictures.py` | It fails CI if a page has a PNG without an entry, or if a picture does not exist. |

## Taking pictures again

You need Windows, and a build of this checkout with `forge`, `forge-gui` and `hearth` in `bin/`:

```text
python tools/pictures/take_pictures.py --build <build tree> --list
python tools/pictures/take_pictures.py --build <build tree> --only karaoke --out <folder to look in>
python tools/pictures/take_pictures.py --build <build tree> --only karaoke --stamp
```

| Option | Effect |
|---|---|
| `--list` | It shows the entries. |
| `--only <text>` | It makes only the pictures whose path contains the text. |
| `--out <folder>` | It writes the pictures into a different folder, so that you can look at them first. Without it, they replace the files in the repository. |
| `--stamp` | It writes the commit and the CMake configuration into the entry. It refuses a checkout with changes that are not in a commit, and a build of a different checkout. |
| `--media <folder>` | The folder for the audio files. The programs show its path. The default is `pictures-media` in the build tree. |

If a program fails, its picture does not change. The tool prints the messages of the program and stops with exit code 1.

**Look at each new picture before you commit it.** These items come from your computer:

- The monospaced font.
- The height of the window, which cannot be larger than the screen.
- The name of the sound output in the pictures of Hearth, and the capture devices in three pictures of the Forge GUI.

## An entry

```json
{
  "path": "docs/karaoke/screenshots/forge-karaoke-hear.png",
  "program": "forge-gui",
  "args": ["--smoke-shot", "{out}",
           "project=examples/karaoke/auld-lang-syne/auld-lang-syne.forgeproj", "karaokeStep=hear"],
  "environment": "hidden-desktop",
  "build": "262363c4a"
}
```

| Field | Content |
|---|---|
| `program` | The name of the program in `bin/`. It runs in the root of the repository. |
| `args` | The command line. `{out}` is the picture, `{media}` is the folder of `make_media.py`, and `{scratch}` is a temporary folder. |
| `environment` | One of the `environments` in the file: the variables that it sets and removes |
| `env` | More variables for this picture, for example `ICLFORGE_GUI_LOCALE` |
| `build` | One of the `builds` in the file: the full commit, and the content of the build |
| `note` | Information for the reader, for example which items come from the computer |
| `by_hand` | For a picture without a command line: how you made it. It replaces `args`, `environment` and `env`. |

The pictures of the Android app come from its tests on a device, and those of the ESP32-P4 screen come from `panel_preview`. The pictures of the Windows demo show an old program, so do not make them again.

## Adding a picture

1. Add the entry. Copy the `build` of a different entry.
2. Run `take_pictures.py --build <tree> --only <its name> --stamp`. It makes the picture and corrects the build.
3. Add the picture to the page.
4. Run `python tools/checks/check_doc_pictures.py`.

If the command line of a program cannot show the necessary state, add an option to the program:

| Program | Options |
|---|---|
| `forge-gui --smoke-shot` | `prop=value` for each property of the controller and the window, `project=<file.forgeproj>`, `karaokeStep=<step>` (`apps/forge/gui/src/main.cpp`) |
| `hearth --smoke-shot` | `--page`, `--open`, `--seek`, `--size`, `--setting`, `--sing`, `--finish-singing` ([command line](../../docs/hearth/index.md#command-line)) |

## The environment

The two environments use a real window of the Windows platform plugin of Qt:

- `QT_QPA_PLATFORM=windows:darkmode=0` always gives the light theme.
- `QSG_DISTANCEFIELD_ANTIALIASING=gray` removes the coloured edges of the text.
- Do not use `QT_QPA_PLATFORM=offscreen`. It cannot draw the arrows of the drop-down lists.

The window is on a second desktop (`CreateDesktopW`), so you do not see it. `hearth --smoke-shot` and `forge-gui --smoke-shot` use temporary settings, and the network discovery of Hearth is off.

**Never run `hearth --shot` without a person at the computer.** It looks for sinks on the network, and Windows then asks for a firewall rule.

`hearth --seek` plays the item for a moment. The files of `make_media.py` are silent from 0.8 s to 2.4 s, so pictures without meters use `--seek 1500`.

For a picture of a **performance**, use `hearth --sing <voice.wav> --seek <ms>`. To show the summary, add `--finish-singing`. The file replaces the microphone, and the song plays to an output that makes no sound. Thus you need no sound device. The run is in real time until the `--seek` position.

With `QT_FORCE_STDERR_LOGGING=1`, the log shows the score and the measured delay. The delay is about 10 ms for the lead vocal of the example.

## Crucible

`crucible --shot` is safe to run. It uses temporary settings and never reads or changes your own. With `--app`, it uses an artificial computer (`apps/crucible/ui/src/scripted_machine.hpp`) with your list of applications, one pair of stereo speakers and no silent output. It opens no real device and makes no sound.

These are the other options (`apps/crucible/ui/src/main.cpp`):

| Option | What it does |
|---|---|
| `--page room`, `room3d`, `output`, `settings` | The first page. `firstrun`, `about` and `licences` open that dialog above the room. |
| `--app "Name[,idle\|silent\|background]"` | It adds an application that plays. `idle` has no sound, `silent` has no session and is grey, and `background` has no window. You can use the option more than one time. Without it, the window shows the applications of your computer. |
| `--place "Name=x,y,z[,split]"` | It puts an application at a position. `split` makes a stereo pair. |
| `--lyrics "Name=<file>[@<time>]"` | It selects an application and loads the lyrics file for it. The time is in seconds (`5.75`) or in the format of the file (`0:05.75`). With a time, the picture shows the line at that time. |
| `--size <width>x<height>` | The size of the window. The usual size is 1480 by 820. For a picture of the lyrics in the room, use `--size 1480x1280`. |
| `--setting group/key=value` | A temporary setting, for example `behaviour/showSilentApps=false` |
| `--language <code>` | The language of the window |

If the program cannot show what you ask for, it makes no picture and stops with exit code 3. This occurs, for example, if an application is not in the list, or if it cannot read the lyrics file.

To show that a signing key is loaded, set `ICLFORGE_SIGNING_KEY_FILE={media}/demo-signing.key` in the `env` of the entry. The monospaced font and the times in the status line come from your computer.

```text
python tools/pictures/take_pictures.py --build <build tree> --only docs/crucible --out <folder to look in>
python tools/pictures/take_pictures.py --build <build tree> --only docs/crucible --stamp
```

The test `crucible_capture_scripted` (label `crucible-ui`) makes one picture on each platform. Thus an error in these options fails a test.
