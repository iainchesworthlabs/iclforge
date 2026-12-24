# Forge — the CLI and the GUI

Forge has two applications that use the [ICL Forge library](../library/index.md):

- **`forge`** is a command-line tool. See the [CLI reference](cli/index.md). It can:
    - make test signals
    - encode and decode AC-3, E-AC-3 (with Atmos objects), AC-4 and TrueHD, and decode MLP
    - put streams in containers and take them out
    - inspect, measure and check streams
    - capture and play live audio
    - encode and decode karaoke streams, and write the lyrics of a song with the stream
    - sign an AC-4 stream with your key, and check the signature
    - run a project file from the GUI.
- **`forge-gui`** is a window with two panes. See the [GUI guide](gui/index.md). It can:
    - load a source, and set the codec, the format, the channels and the metadata
    - put objects on a plan of the room and move them
    - capture live audio (AC-3, E-AC-3 and AC-4)
    - check, play and inspect a stream, and show the level of each channel
    - [encode TrueHD](gui/truehd-encode.md) from WAV files
    - make a [karaoke stream](gui/karaoke.md) from a backing, a melody guide and vocals
    - sign an AC-4 stream with your key when it encodes it
    - save the session as a [project file](gui/projects.md).

`forge-gui` shows the equivalent `forge` command at the bottom of the window. It cannot check the signature of
an AC-4 stream. The two applications refuse an MP4 file with protected audio, and give the
reason.

Where the two applications are available, one package contains them.

## Installing

Use one of these methods:

- **A prebuilt archive.** Each [release](https://github.com/iainchesworthlabs/iclforge/releases) has a
  `.zip`, `.tar.gz` or `.dmg` file for each platform. The name is `iclforge-<version>-<platform>`. The file
  contains `forge`, and `forge-gui` where the build includes it. For Windows there is also an installer
  (`.exe`). Releases up to `0.10.0-beta.1` have the older names `ac3forge-*`, `ac3cli` and `ac3gui`
  ([Renamed](../renamed.md#what-a-release-carries)).
- **Homebrew** (macOS and Linux). The formula and the cask are in the tap
  [`iainchesworthlabs/homebrew-iclforge`](https://github.com/iainchesworthlabs/homebrew-iclforge). At this
  time the tap has only the older release `0.10.0-beta.1`, with the older names:
    - `brew install iainchesworthlabs/iclforge/ac3forge` builds and installs `ac3cli`.
    - `brew install --cask iainchesworthlabs/iclforge/ac3gui` installs `ac3gui.app`. There is no full test
      of the cask on a Mac.

    When the tap has a newer release, the formula and the cask will have the name `iclforge`. See
    [Homebrew formula and cask](../releasing.md#homebrew-formula-and-cask).

- **winget** (Windows). The package is not in the winget registry, so
  `winget install iainchesworthlabs.iclforge` does not find it. You can install it from the manifest in a
  clone of this repository:

    ```powershell
    winget install --manifest packaging/winget/manifests/i/iainchesworthlabs/iclforge/0.11.0-beta.1
    ```

    See [winget manifest](../releasing.md#winget-manifest).

To build from source, see [Quick start](../quickstart.md). [Releasing](../releasing.md#what-gets-published)
gives the publication status of each package.

The library has its own packages: the `iclforge-dev-*` archives, and on Linux the `libiclforge0` runtime
package. The development package on Linux is `libiclforge-dev` (DEB) or `iclforge-devel` (RPM).
[What it is](../library/index.md) tells you how to use the library.

## Where to go next

- [CLI reference](cli/index.md): the commands of `forge`, the syntax of the options, and the JSON output.
- [GUI guide](gui/index.md): each screen of `forge-gui`, with pictures.
- [Karaoke](../karaoke/index.md): how to play, time, sing and make karaoke streams.
- [Capabilities](../library/capabilities.md): the functions of the codec in the two applications.
- [Crucible](../crucible/index.md): how to capture applications and put them in an Atmos scene.
- [Hearth](../hearth/index.md): how to play streams on a desktop, an ESP32 sink or an Android TV box.
