**Python has the E-AC-3 metadata, the variable bit rate and the output controls.** `eac3.FrameConfig` and `EncoderConfig` now have the mixing and informational metadata and the other settings of C++. The bit rate can be variable or average, and an access unit can have more programmes. `DecoderConfig` has the downmix, the operating modes, concealment, the programme choice and the other fields. The decoded frames give the metadata of the stream. New functions read and change the metadata of a complete AC-3 or E-AC-3 stream.

`eac3.AccessUnitEncoder` and `AtmosEncoder` now accept short frames.
