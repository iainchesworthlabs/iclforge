# iclforge::truehd

This library has a lossless decoder and an encoder for Dolby TrueHD and MLP. It follows the *Dolby TrueHD (MLP) Reference Specification* v3.9 ("TH spec"). We compared it with the streams and the decoder of FFmpeg.

[ERRATA.md](ERRATA.md) lists the open questions, and each place where the specification and the streams do not agree. [TrueHD and MLP](../../docs/library/truehd.md) is the guide for users of the library.

The library links only `iclforge::base`. The option is `ICLFORGE_BUILD_TRUEHD` (on by default).

## Layout

| Directory | File | Content |
|---|---|---|
| `include/iclforge/truehd/core/` | `format.hpp` | Constants, sample rates and channel names |
| | `error.hpp` | `ErrorKind`, `Error` |
| | `crc.hpp` | The four check values |
| | `syntax.hpp` | A reader and a writer for the restart header, the block header, the filters, the matrices and the Huffman codes |
| `include/iclforge/truehd/io/` | `major_sync.hpp` | The major sync |
| | `access_unit.hpp` | It reads a unit, and writes its header and directory. |
| | `elementary.hpp` | `probe_stream`, `ElementaryReader` |
| | `scan.hpp` | `scan_stream`: the length, the timing and the restart points for a seek |
| | `evolution.hpp` | The evolution frame of the extra data (provisional) |
| `include/iclforge/truehd/decoder/` | `decoder.hpp` | `Decoder`, `DecoderConfig`, `DecodedAccessUnit`, `DecoderCounters` |
| `include/iclforge/truehd/encoder/` | `encoder.hpp` | `Encoder`, `EncoderConfig`, `EncodedAccessUnit`, `EncoderStats`, `DownmixMode` |
| `src/` | | The same directories. `core/huffman.hpp` has the codebooks. |
| `tests/` | | The Catch2 tests and `iclforge-truehd-encode-tool` |
| `fuzz/` | | The fuzzers `fuzz_truehd_parse`, `fuzz_truehd_decode`, `fuzz_truehd_encode` and `fuzz_differential_truehd_decode`, with a mutator that corrects the check values |

## Decoding

```cpp
#include "iclforge/truehd/decoder/decoder.hpp"
#include "iclforge/truehd/io/elementary.hpp"

iclforge::truehd::ElementaryReader reader(stream_bytes);
iclforge::truehd::Decoder decoder;
while (const auto unit = reader.next()) {
    auto result = decoder.decode(*unit);          // std::expected<std::optional<DecodedAccessUnit>, Error>
    if (result && *result) {
        // (*result)->pcm: samples x channels, interleaved, 24-bit values in int32
    }
}
```

`decode()` returns no samples and no error for a unit before the first major sync, or before the first restart header of a substream. If a check fails, `Strictness::kStrict` returns an error, and `kLenient` counts it. The checks are the check nibble, the CRC, the parity byte and the lossless check.

The decoder reads substreams 0 to 2 (up to 8 channels) and the 16-channel substream 3. The encoders of FFmpeg write no 7.1 and no substream 3. The decoder of FFmpeg reads the 7.1 streams of our encoder, but it refuses substream 3. The open-source `truehdd` decoder reads the default layout of substream 3 (ERRATA.md, entry 104).

## Encoding

```cpp
#include "iclforge/truehd/encoder/encoder.hpp"

iclforge::truehd::EncoderConfig config;      // 48 kHz, 2 channels, 24 bits by default
config.channels = 6;
auto encoder = iclforge::truehd::Encoder::create(config);   // std::expected<Encoder, EncodeError>
auto units = encoder->encode(interleaved_pcm);                // the access units that are complete
auto tail = encoder->flush();                                  // pads and ends the stream
```

The encoder keeps one restart interval of input before it writes it. With `verify`, the decoder reads each unit back. `Encoder::refusal_reason()` tells you which rule a configuration does not obey. See [Encoding](../../docs/library/truehd.md#encoding).

### Atmos

`AtmosConfig::object_channels` (1 to 16), in `EncoderConfig::atmos`, adds a fourth substream with object channels after the 7.1 bed. `encode()` then takes `channels` + `object_channels` values for each frame. The bed is byte-identical to the 7.1 stream, so FFmpeg can decode it. `Presentation::kAll` decodes the object channels.

The library does not read or write the object metadata, because it links only `iclforge::base`. `forge` does this with `iclforge::objects` (`forge truehd-atmos`, `forge decode`). This is provisional: see entries 60 to 64 of ERRATA.md.

`AtmosConfig::object_layout = ObjectLayout::kBedMatrices` writes substream 3 with the structure of commercial discs (ERRATA.md, entry 70). It codes only the channels from 8 up. Matrices then calculate all the `object_channels` (9 to 16) from the bed and these channels. The encoder makes the 7.1 bed from the objects, so `encode()` takes only the objects. They cannot move in a restart interval, and there are no downmix presentations.

## Checks

| Test | What it examines |
|---|---|
| `iclforge-truehd-tests`, own streams | The writers and the decoder of the library |
| `iclforge-truehd-tests`, `testdata/truehd/` | The SHA-256 of streams from FFmpeg (`tools/generators/gen_truehd_ffmpeg.py`), compared with the strict decode of FFmpeg |
| `testdata/truehd/handbuilt/` (`tools/references/truehd_writer.py`) | 33 streams with functions that FFmpeg does not write, compared with their source signal. Our decoder and `tools/references/truehd_syntax.py` read them. |
| `tools/checks/verify_truehd_interop.py --handbuilt` | FFmpeg returns the source signal of 19 of these streams, and the bed of four more. The manifest tells you what it does with the other ten. |
| `tools/checks/verify_truehd_encode_interop.py --encoder <iclforge-truehd-encode-tool>` | It encodes 54 cases. The strict decode of FFmpeg must agree with the source. |
| `tools/ci/fuzz_truehd_encoder_space.py` | The same, for random configurations and difficult PCM. `--replay <seed>` runs a case again. |

The hand-built streams have these functions:

- An IIR filter, LSB bypass, the noise generators 0 and 1, and a negative output shift
- Some matrices with a different `ch_assign`, also with a change at each restart
- 16-bit MLP words, the block data check, the terminators and the end-of-stream marker
- The extra data and the DRC word of the directory
- The 16-channel substream, and a 12-channel substream 3 with object metadata (`hb_atmos_objects`)

Nothing outside this project examines the structure of the extra data, the DRC values, the block data CRC and the terminators.
