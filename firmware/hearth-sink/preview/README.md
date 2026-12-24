# The lyric screen on a computer

`preview.cpp` draws the screen of the ESP32-P4 sink on a computer. It uses the same `main/panel/lvgl/lyric_screen.cpp` as the board, with the software renderer of LVGL. A test document and a position replace the Sendspin player. A firmware build takes about ten minutes, and this program takes seconds.

The program writes one 24-bit BMP file for each screen, at 1024 by 600:

- The lyrics: waiting, singing, a duet, a gap, a line-timed file, plain text, and right-to-left text.
- The idle screen, and an item without lyrics.
- The loudspeakers in five rooms, and the title card with different titles.
- The controls sheet, and the dimmed screens. The program also makes sure that a touch lights the screen again.
- The developer view, which it opens with three taps on the name of the board. The data is a fixture in `preview.cpp`.

It then draws the **Adjust** and **Preferences** sheets at four sizes: 1024 by 600, 800 by 480, 480 by 320 and 320 by 240. The names of the files start with `adjust-`, `prefs-`, `prefs-greyed-`, `prefs-dark-` or `footer-`.

On these sheets, the run fails with exit code 3 for each of these conditions:

- Text does not fit its label.
- A control goes out of its container or off the screen.
- A touch target is smaller than 48 px, or less than 6 px from a different target.
- A tap has no effect, or an unavailable option answers a tap.
- A list that is longer than the screen does not scroll.
- The dim time or the idle time is not correct while **Preferences** is open.

The program also uses the editors of the night schedule and of the time zone, and it examines the night schedule itself. The names of these files start with `prefs-night-times-` or `prefs-zone-`. The program finds a button by its text, so a change of the layout does not stop the test. `iclforge/board_variants.hpp` gives the boards.

The program does not simulate the Sendspin player, the DSI host, the PSRAM or the speed of the board. It reads the songs in `examples/karaoke` and the fonts in `main/panel/fonts`.

```
# LVGL is the registry's copy that any P4 build of firmware/hearth-sink puts under managed_components
cmake -S firmware/hearth-sink/preview -B build-preview -G Ninja -DLVGL_DIR=<firmware/hearth-sink/managed_components/lvgl__lvgl>
cmake --build build-preview
build-preview/panel_preview <output directory>
```

This program is not part of the usual build, and no CI job runs it. It needs the source code of LVGL, which only a P4 firmware build gets. The pictures `docs/hearth/screenshots/p4-panel-*.png` are its output.

These directories are different projects:

| Directory | Function |
|---|---|
| `speakers_options/` | It draws the styles of the loudspeakers view for 2.0, 5.1, 7.1.4 and 9.1.6, and counts the pixels. `speakers_tune` selects the constants of the glow. |
| `meters_options/` | `meters_options` and `meters_adaptive` draw the meters view for each size of screen and each room. `meters_tune` examines the spectrum analysis (`iclforge/dsp/spectrum.hpp`) and measures its cost. |

## Scripted taps

`panel_preview --drive` runs the same screen with a virtual pointer. It reads one command on each line, and it answers with one line of JSON.

| Command | Function |
|---|---|
| `init` | Start the screen. |
| `tap LABEL [ROW]`, `tap-at`, `swipe` | Touch the screen. The program finds a button by its text, and it scrolls the list to get to it. |
| `wait` | Let the time continue. |
| `shown`, `ui`, `shot` | Give the text, the state of the interface or a picture. |
| `prefs` | Give the same JSON as `GET /preferences` on a board. |

`tools/hearth/screen_script.py` runs a script of taps and expected results. The scripts are `scripts/*.screen`, and the header of the tool gives the grammar:

```
board p4-rev3-kit
display 1024 600
scene lyrics

tap "Preferences"
tap "+" in "Brightness"
expect pref brightness = 90
expect shown "90%"
```

```
python tools/hearth/screen_script.py check                                   # the grammar, no preview needed
python tools/hearth/screen_script.py run --preview build-preview/panel_preview   # every script, on the preview
ctest --test-dir build-preview --output-on-failure                           # the same, registered with this project
```

`tools/hearth/test_screen_script.py` tests the grammar and the runner in CI, with a simulated screen. If `ICLFORGE_PANEL_PREVIEW` gives a built `panel_preview`, it also runs each script on the real screen code.

The tool can also run a script on a board and on the preview together (`--board`). There is no recorded run on a board.
