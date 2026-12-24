**MPEG-TS output has presentation times a decoder can meet.** Each access unit had the same time for
its arrival (PCR) and for its presentation (PTS), so a receiver that follows the clock was asked to
play audio it had received one packet of. The PTS is now one access unit later. PAT and PMT repeat
at least every 100 ms instead of every 20 access units, which was 640 ms at 48 kHz and over the
500 ms that ETSI TR 101 290 allows. `MuxOptions::psi_repeat_every_au` still sets a fixed period, and
0, now the default, is the 100 ms one.
