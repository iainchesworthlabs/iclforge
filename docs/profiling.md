# Profiling with Tracy

Each program has the [Tracy](https://github.com/wolfpld/tracy) profiler in it, in release builds also. Use it to see where the time goes, when a program is slow or its audio stops for a moment. You do not need a special build.

The profiler is off in a release build and on in a Debug build. While it is off, the program has no open port and no thread for it, and sends nothing.

## Record a program

Get the Tracy programs of **version 0.15.1** from the [Tracy releases](https://github.com/wolfpld/tracy/releases/tag/v0.15.1). A different version cannot connect. From a checkout, `vcpkg install --x-feature=profiling-tools --overlay-ports=cmake/vcpkg/ports` builds the command-line programs (`vcpkg_installed/<triplet>/tools/tracy`).

1. Turn on the profiler in the program:

    | Program | How |
    |---|---|
    | Forge | **Settings**, **Profiling**, **Let a Tracy profiler connect** |
    | Hearth | **Settings**, **Diagnostics**, **Let a Tracy profiler connect** |
    | Crucible | **Settings**, **Diagnostics**, **Let a Tracy profiler connect** |
    | Each program, at its start | `--profile`, or `ICLFORGE_PROFILE=1` in the environment |

2. Start the Tracy profiler on the same computer and select the program. To record to a file, use `tracy-capture -o trace.tracy`.

The switch in a window applies immediately. The program does not keep it: the next start is with the profiler off.

A command that takes less than some seconds can end before the profiler connects. Let it wait for the profiler:

```bash
forge encode in.wav out.ac3 --profile-wait=30
```

### Less exact times on some computers

Tracy reads the time from a counter in the processor. Some computers do not have a steady counter, for example many virtual machines and old computers. The program then uses the clock of the operating system. The profiler works in the same way, but each reading takes more time and can have a lower resolution. Thus do not rely on the times of very short steps there.

## Options

`forge`, `forge-gui`, `hearth`, `hearth-player`, `hearth-render`, `crucible` and `crucible-run` have these options. An option replaces the environment variable.

| Option | Environment | Effect |
|---|---|---|
| `--profile` | `ICLFORGE_PROFILE=1` | The profiler starts with the program. |
| `--profile=<port>` | `ICLFORGE_PROFILE_PORT=<port>` | It uses this port. Without it, the first free port from 8086 to 8105. |
| `--profile-wait=<seconds>` | `ICLFORGE_PROFILE_WAIT=<seconds>` | It also waits for a profiler to connect, for this time at most. |
| `--profile-remote` | `ICLFORGE_PROFILE_REMOTE=1` | It also lets another computer connect. Read [Security](#security) first. |
| `--no-profile` | `ICLFORGE_PROFILE=0` | The profiler does not start, in a Debug build also. |

## Security

Tracy has no password and no encryption. A profiler that connects can read the names and the times of the steps. A changed profiler can read all of the memory of the program, and the memory can have a key in it. The program does not send files: our build removes that function from Tracy. Thus:

- Nothing listens until you turn the profiler on.
- It then listens only on `127.0.0.1`. Other computers cannot connect, but other users of the same computer can.
- It does not announce itself on the network.
- `--profile-remote` opens the port on each network address. Use it only on a network that you trust. No window has a switch for it.

When you turn the profiler off in a window, the recording stops. The port stays open until the program closes, because Tracy cannot close it earlier. A profiler that connects then gets no data about the steps of the program.

## Where it is not

| Build | Reason |
|---|---|
| The libraries: C++, C, Python, and the packages of the package managers | The steps are marked in the code of the libraries, but the profiler is only in our programs. Two Tracy clients in one process can have a conflict, and your program can have its own. |
| A program that you build with shared libraries (`BUILD_SHARED_LIBS=ON`) | The profiler works, but shows only the steps of the program and not those of the libraries. The packages have static libraries in the programs. |
| The sanitizer, coverage and fuzz builds | Tracy gives these tools false results. |
| WebAssembly, the ESP32 firmware and the small builds | They have no usable sockets or threads for it, or no space. The small builds have [stage timers](building.md#options). |
| Android | The Shield application and Hearth for Android are not in this build system of vcpkg. Use the Android Studio profiler. |
| The test programs | A test starts it only when it is the subject of the test. `ctest` turns it off for the `forge` commands of the tests, because its start takes a quarter of a second each time. |

## For developers

The presets select the vcpkg feature `profiling`, and `ICLFORGE_ENABLE_TRACY` is then `ON`. To build without Tracy, use `-DICLFORGE_ENABLE_TRACY=OFF`. CMake then gives a warning, because an old build directory can also have this value in its cache.

To mark a step, use `ICLFORGE_ZONE_SCOPED_N("name")` from `iclforge/base/detail/profiling.hpp`. This header does not name Tracy. Each mark reads one pointer, which is null while the profiler is off. `iclforge::app_profiling` (`apps/shared/profiling`) sets the pointer. It is the only target that links Tracy, and no library can link it.

The Tracy port in `cmake/vcpkg/ports/tracy` sets the version. When you change it, change the version on this page and in `forge --help`.
