**The Rust crate has the TrueHD encoder and all of the AC-4 encoder's configuration.**
`iclforge::truehd::Encoder` writes integer PCM as a TrueHD stream; its errors are
`Error::TruehdEncode`. `iclforge::ac4::EncoderConfig` takes loudness values, DRC, downmix and
dialogue enhancement, several substreams and the presentations made of them, and
`Encoder::encode_dialogue()` takes a dialogue stem.
