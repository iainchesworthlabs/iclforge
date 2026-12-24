**The MP4 reader finds the samples of a fragment that does not say where its data starts, and reads
AC-3 from QuickTime files.** A fragment may leave out both the base data offset and the
`default-base-is-moof` flag; its data then starts at its own `moof` box, or where the track fragment
before it ended (ISO/IEC 14496-12 §8.8.7). The reader took it to start at the first byte of the file,
so `forge demux` wrote the right number of wrong bytes and reported success. FFmpeg writes such files
with `-movflags omit_tfhd_offset`. A `trun` box with no data offset now follows on from the one before
it, and each track keeps its own defaults from `trex`. A `.mov` file with AC-3 (a version 1 or 2 sound
description, with `dac3` inside a `wave` box) was refused as malformed and is now read. A `dec3` box
that describes more than one programme no longer has the second one read as the Atmos extension.
