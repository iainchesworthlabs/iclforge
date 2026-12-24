**The encoder writes MLP, the lossless format of DVD-Audio.** `forge truehd-encode in.wav out.mlp` encodes
1 to 6 channels of 16, 20 or 24 bit PCM at 44.1 to 192 kHz, in one substream. In the C++ library, set
`EncoderConfig::kind` to `kMlp`. The strict decode of FFmpeg gives back each sample of the source. MLP has no
end-of-stream marker, so zero samples fill the last access unit (40 samples at 48 kHz). The
C API, the bindings and the GUI do not write MLP.
