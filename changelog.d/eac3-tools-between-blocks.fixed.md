**E-AC-3 tools that change inside a frame decode correctly.** When a frame turned spectral extension
off and on again, the decoder read a bit that the stream does not have and refused the frame: 16 of
3,745 frames of a Dolby stereo stream at 96 kbit/s, which stopped `forge decode`. A strategy for
coupling or spectral extension that is sent again now keeps the coordinates that the stream uses
again, and a region that moves keeps its band structure. The reader for object metadata has the same
correction.
