# Releasing ICL Forge

This page describes how to make a release: how `.github/workflows/release.yml` starts, what it makes, and where the packages go. It also describes the signing keys.

Up to the pre-release 0.10.0-beta.1, the name of ICL Forge was AC3Forge. The packages have the new names from `v0.11.0-beta.1`. [Renamed](renamed.md) compares the old and new names.

## What a release does today

A tag, or a manual start of `release.yml`, starts these workflows:

| Workflow | What it does for a tag `v*` | What goes to a registry |
|---|---|---|
| `release.yml` | It builds, tests and packages everything (`tier: all`), and compares the packages with a list. It signs them with GPG, writes an SBOM and makes the provenance. Then it makes the GitHub Release from the changelog, uploads the files and publishes the documentation again. | A GitHub Release. It is a prerelease if the tag has a suffix. |
| `manifest-bump.yml`, called by `release.yml` | It changes the four package manifests to the new tag and opens a pull request here. With `HOMEBREW_TAP_TOKEN`, it also opens a pull request on the Homebrew tap. | The Homebrew tap, after a person merges its pull request |
| `wheels.yml` | It builds the Python wheels and uploads them with trusted publishing. | PyPI, package `iclforge` |
| `npm.yml` | It builds, tests and packs `bindings/js/`. Its `publish` job runs only with a manual start on a tag. | Nothing |
| `esp-component.yml` | It packs and tests the ESP-IDF component. Its `publish` job needs a manual start, and an `esp-component` environment and token that do not exist. | Nothing |

This table shows the published packages on 2026-12-31, from GitHub and from each registry:

| Registry | State |
|---|---|
| GitHub Releases | Seventeen prereleases, from `v0.2.0-beta.1` to `v1.0.0-rc.2`. There is no stable release. |
| PyPI | [`iclforge`](https://pypi.org/project/iclforge/) 1.0.0rc2, with 25 wheels for CPython 3.10 to 3.14. The old project [`ac3forge`](https://pypi.org/project/ac3forge/) has 0.9.0b1 and 0.10.0b1, with fifteen wheels each. There is no sdist. |
| Homebrew | The tap [`iainchesworthlabs/homebrew-iclforge`](https://github.com/iainchesworthlabs/homebrew-iclforge) has the formula and the cask `iclforge`, at `v1.0.0-rc.2`. |
| vcpkg | The registry [`iainchesworthlabs/vcpkg-registry`](https://github.com/iainchesworthlabs/vcpkg-registry) has each release from `0.12.0-beta.1` to `1.0.0-rc.2` ([vcpkg port](#vcpkg-port)). It is not in `microsoft/vcpkg`: pull request #53470 there has the old name `ac3forge`, and is a draft. |
| winget | Not published. A bot closed pull request #419594 on `microsoft/winget-pkgs` (see [winget manifest](#winget-manifest)). |
| ConanCenter | Not published. There is no pull request. |
| npm | Not published |
| crates.io | Not published. The crates in `bindings/rust/` have no publish step. |
| ESP Component Registry | Not published |

This table shows what each GitHub Release added. The number includes the signatures and the provenance files.

| Release | Files | New |
|---|---:|---|
| `v0.2.0-beta.1` | 25 | The Windows zip, the Linux packages for x86-64, the macOS `.dmg` and `.zip`, the SBOM, `SHA512SUMS` and the GPG signatures |
| `v0.3.0-beta.1`, `v0.4.0-beta.1` | 52 | The library archives, the Shield APK and the provenance files |
| `v0.5.0-beta.1` | 68 | Separate `runtime`, `library` and `libruntime` packages for Linux |
| `v0.6.0-beta.1` to `v0.9.0-beta.1` | 108 | The Linux packages for aarch64. For 0.8.0, `v0.8.0-beta.2` is the second one. |
| `v0.10.0-beta.1` | 127 | The Windows installer, the Windows arm64 packages, the AppImage and the conformance vectors. The macOS `.zip` of the programs is not there. |
| `v0.11.0-beta.1` | 246 | The new names, the packages of Hearth and Crucible, and the sink firmware for five boards |
| `v0.12.0-beta.1` | 254 | The macOS packages of Hearth and Crucible |
| `v0.13.0-beta.1` | 302 | The packages of `hearth-player`, and Hearth for Android |
| `v0.14.0-beta.1` | 302 | No new type of file |
| `v0.15.0-beta.1` | 302 | No new type of file |
| `v1.0.0-rc.1` | 310 | The Windows arm64 packages of Hearth and Crucible. The arm64 packages of Forge also have the window. |
| `v1.0.0-rc.2` | 294 | An installer and a macOS `.dmg` for each of Forge, Hearth and Crucible. The Linux `.zip` copies are not there. |

The releases after `v1.0.0-rc.1` have the names in [Names of the files](#names-of-the-files). Each application has a Windows installer and a macOS `.dmg`. There is no `.zip` for Linux.

## Versioning

**The version comes from the git tag.** `cmake/GitVersionDerivation.cmake` runs `git describe --tags --match "v*"` before `project()`, and gives the result to CMake. No file has a version that you must change. The `vcpkg.json` at the root has no `version` field, because it only lists the build dependencies.

Thus a release has two steps:

1. Merge the changes to `main`.
2. Tag the commit.

The tag must be SemVer 2.0.0: `vMAJOR.MINOR.PATCH[-(alpha|beta|rc).N]`, such as `v0.2.0` or `v0.2.0-beta.1`. A tag with a suffix makes a prerelease.

| Value | Content | Where you see it |
|---|---|---|
| `PROJECT_VERSION` | `X.Y.Z`, without the suffix | The versions of the packages |
| `PROJECT_VERSION_FULL` | The full tag, with `+N` for a build that is N commits after it | `iclforge::ac3::version_full`, the first line of `forge --version`, and the `generator` field of `forge probe ... json=1` |

If the build cannot find a tag, the version is `0.0.0-dev`. This is usual for CI, which downloads only the last commit. `release.yml` downloads the full history, or sets the version with `-DDERIVED_VERSION_OVERRIDE=`.

## Pre-release checklist

1. Examine the code-scanning alerts of `main` (see below).
2. Make sure that CI passed for the commit. The `verified` branch is the newest commit that passed. `git log verified..main` shows the commits after it ([After the merge](ci-agentic.md#after-the-merge)).
3. Make sure that the nightly run passed. It moves `verified-nightly`, and tests the sanitizers, the coverage and the ABI.
4. Make sure that the commit is on `main`. `resolve-version` refuses other commits, but a dry run is permitted.
5. Select the tag.
6. Put the changelog together, before you tag (see below).
7. For `v1.0.0` only: do the steps of [Publishing to npm](#publishing-to-npm) that come before the tag.

**The code-scanning alerts.** This command lists the open alerts:

```bash
gh api "repos/iainchesworthlabs/iclforge/code-scanning/alerts?ref=refs/heads/main&state=open" -q '.[] | [.number, .rule.id, .most_recent_instance.location.path] | @tsv'
```

The list must be empty, or you must understand each alert. Then correct it, or dismiss it with a reason. `release.yml` has the same check (`alert-review`), but it only gives a warning.

The analysis tools run each night on `main`, at about 08:30 UTC ([Self-hosted CI runners](ci-self-hosted-runners.md#nightly-analysis-window)). Thus they did not examine the merges of the same day. Wait for the next night, or start them: `gh workflow run codeql.yml`, `msvc-analysis.yml`, `static-analysis.yml` and `sonarcloud.yml`. If there is an open `nightly-analysis` issue, examine it before you tag. Also look at the [SonarCloud dashboard](https://sonarcloud.io/project/overview?id=iainchesworthlabs_ac3forge), because it has results that the list does not.

**The changelog.** Each change has a fragment in [`changelog.d/`](https://github.com/iainchesworthlabs/iclforge/tree/main/changelog.d). Make a release pull request from the branch `chore/release-x-y-z`. The name of a branch cannot have a dot. Run these commands in the branch:

```bash
python3 tools/release/changelog_tool.py pending        # read what will be written
python3 tools/release/changelog_tool.py assemble --version 0.10.0-beta.1 --date 2026-09-01
```

`assemble` writes the section `## [x.y.z] - YYYY-MM-DD` below `## [Unreleased]`, with the version of the tag without its `v`. It puts the fragments in the groups Added, Changed, Deprecated, Removed, Fixed and Security. It also keeps the text that is already below `## [Unreleased]`, and deletes the fragments. Read the section, correct the text, and merge the pull request. Only this pull request can edit `CHANGELOG.md`.

If the section is not on `main` when you tag, the release fails.

## Option A: tag-based release (the normal path)

```bash
git checkout main
git pull origin main
git tag v0.2.0
git push origin v0.2.0
```

For a prerelease, use a tag with a suffix, such as `v0.2.0-beta.1`. The run is in Actions > Release.

## Option B: manual dispatch

1. Open Actions > Release > Run workflow.
2. Set `version` (such as `v0.2.0`), `prerelease` and `dry_run`.
3. Start the run.

The tag must not exist. The `github-release` job makes it after the build, the packages, the signatures and the provenance pass. If one of these fails, there is no tag.

If a later step fails, `cleanup-failed-prerelease` deletes the tag of a prerelease. It does not delete the tag of a stable release, so delete that one yourself.

## Dry run

A dry run builds and packages all the platforms. It makes no tag, no signature and no release. You can run it from each branch, for example to test a change to the packages.

## Post-release

1. Examine the release page: the files must be complete and the text must be correct. The summary of the `github-release` job compares the size of each package with the last release. A warning there shows a package that grew by more than 10%. Make sure that you know the reason.
2. Make sure that the [browser installer](hearth/sink-installer.md) shows the new version. The release publishes the documentation again, with the new sink firmware.
3. Examine and merge the pull request of `manifest-bump.yml`.
4. Test the formula and the cask on a Mac. Then merge the pull request on the Homebrew tap.
5. For `v1.0.0` only: publish the first npm version manually ([Publishing to npm](#publishing-to-npm)). Then correct the pages that say that the package is not on npm (`docs/platforms/index.md`, `docs/platforms/wasm.md` and this page).
6. For the first release of a type (for example `v1.0.0`), correct the text about the status. It is in `README.md`, `docs/index.md`, `docs/library/api-stability.md` and the [product pages](https://github.com/iainchesworthlabs/iclforge/tree/main/product-pages) (`index.html`, `downloads.html` and `library.html`).

**The release notes** come from `CHANGELOG.md` (`tools/release/render_release_notes.py`), with a link to the full comparison. To add text, use `gh release edit vX.Y.Z --notes-file notes.md`. Write the changelog as in [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), with a **bold** start for each item.

**The documentation.** `docs.yml` publishes `https://iainchesworthlabs.com/forge/docs/` again after a release. It builds the documentation of the tag below `versions/<tag>/`, with its API reference ([Versions](versions.md)). The site keeps the eight newest releases. Later runs leave the documentation of a release as it is.

The `gh-pages` branch has the old address of the site, `https://iainchesworthlabs.github.io/iclforge/`. Each page there goes to the same page at the new address. No workflow writes to that branch. Do not delete it, because released packages link to it.

**The package manifests.** [`manifest-bump.yml`](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/workflows/manifest-bump.yml) downloads the source archive, the `.dmg` and the Windows installers of the release, and calculates their digests. It compares the `.dmg` and the installers with `SHA512SUMS`. Then it opens one pull request with the changes to the [vcpkg port](#vcpkg-port), the [Homebrew formula and cask](#homebrew-formula-and-cask), the [winget manifest](#winget-manifest) and the [Conan recipe](#conan-recipe).

It does not send anything to `microsoft/vcpkg`, `conan-center-index` or `microsoft/winget-pkgs`. The sections below give those steps.

To test it without a release, open Actions > Manifest Bump > Run workflow, with an existing tag. `dry_run: true` is the default, and shows the changes only. For a tag before the rename, it does not find the files for the cask and winget.

`tools/checks/check_packaging_versions.sh -r .` gives a warning for each manifest that does not have the last tag. It runs in the static checks.

**A digest from before the rename is not valid now.** GitHub puts the name of the repository into the source archive. Thus the archive of a tag before the rename changed when the repository got its new name. This applies to the formula `ac3forge` in the tap. The digests of the release files did not change.

**The two permissions of `manifest-bump.yml`:**

| Item | Function |
|---|---|
| Secret `HOMEBREW_TAP_TOKEN` (optional, and set on this repository) | A fine-grained token for `iainchesworthlabs/homebrew-iclforge` only, with `Contents: Read and write` and `Pull requests: Read and write`. Without it, there is no pull request on the tap. |
| <!-- ste-off -->"Allow GitHub Actions to create and approve pull requests"<!-- ste-on -->, in Settings > Actions > General | It permits the pull request in this repository. |

A person must make the token and put it in the secrets. Do not give it to an agent.

## vcpkg port

The port is in [`packaging/vcpkg-port/iclforge/`](https://github.com/iainchesworthlabs/iclforge/tree/main/packaging/vcpkg-port/iclforge) (`vcpkg.json`, `portfile.cmake`, `usage`). It is not in the `microsoft/vcpkg` registry. [The library page](library/index.md) describes how to use it.

The port installs only the library, and not the programs, tests, examples or fuzzers. `vcpkg install iclforge` installs `iclforge::ac3`. Each feature adds a library:

| Feature | Library |
|---|---|
| `matroska`, `mp4`, `mpegts` | `iclforge::containers::matroska`, `iclforge::containers::mp4`, `iclforge::containers::mpegts` |
| `capi` | `iclforge::c` |
| `ac4` | `iclforge::ac4` |
| `truehd` | `iclforge::truehd` |
| `iab` | `iclforge::iab` |
| `iamf` | `iclforge::containers::iamf` |

No feature is on by default, because the [rules of vcpkg](https://learn.microsoft.com/vcpkg/contributing/maintainer-guide#default-features-should-enable-behaviors-not-apis) do not permit default features that add an API. `iclforge::adm` has no feature, because it contains the external libraries libbw64 and libadm.

The port sets these options to OFF:

| Option | Reason |
|---|---|
| `ICLFORGE_BUILD_HEARTH` | Hearth is a program, and its dependencies are not in the port. |
| `ICLFORGE_BUILD_ADM`, `ICLFORGE_ENABLE_TRACY` | A later change of the default must not add a dependency. |
| `ICLFORGE_WITH_ALSA`, `ICLFORGE_WITH_PIPEWIRE` | Without this, CMake looks for these libraries on the build computer. |

`"supports": "!(android & !arm64)"` excludes the 32-bit Android platforms, which do not compile ([Android](platforms/android.md)).

`tools/checks/check_packaging_versions.sh` fails if the features of the port and the options of the Conan recipe do not agree. It also fails if a default option of the root `CMakeLists.txt` is missing from a recipe.

**To add an optional library**, change these files:

1. Add the CMake option, its condition in `cmake/InstallLibrary.cmake`, and an `iclforge_install_pkgconfig()` call.
2. Add the feature to `vcpkg.json`, and a line to `vcpkg_check_features()` in `portfile.cmake`.
3. Add the option to `packaging/conan/conanfile.py`, off by default, with its `tc.variables` line.
4. Add the library to `tools/checks/check_install_consumer.sh`.

If the library links an external library, do only steps 1 and 4 ([ADM](library/adm.md#why-opt-in)).

**Which registry.** `microsoft/vcpkg` accepts a component that has a release of six months or more, or six months of public development ([maturity](https://learn.microsoft.com/vcpkg/contributing/maintainer-guide)). It sees frequent changes of the name as a sign against a component. The first release was on 2026-08-10, and the name changed in `0.11.0-beta.1`. Thus do not submit the port before 2027-02-10.

Until then, the git registry [`iainchesworthlabs/vcpkg-registry`](https://github.com/iainchesworthlabs/vcpkg-registry) supplies the port, from `0.12.0-beta.1`. To put a release into it, after the pull request of [`manifest-bump.yml`](#post-release) is merged:

1. Clone the registry.
2. Run `python3 tools/release/update_vcpkg_registry.py --registry <clone>`.
3. Examine the change, commit it and push it.

A project then names the registry in its `vcpkg-configuration.json`:

```json
{
  "registries": [
    {
      "kind": "git",
      "repository": "https://github.com/iainchesworthlabs/vcpkg-registry",
      "baseline": "<commit of the registry>",
      "packages": ["iclforge"]
    }
  ]
}
```

**The port of `0.11.0-beta.1` does not build** with the current vcpkg registry. That registry has fast_float 9, and that release accepts only version 8. `0.12.0-beta.1` accepts the two versions.

**For each release, after the port is in the `microsoft/vcpkg` registry:**

1. Merge the pull request of [`manifest-bump.yml`](#post-release). It changes `version-semver`, `REF` and `SHA512`.
2. Test the port on your computer (see below).
3. Copy the port into `ports/iclforge/` of the `microsoft/vcpkg` fork.
4. Run `vcpkg format-manifest ports/iclforge/vcpkg.json`, and then `vcpkg x-add-version iclforge`. Do not edit the version files manually.
5. Open the pull request.

**To test the port on your computer**, run these commands:

```bash
vcpkg install iclforge --classic --overlay-ports=packaging/vcpkg-port --triplet x64-windows
vcpkg install iclforge --classic --overlay-ports=packaging/vcpkg-port --triplet x64-windows-static
vcpkg install iclforge[matroska,mp4,mpegts,capi,ac4,truehd,iab,iamf] --classic --overlay-ports=packaging/vcpkg-port --triplet x64-windows
```

`--classic` is necessary here, because the `vcpkg.json` at the root starts the manifest mode. Examine these results:

- There are no warnings after the build.
- The first two commands install no file of a feature.
- The third command installs all eight.

The port downloads a tag, so it cannot test a CMake option that is newer than the last tag. For such a test, make a copy of `portfile.cmake`, and replace `vcpkg_from_github()` with `set(SOURCE_PATH "<absolute path to this checkout>")`. Do not commit the copy.

## Publishing to PyPI

The Python package is `iclforge` (`bindings/python/`, see [the Python API](library/python-api.md)). `wheels.yml` builds the wheels with `cibuildwheel`:

| Platform | Architectures |
|---|---|
| Windows | x64 |
| macOS | arm64 and Intel |
| Linux | x86-64 and aarch64 |

There is one wheel for each CPython from 3.10 to 3.14. The `python` lane of `ci.yml` also builds the wheels, after a merge that changes the binding and each night ([CI lane partitions](ci-lanes.md)).

A tag `v*` starts the `publish` job. The job uses the `pypi` environment and [trusted publishing](https://docs.pypi.org/trusted-publishers/), so there is no token to store. If you push the tag again, the upload ignores the files that PyPI has (`skip-existing`).

**Never make a permanent PyPI token, and never give one to an agent or to a GitHub secret.**

The setup is complete. A maintainer did these steps one time:

1. On PyPI, open Your projects > Publishing > "Add a pending publisher". This does not need a first upload.
2. Set the owner `iainchesworthlabs`, the repository `iclforge`, the workflow `wheels.yml` and the environment `pypi`.
3. On GitHub, make an environment with the name `pypi` (Settings > Environments). It needs no secrets. You can add reviewers who must approve each upload.

## Publishing to npm

The package for browsers is `iclforge-wasm-decoder` (`bindings/js/`, see [WebAssembly](platforms/wasm.md)). It contains the compiled modules, which `npm run embed-wasm` copies into it. `npm publish` first runs `check-package`, which refuses a package without them. `bindings/js/package.json` has the version `0.0.0-dev`, and the `publish` job of `npm.yml` sets the real version from the tag.

**The first version on npm will be `1.0.0`.** The package goes out with the `v1.0.0` release, and not before. The `publish` job accepts only a manual start. A tag builds and tests the package, and then stops. The job uses [trusted publishing](https://docs.npmjs.com/trusted-publishers), without a token.

**Never make a permanent npm token, and never give one to an agent or to a GitHub secret.**

A maintainer does these steps, and an agent does not. npm sets the sequence: a trusted publisher needs a package that exists, and a new one expires if it does not publish in two days.

**Before the `v1.0.0` tag:**

1. Get an npmjs.com account with two-factor authentication, and install Node 24.
2. On GitHub, make an environment with the name `npm`. It needs no secrets. Add a reviewer if a person must approve each publication.

Do not test with `npm stage publish`. For a new name, it immediately makes a public version, `0.0.0-stage`.

**When the `v1.0.0` release is complete,** and the `npm.yml` run of the tag passed, publish the first version manually. Check out the tag `v1.0.0`, and build the package with its modules ([Install](https://github.com/iainchesworthlabs/iclforge/blob/main/bindings/js/README.md#install)). Then run these commands in `bindings/js`:

```bash
npm version 1.0.0 --no-git-tag-version --allow-same-version
npm test
npm publish --dry-run     # read the file list
npm login
npm publish
npm logout
```

**Before the next release after `1.0.0`,** on the day of that release:

1. On npmjs.com, add a trusted publisher in the settings of the package. Use GitHub Actions, the organisation `iainchesworthlabs`, the repository `iclforge`, the workflow **`npm.yml`** and the environment `npm`. Permit direct `npm publish`, because a new publisher permits only `npm stage publish`.
2. After the tag, start the job manually on it, and make sure that it publishes.
3. Remove the condition `github.event_name == 'workflow_dispatch'` from the `publish` job in `npm.yml`. After this, each tag `v*` publishes the package.

The job builds the modules, and copies them into the package. It stops if npm is older than 11.5.1, which trusted publishing needs. npm adds the provenance automatically. Version `1.0.0` has none, because a person publishes it.

## Homebrew formula and cask

| File | Package | Content |
|---|---|---|
| [`packaging/homebrew/Formula/iclforge.rb`](https://github.com/iainchesworthlabs/iclforge/blob/main/packaging/homebrew/Formula/iclforge.rb) | Formula | `forge`, built from the source archive, without the GUI |
| [`packaging/homebrew/Casks/iclforge.rb`](https://github.com/iainchesworthlabs/iclforge/blob/main/packaging/homebrew/Casks/iclforge.rb) | Cask | `forge-gui.app`, from the `.dmg` of the release |

The tap [`iainchesworthlabs/homebrew-iclforge`](https://github.com/iainchesworthlabs/homebrew-iclforge) has the two from `v0.12.0-beta.1`. Its `tap_migrations.json` leads from the old names `ac3forge` and `ac3gui` to the new ones. [`packaging/homebrew/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/packaging/homebrew/README.md) gives the reason for a tap of our own.

**For each release:**

1. Merge the pull request of [`manifest-bump.yml`](#post-release). It changes the version, the `url` and the `sha256`.
2. Run the `Tap Test` workflow of the tap on the branch of its pull request. It installs, tests and starts the two on a macOS runner. To do the same on your own Mac, see below.
3. Merge the pull request on the tap. The `main` branch of the tap accepts only pull requests.

If there is no pull request on the tap, make one with the two files.

**To test the formula**, run these commands on a Mac with Homebrew:

```bash
brew install --build-from-source ./packaging/homebrew/Formula/iclforge.rb
brew test iclforge
brew audit --formula ./packaging/homebrew/Formula/iclforge.rb
brew uninstall iclforge
```

**To test the cask**, run these commands:

```bash
brew audit --cask ./packaging/homebrew/Casks/iclforge.rb
brew install --cask ./packaging/homebrew/Casks/iclforge.rb
brew uninstall --cask iclforge
```

## winget manifest

The manifests are in [`packaging/winget/manifests/`](https://github.com/iainchesworthlabs/iclforge/tree/main/packaging/winget/manifests), with the same directories as `microsoft/winget-pkgs`. One package contains `forge` and `forge-gui`.

| Versions | Package identifier | Directory |
|---|---|---|
| Up to `0.10.0-beta.1` | `iainchesworthlabs.ac3forge` | `ac3forge/` |
| From `0.11.0-beta.1` | `iainchesworthlabs.iclforge` | `iclforge/` |

**The package is not in the winget registry.** The only submission was `0.8.0-beta.1` (`microsoft/winget-pkgs` #419594, on 2026-08-18). It passed the automatic validation. On 2026-09-21, a reviewer said that the manifest does not declare some dependencies. Nobody replied, and a bot closed the pull request on 2026-09-29.

The reviewer probably meant the Visual C++ runtime. The packages up to `0.11.0-beta.1` contain `vc_redist.x64.exe`, but nothing starts it. Thus their programs do not start on a computer without the runtime. The packages now contain the DLLs of the runtime (`cmake/WindowsRuntime.cmake`), and `tools/ci/check_windows_runtime.py` examines each package. The manifest from `0.11.0-beta.1` also names `Microsoft.VCRedist.2015+.x64` as a dependency.

**arm64.** If the release has an arm64 installer, `bump_manifests.py` adds it to the manifest, with `Microsoft.VCRedist.2015+.arm64`.

**The type of installer.** `bump_manifests.py` uses the NSIS installer of Forge (`InstallerType: nullsoft`) if the release has one. Hearth and Crucible have no winget manifest. If not, it uses the Windows zip (`InstallerType: zip` with `NestedInstallerType: portable`). Do not change the manifest of a release before `0.11.0-beta.1`.

**For each release:**

1. Merge the pull request of [`manifest-bump.yml`](#post-release). It makes the directory `packaging/winget/manifests/i/iainchesworthlabs/iclforge/<new-version>/` with three files.
2. Test the manifest (see below).
3. Copy the directory into the `microsoft/winget-pkgs` fork, and open the pull request.

The programs in the installer have no Authenticode signature, because the project has no certificate. Thus Windows SmartScreen can show a warning.

**To test the manifest**, run this command on Windows:

```bash
winget validate --manifest packaging/winget/manifests/i/iainchesworthlabs/iclforge/<version>
```

For a version up to `0.10.0-beta.1`, use the directory `ac3forge`.

## Conan recipe

The Conan 2 recipe is in [`packaging/conan/`](https://github.com/iainchesworthlabs/iclforge/tree/main/packaging/conan) (`conanfile.py`, `conandata.yml`, `test_package/`). It is not in ConanCenter. It installs the same libraries as the vcpkg port, with one option for each feature:

| Options | Default |
|---|---|
| `matroska`, `mp4`, `mpegts` | On. In the vcpkg port they are off. |
| `capi`, `ac4`, `truehd`, `iab`, `iamf` | Off |

The recipe uses the CMake configuration that the library installs, and Conan does not make a second one (`cmake_find_mode` is `"none"`). Thus `find_package(iclforge CONFIG REQUIRED)` operates in the same way as without Conan ([the library page](library/index.md)).

**For each release, after the recipe is in ConanCenter:**

1. Merge the pull request of [`manifest-bump.yml`](#post-release). It adds the version to `sources` in `conandata.yml`.
2. Test the recipe on your computer (see below).
3. Copy the recipe into `recipes/iclforge/` of the `conan-center-index` fork, add the version to its `config.yml`, and open the pull request.

**To test the recipe**, run these commands:

```bash
conan create packaging/conan --version <version> -s compiler.cppstd=23
conan create packaging/conan --version <version> -s compiler.cppstd=23 -o "&:shared=True"
conan create packaging/conan --version <version> -s compiler.cppstd=23 -o "&:matroska=False" -o "&:mp4=False" -o "&:mpegts=False"
conan create packaging/conan --version <version> -s compiler.cppstd=23 -o "&:capi=True"
conan create packaging/conan --version <version> -s compiler.cppstd=23 -o "&:ac4=True" -o "&:truehd=True" -o "&:iab=True" -o "&:iamf=True"
```

`-s compiler.cppstd=23` is necessary, because the default profile usually has an older C++ version. Each command also builds and runs `test_package/`, which uses the library as a real program does. To test an option that is newer than the last tag, set a `url` in `conandata.yml` to an archive of your checkout. Do not commit this change.

## What gets published

A release has one package for each operating system and architecture. If two compilers build the same platform, only one of them makes the package. `release_package: true` in `.github/ci/legs.jsonc` selects the leg.

| Platform | Architecture | Leg | Packages for users | Library (`iclforge-dev-*`) |
|---|---|---|---|---|
| Windows | x64 | windows-msvc | `.exe` (installer), `.zip` | `.zip` |
| Windows | arm64 | windows-msvc-arm64 | `.exe` (installer), `.zip` | `.zip` |
| Linux | x86_64 | linux-gcc | `.tar.gz`, `.deb`, `.rpm` | `.tar.gz`, and the packages `libiclforge1` and `iclforge-devel` (RPM), or `libiclforge1` and `libiclforge-dev` (DEB) |
| Linux | aarch64, such as Raspberry Pi 4 and 5 | linux-gcc-arm64 | `.tar.gz`, `.deb`, `.rpm` | The same as x86_64 |
| macOS | arm64 and x86_64 (universal) | macos-llvm and macos-llvm-x64, joined by `package-macos-universal` | `.dmg` | `.zip`, which can be missing |
| Android (Shield) | arm64 | build-android | `.apk` | None |
| Android TV (Hearth for Android) | arm64 | build-android-hearth | `.apk` | None |
| hearth-player, Windows | x64 and arm64 | windows-msvc and windows-msvc-arm64 | `.zip` | None |
| hearth-player, Linux | x86_64 and aarch64 | linux-gcc and linux-gcc-arm64 | `.tar.gz`, `.deb`, `.rpm` | None |
| hearth-player, macOS | arm64 and x86_64 (universal) | `package-macos-universal` | `.zip` | None |
| Hearth, Windows | x64 and arm64 | windows-msvc and windows-msvc-arm64 | `.exe` (installer, with hearth-player), `.zip` | None |
| Crucible, Windows | x64 and arm64 | windows-msvc and windows-msvc-arm64 | `.exe` (installer), `.zip` | None |
| Crucible, macOS | arm64 and x86_64 (universal) | `package-macos-universal` | `.dmg` | None |
| Hearth, macOS | arm64 and x86_64 (universal) | `package-macos-universal` | `.dmg` | None |
| Crucible, Linux | x86_64 | linux-llvm | `.tar.gz`, `.deb` | None |
| Crucible, Linux | aarch64 | linux-llvm-arm64 | `.tar.gz`, `.deb` | None |

A release also has the Linux packages of Hearth ([Hearth](hearth/index.md)), a `forge-gui` AppImage for Linux x86_64 ([Linux](platforms/linux.md#appimage)), the conformance vectors and the sink firmware.

### Names of the files

A name gives the product, the full version, the system and the processor, in this order:

| Files | Pattern | Example |
|---|---|---|
| Installers, disk images, archives, AppImage, Android packages | `<product>-<version>-<system>-<processor>.<type>` | `iclforge-hearth-1.0.0-windows-x86_64.exe` |
| Debian packages | `<product>_<version>_<processor>.deb` | `iclforge-hearth_1.0.0_amd64.deb` |
| RPM packages | `<product>-<version>-1.<processor>.rpm` | `iclforge-hearth-1.0.0-1.x86_64.rpm` |

- **Product:** `iclforge` (Forge), `iclforge-hearth`, `iclforge-crucible`, `iclforge-hearth-player`, `iclforge-dev` (the library) or `iclforge-shield`.
- **Version:** the tag without the `v`, for example `1.0.0` or `1.0.0-rc.1`. In the Linux packages, the suffix of a prerelease comes after a period (`1.0.0.rc.1`).
- **System:** `windows`, `linux`, `macos` or `android`.
- **Processor:** `x86_64`, `arm64`, or `universal` for the two in one file. The Debian and RPM packages use the words of those systems: `amd64` and `arm64`, or `x86_64` and `aarch64`.

`cmake/Packaging.cmake` makes the names, and `_build.yml` gives the same pattern to the files that CPack does not make. `release.yml` lists the names that a release must have, and stops if one is missing. If you change a name, also change `manifest-bump.yml` and `tools/release/bump_manifests.py`.

Releases up to `v1.0.0-rc.1` have other names: `win64` and `win-arm64`, `Linux-x86_64` and `Linux-aarch64`, and `Darwin`. The version in those names does not have the suffix of a prerelease.

**The user packages** contain `forge` and `forge-gui`. **The library packages** are for a program that uses `find_package(iclforge)` ([the library page](library/index.md)). They contain the headers, the static and shared libraries and the CMake configuration. They do not contain `iclforge::audio`.

**Windows arm64.** Releases since `v1.0.0-rc.1` have `forge-gui`, Hearth and Crucible for arm64. Earlier ones have only `forge` and `hearth-player`. The failure of this leg fails the job. The step "Verify every documented package was built" of `release.yml` finds the missing packages and stops the release.

**macOS.** `package-macos-universal` gets the installed files of the two builds, and `tools/ci/merge_macos_trees.py` joins them with `lipo -create`. The job signs each application again, without a certificate. It makes a `.dmg` for each of Forge (`forge` and `forge-gui`), Hearth and Crucible.

Then the job opens the packages and starts `forge`, `forge-gui` and Hearth. If one of these steps fails, the release stops. The job also tries to make the library archive, but the release continues if that fails.

The two builds send their files as a tar file. GitHub artifacts do not keep the execute permission or the symbolic links, and an application without them does not start. The `.dmg` of `v0.11.0-beta.1` has this fault.

**hearth-player.** [The sink with no window](hearth/player.md) has its own package, because it does not need Qt. `tools/ci/check_hearth_package.py` reads the archive on each platform. It refuses an archive that has Qt or has no licence notices.

**Hearth for Android.** The job that makes this APK can fail without a stop of the run (`continue-on-error`). But the release needs the APK, and stops if it is not there.

**Linux packages.** Each Linux library has three packages, like other C libraries:

| Package | Content |
|---|---|
| `iclforge` | `forge` |
| `libiclforge1` | The shared library that a program loads |
| `libiclforge-dev` or `iclforge-devel` | The headers, the static libraries and the CMake configuration. It needs the same version of `libiclforge1`. |

**Crucible for Windows.** The installer and the archive have `crucible.exe`, `crucible-run`, the scripts of the driver, its own copy of Qt, and the notices. They do not contain the driver, because it has only a test signature and Windows must accept test signatures. `tools/ci/check_crucible_package.py` examines the archive.

**Crucible for Linux.** The packages have `crucible`, `crucible-run`, the desktop files and the notices. They have no Qt and no driver. The `.deb` needs `pipewire` and a session manager. There is no `.rpm`. The two linux-llvm legs make the packages, because they use PipeWire, which Crucible needs ([ALSA or PipeWire](crucible/design/promotion.md#alsa-or-pipewire)).

On x86_64, the leg does not make the package if Qt is older than 6.8, and the release continues. On arm64, the leg fails in this case.

**The Shield APK** has a release signature if the keystore is available, and a debug signature if not. The four `ANDROID_KEY*` secrets are set on this repository. You can install the two types on a Shield in developer mode. The Play Store needs the release signature. This signature is not the object signature, which has its own key (see below).

**The conformance vectors** (`iclforge-conformance-vectors-<version>.tar.gz`) are 60 streams of AC-3, E-AC-3 and Atmos, with the source PCM, the hashes and a manifest. The release makes them two times, and fails if a hash is different. See [Conformance vectors](conformance-vectors.md).

**The sink firmware of Hearth** has images for five boards: `hearth-sink-esp32s3`, `hearth-sink-esp32c6` (4 MB), `hearth-sink-esp32c6-16mb`, `hearth-sink-esp32p4-rev1` and `hearth-sink-esp32p4-rev3`. Each image has four files:

| File | Use |
|---|---|
| `<image>-<version>.bin` | An update through the network |
| `-factory.bin` | A new board. It writes the full flash from `0x0`, and removes the settings in NVS. |
| `-parts.zip` | A new flash layout for a board in use. It keeps NVS. |
| `-elf.zip` | The analysis of a backtrace or a core dump |

`hearth-sink-manifest.json` describes the images, and `tools/hearth/ota.py push --release` uses it. `tools/ci/check_firmware_package.py` examines each image: the chip, the revision, the flash, the PSRAM, the SHA-256 and the slot size. It also makes sure that no network name is in the image. The boards do not check a signature (O7). Each CI run keeps the images for 14 days as `esp32-firmware`, for `ota.py push --run <run id>`.

**The checks for each file:**

| Item | Content |
|---|---|
| `*.sha512` and `SHA512SUMS` | The digests |
| `*.intoto.jsonl` | The provenance (Sigstore), which GitHub also stores |
| `iclforge-<version>.spdx.json` | The SBOM |
| `*.asc`, `SHA512SUMS.asc`, `iclforge-signing-key.asc` | The GPG signatures and the public key |

## Provisioning the GPG signing key (optional, one-time)

This repository has the secrets `REPO_GPG_PRIVATE_KEY` and `REPO_GPG_PASSPHRASE`. Without the first one, the release has no GPG signatures, but it still has `SHA512SUMS`.

**Never paste a private key into a chat with an agent, and never ask an agent to make one.** Do these steps on your own computer:

```bash
# 1. Generate a signing-only key (no passphrase keeps CI simplest - see the
#    tradeoff note below before deciding that's right for you).
gpg --batch --quick-generate-key "iclforge <you@example.com>" rsa4096 sign never

# 2. Export the private key.
gpg --armor --export-secret-keys "iclforge" > iclforge-signing-key-private.asc
```

3. On GitHub, open Settings > Secrets and variables > Actions. Add `REPO_GPG_PRIVATE_KEY` with the full content of `iclforge-signing-key-private.asc`.
4. If the key has a passphrase, add it as `REPO_GPG_PASSPHRASE`.
5. Delete the file `iclforge-signing-key-private.asc`.

A key without a passphrase is easier to use in CI, but it is weaker if a person gets the secrets of GitHub. There is no procedure to replace the key. If you want one, write it before you need it.

## Provisioning the Android release keystore (optional, one-time)

The `build-android` job uses the four secrets below. Without them, it signs the APK with the debug keystore.

**Never paste a private key into a chat with an agent, and never ask an agent to make one.** Do these steps on your own computer:

```bash
# 1. Generate a release keystore. Requires a JDK (keytool ships with any
#    JDK - `java -version` to check; CI uses Temurin 17, matching that isn't
#    required but keeps things consistent). Leave -storepass/-keypass off so
#    it prompts interactively - keeps the passwords out of shell history and
#    the process list. The -dname prompts (name/org/etc) only populate the
#    certificate's subject line, not security-relevant - answer them however
#    you like. PKCS12 (the modern default) uses one password for both the
#    keystore and the key - there is no separate key password to set.
keytool -genkeypair -v \
  -keystore iclforge-shield-release.keystore \
  -storetype PKCS12 \
  -alias iclforge-shield \
  -keyalg RSA -keysize 4096 \
  -validity 10000

# 2. Back up the keystore file itself right now, before doing anything else -
#    e.g. into a password manager's secure file storage, or an encrypted
#    offline drive. Unlike a GPG key, there is no separate keyring backing
#    this file up - it IS the private key, with no other copy anywhere.
#    Losing it means never being able to sign an update to this app under
#    the same identity again.

# 3. Base64-encode it into one line, ready to paste into a GitHub secret
#    (GitHub Actions secrets are text; this is the standard way to carry a
#    binary keystore through one).
base64 -w0 iclforge-shield-release.keystore > iclforge-shield-release.keystore.b64
```

4. On GitHub, open Settings > Secrets and variables > Actions, and add the secrets in the table.
5. Delete the file `iclforge-shield-release.keystore.b64`. **Keep the `.keystore` file.** Without it, you cannot sign an update of the app.

| Secret | Value |
|---|---|
| `ANDROID_KEYSTORE_BASE64` | The full content of `iclforge-shield-release.keystore.b64` |
| `ANDROID_KEYSTORE_PASSWORD` | The password from step 1 |
| `ANDROID_KEY_ALIAS` | `iclforge-shield`, or your own `-alias` |
| `ANDROID_KEY_PASSWORD` | The same password, because PKCS12 has only one |

There is no procedure to replace this key.

## Provisioning the Android object-signing key (optional, one-time)

This key signs the objects of Atmos, so that a decoder with a check accepts them ([Object signing](concepts/object-signing.md)). It is not the keystore of the APK. Without the secret `ATMOS_SIGNING_KEY`, the app has no key and plays the unsigned 5.1 bed.

**Supply your own key, and never paste it into a chat with an agent.** Do these steps on your own computer:

```bash
# Base64-encode your 32-byte key file into one line, ready to paste into a
# GitHub secret. CI writes this base64 verbatim into the app's bundled
# signing.key asset; the app base64-decodes it at startup (the same
# decode_signing_key() the desktop CLI uses, which also accepts a raw key).
base64 -w0 atmos.key > atmos.key.b64
```

1. On GitHub, open Settings > Secrets and variables > Actions. Add `ATMOS_SIGNING_KEY` with the full content of `atmos.key.b64`.
2. Delete the file `atmos.key.b64`.

!!! danger "An APK with the file `signing.key` contains the key"
    The app signs on the device, so an APK with this file contains your key. Never give such an APK to a different person. Install it only on your own Shield.

    In CI, only the debug APK has the key, and it does not leave the runner. `build-android` deletes the file before the release steps, and then makes sure that the release APK does not contain it.

    If an APK with the key left your computer, make a new key and change the secret.

## Verifying a download

```bash
# Provenance (keyless, ties the bytes to this exact repo/workflow/commit), for a release made
# after the rename
gh attestation verify iclforge-<version>-windows-x86_64.exe --repo iainchesworthlabs/iclforge
# The releases up to v0.10.0-beta.1 were attested while the repository was named ac3forge, so
# they are verified by owner
gh attestation verify ac3forge-0.2.0-win64.zip --owner iainchesworthlabs

# GPG (ties the bytes to the maintainer's key). The public key is the release's
# iclforge-signing-key.asc, or ac3forge-signing-key.asc up to v0.10.0-beta.1
gpg --import iclforge-signing-key.asc
gpg --verify SHA512SUMS.asc SHA512SUMS && sha512sum -c SHA512SUMS
gpg --verify iclforge-<version>-windows-x86_64.exe.asc iclforge-<version>-windows-x86_64.exe
```

## Troubleshooting

| Message | Cause and solution |
|---|---|
| "... is not on main - releases must be cut from main" | The commit is not on `main`. Merge it first. |
| "tag vX.Y.Z already exists" (manual start only) | Use a different version. If the tag is an error, delete it: `git push origin :refs/tags/vX.Y.Z && git tag -d vX.Y.Z`. |
| "this release is missing packages it is documented to publish" | A package from [What gets published](#what-gets-published) did not arrive. The log names it. Look at the leg that makes it. A failure of `windows-msvc-arm64` does not show as red. |

These packages can be missing without a failure:

- The library archive for macOS.
- The Crucible packages for Linux x86_64, if Qt was older than 6.8. The log of `linux-llvm` shows this.

If the Crucible packages for Linux aarch64 are missing, the leg `linux-llvm-arm64` failed.

## What's deliberately not here

A release does not make an APT or DNF repository, a Docker image or a Home Assistant add-on. It also publishes nothing to npm, the ESP Component Registry, crates.io, vcpkg, ConanCenter or winget. See [What a release does today](#what-a-release-does-today).
