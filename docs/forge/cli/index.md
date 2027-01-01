# forge

`forge` is the command-line program of ICL Forge. It has more than 50 commands to make, encode, decode, examine, wrap, capture and play streams. It reads and writes AC-3, E-AC-3 (with Atmos objects), AC-4,
TrueHD and MLP. [Commands](commands.md) tells you which codecs each command accepts.

To see the full list of commands, run it without arguments:

```bash
forge
```

The list in [Commands](commands.md) is a copy of this text. If the two are different, `forge help` on your computer is correct.

`atmos-adm` and `atmos-iab` operate only in a build with `-DICLFORGE_BUILD_ADM=ON`. The list always shows them.

For developers: the codecs and the formats are in the [library](../../library/index.md). The program has only small functions of its own, for example the DASH MPD that `fmp4` writes.

## Installing

`forge` is part of Forge. See [Installing Forge](../index.md#installing).

Two other products also have a command with the name `forge`: Foundry (the Ethereum tools) and Laravel Forge. If you have one of them, the shell runs the first one in the `PATH`. To find out which one runs, use
`forge --version`. The output of ICL Forge starts with `iclforge`. If the incorrect program runs, put the folder of ICL Forge first in the `PATH`, or use the full path.

In the pre-releases up to `0.10.0-beta.1`, the name of the program is `ac3cli`. [Renamed](../../renamed.md) lists the other old names.

## Version

```bash
forge --version
```

The output shows the version and where the build came from:

```
iclforge 0.10.0-beta.1+2637
  release: v0.10.0-beta.1-2637-g8d797cb05
  commit:  8d797cb05765bacfc61ef23c72429d8fd3aff045
  branch:  main
  target:  Windows x86_64 (MSVC 19.51.36260.0)
  kernels: x86_64-sse2
```

- **The version** comes from the nearest `v*` tag in git ([Releasing](../../releasing.md), `cmake/GitVersionDerivation.cmake`). `+2637` means that the build is 2 637 commits after that tag.
- **`kernels:`** is the set of vector functions in the build: `generic`, `x86_64-sse2` or `aarch64-neon` (the `arch-*` folder of `libs/base/variants/`).
- **`state:   dirty (uncommitted changes)`** appears if the source had changes that were not in a commit.

`-v` is the same as `--version`. `--help` and `-h` show the help of the command that you give, or the full list.

## Conventions shared across commands

### Layouts

A layout is one of these names: `mono | stereo | 1+1 | 51 | 71 | 512 | 514 | 714`. AC-3 accepts only `mono | stereo | 1+1 | 51`, because the others need the dependent substreams of E-AC-3.

A layout can also be a list of positions from [Table E2.5](../../library/channel-plans-and-routing.md), for example `L,C,R,LFE,Vhl,Vhr`. See [Options and grammars](metadata-options.md).

`ac4-encode` has no `[layout]` argument. It uses the number of channels in the WAV file: 1 (mono), 2 (stereo), 5 (5.0), 6 (5.1), 9 (5.0.4) or 10 (5.1.4). See [`ac4-encode`](commands.md#ac4-encode). `record` and `live` with
`codec=ac4` accept `layout=` for mono, stereo, 5.0 (`layout=L,C,R,Ls,Rs`) and 5.1.

### File names

Most commands ignore the extension of the output file, because the command selects the codec. `encode` writes AC-3, `eac3-encode` writes E-AC-3, and `ac4-encode` writes AC-4. These commands use the extension:

| Command | What the extension selects |
|---|---|
| `transcode` | the codec. If the name does not show it, use `codec=ac3\|eac3\|ac4` |
| `ac4-encode`, and `atmos-encode` with `codec=ac4` | an MP4 file for `.mp4`, `.m4a` and `.mov`, or a raw stream |
| `truehd-encode`, `truehd-atmos` | Matroska, MP4, a Blu-ray transport stream, or a raw stream |
| `silence`, `sine` | TrueHD for `.thd`, or AC-3 |
| `remux` | the container |

### Pipes

`-` in place of a path means stdin or stdout, so you can use a pipe:

```bash
forge encode - - 448 couple < in.wav > out.ac3
forge decode - - < out.ac3 > out.wav
```

| Use | Commands |
|---|---|
| A stream or a container from stdin | `decode`, `probe`, `qc`, `levels`, `loudness`, `transcode`, `metadata`, `normalize`, `cut`, `cat` (one input), `strip-objects`, `demux`, `remux`, `mp4`, `mkv`, `ts`, `fmp4`, `spdif` |
| IEC 61937 bursts from stdin | `unspdif` |
| A WAV file from stdin | `encode`, `eac3-encode`, `ac4-encode`, `atmos-encode`, `atmos-cbi`. `levels` and `loudness` cannot do this |
| Output to stdout | `encode`, `eac3-encode`, `ac4-encode`, `atmos-encode`, `atmos-cbi`, `decode`, `transcode`, `metadata`, `normalize`, `cut`, `cat`, `strip-objects`, `unspdif`, `demux`, and `silence`, `sine`, `orbit`, `atmos`, `atmos-path`, `eac3-silence`, `eac3-sine` |

`mp4`, `mkv`, `ts` and `spdif` write to a file with the name `-`. `remux` refuses `-` as an output. On Windows, `forge` sets the pipe to binary mode.

### Options

You can put the metadata options (`drc=`, `heavy`, `dialnorm=`, `cmixlev=`, …) after the arguments of an encode command, in any order. See [Options and grammars](metadata-options.md).

For TrueHD and MLP, few options apply. `forge` refuses the others with exit code 1. See [TrueHD and MLP](commands.md#truehd-and-mlp).

All commands accept these options:

- `quiet` stops the status text. It does not stop errors, reports, or the output of a pipe.
- `verbose` always shows the progress line on stderr.
- `decryption-keys=<file>` gives your keys for a [protected input](../../concepts/protected-files.md).
- `--profile` lets the [Tracy profiler](../../profiling.md) connect, to see where the time goes.

### Output and exit codes

A command that encodes or decodes shows the peak and the RMS of each channel at its end. `record` shows them during the capture. If the output is `-`, all the status text goes to stderr.

The exit codes are:

| Code | Meaning |
|---|---|
| `0` | success |
| `1` | usage error |
| `2` | input error |
| `3` | output error |
| `4` | not available in this build |
| `5` | runtime error |
| `6` | a QC check failed |
| `7` | internal error |

`forge help exit-codes` shows this table. [Options and grammars](metadata-options.md#exit-codes) explains each code.

### Help

`help <command>` shows the help of one command. `man` prints a man page, and `completions <shell>` prints a completion script. All of these come from the same table as the commands.

### Audio hardware

`devices`, `record`, `monitor`, `live`, `outputs`, `identify`, `play` and `spatial` need audio hardware. If the build has no audio backend for a command, the command tells you. These pages show what has a test on real hardware:
[Windows](../../platforms/windows.md), [Linux](../../platforms/linux.md), [Raspberry Pi](../../platforms/raspberry-pi.md), [macOS](../../platforms/macos.md) and [Android](../../platforms/android.md).

If you give a `device_index` to `play`, it finds out what the device accepts before it selects a format. See [Following the sink](commands.md#following-the-sink).

## Next

- [Commands](commands.md): all the commands
- [Options and grammars](metadata-options.md): the options, the `tools` argument and the layouts
- [Concepts](../../concepts/index.md): terms such as `bsid`, syncframe and JOC
