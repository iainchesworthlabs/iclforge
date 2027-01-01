# ICL Forge

ICL Forge is a clean-room C++23 implementation of AC-3, E-AC-3, Dolby Atmos and AC-4. It decodes and
encodes each of these formats. It also has a TrueHD and MLP codec, which was written from a
specification that the owner of the project supplied. The repository contains the codec library and
three applications that use it.

AC-4 is in these parts of the project:

- the library, `forge` and the Forge GUI
- the Hearth desktop player, `hearth-player` and Hearth for Android
- the C, Python, Rust and WebAssembly bindings.

Crucible does not use AC-4. The published ESP32-S3 and ESP32-P4 sink images decode AC-4 in a Sendspin
group: the S3 to 2.0, and the P4 to 5.1.4. The ESP32-C6 does not have sufficient memory for the decoder, so its server sends PCM.

TrueHD is in these parts of the project:

- the library, `forge` and the Forge GUI
- the Hearth desktop player, `hearth-player` and Hearth for Android
- the C, Python, Rust and JavaScript interfaces
- Crucible, as an output mode that you select.

The published ESP32-S3 and ESP32-P4 sink images decode TrueHD in a Sendspin group: the S3 at 2.0, and the
P4 to 5.1. The ESP32-C6 does not have sufficient memory for the decoder.

## Choose what you need

| Goal | Start here |
|---|---|
| Learn what AC-3, E-AC-3, Atmos, AC-4, and TrueHD mean | [Concepts](concepts/index.md) |
| Install or use the CLI and GUI | [Forge](forge/index.md) |
| Capture desktop applications and put them in an Atmos scene | [Crucible](crucible/index.md) |
| Play audio through the desktop player or an ESP32 network sink | [Hearth](hearth/index.md) |
| Play, time, sing or make a karaoke stream | [Karaoke](karaoke/index.md) |
| Decode or encode AC-4 | [AC-4 in the library](library/ac4.md) |
| Decode or encode TrueHD or MLP | [TrueHD and MLP in the library](library/truehd.md) |
| Link the codec from C++, C, Python, Rust, or WebAssembly | [Library](library/index.md) |
| Compare products and features by platform and architecture | [Platforms](platforms/index.md) |
| Find the new name of something from a pre-release (`ac3cli`, `ac3forge`, ...) | [Renamed](renamed.md) |

The [Quick start](quickstart.md) tells you how to install the software, how to build it from source,
and where to find the ESP32-S3 sink.

!!! note "Status"
    The newest version is a release candidate for 1.0.0. Its API is frozen, and the promise of
    compatibility starts with 1.0.0 ([API stability](library/api-stability.md)). The
    [changelog](https://github.com/iainchesworthlabs/iclforge/blob/main/CHANGELOG.md) records
    the changes in each release. The platform pages show which results are from CI, from emulation and
    from real hardware.

## Performance and quality

The *Measured on main* strip above shows the newest figures. CI adds these figures to the measurement
history on the `quality-history` branch. The line below the strip gives the commit that was measured
and the age of the figures.

Each tile has one line for each of AC-3, E-AC-3 and AC-4. A line gives the worst result from the
workloads of that codec, and the name of the workload. The codecs have different workloads, so do not
compare one line with another. If a line comes from an older commit than the newest line, it says so.
There are no figures for TrueHD at this time.

[Performance and quality](performance-quality.md) explains the measurements. It has links to the full
histories for performance, decoder accuracy, listening quality, object quality and memory.

## Project information

- [Capabilities](library/capabilities.md): the formats, coding tools, layouts and limits.
- [Development status](library/development-status.md): the parts of each codec that are complete,
  partially complete or not started.
- [Application coverage](library/application-coverage.md): the library features that each application
  uses.
- [Validation](verification.md): how the project checks its output, and the limits of independent
  checks.
- [Building from source](building.md): toolchains, presets, options and platform details.
- [Profiling with Tracy](profiling.md): how to see where the time goes in a program.
- [Renamed](renamed.md): the old and new names of each program, library, package and setting.
- [Contributing](contributing.md): the structure of the repository and the rules for contributions.

!!! warning "Standards and trademarks"
    "Dolby", "Dolby Digital", "Dolby TrueHD", and "Dolby Atmos" are trademarks of Dolby Laboratories.
    This project implements ATSC A/52:2018, ETSI TS 102 366, ETSI TS 103 420, and ETSI TS 103 190.
    It implements TrueHD from a specification that its owner supplied. It is not
    affiliated with, endorsed by, or certified by Dolby Laboratories. The effect of patents
    depends on how and where you use the formats.
