**A mono TrueHD stream whose second substream codes no channel now decodes.** Its restart header has `min_chan` one above `max_chan`, which the
decoder refused ("restart header channel range"), so nothing of the stream was decoded. FFmpeg's FATE sample `ticket-1726-monocut.thd` now
decodes to FFmpeg's samples, bit for bit.
