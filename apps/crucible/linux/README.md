# apps/crucible/linux: the Linux-only pieces of Crucible

Crucible itself is in [`apps/crucible/`](../), with a directory for each platform ([the platform tree](../../../docs/crucible/design/promotion.md)). This directory has only a test computer. Nothing here is part of the build or the packages.

| Directory | Content |
|---|---|
| [`tray-vm/`](tray-vm/) | A temporary Debian 13 virtual machine, to examine a crash of the tray icon on Linux. Crucible has a workaround for this crash. The Raspberry Pi of the project has only 2 GB of memory, so it cannot run the sanitizers. The structure is the same as in [`apps/crucible/windows/driver-vm/`](../windows/driver-vm/). |
