# Code scanning triage after dependency bumps

`tools/ci/summarize_code_scanning_alerts.sh` counts the open alerts for each tool and rule. Run it before and after the merge of the update. It needs `gh auth login`.

## Dismiss (not fix) when

| Alert source | Package / rule class | Justification |
|--------------|---------------------|---------------|
| OSV-Scanner | `catch2`, `tracy` | Only for tests and tools. No release program contains them. |
| OSV-Scanner | `fmt` | The libraries and the applications contain version 12.2.0. Dismiss an advisory only if it does not apply to 12.2.0, or if we do not call the related code ([fmt](#fmt)). |
| OSV-Scanner | `requirements-*` Python packages | Tools for CI and the documentation. No release contains them. |
| OSV-Scanner | `bindings/js/` and `apps/demos/wasm/tests/` npm | Only for development: the WASM demo and the browser tests |
| OSV-Scanner | Android `androidTest*` / UTP transitives | Only for tests. The release APK uses set versions of Netty, protobuf and commons-io. |
| OSV-Scanner | Duplicate CVE across lockfiles | The same advisory for the same version in two files |
| SonarQube Cloud | `CODE_SMELL` (if any reach Code scanning) | These are about maintenance and not security. Examine them on sonarcloud.io. |

### fmt

The libraries, `forge`, `forge-gui`, Hearth, Crucible and the WebAssembly modules contain {fmt}. The copy in the libraries is private (`fmt::ac3_private`, in `cmake/Fmt.cmake`). The minimum-footprint profile and the firmware do not use it.

The version is 12.2.0, in three places:

- The `builtin-baseline` in `vcpkg.json`, for the desktop builds
- `ICLFORGE_FMT_VERSION` in `cmake/Fmt.cmake`, for the builds without vcpkg (WebAssembly, Android, the Python wheels and the Rust crate)
- `fmt/12.2.0` in `packaging/conan/conanfile.py`

`cmake/Fmt.cmake` also accepts an installed {fmt} from version 11.1.0 (`ICLFORGE_FMT_MINIMUM_VERSION`).

OSV-Scanner v2.6.0 does not read these three files, so it does not find {fmt}. On 2026-09-25, we looked for advisories in the {fmt} project, the GitHub Advisory Database, NVD and OSV. None of them applies to 12.2.0:

| Advisory | Affected | Outcome |
|----------|----------|---------|
| CVE-2018-1000052 | before 4.1.0 | Corrected in 4.1.0 |
| CVE-2021-45959 (OSV-2021-991) | 7.1.0 to 8.0.1 | Corrected in 8.1.0 |
| OSV-2022-165, OSV-2022-168 | development code between 8.1.1 and 9.0.0 | No release contains them. |
| GHSA-65g5-63wg-xjh4 | 8.0.0 to before 12.0.0 | Corrected in 12.0.0. The error is in `fmt::say()` in `<fmt/os.h>` (only on macOS), which we do not include. |

For a new advisory, ask two questions: does it apply to 12.2.0, and do we call the related code? If the two answers are yes, update the version. Change the three places together, in a separate pull request.

## Fix (version bump) when

| Ecosystem | Where to bump |
|-----------|---------------|
| vcpkg | `vcpkg.json` `builtin-baseline`; overlay ports under `cmake/vcpkg/ports/` |
| PyPI | `requirements/*.in` then `pip-compile` |
| Maven | `apps/demos/android/app/build.gradle.kts` then `./gradlew --write-locks` |
| npm | `npm update` in `bindings/js/` and `apps/demos/wasm/tests/` |
| crates.io | `cargo update` in `bindings/rust/` |
| GitHub Actions | Dependabot PRs (`.github/dependabot.yml`) |

After you correct or dismiss the findings of CodeQL, PREfast, clang-tidy or Sonar, close the related `nightly-analysis` issues. Give the reason in one line.
