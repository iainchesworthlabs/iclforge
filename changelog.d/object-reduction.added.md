**Masters with more than 15 beds and objects encode.** `forge atmos-adm`, `atmos-iab` and
`truehd-atmos` refused an ADM or IAB master with more bed channels and objects than the stream
carries. They now mix the sources that are nearest each other into shared objects, and a warning says
how many there were and how far they moved. With `codec=ac4`, up to 64 objects go through as they are,
where 15 was the limit. In the library, `iclforge/objects/reduce.hpp` has `reduce_objects()`, and
`iclforge::adm::build()` and `build_iab()` take a `max_objects`.
