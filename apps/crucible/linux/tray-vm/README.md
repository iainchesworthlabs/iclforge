# A Linux guest for the Crucible tray crash

Crucible on Linux crashed when it published its tray icon, on nine or ten starts of ten. This virtual machine showed the cause, and it can show it again.

**The cause is an error in Qt.** `QDBusPlatformMenu` does not have a function `createSubMenu()`. If the menu of a tray icon has a submenu, Qt uses an object of the incorrect type. The first request of the panel for the menu then reads incorrect memory.

Thus the tray menu of Crucible has no submenu, and the crash does not occur. Qt still has the error, so do not add a submenu. See [`tray_support.cpp`](../../ui/src/platform/linux/tray_support.cpp), and [the measurements](../../../../docs/crucible/design/promotion.md) (Phase 4).

The crash first occurred on a Raspberry Pi 4B, which does not have sufficient memory for the sanitizers and the debug symbols of Qt. The scripts make a VMware Workstation virtual machine with Debian 13 (trixie). It has Qt 6.8.2, which is the version on the Pi, its debug symbols, `gdb`, `valgrind` and a desktop with a StatusNotifier host. The architecture is x86_64, so the signal is `SIGSEGV` and not `SIGBUS`.

## What you supply

Nothing. `New-TrayTestVm.ps1` downloads the Debian cloud image (305 MB) to `D:\ISOs` one time, and compares it with the `SHA512SUMS` of Debian.

## The scripts

| Script | What it does |
|---|---|
| `New-TrayTestVm.ps1` | It makes the virtual machine in `D:\Virtual Machines\Crucible Tray Test`, and starts it. The machine has 8 vCPU, 16 GB of memory, a 60 GB disk, NAT, and a console on VNC port 5952. |
| `New-SeedIso.ps1` | It writes the cloud-init CD from `seed/` and `guest/`, and the ssh key. With `-Reboot`, it restarts the machine with the new CD. Use this after a change to `guest/provision.sh`. |
| `Wait-TrayTestVm.ps1` | It waits until the installation is complete. It then shows the installed versions and **the process that owns `org.kde.StatusNotifierWatcher`**, and makes the snapshot `clean-install`. |
| `Sync-Source.ps1` | It copies the working tree to `~/src`, with changes that are not in a commit, but without build directories. |
| `Test-Tray.ps1` | It builds `crucible`, starts it ten times and counts the successful starts. `-NestSubmenu` also tests a menu with a submenu. `-Gdb` prints the backtrace of a crash, `-Valgrind` uses memcheck, and `-Asan` builds Crucible with AddressSanitizer. |
| `TrayVmCommon.ps1` | The functions that the other scripts use |
| `guest/provision.sh` | The installation in the machine. `sudo crucible-provision` runs it again. |
| `guest/build-crucible.sh` | The command `crucible-build` in the machine. `--nest-submenu` adds a submenu, `--tray` always turns the tray on, and `--asan` adds the sanitizer. After each build, it restores the source. |
| `guest/run-trials.sh` | The command `crucible-trials` in the machine: a number of starts, the count, and the modes for gdb and valgrind |

Before ssh operates, you can use `apps/crucible/windows/driver-vm/guest_console.py` with `--port 5952`.

## A run

The first command takes 20 to 40 minutes.

```powershell
cd apps\crucible\linux\tray-vm
.\New-TrayTestVm.ps1     # 20-40 min unattended: a desktop, a Qt kit, Qt's debug symbols, vcpkg
```

```powershell
.\Wait-TrayTestVm.ps1    # snapshot when ready, and say what owns the watcher
```

```powershell
.\Sync-Source.ps1 ; .\Test-Tray.ps1 -NestSubmenu
```

## The reproducer

`crucible-build --nest-submenu` adds one `Platform.Menu` to the tray menu in `apps/crucible/ui/assets/qml/Main.qml`, and removes it after the build. Always do ten starts, because one start proves nothing. These are the results of 2026-09-06:

```
=== shipped ===          10 of 10 survived, 0 died
=== nested-submenu ===    0 of 10 survived, 10 died      (SIGSEGV)
```

The usual program started 20 times of 20. valgrind found no incorrect read or write in 180 seconds.

## The precondition

The crash occurs only if a process owns `org.kde.StatusNotifierWatcher`. If there is no such host, a successful start proves nothing. Thus `run-trials.sh` stops if `busctl --user list` does not show a host.

The compositor is **labwc**, as on the Pi. The panel is **waybar**, because the panel of the Pi has no amd64 package. The two panels use the same library for the menu. `agetty` logs the user in, and there is no display manager.

The window can use the two Qt platforms: `QT_QPA_PLATFORM=wayland` (the default of `run-trials.sh`) or `xcb`.

## Things learned the hard way

| Subject | What you must know |
|---|---|
| The ISO format | Cloud-init reads only `vfat` and ISO 9660. In `Build-Iso.ps1`, call `ChooseImageDefaultsForMediaType` before you set the file system, because the call changes it. |
| `ssh-keygen -N '""'` in PowerShell | It sets a password of two quotation marks. `New-SeedIso.ps1` removes it. |
| `vmrun getGuestIPAddress` | It needs VMware Tools, which are not there at first. `Get-TrayVmAddress` reads `vmnetdhcp.leases` instead. |
| `vmware-vdiskmanager` | It cannot read a raw image. Write a `monolithicFlat` descriptor next to `disk.raw`, convert it, and then make the disk larger. |
| cloud-init | It runs one time for each `instance-id`. `New-SeedIso.ps1` changes the id each time. |
| An ssh session | It does not have the display and the session bus of the desktop. The desktop writes them to `~/.crucible-session-env`, and `run-trials.sh` reads the file. |
| `mks.enable3d = "TRUE"` | Without it, labwc stops with "unable to create renderer". |
| `LIBGL_ALWAYS_SOFTWARE=1` | Without it, the window stops with "importing the supplied dmabufs failed". This is a problem of the graphics driver, and not the crash. |
| `--no-install-recommends` | It does not install `xserver-xorg` with a desktop. Also, `apt-get install` stops if one package does not exist, so `install_group` examines each name first. |
| Xfce | It does not operate with this image. `xfconfd` stops, and the panel has no plugins. |
| Line endings | A working tree from Windows has CRLF, and an anchored `sed` then finds nothing. `Sync-Source.ps1` removes the CR. |
| `crucible_lupdate` | It sees only the text of its own platform. Do not run it here, because it deletes the Windows text from the six catalogues ([localisation](../../../../docs/crucible/localisation.md)). |

The user name and the password are `crucible`, and the machine uses only NAT. Do not put important data on it.
