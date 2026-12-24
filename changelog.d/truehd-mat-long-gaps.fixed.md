**TrueHD over HDMI keeps a long gap in the timing of the stream.** When a stream has a low peak rate, a
large access unit starts early. The next unit can then start up to 75 ms later. The IEC 61937 packer
closed a gap of 10 ms or more, so the audio after it came to the receiver too early. `forge spdif`,
`forge play`, Hearth, Crucible and the Sendspin sink now keep the gap, as FFmpeg 9.1 does. In the library,
`MatPacker::push` now returns a list of bursts, because a unit after a gap can complete more than one.
