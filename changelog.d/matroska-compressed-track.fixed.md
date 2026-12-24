**A Matroska track with compressed frames is refused, and no longer read as if it were not
compressed.** Matroska can compress a track's frames with zlib or leave out the bytes that every frame
begins with (header stripping). The reader does neither in reverse, but it handed the frames back as
they were, without their sync words, and `forge demux` reported success. It now stops with the new
`DemuxError::kCompressedTrack`. The message says how to write the file again without compression
(`mkvmerge --compression -1:none`).
