**E-AC-3 channels coded with the adaptive hybrid transform are dithered.** A frequency that was
sent no bits stayed silent in these channels whatever the stream asked for, which hollowed out the
top of the band at low rates. The decoder now fills it as it does in every other channel, and the
encoder decides for these channels whether to ask for it.
