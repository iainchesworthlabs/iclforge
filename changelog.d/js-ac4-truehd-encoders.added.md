**The JavaScript package has the TrueHD encoder and all of the AC-4 encoder's configuration.**
`TruehdEncoder` in `iclforge-wasm-decoder/truehd` writes integer PCM as a TrueHD stream and throws
a `TruehdEncodeError` for what it refuses. `Ac4Encoder` takes loudness values, DRC, downmix and
dialogue enhancement, several substreams and the presentations made of them, and
`encodeDialogue()` takes a dialogue stem. The AC-4 module is now built for Node as well as the
web, and CI runs its tests against the compiled module.
