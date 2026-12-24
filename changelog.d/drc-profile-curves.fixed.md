**The AC-3 and E-AC-3 DRC profiles follow their published curves.** Every ratio in a profile was
applied the wrong way round, so a 5:1 boost acted as 1.25:1 and a 20:1 cut as almost no cut at
all: `drc=speech` lifted a passage 19 dB below dialogue by 3 dB instead of 15, and
`film-standard` cut a full-scale passage by 6 dB instead of 20. The cut now stops at 24 dB, or at
15 dB for `music-light`, which cuts at 2:1 all the way there. Only the 2:1 regions were right
before. The curves match ETSI TS 103 190-1 Table 162, and so do the gain words of Dolby's own
encoder on a stepped tone. Streams encoded with a DRC profile carry different `dynrng` words, and
`meta::Profile` has a new `max_cut_db`.
