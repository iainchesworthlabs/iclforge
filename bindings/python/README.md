# ICL Forge

These are the Python bindings of [ICL Forge](https://github.com/iainchesworthlabs/iclforge), an encoder and decoder in C++23. We wrote it only from the public standards.

| Module | Content |
|---|---|
| `iclforge` | An encoder and a decoder for AC-3 and E-AC-3 (Dolby Digital and Dolby Digital Plus), with Atmos objects (OAMD and JOC) |
| `iclforge.ac4` | An encoder and a decoder for AC-4 (ETSI TS 103 190), with objects |
| `iclforge.truehd` | A lossless decoder for TrueHD and MLP, with the length, the timing and the seek points of a stream |

The bindings do not have the TrueHD encoder. Use the [C API](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/c-api.md#truehd-and-mlp) or `forge`.

```bash
pip install iclforge      # or, from a checkout of the repository: pip install ./bindings/python
```

The first release with this name is 0.11.0b1. The older versions 0.9.0b1 and 0.10.0b1 have the name `ac3forge` for the project and the module, and no AC-4.

```python
import numpy as np
import iclforge as ac3

encoder = ac3.FrameEncoder(ac3.EncoderConfig(acmod=ac3.Acmod.k2_0, bitrate_kbps=192))
tone = 0.2 * np.sin(2 * np.pi * 440 * np.arange(ac3.SAMPLES_PER_FRAME) / 48000).astype(np.float32)
frame = encoder.encode_frame([tone, tone])

decoder = ac3.FrameDecoder()
decoded = decoder.decode_frame(frame)
print(decoded.channels[0].shape)  # (1536,)
```

PyPI has wheels for Python 3.10 to 3.14 on Windows x64, macOS (Apple Silicon and Intel) and Linux (x86_64 and aarch64). They include all three modules. On a different platform, install from a checkout.

See the [Python API](https://iainchesworthlabs.github.io/iclforge/library/python-api/) for all the functions, and the [README of the project](https://github.com/iainchesworthlabs/iclforge) for the codecs. The licence is GPL-3.0-or-later ([LICENSE](https://github.com/iainchesworthlabs/iclforge/blob/main/LICENSE)).
