**The C API configures all of the AC-4 encoder's metadata, substreams and presentations.**
`iclforge_ac4_encoder_config_t` takes loudness values, DRC, the stereo and height downmixes,
dialogue enhancement, several substreams and the presentations made of them.
`iclforge_ac4_encoder_encode_dialogue()` takes a dialogue stem with the programme. The experimental
flags for 9.X.4 and 22.2 layouts, DRC gains, 3.0 substreams, noise fill and the efficient high frame
rate mode are bound too.
