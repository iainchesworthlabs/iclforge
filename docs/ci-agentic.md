# CI for many agents

*These are notes for the maintainer about the structure of CI. They are not a guide to build or contribute.*

Many agents open, update and merge pull requests at the same time: about 26 merges a day, from some dozens of branches. This page describes the stages of CI and what an agent sees. [CI lane partitions](ci-lanes.md) describes how CI selects its jobs, and [Self-hosted CI runners](ci-self-hosted-runners.md) describes the runners.

## Why it changed

These are measurements of 3.5 days in September 2026, with 300 runs of `ci.yml` and about 15,000 jobs:

- A full run used 6 to 10 runner-hours. Each change paid for it three times: on each push, in the merge queue and on `main`.
- The runs used about 1,750 runner-hours. 51% was for runs that stopped early, 19% for runs that failed, and 27% for runs that passed.
- In the runs that failed, 57% of the time was after the first job failed.
- GitHub Free permits 20 hosted jobs at the same time for the organisation, and 5 for macOS. The self-hosted runners were also full.
- A Linux GCC build with all the tests found 20 of the 28 real failures (71%). Four of the other eight were in Windows MSVC.
- No job used ccache, and ctest ran its 3,000 tests one at a time.

## The stages

| Stage | When | What | Where |
|---|---|---|---|
| Before a push | You start it. | `python tools/ci/precheck.py`: the static checks that need no build, and the plan of the gate for your change | Your computer |
| Pull request | On each push to the branch | [`pr-gate.yml`](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/workflows/pr-gate.yml): the static checks, then a Linux GCC build, all the tests and the gold-reference gate. Two ESP32 checks also run for some changes (see below). | GitHub-hosted |
| Merge queue | For each entry | The same on the merged tree, always with the Qt GUI, and also Windows MSVC | GitHub-hosted |
| After a merge | On each push to `main`, one run at a time | [`ci.yml`](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/workflows/ci.yml) with tier `t2`: the builds that a merge can break ([The tiers](#the-tiers)). Then [`main-health.yml`](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/workflows/main-health.yml). | The self-hosted runners. macOS, arm64 and the satellites use GitHub-hosted runners. |
| Each night | At about 19:47 UTC (05:47 or 06:47 in Sydney), and when you start it | `ci.yml` with tier `all`: all the builds, all the extra passes and all the lanes | The same |

These are the two ESP32 checks of a pull request:

| Check | When | What it does |
|---|---|---|
| `_profiles.yml` | The change is in the profiles, the Kconfig or the fragments of the ESP32 sinks | It configures each profile in the IDF image and compares it with its definition. It does not compile. |
| `_esp_size.yml` | The change is in the code of an ESP32 image: the sink, the component, the profile tools or a library | It builds the 4 MB image for the ESP32-C6. The check fails if the image is too large for its OTA slot, or if less than 10 KiB is free. It uses one runner for about six minutes. |

A Linux gate cannot see a different compiler, operating system or architecture. It also cannot see the sanitizers and the QEMU boards. The run after a merge finds the first three, and the nightly run finds the others. Thus the gate is fast and uses few runners. If a later stage fails, it names the merges that can be the cause.

## The pull-request gate

`pr-gate.yml` makes the mandatory checks `Branch Name` and `CI Status`. `CI Status` fails if a job in the plan does not pass. A job that is in the plan but did not run is also a failure.

GitHub does not start `pr-gate.yml` for a pull request that a workflow opened with `GITHUB_TOKEN`. Thus `manifest-bump.yml` starts it, with the number of the pull request in the input `pull_request`. The planner then reads the files of that pull request. The run fails if its commit is not the head of the pull request, or if the pull request is not for `main`.

The planner ([`tools/ci/plan_gate.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/ci/plan_gate.py)) reads the changed files:

| Change | Result |
|---|---|
| Only documentation: `docs/`, `docs-snippets/`, `overrides/`, `assets/`, `product-pages/`, each `.md` file, `LICENSE`, `mkdocs.yml` | Only the static checks |
| Only files that a Linux C++ build does not read. These are the bindings, the ESP firmware, `firmware/baremetal/`, and the Android and WASM demos. They are also `apps/crucible/linux/`, `packaging/`, `requirements/`, the other workflows, and the scripts in `tools/` for CI, Hearth, packaging and releases. | Only the static checks. The lanes for these files run after the merge. |
| `apps/forge/gui`, `apps/hearth`, `apps/crucible`, `apps/shared/media/src`, their tests, `cmake/`, or the CMake and vcpkg files at the root | Linux GCC with Qt and the GUI |
| Other known files | Linux GCC without the GUI |
| A path that the planner does not know | Everything |
| The files of the gate: `pr-gate.yml`, `_static.yml`, `.github/actions/` and the toolchain scripts | Everything |

The planner gets the projects from [`tools/checks/projects.json`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/checks/projects.json), and has no list of its own:

- A project does not have a Linux build if its row has no `core` lane and no `linux` lane.
- The comparisons of speed and memory run for the kinds `library` and `vendored`.
- An exception in the table gives the files that it uses. The gate builds a change to such a file. An example is a header of the ESP-IDF component that a test of a library includes.

The static checks are one job, [`_static.yml`](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/workflows/_static.yml):

- `ruff`, `shellcheck` and `actionlint`.
- The unit tests of the scripts.
- The paths in the documentation, and the generated tables and pages.
- The packages, the fixtures and the list of tests in quarantine.
- The rule against preprocessor conditions, and the ESP-IDF settings that stop USB recovery.
- The attribution rule, for pull requests only.

All the checks run, also after one fails, so one run gives all the failures. They run on pull requests and queue entries, and not again after the merge.

The build uses ccache. ctest then runs in three phases:

1. The Catch2 tests run in parallel.
2. The Qt Quick tests (`*_qml_tests_*`) run in their own phase, with `ctest-qml-jobs` at the same time. The gate uses the number of CPUs.
3. The speed tests (label `Performance`) run alone.

CI runs a failed test again one time. If it then passes, CI gives a warning. If a parallel phase has failures, CI runs the failed tests again one at a time:

- A test that passes alone is a pass with a warning.
- A test that fails alone is a failure.
- The job also fails if the second run does not start exactly the tests that failed. It uses their names (`ctest --tests-from-file`), and not `--rerun-failed`, because the numbers of the tests change with `ctest -E`.

The summary of a failed run gives the compiler errors or the failed tests, and the command to repeat them. If the build passes, the checks of the programs run also after a failed test. These are the gold-reference gate, the smoke test of the GUI and the checks of the translations.

To run more before the merge, use one of these commands:

| Command | Result |
|---|---|
| `gh workflow run ci.yml --ref <branch>` | The full matrix. It uses more than 12 hosted runners for almost an hour, and the other pull requests wait. |
| `gh workflow run ci.yml --ref <branch> -f legs=linux-llvm,macos-llvm` | Only these builds. The names are the presets in `.github/ci/legs.jsonc`, and `windows-driver` for the null-sink driver of Windows. |
| `gh workflow run pr-gate.yml --ref <branch> -f windows=true` | The gate with Windows MSVC |

If a pull request shows an old `CI Status`, start `pr-gate.yml` on its branch.

## The merge queue

The gate runs on the merged tree of each entry. It always builds Qt, because a change in a library and a change in the GUI can first come together there. Windows MSVC runs one time for each entry, on `windows-latest`. The entries build in parallel and merge in groups (the `merge-queue-main` ruleset, see [branch protection](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/branch-protection.md)).

If the change is in the code of a library, two comparisons also run ([`_compare.yml`](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/workflows/_compare.yml)). They build and measure the commit before the entry and the entry itself:

| Comparison | Programs | Label that accepts a failure |
|---|---|---|
| Speed of the encoder | `iclforge-bench`, `iclforge-kernelbench` | `perf-regression-approved` |
| Heap traffic | `iclforge-membench` | `memory-regression-approved` |

The entry fails if a workload takes two times as long, or has two times the heap traffic. The gate reads the label when it runs, so add the label first, or add it after a failure and queue the pull request again. A comparison that cannot measure does not stop the entry.

The comparisons take less time than the Windows job, which runs at the same time. The summary of the job shows the tables. The trend jobs after a merge fail at the same limits.

The ABI gate also runs, if the change can alter what the shared libraries export ([`_abi.yml`](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/workflows/_abi.yml)). These are the code of a library, the CMake files, and the lists of symbols. The gate builds only the libraries. It compares them with the last release (`abidiff`) and with `tools/ci/abi-allowlist/`. The nightly run keeps a build of the release in the cache, so an entry usually builds only itself. Until the [interface freeze](library/api-stability.md), the gate only reports its result.

## After the merge

`ci.yml` runs on each push to `main`. One run is active, and a maximum of one waits. The newest push takes the place that waits. Thus one run can test many merges.

If the run passes, the `verified` branch moves to its commit. `verified` moves only forward, and is a safe commit for a branch or a release. `git log verified..main` shows the merges that CI did not test yet.

[`main-health.yml`](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/workflows/main-health.yml) reads each completed run:

- **All the failures are known problems of the infrastructure.** The jobs run again one time (`gh run rerun --failed`). [`tools/ci/known_flakes.json`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/ci/known_flakes.json) has the error texts, such as a lost runner, a 503 from Launchpad or a QEMU crash at a restart. If you find a new problem of this type, add its text and its job.
- **Other failures.** The workflow opens the `main-red` issue, or adds to it. Each pull request that can be the cause gets one comment.
- **The run passes.** The workflow closes the issue.

The `main-red` issue contains these items:

- The failed jobs, with a part of the log.
- The merges since `verified`.
- The command to repeat each failure.
- A revert command if there was only one merge, or the steps for `git bisect`.

The nightly run has its own records, because it runs more builds:

| | Run after a merge | Nightly run |
|---|---|---|
| If it passes, it moves | `verified` | `verified` and `verified-nightly` |
| If it passes, it closes | `main-red` | `main-red` and `main-red-nightly` |
| If it fails, it uses | `main-red`, with a comment on each pull request | `main-red-nightly`, with no comments |
| The merges that it names | Since `verified` | Since `verified-nightly` |

CI does not revert a merge automatically. A pull request from the built-in token cannot start CI.

If a comment names your pull request, read the issue. Then revert the merge with its command, or push a correction through the gate.

## The tiers

`ci.yml` has two tiers. The run after a merge (`t2`) must be cheap, because it runs for each group of merges. The nightly run (`all`) runs everything, so it finds the other failures in one day.

| | After a merge | Only each night |
|---|---|---|
| Builds | Linux GCC and LLVM (x64), Linux GCC (arm64), Windows MSVC and LLVM, macOS arm64 | Linux LLVM (arm64), ASan and UBSan, TSan, Windows MSVC (arm64), macOS x64 |
| Extra passes in a build | | Linux GCC without ALSA (x64 and arm64), the float32 and fixed-point variants of Linux GCC, the shared libraries of Linux LLVM, the macOS package |
| Core jobs | The ADM module, Hearth Sendspin | The coverage, the build without TrueHD, the ABI gate, FFmpeg Validate and its two trend jobs |
| Trend | Speed, kernels, memory, and the gold-reference results of the builds that ran | The same, for all the builds |
| Other jobs | The build of a lane, if its own files changed | The Linux AppImage, and all the satellites (Android, WASM, ESP-IDF, Rust, wheels, npm) |

### Which runs record the trend

A run on `main` with the usual matrix records its measurements. This is the run after a merge, the nightly run, or a manual run on `main` without `legs`. The `changes` job of `ci.yml` decides this (`record_trend`). A branch never writes to the trend. Each commit has one record, so a second run adds only the missing data.

Each job that records data needs only the job that measured it:

| Job | Condition |
|---|---|
| `persist-performance-trend`, `performance-trend-arm64` | None. They build and run the benchmarks themselves. |
| `quality-trend` | It records each build with a gold-reference gate that passed, also if other builds failed. |
| `persist-external-comparison-trend` (with the AC-4 series) | It also runs after a failed `FFmpeg Validate`, and records the scores that exist. A score below its limit is also a record. |
| `persist-object-quality-trend` | `FFmpeg Validate` must pass, because its scores come from the last step. |

The pages say how old their newest record is. See [Performance & quality](performance-quality.md#where-each-number-comes-from).

The run after a merge selects its lanes from the files since `verified`:

- A change to only the documentation or the Python code builds little or nothing.
- A satellite lane runs only for a change in its own files. A change to a library gets to the satellites in the nightly run.
- The ESP-IDF lane also runs for the files that its component contains.
- An unknown path, or a change to a workflow, starts all the lanes. All the lanes also run if there is no `verified` branch.

GitHub starts the scheduled workflows of this repository 4 to 6.5 hours after their cron time (measured in September 2026). Thus the cron of `ci.yml` is 13:17 UTC, for a start at about 19:47 UTC. If the delay changes, move the cron.

To run the nightly tier on a branch before the merge, add the label `ci:deep` to the pull request, or run `gh workflow run ci.yml --ref <branch>`. These options change what runs:

| Option | Result |
|---|---|
| `-f tier=t2` | The builds of the run after a merge |
| `-f legs=linux-llvm-asan-ubsan` | Only this build, with its extra passes |
| `-f legs=… -f tier=t2` | Only these builds, without the extra passes |

Three places decide the tier of a job:

- `tier` and `deep_only` in `.github/ci/legs.jsonc`.
- The conditions with `inputs.tier` in `_ci-core.yml` and `_build.yml`.
- The rule for satellites in `classify_changes.py`.

If you change a planner, compare it with the old one. See [Changing a planner](ci-lanes.md#changing-a-planner).

## The legs

A leg is one build of the matrix. [`.github/ci/legs.jsonc`](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/ci/legs.jsonc) has all the legs for Linux, Windows and macOS, with their options. [`tools/ci/plan_legs.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/ci/plan_legs.py) selects the legs of a run. The `plan-legs` job in `_build.yml` gives each platform its list, and `_ci-linux.yml`, `_ci-windows.yml` or `_ci-macos.yml` uses it as its matrix. A platform without a leg does not run.

Each leg has a `tier`. `t2` is for the run after a merge, and `deep` is for the nightly run only. A `t2` leg can have `deep_only` options. These are slow passes that the run after a merge does not do.

The planner has two inputs:

| Input | Values |
|---|---|
| `TIER` | `all`, `t2` or `deep` |
| `LEGS` | A list of presets with commas, such as `linux-gcc,windows-msvc`. Exactly these run, with all their passes unless `TIER` is `t2`. It also accepts the jobs in `SATELLITES`, which has only `windows-driver`. |

To add a leg, do these steps:

1. Add it to `legs.jsonc`. Use `runner` for fixed labels, or `runner_slot` for a leg that can use the self-hosted runners.
2. Run `python3 tools/ci/plan_legs.py --check`.

The unit tests make sure that the workflows and the file use the same fields. `actionlint` cannot check this, because the matrix arrives during the run.

## Caches

The gate, the queue and the run on `main` read the compiler caches (ccache). Only a push to `main` saves them. The repository has 10 GB for all its caches, and caches from pull requests would remove the ones that all the runs use. For this reason, Linux GCC and Windows MSVC of the gate also run on a push to `main`.

These legs use the cache: Linux GCC and LLVM on x64 and arm64, Windows MSVC on x64 and arm64, and macOS. They also use the three phases of ctest.

| Leg | Cache | Three phases |
|---|---|---|
| Sanitizers | No | No, because their presets have label filters |
| Windows LLVM (clang-cl) | No | Yes |
| A release build (`do_package`) | No | No |

A leg saves its cache only if it compiled 25 or more new objects. The key has the leg, the operating system and the architecture. ccache uses a hash of the compiler, because each job installs a new copy. The cache is in the temporary directory of the job, which the runner clears. A runner that cannot install ccache builds without it and gives a warning.

## Settings

| Setting | Effect |
|---|---|
| Variable `GATE_RUNNER_JSON` | The runner labels for the Linux and control jobs of the gate, such as `["self-hosted","Linux","X64"]`. The default is `ubuntu-latest`. A pull request from a fork always uses GitHub-hosted runners. |
| Variable `GATE_WINDOWS_RUNNER_JSON` | The runner labels for the Windows job of the gate. The default is `windows-latest`. |
| Variable `GATE_COMPARE_RUNNER_JSON` | The runner labels for the comparisons in the queue. The default is `GATE_RUNNER_JSON`, and then `ubuntu-latest`. A self-hosted computer gives more stable times. |
| Variable `CONTROL_RUNNER_JSON` | The runner labels for the control jobs of `ci.yml`, and for `Scan dependency diff` |
| Variable `PAUSE_NONESSENTIAL_CI` | `true` stops the pull-request runs of OSV-Scanner, Zizmor and Fuzz Regress, which are not mandatory. The runs on `main` and the scheduled runs continue. |
| `pr-gate.yml` input `windows` | It adds Windows MSVC. |
| `pr-gate.yml` input `save_cache` | It saves the compiler caches. |
| `pr-gate.yml` inputs `compare`, `compare_base`, `compare_pr` | They run the comparisons against `compare_base` (the default is `main`), with the labels of pull request `compare_pr`. |
| `ci.yml` input `legs` | Only these legs run, and `windows-driver` for the driver job. |
| `ci.yml` input `tier` | `all` (the default) or `t2` |
| Label `ci:deep` on a pull request | It runs `ci.yml` with tier `all` on the branch. Add it again for a second run. |

## Not built yet

- **A selection of the tests from the changed files.** It needs a table of the coverage of each test, which the nightly coverage run can make.
