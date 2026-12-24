**`hearth-player` runs on Linux and macOS, takes AC-4 and TrueHD, and renders to more than stereo.**
The network sink with no window was a Windows program that folded AC-3 and E-AC-3 to stereo.
`--layout` now chooses the speakers (a name, a list, or `auto` for the ones the device has), objects
are placed on them, and each speaker's samples go to the device channel that has that speaker. It
follows a server's volume, mute and choice of karaoke vocals, opens a device again that went away, and
prints the words of a song as they are sung (`--lyrics`). Each release has a package of it for Windows,
Linux and macOS, without Qt.
