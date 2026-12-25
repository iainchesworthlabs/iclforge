**E-AC-3 streams with enhanced coupling have the correct level.** The decoder left the coupled band
6 dB too quiet, and the encoder made it 6 dB too loud, so a stream that Forge encoded and decoded was
right and every other combination was wrong. A Dolby stream now decodes within 0.4 dB of the same
song coded with standard coupling. Encode a stream made with `cpl+ecpl` again, or it plays with its
coupled band 6 dB too loud. The encoder also no longer clips the shared channel when loud channels are
in phase, which made them up to 9 dB too quiet.
