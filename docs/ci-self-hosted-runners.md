# Self-hosted CI runners

The self-hosted runners are for the run on `main` (`ci.yml`), and not for the pull-request gate. Pull requests and queue entries run `pr-gate.yml` on GitHub-hosted runners, which are free for this public repository. The variables `GATE_RUNNER_JSON` and `GATE_WINDOWS_RUNNER_JSON` can move the gate to the self-hosted runners. See [CI for many agents](ci-agentic.md).

This page describes how the run on `main` selects its runners. [iainchesworthlabs/ci-runners](https://github.com/iainchesworthlabs/ci-runners) has the runners themselves: the Packer images and the scripts. All the projects of the organisation share them.

These jobs can use a self-hosted runner:

| Job | How it selects the runner |
|---|---|
| The Linux and Windows x64 legs of `.github/ci/legs.jsonc` with a `runner_slot`: Linux GCC, LLVM, ASan and UBSan, TSan, and Windows MSVC and LLVM | `check-runners` in `_build.yml` |
| `build-footprint`, ESP32-S3 and ESP32-C3 in `_build.yml` | `check-runners`, Linux slots 5 to 7 |
| `Detect changes` in `ci.yml`, and the ADM, Hearth Sendspin, ABI and FFmpeg Validate jobs in `_ci-core.yml` | `check-runner` in `ci.yml` |
| The Windows wheel in `wheels.yml` | Its own job |
| CodeQL, MSVC PREfast and clang-tidy | Their own jobs, one time each night. See [Nightly analysis window](#nightly-analysis-window). |

These jobs always use a GitHub-hosted runner:

| Job | Reason |
|---|---|
| macOS and arm64 | There is no self-hosted runner of this type. |
| Coverage | A shutdown signal stops it on the self-hosted runners. The cause is not known. |
| WASM, Android and Rust | They use toolchains that only the hosted image has. |
| The Linux and macOS wheels | The Python of the self-hosted image has no pip, which `cibuildwheel` uses. |
| The pull-request gate | See above. The two variables can move it. |

**The control jobs use the variable `CONTROL_RUNNER_JSON`.** Its value is a JSON array of labels, such as `["self-hosted","Linux","X64"]`, and this repository has it. The control jobs are these:

- The jobs that select the runners in `ci.yml`, `_build.yml`, `codeql.yml` and `static-analysis.yml`.
- `resolve` in `_toolchain-versions.yml`.
- `Verify Status` in `ci.yml`.
- `Scan dependency diff` in `dependency-review.yml`.

They take some seconds, and all the other jobs wait for them, so they must not wait in the queue of the hosted runners. If the self-hosted runners stop, delete the variable, and the jobs go to `ubuntu-latest`. The jobs in `msvc-analysis.yml` and `wheels.yml` always use `ubuntu-latest`. The gate has its own variables: see [Settings](ci-agentic.md#settings).

A pull request from a fork always uses GitHub-hosted runners, because its code is not trusted.

## How the decision gets made

The `check-runners` job runs first in `_build.yml`, which `ci.yml` and `release.yml` call. It selects labels for seven Linux jobs and two Windows legs. The platform workflows use these labels in `runs-on`. For each operating system, these are the rules, in this order:

1. **A fork always uses GitHub-hosted runners.** A self-hosted runner is cleared between jobs, but this does not protect it during a job.
2. **A manual setting is next.** The variables `RUNNER_LINUX_MODE` and `RUNNER_WINDOWS_MODE` can be `auto` (the default), `self-hosted` or `github-hosted`. With `self-hosted`, a job waits until a runner is online.
3. **`auto` counts the runners that are online.** If N runners are online, the first N jobs of that operating system use them. The other jobs use `ubuntu-latest` or `windows-latest`. If the count is zero, or the request fails, all the jobs use GitHub-hosted runners.

The count has two parts, and reads all the pages of each list:

| Source | Request | Token |
|---|---|---|
| The runners of this repository. There are none. | `GET /repos/iainchesworthlabs/iclforge/actions/runners` | `GITHUB_TOKEN` |
| The runners of the organisation | `GET /orgs/iainchesworthlabs/actions/runners` | The secret `ORG_RUNNERS_TOKEN`, with "Self-hosted runners: read". This repository has it. |

A runner is in the count if it is `online` and has the labels `self-hosted` and `Linux` or `Windows`. The jobs then use the labels `self-hosted, Linux, X64` or `self-hosted, Windows, X64`.

## Why the check, not a static switch

A variable with fixed labels shows only that a person selected self-hosted runners. It does not show that a runner is available. All the repositories of the organisation share the runners, so their number changes. With the check, a job uses a GitHub-hosted runner if no self-hosted runner is online, and does not wait.

## Why online, not idle

The count includes the runners that are busy. The runners are ephemeral: after each job, a runner removes its registration, clears its workspace and registers again. During these 10 seconds, the API does not show it. With many short jobs, a measurement on 2026-08-28 found that each runner was missing about 40% of the time.

Thus a count of the idle runners was too small, and long jobs went to the hosted queue, which had a delay of hours. A busy runner is free again in some minutes, so it is better to wait for it. If most of the runners are off, the limit of one job for each runner sends the other jobs to GitHub.

## Measuring whether it's actually worth it

Each leg installs the same tools on the two types of runner: GCC, LLVM, Qt, ffmpeg, Ninja and the vcpkg cache. Thus a comparison of the times measures only the runner.

There is one exception, the Windows LLVM leg. It does not install LLVM if the correct version is on the computer. The self-hosted image has it (`scripts/windows/03-llvm-toolchain.ps1` in `ci-runners`), and this saves about 10 minutes. To add more tools to the image, first measure the advantage.

## Nightly analysis window

CodeQL (`codeql.yml`), MSVC PREfast (`msvc-analysis.yml`), clang-tidy (`static-analysis.yml`) and SonarCloud (`sonarcloud.yml`) run one time each night on `main`. The first three use the self-hosted runners if one is online. SonarCloud always uses a GitHub-hosted runner, because its C++ analyser needs more memory than the 12 GB of a self-hosted runner. No workflow here uses the label `big`.

A new result, or a failure, opens or updates a `nightly-analysis` issue (`report-nightly-failure` of icl-common-infra). GitHub does not send a reliable notification for a new alert on the default branch.

`aqualink-automate` uses the same runners, so the two repositories have different times. ICL Forge has 02:00 to 03:15 UTC, and `aqualink-automate` has the hour from 04:00.

| Cron (UTC) | Repository | Workflow | Self-hosted runners |
|---|---|---|---|
| 02:17 | ICL Forge | `codeql.yml` (C++, JavaScript, Python and Kotlin) | Linux |
| 02:23 | ICL Forge | `msvc-analysis.yml` (PREfast) | Windows |
| 02:29 | ICL Forge | `static-analysis.yml` (clang-tidy) | Linux |
| 02:35 | ICL Forge | `sonarcloud.yml` | None |
| 03:17 | ICL Forge | The nightly jobs of `fuzz.yml` | None |
| 04:43 | ICL Forge | `interop.yml` | None |
| 13:17 | ICL Forge | The nightly run of `ci.yml` ([The tiers](ci-agentic.md#the-tiers)) | Linux and Windows, and hosted runners |
| Mon 03:45 / 03:50 / 04:00 | ICL Forge | `osv-scanner.yml` / `zizmor.yml` / `scorecard.yml` | None |
| Tue 21:42 / 22:17 / 22:27 / 22:37 | aqualink-automate | `automated-codescanning.yml` / trivy / osv / scorecard, each week. The plan is to move the first to 04:07. | Linux `big` and Windows `big` |

GitHub starts the workflows of this repository some hours after these times. On 2026-09-29, the CodeQL run for 02:17 started at 08:36 UTC, and the other three started less than 25 minutes later. Thus the full set starts about 6.5 hours late, with the same order. See [The tiers](ci-agentic.md#the-tiers).

These are the run times of the three nights to 2026-09-29:

| Job | Time |
|---|---|
| CodeQL C++ | 27 to 46 minutes |
| MSVC PREfast | 18 to 78 minutes |
| clang-tidy | 10 to 15 minutes |
| SonarCloud | 10 to 69 minutes |
| Nightly fuzz job | About 3.5 to 4 hours |

If you add or move a cron that uses the self-hosted runners, update this table. Also update the copy in [iainchesworthlabs/ci-runners](https://github.com/iainchesworthlabs/ci-runners).

### SonarCloud setup

`sonarcloud.yml` needs a configuration on SonarCloud. Without the token, the workflow skips itself with a notice. The project has this configuration since 2026-09-05. If you must do it again, a person with administrator rights on the two sides does these steps:

1. Use the organisation `iainchesworthlabs` and the project key `iainchesworthlabs_ac3forge`, from `sonar-project.properties`. `aqualink-automate` has a different organisation (`iainchesworth`), with its own settings and token.
2. In **Project > Administration > Analysis Method**, turn off Automatic Analysis. If it is on, SonarCloud refuses the analysis from CI, and cannot analyse C++.
3. In **Project > Administration > New Code**, set a number of days. Use 1 for the last night, or 2 to include a night without a run. Do not use the default "previous version", because all the commits then stay new.
4. Make a token in My Account > Security. Add it to the repository as the secret **`SONAR_TOKEN`** (Settings > Secrets and variables > Actions).
5. If you want the badge in `README.md`, add it after the first run.

The scan runs in the `ubuntu:26.04` container of this repository. If the container causes a problem, build in the container and scan outside it. The paths in the compile database must then agree.

## Toolchain version pins

The compiler, CMake, Qt and vcpkg must have the correct versions on each runner. Two mechanisms do this.

**1. Each version is in one file only.** To change a version, edit that file and nothing else.

| Version | File |
|---|---|
| MSVC toolset (`msvc_toolset`), Qt (`qt`), LLVM for Windows (`llvm_windows_version`) | [`.github/toolchain-versions.json`](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/toolchain-versions.json) |
| GCC and LLVM for Linux | `.github/toolchain/02-gcc-toolchain.sh` and `03-llvm-toolchain.sh`, which are copies from [`ci-runners`](https://github.com/iainchesworthlabs/ci-runners) |
| CMake minimum | `cmakeMinimumRequired` in `CMakePresets.json` |
| vcpkg | `builtin-baseline` in `vcpkg.json` |

[`_toolchain-versions.yml`](https://github.com/iainchesworthlabs/iclforge/blob/main/.github/workflows/_toolchain-versions.yml) reads these files and gives the versions as outputs. It fails if the two LLVM versions have a different major number. Each workflow that needs a version calls it as its `toolchain-versions` job.

**2. Each leg compares the installed version.** The step "Report and assert toolchain versions" of `.github/actions/build-leg/action.yml` reads the version of the compiler. The job fails if it is not the correct one, on the two types of runner. The macOS legs and `windows-msvc-arm64` only report the version, because their images have no fixed version.

### Why no separate drift-warning action

`aqualink-automate` has a second action, [`check-toolchain-drift`](https://github.com/iainchesworthlabs/aqualink-automate/blob/main/.github/actions/check-toolchain-drift/action.yml), which only gives a warning on self-hosted runners. Its jobs use the tools of the image, so a difference is a problem of the image and not of the pull request.

ICL Forge does not need this action:

- Each Linux leg runs in an `ubuntu:26.04` container and installs its tools in each run. It never uses the tools of the image. Thus a difference is a defect in this repository, and the job must fail.
- Windows MSVC uses the toolset of the computer. The gold-reference results can change with the toolset, so the job must also fail.
- Windows LLVM uses the copy on the computer only if its version is correct.

If the images later include more tools, look at this decision again.
