# apps/crucible/windows: the Windows-only pieces of Crucible

The application is in [`apps/crucible/`](../), for all the platforms. This directory has only the parts for Windows:

| Directory | Content |
|---|---|
| [`driver/`](driver/) | `IclForgeNullSink`, the silent output "Speakers (Crucible Silent Output)". It is a kernel-mode ACX driver with a **separate licence** (MS-PL, from the ACX AudioCodec sample of Microsoft). See its `LICENSE` and `README`. |
| [`driver-vm/`](driver-vm/) | The scripts for the virtual machine in which we test the driver. `Deploy-Desk.ps1` also copies `crucible` into that machine. |

## Why the driver did not move with the application

Only Windows needs a driver. Linux uses the PipeWire module `support.null-audio-sink`.

macOS does not need a silent output, because it can mute each application where it captures it.

## The driver's names

The driver got its current names on 2026-10-01:

| | Before | Now |
|---|---|---|
| The hardware id, the service, the files and the scripts | `ROOT\Ac3ForgeNullSink`, `Ac3ForgeNullSink` | `ROOT\IclForgeNullSink`, `IclForgeNullSink` |
| The .NET namespace of the scripts | `Ac3Forge` | `IclForge` |
| The output and the device | "Speakers (Desktop Atmos)", "Desktop Atmos" | "Speakers (Crucible Silent Output)", "Crucible Silent Output" |
| The provider and the manufacturer in the INF | `ac3forge` | "ICL Forge" |

The old name of the output contained a trademark of Dolby. A new name after the signature by Microsoft would need a new signature and a new installation, so we made the change before that.

Crucible finds the output by its name: `kWindowsSilentDeviceName` in `apps/crucible/engine/src/virtual_device.hpp`. If you change the name, also change the `DeviceDesc` of the INF and the guest scripts.

**Current limits.** The driver has no signature from Microsoft, so it operates only with test signing on and memory integrity off. We tested it only in the virtual machine, and not on a real computer.
