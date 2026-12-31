# Projects

A **project** is a file with the setup of the window. It has the sources, the assignments, the encode settings, the motion of the objects and the tier. It
contains no audio and no stream.

- To write a project, use **Project… > Save project…**.
- To open a project, use **Project… > Open project…**, drag it onto the window, or give its name on the command line:

```text
forge-gui examples/karaoke/auld-lang-syne/auld-lang-syne.forgeproj
```

**`forge` reads the same file.** `forge project` runs the commands of the project and writes the stream. With `print`, it shows the commands and does
not run them. See [`forge project`](../cli/commands.md#projects-a-forge-project-file-run).

```text
forge project examples/karaoke/auld-lang-syne/auld-lang-syne.forgeproj out.ac3
forge project examples/karaoke/auld-lang-syne/auld-lang-syne.forgeproj print
```

This project is part of the
[Auld Lang Syne example](https://github.com/iainchesworthlabs/iclforge/tree/main/examples/karaoke/auld-lang-syne), which also has four parts, the stream
and its words. The first command writes the same bytes as the stream of the example. The window does the same.

## What it holds

| Key | Contents |
|---|---|
| `format`, `version` | `"iclforge-project"` and the version of the format, which is 1. |
| `title` | A name for the project. It is optional. |
| `flow` | The tier: `guided`, `advanced`, `expert` or `karaoke`. |
| `sources` | The source files, in order. Each one has a `path`. It can also have an `offsetSeconds`, and a `part` for Karaoke (`backing`, `melody`, `vocal1`, `vocal2`, `lfe` or `file`). |
| `bed`, `lfe`, `extras`, `atmos` | The channels: the layout (`"3/2"`), the LFE, the extra channels (`"wide"`, `"rear"`, `"topf"`, `"topr"`, `"lfe2"`), and object mode. |
| `assignments` | The destination of each source channel: `source`, `channel` and `to` (`"L"`, `"C"`, `"Ls"`, `"obj"`, `"none"`, with `@-3.5` for a trim). This is `map=` on the command line. If there is one row, there must be a row for each channel. |
| `objects` | The positions and motion of the objects: `count` and `scene`. `scene` is the file that `forge atmos-encode` reads. |
| `encode` | The encode settings, see below. |
| `karaoke` | The settings of the Karaoke tier: `input` (`"parts"` or `"file"`), `listening` and `vocals`. |

Only `format` and `version` are necessary. If the project has no layout or assignments, the window calculates them. If an `encode` setting is not there, the
window uses the default of the command line, and not its previous value.

The `encode` object has these keys. The values are the words of the command line:

| Key | Values |
|---|---|
| `codec` | `"ac3"`, `"eac3"`, `"ac4"` or `"truehd"`. For `"truehd"`, see [TrueHD projects](#truehd-projects) |
| `container` | `"elementary"`, `"matroska"`, `"spdif"`, `"mp4"`, `"fmp4"`, `"mpegts"` |
| `bitrateKbps` | A rate of the codec, for example `384` |
| `tools` | The coding tools, as in the token of `eac3-encode`: `"cpl+spx"`, `"auto"`, `"aht:0"`. If there are no tools, leave it out. |
| `vbr` | The variable bit rate, as in the token of `eac3-encode`: `"q:0.75,max:640"`. For CBR, leave it out. |
| `options` | The metadata, the loudness and the compression, see below. |

### `options`

`options` has the keys and the values of the command line. It has only the values that are different from the defaults. A flag is `true`.

| Key | Value |
|---|---|
| `dialnorm` | `1` to `31`, or `"auto"` to measure it |
| `drc`, `heavy`, `ceiling`, `dialogue` | A profile name, `true`, and the two levels in dB |
| `dialnorm2`, `drc2`, `heavy2`, `ceiling2`, `dialogue2` | The same, for the second programme of dual mono |
| `cmixlev`, `surmixlev` | The centre and surround mix levels: `-3`, `-4.5`, `-6`, and `"off"` for the surround |
| `lfemix`, `dmixmod`, `mixmeta` | The LFE level (0 to 31 or `"off"`), `"loro"`/`"ltrt"`/`"none"`, and the mixing metadata flag. E-AC-3 carries the two in its mixing metadata. AC-3 carries only `dmixmod`, with Annex D |
| `bsmod` | `"cm"`, `"me"`, `"vi"`, `"hi"`, `"dialogue"`, `"commentary"`, `"emergency"`, `"voiceover"`: the service of A/52 Table 5.7. With a layout above 1/0, `"voiceover"` is the karaoke main service |
| `dsurmod`, `dheadphonmod`, `dsurexmod` | `"none"`, `"off"`, `"on"` (and `"ex"`, `"pliiz"` for the last) |
| `mixlevel`, `roomtyp` | The mixing level, 80 to 111 dB SPL, and `"none"`, `"large"`, `"small"` |
| `adconvtyp`, `copyright`, `origbs`, `annexd` | `"hdcd"`, and the three flags |

You can use all the keys of the command line in that group. If the window has no control for a key (for example `lorocmixlev=`), it keeps the key in the file. `forge`
uses the key, but the encode of the window does not. The window tells you this when it opens the project.

### AC-4's `options`

For `"codec": "ac4"`, the keys are those of `ac4-encode`. For AC-4 objects (`"atmos": true`), use only `coding`, `dialnorm` and `crc`.

| Key | Value |
|---|---|
| `frame-rate` | `23.976`, `24`, `25`, `29.97`, `30`, `47.95`, `48`, `50`, `59.94`, `60`, `100`, `119.88`, `120`, or `"native"` (the default) |
| `rate-mode`, `codec-mode` | `"constant"`, `"average"`, `"variable"`; `"auto"`, `"simple"`, `"aspx"`, `"aspx-acpl-1"`, `"aspx-acpl-2"`, `"aspx-acpl-3"` |
| `dialnorm`, `loudness` | `"auto"` or 0 to 31.75 dB in steps of 0.25 (whole dB, 1 to 31, for objects); the practice for the loudness measurement (`"ebu-r128"`, `"atsc-a85"`, ...) |
| `drc` | `"film-standard"`, `"film-light"`, `"music-standard"`, `"music-light"`, `"speech"` |
| `cmixlev`, `surmixlev`, `dmixmod` | The stereo downmix's centre (`"+3"` to `-6` or `"off"`) and surround levels, and `"loro"`, `"ltrt"`, `"pl2"`, `"none"` |
| `dialogue-channels`, `dialogue-method`, `dialogue-max-gain` | The channels (`"l,c"`), `"independent"`, `"mid"` or `"cross"`, and 3, 6, 9 or 12 dB |
| `dialogue-stem` | The WAV file of the dialogue. Its path follows the same rules as the path of a source |
| `substreamN-emdf`, `presentationN-emdf` | A payload (`"1:0a0b"`), or a list of payloads |
| `iframe-interval`, `crc` | A number of frames, and `"off"` for a raw stream with no Annex G CRC |
| `coding` | Objects only: `"ajoc"` (the default) or `"direct"` |

An option that the command line accepts more than one time is a list in the project.

`ac4-encode` has more options: `lfemix=`, `programme2-*`, `substreamN-*` and `experimental=`. The window keeps them in the file and `forge project` uses them.

### TrueHD projects

A project with `"codec": "truehd"` is for the [Encode TrueHD](truehd-encode.md) dialog and `forge truehd-encode`.

- `sources`, `assignments` and `offsetSeconds` become `src=`, `map=` and `offset=`. The `to` of an assignment is a TrueHD channel name (`L`, `Ls`, `LFE2`, …).
- `encode.truehd` has the options of the dialog. `verify` is true or false, and `downmix` is `"none"` or `"standard"`.
- The other keys of `encode.truehd` are `restart`, `peakRate`, `rateCheck`, `bitrate`, `majorSync`, `firOrder`, `matrix`, `stereoMode` and `downmixGains`. Each one is the text of the
  option on the command line, for example `truehd-restart=`. An empty value uses the default.
- If `encode.truehd` has a key that Forge does not know, Forge tells you and does not use it. The window keeps it in the file.
- `options` must be empty. A TrueHD project cannot have `atmos` or the container `fmp4`. Forge ignores `bitrateKbps`.
- If `truehd-encode` refuses a value, Forge tells you before it starts.

The window saves a TrueHD project if the dialog has a WAV file and the workbench has no source. When it opens one, the workbench does not change. The project does not contain the output
file or the container of the dialog.

### An example

```json
{
  "format": "iclforge-project",
  "version": 1,
  "title": "Auld Lang Syne (karaoke example)",
  "flow": "karaoke",
  "sources": [
    { "path": "parts/backing.wav", "part": "backing" },
    { "path": "parts/melody-guide.wav", "part": "melody" },
    { "path": "parts/vocal-1-lead.wav", "part": "vocal1" },
    { "path": "parts/vocal-2-harmony.wav", "part": "vocal2" }
  ],
  "bed": "3/2",
  "assignments": [ { "source": 0, "channel": 0, "to": "L" }, "..." ],
  "encode": {
    "codec": "ac3",
    "container": "elementary",
    "bitrateKbps": 384,
    "options": { "bsmod": "voiceover" }
  },
  "karaoke": { "input": "parts", "listening": "aware", "vocals": "both" }
}
```

## Paths

A source `path` is relative to the folder of the project, with `/` between the names. Thus you can move the folder with its project. If the source is on a different drive, the path is
absolute. If a source is not there, the window tells you and opens the other parts of the project.

## Extending it

These rules let the format grow:

- **`version` changes only when the meaning of a key changes.** A new key or a new value does not change it. Forge opens the versions that it knows, and refuses a newer one with a message.
- **Forge keeps a key that it does not know.** It reads and writes the document in its order (`ordered_json` from nlohmann/json). Thus, if you open and save a project from a newer Forge, you
  lose nothing.
- **A setting has the name that it has on the command line.** `options` accepts a new option of `forge` immediately. For the window, add a row to the table in
  [`apps/forge/gui/src/project_file.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/forge/gui/src/project_file.cpp) and a line to `tst_projects.qml`.
- **A value is a word, or a code from a standard.** It is not a position in a list. If the window does not know a value, it tells you and uses the default.
- **Each tier has its own key.** `karaoke` is for the Karaoke tier. The window ignores the key of a tier that it does not have.

When the window cannot use all of a project, it shows a note. If the file is not a project, or is a newer version, the window shows a note and changes nothing.

## Parts that name themselves

A karaoke project can leave out the assignments. Each source must have a `part`, and there must be no `bed`. Forge then puts the parts in the positions of Table C.2.1 (Annex C). It also
sets `bsmod` to 7, unless `options` has a different value. For example, this is a 2/1 stream with the backing on the left and the right, and the vocal in the surround channel:

```json
{
  "format": "iclforge-project", "version": 1, "flow": "karaoke",
  "sources": [
    { "path": "backing.wav", "part": "backing" },
    { "path": "lead.wav", "part": "vocal1" }
  ],
  "encode": { "codec": "ac3", "bitrateKbps": 192 }
}
```

Forge refuses a project with two sources for one part, with a second vocal but no first vocal, or without a backing.

## What it does not do

- **It does not guess the destinations of more than one source.** Such a project must have `assignments` and a `bed`, or a `part` for each source. If not, Forge refuses it.
- **It does not connect `.forgeproj` files to the desktop.** Open them from the window or from the command line.
- **It does not contain** a live session or the preview of the motion.
- **The window does not use an option that it has no control for.** Only `forge project` uses it.
