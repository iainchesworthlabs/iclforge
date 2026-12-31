# The null-sink driver on ACX: plan and record

The silent output device of [Crucible](../crucible/index.md) on Windows is a kernel driver, because Windows has no other method to make an audio device. It is an ACX driver of about 1,800 lines of C++. ACX is the current Microsoft framework for audio drivers. On 2026-09-04, this driver replaced an older one that used PortCls and about 9,700 lines of a Microsoft sample.

This page has the current status first. The plan and the record of the work follow, because they give the reasons for the design.

| | |
|---|---|
| Driver | An ACX driver on KMDF in `apps/crucible/windows/driver/`. [Its README](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/crucible/windows/driver/README.md) describes each file |
| Names | `IclForgeNullSink` (the hardware id `ROOT\IclForgeNullSink`, the service and the files) and the device "Speakers (Crucible Silent Output)", since 2026-10-01. Before that date, the names were `Ac3ForgeNullSink` and "Speakers (Desktop Atmos)". See [the rename](#the-rename-2026-10-01) |
| Signature | **Test signature only.** The driver loads only with test signing on and memory integrity off. The EV certificate and the attestation are not done |
| CI | The `windows-driver` job builds the package for x64 and ARM64 with a test signature, runs Code Analysis, and uploads `iclforge-nullsink-driver-testsigned`. It does not install the driver. To run only this job, start `ci.yml` with `-f legs=windows-driver` |
| Tests | The static and dynamic tests passed in a VMware guest on 2026-09-04 (also with KASAN), and again on 2026-10-01 (without KASAN). There is no recorded sleep and resume of a guest. All these tests used x64. There is no test that loads the ARM64 driver |
| Memory integrity (HVCI) | No recorded test. The guest runs with memory integrity off. The first test must use a signed build on a default Windows installation |
| Distribution | Not in a release. The Windows archive of Crucible has the install scripts and no driver |

## Why ACX, in three sentences

- Microsoft calls PortCls "the current legacy model", and recommends ACX 1.1 for all new drivers. ACX runs on Windows 10 version 2004 and later, which is older than the version that process loopback needs (build 20348).
- An ACX driver is a plain KMDF driver, so all DDI compliance checks of Driver Verifier apply. They could not run on the PortCls driver.
- Each driver binary needs its own signing work: an EV certificate and an attestation, and an SBOM and a VEX statement from March 2027. Thus the project does that work once, for the driver that it keeps.

## What does not change

The change to ACX kept these items the same:

- **The format.** The device has one format: 8 channels, 48 kHz, 16-bit, `KSAUDIO_SPEAKER_7POINT1_SURROUND`. Thus a game that makes surround sound sends all its channels to Crucible.
- **The behaviour.** The driver discards the audio. Its position moves at the nominal rate, so Windows sees a device that plays the sound.
- **The install method and the package layout.** `pnputil /add-driver` installs a root-enumerated device. `x64\Release\package\` contains the `.sys`, `.inf` and `.cat` files and the test certificate.
- **The licence.** The ACX samples have the same MS-PL licence as the older sample (`apps/crucible/windows/driver/LICENSE`).
- **The build tools.** The EWDK (kit 10.0.28000) contains the ACX headers and libraries.

The names stayed the same until [the rename](#the-rename-2026-10-01).

## What the new driver is

The driver comes from `audio/Acx/Samples/AudioCodec` in microsoft/Windows-driver-samples. It keeps the render circuit and the stream engine of that sample. It does not have the capture circuit, the tone generator, the file writer, the keyword detector or the peak meter.

| Part | Function |
|---|---|
| `driver.cpp` | `DriverEntry`, the add-device callback and `AcxDriverInitialize` |
| `device.cpp` | The device context, the power callbacks, and one static render circuit |
| `circuit.cpp` | The circuit: a host pin, a bridge pin, the format list, and volume and mute elements that change nothing |
| `stream.cpp`, `stream.h` | The stream engine: buffers from non-paged memory, run and pause, and the position |
| `position.h` | The position clock, which has no kernel dependencies |
| `nullsink.h`, `NewDelete.cpp` | The shared declarations and the memory allocator |
| `IclForgeNullSink.inx` | The install file. The minimum Windows version is `10.0...22000` |

The install file does not have the `SignatureAttributes.DRM` and `PETrust` entries, or the legacy `wdmaud` entries. Old applications that use `winmm` can still play to the device.

## Steps

The plan had six steps, and each step had a script that confirmed its result:

| Step | Work | Status |
|---|---|---|
| 1. Prototype | The render circuit of the sample, installed in the guest | Done, 2026-09-04 |
| 2. Parity | The position clock and the 7.1 format, the same as in the old driver | Done, 2026-09-04 |
| 3. Verification | Code Analysis, CodeQL, Driver Verifier and KASAN | Done, 2026-09-04 |
| 4. Install path | No `devcon`, because it is a WDK sample tool | Done, 2026-09-04 |
| 5. Switch-over | The ACX driver replaces the PortCls driver in the tree | Done, 2026-09-04 |
| 6. Signing | An EV certificate and the attestation | Not done |

## Risks, and what answers each

| Risk | Answer |
|---|---|
| An ACX virtual device cannot work in VMware | It works. The device appeared in the guest in step 1 |
| Windows must have volume, mute and jack elements on a device | The driver has volume and mute elements, and a jack that is always connected |
| The position clock is different from the clock of the old driver | The clock is now in `position.h`, and a unit test checks it |
| The driver does not work with memory integrity (HVCI) | Not known. The code-integrity checks of Driver Verifier pass. Run the HVCI readiness test of the HLK before the submission |
| The ACX header version is different from the version in the sample | The kit has ACX 1.1, and the project uses that version |

## Findings from the current driver that carry over

The work on the PortCls driver ([the record](windows-demo.md#phase-4-driver)) gave these rules. They apply to each change of the ACX driver:

- **Initialise each member at its declaration.** Code Analysis found 70 members with no initial value in the older sample.
- **Do not allocate executable memory.** The allocator removes the `POOL_FLAG_NON_PAGED_EXECUTE` flag, and the stream buffers use `POOL_FLAG_NON_PAGED`. HVCI also needs this.
- **Make one change at a time.** Install each change in the guest with `Test-Driver.ps1`, and then run `Verify-Driver.ps1`. A step of the old sample that looked unnecessary was necessary for the device to start.
- **Record a failed optional step, but do not stop the start.** For each call in the prepare callback, decide if it is necessary or optional.
- **Remove sample code that is not used.** Do not keep it with a count of zero.
- **Give a reason for each suppression.** Put the reason in the source, or in the `$known` list of `Analyze-Driver.ps1`.
- **Prove that KASAN works.** Make a build with a deliberate error, and make sure that the guest stops. A build that loads is not a proof.
- **Test the logic outside the kernel.** It is not possible to measure code coverage in the kernel. Thus the position clock is in a header with no kernel dependencies.
- **Give each guest step a time limit.** `runScriptInGuest` does not return if the guest stops with a bugcheck.

## What is deliberately not in this plan

- A change to the function of the driver. It discards audio and offers 7.1.
- A capture device or a loopback. Process loopback in user mode does that work.
- Two drivers in the tree. The PortCls driver is only in the history.
- HLK certification. The signing method is attestation, unless the product decision changes.

## Progress

The first five steps were complete on 2026-09-04.

1. **Prototype.** The kit has ACX in `km\acx\km\1.1`, so the project sets `ACX_VERSION_MAJOR=1`, `ACX_VERSION_MINOR=1` and KMDF 1.31. If the start fails, the driver writes `LastFailedStep` and `LastFailedStatus` to its `Parameters` registry key. `Test-Driver.ps1` prints them. The source comments record three more facts:
    - The ACX callbacks must have `extern "C"`.
    - `inf2cat` refuses a UTF-16 INF that has no byte-order mark.
    - `inf2cat` refuses a `DriverVer` date that is after the current UTC date, so the build uses the UTC date.
2. **Parity.** `PositionClock` in `position.h` calculates the position from the QPC time at the nominal rate. `apps/crucible/engine/tests/test_nullsink_position.cpp` has nine tests for it. For example, the position never goes back, and a pause causes no jump.
3. **Verification.** `Verify-Driver.ps1` now uses DDI compliance (`-NoDdi` removes it) and code-integrity checks (`0x02000000`) by default. Its exercise also includes the idle power-down, a format change (`Set-DefaultToNullSink.ps1 -TryFormat 44100`), and removal of the driver during playback.
4. **Install path.** `NullSinkDevice.ps1` does the same SetupAPI calls as `devcon install`, and keeps the instance path `ROOT\MEDIA\0000`. `pnputil /remove-device` removes the device. The plan was to use `SwDeviceCreate`, but it returned `0x8007007E` in the guest, and the cause is not known.
5. **Switch-over.** The ACX source is in the tree, and the README describes the parts of the sample that were removed.

Programs that `vmrun` starts in the guest run in session 0. To get an elevated program on the desktop, use a scheduled task (`schtasks /it /rl highest`).

### Verification results

**Static tests (`Analyze-Driver.ps1`, 2026-09-04).** Code Analysis with the driver rule set gave five reports and no defects. The CodeQL `mustfix` and `recommended` suites gave no findings, with no waivers. The script also makes the DVL.

**Dynamic tests (`Verify-Driver.ps1`).** The checks were the standard set of Driver Verifier, DDI compliance, code integrity and the KMDF verifier. The first run found a true defect: two `0xD1` bugchecks. Some functions of the stream engine were in paged memory and held a spin lock. Those functions are now non-paged, and a comment in `stream.h` gives the reason.

After that correction, all of these operations passed:

- The device appears, becomes the default output, and plays twelve system sounds and three speech clips.
- It goes to D3 after five seconds with no stream, and starts again for the next stream.
- It refuses a 44.1 kHz format (`AUDCLNT_E_UNSUPPORTED_FORMAT`) and continues to play.
- It continues after three restarts without a stream, one restart during playback, and three streams at the same time.
- `remove.ps1` removes it during playback, and it installs again.

Special pool tracked all 132 allocations. The driver loaded six times and unloaded five times. There was no bugcheck.

**KASAN.** The KASAN build passed the same exercise with the same settings. Two test builds with deliberate errors showed that the checks work:

| Deliberate error | Result |
|---|---|
| A read after a 16-byte block, with Driver Verifier | Bugcheck `0x50`, from the guard page of special pool |
| The same read, with KASAN only | Not found |
| A read one byte after a 24-byte block, with KASAN only | Bugcheck `0x1F2`, `KASAN_ILLEGAL_ACCESS` |

**Not done.** There is no recorded sleep and resume of a guest during playback, because a script cannot wake VMware from S3. The idle power-down uses the same driver callbacks. The unit test of the clock replaces the comparison with the old driver.

**Crucible with the driver.** `Deploy-Desk.ps1 -Shot -Page output` started the window in the guest. It listed the silent device and the HD Audio device, and showed the same signal path as on 2026-09-03.

### The rename, 2026-10-01

On this date, the driver got the names in the first table. The provider and the manufacturer in the install file became "ICL Forge". The code sections of the driver file are identical to the sections of the old build, and only the names are different.

**Why the names changed before the signature.** The names are in the package that Microsoft signs, so a later change needs a new submission. A new hardware id also leaves old installations with no driver. On this date, the driver had no release signature, and only the test guest had it. Also, "Desktop Atmos" used a trademark of Dolby as the name of a device ([the promotion plan](../crucible/design/promotion.md#the-name)).

**Why the device is "Crucible Silent Output" and not "Crucible".** The Output page shows the silent device, then the application ("2 · CRUCIBLE"), and then the device that you hear. With the short name, the first two are the same. The name is one constant (`kWindowsSilentDeviceName` in `apps/crucible/engine/src/virtual_device.hpp`) and one string in the install file. A test checks the constant. On the Room page, the narrow column cuts the title, and the line below shows the full name.

**Tests in the guest:**

- The package builds with `/W4 /WX` and no warnings. `IclForgeNullSink.sys` has 32,824 bytes.
- `Test-Driver.ps1` found the device `ROOT\MEDIA\0000`, the output "Speakers (Crucible Silent Output)" and the service `IclForgeNullSink`, with no bugcheck.
- The device accepted the three default roles, and played twelve system sounds and three speech clips.
- Crucible found the device by its new name, on the Settings page and on the Output page.
- `remove.ps1` left no device, output or package.
- `Verify-Driver.ps1` ran the full exercise two times, with the same results as on 2026-09-04.
- `Analyze-Driver.ps1` found no defects, and CodeQL found nothing.

**A `0x124` bugcheck in the guest.** One run stopped with `0x124` (`WHEA_UNCORRECTABLE_ERROR`), and the driver was not the cause. The log of the virtual machine (`vmware.log`) shows that writes to the virtual disk took up to 14.5 seconds. Read that log first if you see a `0x124` in the guest.

**Windows updates in the guest.** After a revert to `clean-install`, the guest installs updates in its first restarts, and a step can then fail without an error. `Verify-Driver.ps1` waits for the guest after each restart and repeats the installation. To keep the current state of the guest, use `-NoRevert`.

**CI.** The `windows-driver` job took two minutes on the branch. It built the package and uploaded four files, and Code Analysis found no defects ([the legs](../ci-agentic.md#the-legs)).

**Not done:**

- the release signature
- a run on a physical computer, and with memory integrity on
- the KASAN tests of the driver with the new names
- a sleep and resume of the guest.
