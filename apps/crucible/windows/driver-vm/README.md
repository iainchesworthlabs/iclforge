# A throwaway guest for the null-sink driver

A test-signed kernel driver needs test signing on and memory integrity off. An error in it can also stop the computer. Thus do not install it on your own computer. These scripts make a VMware Workstation virtual machine with Windows 11 in the correct state, and a snapshot to go back to.

## What you supply

Download a Windows 11 x64 ISO from Microsoft (multi-edition, English) and save it in `D:\ISOs`. The scripts install Windows 11 Pro with a generic key and do not activate it.

## The scripts

| Script | What it does |
|---|---|
| `New-DriverTestVm.ps1 -WindowsIso <iso>` | It makes the virtual machine in `D:\Virtual Machines\Atmos Driver Test`, and starts it. The machine has 4 vCPU, 8 GB of memory, a 64 GB disk and NAT. It has no Secure Boot and no TPM. Its console is on VNC port 5951. |
| `New-NoPromptIso.ps1 -WindowsIso <iso>` | It makes a copy of the ISO, `<stem>-noprompt.iso`, that starts without a key press. `New-DriverTestVm.ps1` calls it. |
| `Wait-DriverTestVm.ps1` | It waits until the installation is complete, and makes the snapshot `clean-install`. |
| `Test-Driver.ps1` | It restores the snapshot, copies the driver package and the scripts, runs `install.ps1`, and shows the result. `-NoRevert` does not restore the snapshot. `-ReportOnly` shows only the result. |
| `Verify-Driver.ps1` | It restores the snapshot, turns on Driver Verifier and the KMDF verifier, installs the driver and uses it. It then shows the result. See [Analysis and verification](../driver/README.md#analysis-and-verification) for its options. |
| `Deploy-Desk.ps1 -BuildDir <dir>` | It copies Crucible, Qt and the VC++ runtime into the machine, and starts the window. Run it after `Test-Driver.ps1`. The table below has its options. |
| `Build-Iso.ps1` | It writes an ISO from a directory. The other scripts use it. |
| `guest_console.py` | It makes screenshots (`shot out.png`), presses keys (`key space`, `combo Super_L+r`) and types text (`type text`) through VNC. Use it before VMware Tools operate. It needs Pillow. |
| `guest/Set-DefaultToNullSink.ps1` | In the machine, it makes "Speakers (Crucible Silent Output)" the default output. `-TryFormat <rate>` asks for a different sample rate instead. |

`Test-Driver.ps1` shows these results:

- The state of test signing and memory integrity (HVCI)
- The MEDIA devices, the audio outputs and the driver service
- The step that failed (`LastFailedStep` and `LastFailedStatus`), if the driver did not start
- The crashes, the minidumps and the end of `setupapi.dev.log`

`Deploy-Desk.ps1` has these options:

| Option | Effect |
|---|---|
| `-Shot out.png -Page output` | A screenshot of one page |
| `-ExtraPages room,output,settings,room3d -ShotDir <dir>` | Screenshots of more pages |
| `-KeyFile <path>` | It copies a signing key into the machine, so the screenshots show the Atmos mode. |
| `-Place 'Name=x,y,z'` | It puts an application at a position before the screenshot. You can use it more than one time. |

To show the correct output in the window, first run `guest\Set-DefaultToNullSink.ps1`.

`autounattend.xml` installs Windows without the TPM, Secure Boot and RAM checks. It makes the administrator `atmos` (password `atmos`), who logs in automatically. It also turns test signing on, turns memory integrity off, and installs VMware Tools.

## A run

```powershell
cd apps\crucible\windows\driver-vm
.\New-DriverTestVm.ps1 -WindowsIso D:\ISOs\Win11_25H2_English_x64_v2.iso # 15-30 min unattended
.\Wait-DriverTestVm.ps1                                                  # snapshot when ready
.\Test-Driver.ps1                                                        # install and report
```

After a change to the driver, build the package and run `Test-Driver.ps1` again. `install.ps1` needs only Windows. It makes the device with SetupAPI (`NullSinkDevice.ps1`), and not with `devcon`.

**The recorded results.** The machine had Windows 11 Pro 25H2 (build 26200):

| Date | Driver | Result |
|---|---|---|
| 2026-09-04 | The ACX driver, with its first names | The installation, the default output and playback operated. Driver Verifier found one error, with two `0xD1` crashes, and the driver now has the correction. The full test then passed, with 132 of 132 allocations correct. |
| 2026-10-01 | `IclForgeNullSink`, built with the EWDK (kit 10.0.28000) | All the tests passed, and Crucible found the output by its new name. The full verification passed two times (454 s and 482 s), without a crash. A request for 44.1 kHz got `AUDCLNT_E_UNSUPPORTED_FORMAT`, as necessary. |

A run between these two on 2026-10-01 stopped with a `0x124` crash. The cause was the disk of the host, which needed 14.5 s for a write, and not the driver. The KASAN results are in [the driver page](../../../../docs/platforms/windows-driver-acx.md).

**What you must know.** The scripts already obey these points:

- A VMX file that you write yourself needs the PCIe root-port bridges. Do not set `bios.bootOrder`.
- The Tools ISO of Workstation 26 has `setup.exe`, and not `setup64.exe`.
- The VNC server uses the US keyboard.
- `vmrun` shows "installed" when Tools are in operation. `runScriptInGuest` needs an empty interpreter, `'""'` in PowerShell.
- In the machine, use `certutil`. `Import-Certificate` does not have sufficient permission.
- After you restore the snapshot, Windows installs its updates during the first two restarts. A command at that time returns no output and no error. `Verify-Driver.ps1` waits for the end of the updates.
- After a `0x124` crash, first look in `vmware.log` for `nvme0:0: Command WRITE(10) took ...`. If it is there, the disk of the host was too slow.

The password is not a secret, and the machine uses only NAT. Do not put important data on it.
