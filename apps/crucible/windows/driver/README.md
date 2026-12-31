# IclForgeNullSink: Crucible's silent output device

This Windows driver makes a virtual output, "Speakers (Crucible Silent Output)". It accepts 7.1 at 48 kHz and discards the audio. Crucible makes it the default output, so all the applications play into it and you do not hear them. [Crucible](../../) captures each application separately. A game can also play 7.1 into it.

It is an ACX driver (Audio Class eXtensions) on KMDF, with about 1,800 lines of C++. See [the driver page](../../../../docs/platforms/windows-driver-acx.md) for its design and its tests.

## Its names, and where each is read

| Name | Where |
|---|---|
| `IclForgeNullSink` | The hardware id `ROOT\IclForgeNullSink`, the service, and the `.sln`, `.inx`, `.inf`, `.rc`, `.sys` and `.cat` files |
| `IclForge` | The .NET namespace in `NullSinkDevice.ps1` |
| "Crucible Silent Output" | The `DeviceDesc` of the INF. Crucible (`kWindowsSilentDeviceName` in `apps/crucible/engine/src/virtual_device.hpp`) and the guest scripts find the output by this name. |
| "ICL Forge" | The provider and the manufacturer in the INF |

To change a name, change it in all these places, in the CI job and in the tests. The names before 2026-10-01 were `Ac3ForgeNullSink` and "Desktop Atmos".

## Licence: separate from the rest of the repository

This directory comes from the **AudioCodec** ACX sample of Microsoft (`audio/Acx/Samples` in [microsoft/Windows-driver-samples](https://github.com/microsoft/Windows-driver-samples)). Its licence is the **Microsoft Public License (MS-PL)**, in [LICENSE](LICENSE). Our changes have the same licence.

The FSF says that the MS-PL is not compatible with the GPL, which is the licence of ICL Forge. The driver is a separate work: it shares no code with the application, which uses it only through public Windows functions. No other part of the repository includes or links it, with two exceptions:

- `apps/crucible/CMakeLists.txt` installs `install.ps1`, `remove.ps1` and `NullSinkDevice.ps1` with the Crucible package. Its `NOTICES.txt` contains this licence.
- The tests of the repository compile `position.h`, which has no kernel headers ([The clock](#the-clock)).

## What the driver is, file by file

| File | What it does |
|---|---|
| `Source/Main/driver.cpp` | `DriverEntry` |
| `Source/Main/device.cpp` | It makes the device and adds the circuit. It also sets the idle power policy, which is optional, and contains `NullSink_NoteFailure`. |
| `Source/Main/circuit.cpp` | The render circuit: the input pin, a volume and a mute that have no effect, a speaker pin with one jack, and the one format |
| `Source/Main/stream.cpp`, `stream.h` | `CNullStream`: two packets of memory that Windows writes into, a timer that tells Windows when a packet is complete, and the position |
| `Source/Main/position.h` | `PositionClock`, the calculation of the position |
| `Source/Main/nullsink.h` | The headers, the constants and the callbacks. The callbacks are in an `extern "C"` block, because the link step fails without it. |
| `Source/Main/NewDelete.cpp` | `operator new` with `ExAllocatePool2`. It never gives executable memory. |
| `Source/Main/IclForgeNullSink.inx` | The INF, for Windows 11 (build 22000) and later. Keep it in UTF-16 with a byte-order mark, because `inf2cat` refuses the file without the mark. |
| `Source/Main/Main.vcxproj`, `Package/package.VcxProj`, `IclForgeNullSink.sln` | KMDF 1.31 and ACX 1.1. The date in `DriverVer` is the UTC date, because `inf2cat` refuses a future date. |

The driver does not have the other parts of the sample. These are the capture circuit, the keyword detector, the file functions, the tone generator, the peak meter, `CircuitHelper`, `CStreamEngine` and WPP tracing. The INF also does not have the DRM and the legacy WDM entries.

### Three things the port learnt, kept in the source

- **If a start fails, the driver writes the step that failed.** `NOTE_AND_RETURN_IF_FAILED` writes the function and its status to `LastFailedStep` and `LastFailedStatus` in the `Parameters` key of the service. `..\driver-vm\Test-Driver.ps1` shows them. For example, `AcxJackCreate` refuses a presence callback without the jack-detection flag, so the jack has neither.
- **An optional step does not stop the driver.** If the idle power policy fails, the driver writes a message and continues. Only the circuit is mandatory.
- **The memory is never executable.** Memory integrity (HVCI) needs this.

### The clock

`PositionClock` (`position.h`) tells Windows how much audio the device has "played". Its inputs are the bytes each second, the size of a packet and the time. It gives the position, the number of complete packets and the time of the next one. The position never goes back, also after a pause or a late timer.

`apps/crucible/engine/tests/test_nullsink_position.cpp` tests it with artificial times, and measures its coverage. Coverage of the other files is not possible, because they run in the kernel.

## Building

You need the Windows Driver Kit. With the Enterprise WDK, you do not have to install anything. Mount its ISO, and run these commands from its root:

```bat
LaunchBuildEnv.cmd
msbuild <repo>\apps\crucible\windows\driver\IclForgeNullSink.sln /p:Configuration=Release /p:Platform=x64
```

The result is in `x64\Release\package\` (the `.sys`, `.inf` and `.cat` files), with the test certificate in `x64\Release\package.cer`. For a computer with an Arm processor, use `/p:Platform=ARM64`. The result is then in `ARM64\Release\package\`. `install.ps1` and Crucible look in the directory for the processor of the computer. **CI builds and analyses the ARM64 driver. There is no test that loads it.** We used the EWDK for Windows 11 26H1 (kit 10.0.28000, VS 2026 build tools). The driver compiles at `/W4 /WX`, and `infverif /w` accepts the INF.

**Without the EWDK, and in CI.** `packages.config` names the NuGet packages with the WDK and the SDK. The computer also needs two Visual Studio components: "Windows Driver Kit" and the Spectre-mitigated libraries. In a Visual Studio developer shell:

```powershell
nuget restore .\packages.config -PackagesDirectory .\packages
msbuild .\IclForgeNullSink.sln /p:Configuration=Release /p:Platform=x64
```

The CI job `windows-driver` does this after a related merge and each night. To start it yourself, use `ci.yml` with `-f legs=windows-driver`. The job also runs Code Analysis, and uploads the package as `iclforge-nullsink-driver-testsigned`. The driver is not in a release, because it does not have an EV certificate.

## Analysis and verification

A kernel driver must pass two groups of checks: a static analysis of the source, and tests of the driver in operation.

**Static.** `Analyze-Driver.ps1` runs these three tools. Each finding is a failure:

1. **Code Analysis**, with the rules of `DriverRecommendedRules.ruleset`.
2. **CodeQL**, with the `mustfix` and `recommended` rules of `microsoft/windows-drivers`. Install the CodeQL CLI, and run `codeql pack download microsoft/windows-drivers` one time. The `$known` list in the script contains the accepted findings with their reasons.
3. **The Driver Verification Log** (`dvl.exe`), which writes `IclForgeNullSink.DVL.XML` for the HLK.

| Option | Effect |
|---|---|
| `-BuildEnv` | The `SetupBuildEnv.cmd` of the EWDK |
| `-CodeQL` | The CodeQL CLI, if it is not on `PATH` |
| `-RuleSet` | A different set of rules |
| `-Database` | The directory of the CodeQL database |
| `-SkipCodeQL`, `-SkipDvl` | They skip a tool. |

The kit no longer contains Static Driver Verifier. Microsoft recommends CodeQL instead.

**KASAN.** This build finds incorrect memory access in the kernel. It operates only on Windows 11 24H2 or later. `Verify-Driver.ps1 -Kasan` sets `KasanEnabled` and restarts the machine. Build it in a copy of this directory, and then put `package\` and `package.cer` into `x64\Release-kasan\`:

```bat
msbuild IclForgeNullSink.sln /p:Configuration=Release /p:Platform=x64 /p:EnableKasan=true /t:Rebuild
```

**Dynamic.** `..\driver-vm\Verify-Driver.ps1` tests the driver in the virtual machine, with Driver Verifier, the KMDF verifier and the DDI compliance checks. It does these actions:

- It makes the driver the default output and plays sounds and speech.
- It restarts the device when it is idle, and one time during playback.
- It opens three streams at the same time.
- It removes the device during playback, and installs it again.

It then shows the state of the verifiers and the driver, and each crash or minidump.

| Option | Effect |
|---|---|
| `-Kasan` | It uses the KASAN build. |
| `-NoVerifier` | Driver Verifier is off. Use it for a KASAN test, because Driver Verifier finds the same error first. |
| `-NoDdi` | No DDI compliance checks |
| `-NoExercise` | It installs the driver but does not use it. |
| `-NoRevert` | It does not restore the snapshot. |
| `-ReportOnly` | It shows only the result. |
| `-VmDir`, `-Name`, `-Workstation` | The virtual machine and the VMware program |

After each change, run `..\driver-vm\Test-Driver.ps1` again.

## Installing (test-signed, your own machine only)

A test-signed driver operates only with test signing on and memory integrity off:

1. In Windows Security, open **Device security**, **Core isolation**. Turn **Memory integrity** off, and restart the computer.
2. As an administrator, run `bcdedit /set testsigning on`. Restart the computer.
3. In PowerShell as an administrator, run `install.ps1`. It trusts the test certificate, adds the package with `pnputil`, and makes the device `ROOT\MEDIA\0000` with SetupAPI.
4. To remove the driver, run `remove.ps1`.

`SwDeviceCreate` does not operate here: it returned `ERROR_MOD_NOT_FOUND` in the test machine. See the note in `NullSinkDevice.ps1`.

For the computers of other people, the driver needs a signature from Microsoft (EV certificate and Partner Center). This is the last item in the plan of Crucible.
