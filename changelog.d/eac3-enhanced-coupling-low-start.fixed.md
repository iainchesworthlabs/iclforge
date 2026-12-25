**E-AC-3 streams whose enhanced coupling starts at a low frequency decode in full.** The bit
allocation did not apply the low-frequency compensation to a coupling channel that starts below bin
22, or stopped it one band late in the channels under it. The decoder then lost its position in the
frame. On a Dolby stereo stream at 88 kbit/s, more than half of the frames were wrong or refused.
