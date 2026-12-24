**Atmos objects no longer step at frame boundaries.** Audio leaves the object filter bank nine of a
frame's 24 timeslots late, and the decoder mixed those nine with a straight ramp whatever the
stream had asked for. An object with two updates a frame, a sudden move, an entry or an exit could
be mixed wrongly for 12 ms of every 32. Those timeslots now follow the previous frame's own
instructions. Objects with one smooth update a frame, which is what forge's encoder writes, decode
to the same samples as before, apart from the end of the stream's first frame.
