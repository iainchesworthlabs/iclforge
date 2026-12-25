# Homebrew formula and cask

| File | What it installs | Source |
|---|---|---|
| `Formula/iclforge.rb` | `forge`, the command-line program | It builds the source archive of a release. |
| `Casks/iclforge.rb` | `forge-gui.app`, the graphical program | The `.dmg` of a release |

The files are first in this directory. A pull request then copies them to the public tap [`iainchesworthlabs/homebrew-iclforge`](https://github.com/iainchesworthlabs/homebrew-iclforge). We did not send them to `homebrew-core`.

```bash
brew install iainchesworthlabs/iclforge/iclforge          # forge, built from source
brew install --cask iainchesworthlabs/iclforge/iclforge   # forge-gui.app, prebuilt
```

The files here are for `v0.11.0-beta.1`. The tap still has the old formula `ac3forge` and the old cask `ac3gui`, at `v0.10.0-beta.1`. The commands above operate only after the tap gets the new files.

`tap_migrations.json` maps the old names to the new ones. `manifest-bump.yml` copies it to the tap with the formula and the cask, and removes `Formula/ac3forge.rb` and `Casks/ac3gui.rb`.

After a release, [`manifest-bump.yml`](../../.github/workflows/manifest-bump.yml) writes the new version and hashes into the two files. If `HOMEBREW_TAP_TOKEN` is set, it also opens a pull request on the tap. A person merges it when the [test on the tap](#validating-locally) passes. See [Releasing](../../docs/releasing.md#homebrew-formula-and-cask).

## Why a personal tap, not `homebrew-core`

`homebrew-core` accepts only programs with many users and a history of maintenance ([Acceptable Formulae](https://docs.brew.sh/Acceptable-Formulae)). ICL Forge does not have these yet. A personal tap has no such conditions.

## What gets packaged

**The formula** builds only `forge` (`ICLFORGE_BUILD_CLI=ON`), without the GUI, the tests, the examples and the fuzzers. Homebrew formulae are for programs. For the libraries, use the [vcpkg port](../vcpkg-port/iclforge/).

**The cask** installs the `forge-gui.app` from `iclforge-*-Darwin.dmg` (`cmake/Packaging.cmake`). Apple did not sign this program, and the `caveats` block of the cask tells the user about it. `version` is the tag, and `sha256` is the hash of the `.dmg`.

Each release needs a new `url` and `sha256` in the formula, and a new `version` and `sha256` in the cask. `manifest-bump.yml` writes them.

## Validating locally

The workflow `tap-test.yml` of the tap does this test on a GitHub Mac for each pull request. It cannot test sound, or the first start by a person. To do the test on your Mac:

For the formula:

```bash
brew install --build-from-source ./packaging/homebrew/Formula/iclforge.rb
brew test iclforge
brew audit --formula ./packaging/homebrew/Formula/iclforge.rb
brew uninstall iclforge
```

For the cask:

```bash
brew audit --cask ./packaging/homebrew/Casks/iclforge.rb
brew install --cask ./packaging/homebrew/Casks/iclforge.rb
brew uninstall --cask iclforge
```

The directory at the top of a source archive has the name of the repository. If the repository gets a new name, the archives of the old tags change, and their `sha256` is then incorrect until the next release.
