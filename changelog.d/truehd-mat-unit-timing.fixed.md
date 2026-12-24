**TrueHD over HDMI places each access unit by the stream's own timing.** The IEC 61937 packer put
access unit *k* of a burst at a fixed place, 2,560 bytes after the one before. That is right only when
the units are evenly spaced in time, which they are not in a stream near its peak rate or in many
Dolby Atmos streams. Such streams reached the receiver with units early or late, and a unit longer
than 2,560 bytes was refused. `forge spdif`, Hearth, Crucible and the Sendspin sink now give the same
bursts as FFmpeg 9.1, byte for byte, on every stream compared. `forge unspdif` read back 1 of the 128
units in FFmpeg's bursts of an Atmos sample, and reported success; it now reads them all, and a capture
that starts part-way through a unit is read from its first major sync. In the library,
`MatPacker::push` now returns a burst when a later unit reaches its end, which for evenly spaced units
is one unit later than before. `mat_slot_capacity()`, `kMatSlotBytes` and
`MatError::kAccessUnitTooLarge` are gone; `kMatUnitPeriodBytes` takes the place of the second, and
`MatError::kBadSlot` is now `kBadAccessUnit`.
