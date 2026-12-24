**Stereo E-AC-3 with spectral extension keeps its left and right levels.** The decoder made the
extension band from the sum and difference signals of a rematrixed block instead of from left and
right, so the top of the band came out at the wrong level: the right channel of a Dolby stereo stream at
96 kbit/s was 8.6 dB below FFmpeg's decode from 10 to 13.5 kHz and is now within 0.8 dB of it. The
encoder measured its levels from the same signals, so its own streams were wrong in other decoders.
Re-encode a stereo stream made with `spx`, `all` or `auto` to correct it.
