# CI lane partitions

*These are notes for the maintainer about the structure of CI. They are not a guide to build or contribute.*

For the code-scanning alerts of GitHub on pull requests, see [`tools/ci/code_scanning_triage.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/ci/code_scanning_triage.md).

A lane is a set of source paths, with the jobs that build or test them. `ci.yml` uses the lanes to decide what to run. For example, a change to only `apps/demos/android/` runs the Android build and no other platform.

`ci.yml` runs on each push to `main`, each night, and when you start it. Pull requests and queue entries run [`pr-gate.yml`](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/workflows/pr-gate.yml), which has its own simple planner (`tools/ci/plan_gate.py`). See [The pull-request gate](ci-agentic.md#the-pull-request-gate).

These are the files that each run examines:

| Event | Files | Lanes |
|---|---|---|
| Push to `main` | All the files since `verified` | From the files. A satellite lane runs only for a change in its own files ([The fan-out rule](#the-fan-out-rule)). |
| Each night | None | All the lanes |
| Manual run | None | All the lanes, or only the platforms of the names in `legs` |

## Current status

The `changes` job in `ci.yml` calls `tools/ci/classify_changes.py`. The job has one output for each lane (`core`, `windows`, `linux`, `macos`, `android`, `wasm`, `esp`, `rust`, `python`, `npm`, `ci_self`, `docs`). It also has these outputs:

- `code`, which is false for a change to only the documentation.
- `tier` ([The tiers](ci-agentic.md#the-tiers)).

`ci.yml` gives eight lanes to `_build.yml` as `run_<lane>` inputs. No job in `_build.yml` reads `run_core`. `ci.yml` itself uses the lanes for its `core`, `wheels`, `npm` and `esp-component` jobs. `ci_self` and `docs` have no job of their own. `ci_self` starts the other lanes.

## What's gated today

`_build.yml` calls one workflow for each desktop platform: `_ci-windows.yml`, `_ci-linux.yml` and `_ci-macos.yml`. Each call has the condition `if: inputs.run_<lane>`. The legs of the matrices are in `.github/ci/legs.jsonc`: three for Windows, six for Linux and two for macOS. The `plan-legs` job selects them ([The legs](ci-agentic.md#the-legs)).

| Lane | Jobs |
|---|---|
| `android` | `build-android`, `build-android-native` (libs/lyrics and libs/sendspin for arm64) and `build-android-hearth` (the debug APK of Hearth, its tests on an x86_64 emulator, and the release APK on a release run). A failure of the last two does not stop the run (`continue-on-error`). |
| `wasm` | `build-wasm`, `device-ui` |
| `esp` | `build-esp32s3` (with the S3 sink image), `hearth-esp32s3` (the sink in QEMU) and `build-esp32c3` (with the C6 probe and the C6 and P4 sink images). Also `package-esp32-firmware`, `build-footprint`, and the `esp-component` call of `ci.yml` (`pack`, `esphome`). |
| `rust` | `build-rust` |
| `windows` | `build-windows` (windows-msvc, windows-llvm, windows-msvc-arm64), `windows-driver` |
| `linux` | `build-linux` (linux-gcc, linux-llvm, linux-gcc-arm64, linux-llvm-arm64, linux-llvm-asan-ubsan, linux-llvm-tsan), `linux-appimage` |
| `macos` | `build-macos` (macos-llvm, macos-llvm-x64), `package-macos-universal` (only for a release) |
| `core` | The `core` call (`_ci-core.yml`). See [The core lane](#the-core-lane). |
| `python` | The `wheels` call of `ci.yml` (`wheels.yml`: `build`, `python-coverage`) |
| `npm` | The `npm` call of `ci.yml` (`npm.yml`: `build`) |

In a lane, the tier selects the legs and the extra passes. `linux-appimage` and the `core` jobs `coverage`, `coverage-qt`, `truehd-off`, `abi-gate` and `ffmpeg-validate` run only each night (`inputs.tier != 't2'`).

`quality-trend` needs the three platform calls. It runs if one or more of them ran and the run records the trend (`persist_quality_trend`). It records each leg with a gate that passed. See [Which runs record the trend](ci-agentic.md#which-runs-record-the-trend).

## The core lane

`_ci-core.yml` has nine jobs. `ci.yml` calls it as one `core` job, if `needs.changes.outputs.core == 'true'`. A change to only one platform does not run it, because no job in it tests a platform.

| Job | What it does | Only each night |
|---|---|---|
| `coverage` | It measures the coverage of the library. | Yes |
| `coverage-qt` | It builds the three Qt applications with the Qt version of the Windows legs, and examines the coverage of their C++ code (`tools/checks/coverage_report.sh -q`). | Yes |
| `truehd-off` | It builds and tests the library with `ICLFORGE_BUILD_TRUEHD=OFF`. Only this job builds the replacements for TrueHD in the C API. | Yes |
| `adm-validate` | It builds and tests the ADM module. | No |
| `hearth-validate` | It builds and tests the Sendspin library. | No |
| `abi-gate` | It calls `_abi.yml`, which compares the ABI with the last release. The merge queue also calls it ([The merge queue](ci-agentic.md#the-merge-queue)). | Yes |
| `ffmpeg-validate` | It compares the output with FFmpeg. | Yes |
| `persist-external-comparison-trend`, `persist-object-quality-trend` | They record the scores of `ffmpeg-validate`. | They need its results. |

Some related jobs are in other files:

- `_compare.yml` compares the speed and the memory for a queue entry ([The merge queue](ci-agentic.md#the-merge-queue)).
- `quality-trend` is in `_build.yml`, because it needs the results of the three platforms. If the quality decreases too much, the job `Publish quality trend` fails.
- `persist-performance-trend` and `performance-trend-arm64` are in `ci.yml`. They build and measure the benchmarks themselves, and do not wait for the build matrix.

### Keeping the per-job breakdown in `Verify Status`

`ci-status` (`Verify Status`) gives the result of a run of `ci.yml`. It is not a mandatory check. The mandatory check is `CI Status` of `pr-gate.yml`, and the names are different so that you cannot confuse them.

`Verify Status` shows the result of each core job except `abi-gate`. GitHub does not permit `${{ jobs.<job_id>.result }}` in the outputs of a workflow call. Thus each of these jobs ends with a step "Record result" (`if: always()`), which writes `job.status` to an output. `_ci-core.yml` gives these outputs to `ci.yml`, which reads `needs.core.outputs.<x>`.

### What `_ci-core.yml` needs from `ci.yml`

A workflow call cannot read the jobs of its caller. Thus `ci.yml` gives these inputs to `_ci-core.yml`:

- The runner (`check-runner.outputs.runner`), which four of the jobs share.
- The vcpkg commit and the LLVM version. Only two step names use the LLVM version.
- The `tier`.

## Why a job, not a workflow-level path filter

If a workflow has a path filter, it does not run for other files. A mandatory check of this workflow then waits forever and stops the pull request. Thus the filter is a job in a workflow that always runs, and a job that the plan did not include counts as a pass. `.github/branch-protection.md` gives more information.

## Lane table

| Lane | Paths that start it | Also started by |
|---|---|---|
| `core` | `libs/`, `external/`, `tests/`, `tools/fuzz/`, `cmake/`, `tools/checks/`, `tools/ci/`, `requirements/`, the Catch2 tests of the programs (see below), and `CMakeLists.txt`, `CMakePresets.json` and `vcpkg.json` at the root | - |
| `windows` | `apps/crucible/windows/`, `notices/forge/platform/windows/`, `packaging/winget/`, `packaging/conan/`, `packaging/vcpkg-port/` | `core`, and the desktop programs below |
| `linux` | `apps/crucible/linux/`, `notices/forge/platform/linux/`, `packaging/conan/`, `packaging/vcpkg-port/` | `core`, and the desktop programs below |
| `macos` | `notices/forge/platform/macos/`, `packaging/homebrew/`, `packaging/conan/`, `packaging/vcpkg-port/` | `core`, and the desktop programs below |
| `android` | `apps/demos/android/` | `core` (not after a merge) |
| `wasm` | `apps/demos/wasm/`, `bindings/js/` | `core` (not after a merge) |
| `esp` | `firmware/esp-idf/`, `firmware/esphome/`, `firmware/baremetal/`, `firmware/hearth-sink/`, `tools/packaging/`, and the files that its component contains: `libs/ac3/`, `libs/base/`, `cmake/` and the root `CMakeLists.txt` | `core` (not after a merge) |
| `rust` | `bindings/rust/` | `core` (not after a merge) |
| `python` | `bindings/python/`, `examples/python/` | `core` (not after a merge) |
| `npm` | `bindings/js/` | Nothing |
| `ci_self` | `.github/workflows/`, `.github/actions/`, `.github/toolchain-versions.json` | - |
| `docs` | `docs/`, `product-pages/`, each `*.md`, `LICENSE`, `mkdocs.yml` | - |

**The desktop programs start the three desktop lanes.** Their paths are `apps/forge/cli/`, `apps/forge/gui/`, `apps/shared/`, `apps/crucible/`, `apps/hearth/`, `notices/crucible/`, `notices/hearth/`, `notices/fragments/` and `notices/licences/`. There are two exceptions:

- The Windows driver and the Linux virtual machine of Crucible start only the lane of their platform.
- Five notice fragments of Forge (`forge-*`, `qt-linux`, `qt-macos`, `qt-windows`) start all the lanes.

**The Catch2 tests of the programs are in `core`.** Their paths are these:

- `apps/forge/cli/tests/`
- `apps/shared/{media,preferences,project}/tests/`
- `apps/hearth/engine/tests/`
- `apps/crucible/engine/tests/`
- The `test_*` files in the `tests/` directories of `apps/forge/gui`, `apps/hearth/ui` and `apps/crucible/ui`

The Qt Quick tests in the same directories go with the program. The planner of the gate uses the same division.

## The fan-out rule

A change in `core` also starts `windows`, `linux` and `macos`, because each platform must test a change to a library.

| Run | Satellite lanes (`android`, `wasm`, `esp`, `rust`, `python`) |
|---|---|
| Each night, or a manual run | `core` starts them. |
| After a merge (`--satellites-direct`) | Only a change in their own files starts them. |

`core` never starts `npm`. The unit tests of this package need to run only for a change in `bindings/js/`, and the `wasm` lane tests the library in the browser.

`ci_self` starts all the lanes, because a workflow can change how a lane builds.

## Conservative defaults

A lane that does not run can hide a defect. Thus three conditions start all the lanes:

- **An empty list of files.** The causes are an error of `gh api`, 3,000 or more files, or no `verified` branch.
- **A path that the script does not know**, such as a new directory at the root, or `assets/`, `examples/` or `overrides/`. One such path is sufficient.
- **The nightly run or a manual run** (`--force-all`).

The ESP-IDF lane also runs for the files that its component contains. `tools/packaging/pack_esp_component.py` has the list (`STAGED_TREES` and `STAGED_FILES`). `test_classify_changes.py` reads the same list, so a new directory without a lane fails a test. The AC-4 directories are only for `--with-ac4`, and wait for the nightly run.

## Scarce hosted legs

GitHub Free runs 20 hosted jobs at the same time for the organisation, and 5 for macOS. On 2026-09-25, about 400 jobs waited, some for more than five hours. Since then, a pull request runs only the gate. These hosted jobs of `ci.yml` run after the merge:

| Lane | Jobs |
|---|---|
| `macos` | `build-macos` |
| `rust` | `build-rust`: three runners, and one is macOS |
| `python` | `wheels`: five runners, and two are macOS |
| `android`, `wasm`, `npm` | All their jobs |
| `linux` | `linux-appimage` |
| `esp` | Only the `esp-component` call. The QEMU jobs use the self-hosted runners. |

The gate in the queue tests the exact merge commit with Linux GCC, Qt and Windows MSVC. The run after the merge tests the others, and `main-health.yml` names the merges if it fails.

To run them before the merge, use `gh workflow run ci.yml --ref <branch>`, with `-f legs=` for some legs only. The label `ci:deep` does the same with tier `all`.

Some jobs in `ci.yml` have the condition `github.event_name != 'pull_request'`. It has no effect now.

## Only the newest main commit runs the hosted jobs

One run of `ci.yml` is active on `main`, and one can wait (the concurrency group `ci-main`, with `cancel-in-progress: false`). The newest push takes the place that waits. Thus many merges cost only two runs. See [After the merge](ci-agentic.md#after-the-merge).

**The disadvantage.** A commit that loses its place has no results from `ci.yml`. The quality series of the hosted legs has no record for it, and it has no coverage and no wheels. The next run includes its changes.

**`Verify Status`.** `main-health.yml` ignores a run that GitHub stopped before its jobs started. `ci-status` accepts `cancelled` from `build-and-test`, `wheels`, `npm` and `esp-component` if `main` has a newer commit. A real failure still fails it. A core job that did not start gives an empty result, which is a pass.

**Other concurrency groups.**

- The groups of the hosted jobs (`appimage-main`, `android-main` and similar) are still in the workflows, but have no effect now.
- `docs.yml` and `osv-scanner.yml` are not in `ci.yml`. For each, one run can wait on `main`.
- Fuzz, Zizmor and Scorecard keep only the run of the newest push.

**Jobs that record data for each commit.** These are `Publish quality trend`, the two `persist-*-trend` jobs in `_ci-core.yml`, and `Publish performance trend` with its arm64 job. Most of them take one to three minutes.

## Known simplifications

- **`requirements/` is fully in `core`**, also `requirements-docs.*`, which is only for the documentation.
- **`packaging/conan/` and `packaging/vcpkg-port/` start the three desktop lanes**, because the two package managers support all of them.
- **`.github/workflows/docs.yml` is in `ci_self`**, but the `code` output counts it as documentation. The two outputs answer different questions. `code` says if the change needs the build matrix. The lanes say if a file can change how a lane builds.
- **`build-footprint` is in the `esp` lane**, but it runs on a Linux runner. A lane is about the source files, and not the runner. The job compiles `firmware/baremetal/`, like `build-esp32s3` and `build-esp32c3`.

## The lanes of a project

The row of a project in [`tools/checks/projects.json`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/checks/projects.json) gives its lanes (`lanes`). `classify_changes.py` has only the paths that are not in a project, and the special cases inside a project. Two other fields also change the lanes:

| Field | Effect |
|---|---|
| `ships` of a firmware project | A change to one of these libraries starts the lanes of the firmware, also after a merge. |
| `to_paths` of an exception | A change to one of these files also starts the lanes of the project that includes it. |

`check_layering.py` fails if a project has no lane, if a lane does not exist, or if an exception is not necessary.

## Changing a planner

To compare your version with the old one, run `python3 tools/ci/compare_planners.py --old <a worktree of the old version>`. The script gives the two versions each tracked file, and the last 150 pull requests that merged. It then reports each difference:

| Result | Meaning |
|---|---|
| Superset | The new version runs all the old jobs and more. |
| Narrower | The new version does not run a job that the old one ran. The script fails. |

`--allow-narrower <prefix>` accepts the narrower results for paths that the old version did not know.

## Where the logic lives

`tools/ci/classify_changes.py` is the source of the table above. `tools/ci/test_classify_changes.py` has examples of the rules, and runs in the static checks of the gate. After a merge, the `changes` job runs this command:

```bash
gh api --paginate "repos/$REPO/compare/$verified...$SHA" --jq '.files[].filename' \
  | python3 tools/ci/classify_changes.py --satellites-direct >> "$GITHUB_OUTPUT"
```

## build-leg-composite: shared steps, factored out once

Two composite actions have the steps that all the platforms use:

| Action | Steps | Used by |
|---|---|---|
| `.github/actions/build-leg` | The check of the toolchain, `setup-vcpkg`, configure, build and test | All the legs, and the two build jobs of `pr-gate.yml` |
| `.github/actions/gold-reference-gate` | `tools/checks/verify_gold_reference.sh` | The legs with `matrix.gold_reference`, and `pr-gate.yml` |

A composite action uses the runner and the workspace of its job. Thus the later steps find `build/config-<preset>` in its usual place.

The steps for only one platform stay in the file of that platform. Examples are the scalar variants of Linux GCC, the Crucible checks, the smoke test of the GUI, and the installation of the tools.

## The reusable-workflow split

| File | Legs | Its own steps |
|---|---|---|
| `.github/workflows/_ci-windows.yml` | windows-msvc, windows-llvm, windows-msvc-arm64 | LLVM, ffmpeg, NSIS, the MSVC environment and Qt; the translation, build and coverage checks of Crucible; the checks of the installer and the package |
| `.github/workflows/_ci-linux.yml` | linux-gcc, linux-llvm, linux-gcc-arm64, linux-llvm-arm64, linux-llvm-asan-ubsan, linux-llvm-tsan | The container and the tools. The scalar variants, the codec matrix and the conformance vectors. ALSA, Crucible with PipeWire, the shared libraries, and a C program with the installed SDK. |
| `.github/workflows/_ci-macos.yml` | macos-llvm, macos-llvm-x64 | Qt, LLVM and ffmpeg; the check of Crucible; the files for the universal package |

`_build.yml` has the jobs that they share: `check-runners`, `toolchain-versions` and `plan-legs`. It gives their outputs to the three calls as inputs.

Some steps are in more than one file, such as `Package`, `Upload package artifacts` and `Install Ninja`. If you change such a step, change all its copies.

A step cannot use a matrix field that no leg of its file defines, because `actionlint` refuses it. In that case, the call gives a fixed value (`"false"` or `""`), or the first leg defines the field.

## The fold-satellites phase

`ci.yml` calls `wheels.yml`, `npm.yml` and `esp-component.yml`, and `Verify Status` includes their results. Thus a failure in one of them fails the run after a merge. Each is one entry in `Verify Status`.

Each of these workflows also starts on a tag `v*`, to publish a release. `ci.yml` does not start on a tag, so the two never run for the same event. The `publish` jobs of `npm.yml` and `esp-component.yml` need a manual start. See [Releasing](releasing.md).

## Shared actions from icl-common-infra

[icl-common-infra](https://github.com/iainchesworthlabs/icl-common-infra) has the parts that are not only for this repository:

- The actions `setup-vcpkg`, `save-vcpkg-cache`, `setup-msvc-env`, `setup-emscripten`, `decide-runner`, `report-nightly-failure` and `prune-actions-cache`.
- The workflow that merges Dependabot pull requests.
- The CMake modules in `cmake/icl/`.

Each `uses:` line has one commit, with its tag in a comment. `cmake/icl/SOURCE` has the same commit, and the static job fails if they are different. Dependabot does not change these lines. To use a new tag, run these commands:

```sh
git clone --branch v0.1.49 https://github.com/iainchesworthlabs/icl-common-infra ../icl-common-infra
python3 tools/ci/repin.py --infra ../icl-common-infra --version v0.1.49
```

Do not edit `cmake/icl/` here. Change icl-common-infra, and then move to its new tag.

## The vcpkg caches

`setup-vcpkg` restores two caches: the built packages (`~/.cache/vcpkg/archives`), and the downloads (`~/.cache/vcpkg/downloads`). `save-vcpkg-cache` is the last step of each job (`if: always()`, `continue-on-error: true`). Thus a job that fails still saves the packages that it built.

- **The key ends with a hash of the files in the directory**: `vcpkg-<os>-<arch>-<vcpkg pin>-<hash(vcpkg.json)>-<lineage>-<hash of the file listing>`. A job that adds a package saves a new entry.
- **A restore uses the newest entry of its lineage**, and then of a different lineage with the same manifest. The lineage is the `cache-key-suffix` (such as `adm` or `hearth`), or `core`. Jobs with different packages have different lineages.
- **Only `main` saves.** A different branch can only restore, because other branches cannot read its entries.
- **Nothing is saved** if there is no new package, or if the same key exists.
- A lineage only grows, until the vcpkg version or the manifest changes. `cache-hygiene.yml` removes the old entries.

## Analysis and scanner workflows

These workflows do not use the lanes, because they examine all of `main`:

| Workflow | When |
|---|---|
| `codeql.yml`, `msvc-analysis.yml`, `static-analysis.yml`, `sonarcloud.yml` | Each night on `main` |
| `fuzz.yml` | `Fuzz Regress` on pull requests and pushes, `Fuzz Short` and `Fuzz Differential` on pushes, and a long run each night |
| `interop.yml` | Each night, and on a pull request that changes the decoder or its comparison scripts |
| `osv-scanner.yml`, `zizmor.yml` | On pull requests and pushes to `main`, and each week |
| `scorecard.yml` | On pushes to `main`, and each week |

The variable `PAUSE_NONESSENTIAL_CI` stops the pull-request runs of OSV-Scanner, Zizmor and Fuzz Regress ([Settings](ci-agentic.md#settings)). [Self-hosted CI runners](ci-self-hosted-runners.md#nightly-analysis-window) has the times. `.github/branch-protection.md` says why these checks are not mandatory.

There is no workflow that starts all of them. Start each one with `gh workflow run codeql.yml` (and similar), or with "Run workflow" on its Actions page.

## Cache hygiene

The repository has 10 GB for its Actions caches. If they use more, GitHub removes the entries with the oldest use, also if they took an hour to build. `cache-hygiene.yml` runs `prune-actions-cache` of icl-common-infra when a pull request closes, and after each `CI` or `PR Gate` run on `main`. It removes these entries:

- The entries of a closed pull request, a deleted branch or a completed queue entry. No other run can read them.
- The old generations. For each branch and version, it keeps the newest entry of each family, and an entry that a job read in the last 20 minutes.

On 2026-10-13, this removed 10 of 31 entries, and 5.1 of 11.2 GB. A manual run only reports, unless you clear `dry_run`. `purge` removes all the entries with a prefix, such as `vcpkg-Windows-`, and the next run then builds everything again. The rules are in `scripts/prune_actions_cache.sh` of icl-common-infra.
