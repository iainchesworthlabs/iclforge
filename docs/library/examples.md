# Example programs

The programs in [`examples/`](https://github.com/iainchesworthlabs/iclforge/tree/main/examples) are in the default build (`ICLFORGE_BUILD_EXAMPLES=ON`). Each is a `ctest` test with the name `example.<name>`. The library pages take their code blocks from these programs, and the "Full program" links go to them.

Some programs are only in a build with these options. All are on by default, except ADM:

| Option | Programs |
|---|---|
| `ICLFORGE_BUILD_ADM` | `read_adm`, `encode_adm`, `encode_iab` |
| `ICLFORGE_BUILD_AC4` | `decode_ac4`, `ac4_content_signature` |
| `ICLFORGE_BUILD_CAPI` | The C programs. The two for TrueHD also need `ICLFORGE_BUILD_TRUEHD`. |

## Encoding

| Example | What it shows | Discussed in |
|---|---|---|
| [`encode_ac3`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/encode_ac3.cpp) | Encode 5.1 PCM from a synthesizer to an AC-3 elementary stream. | [Encoding AC-3](encoding-ac3.md) |
| [`encode_eac3`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/encode_eac3.cpp) | E-AC-3 in its two forms: `FrameEncoder` up to 5.1, and `AccessUnitEncoder` with a bed and dependents for 7.1.4. | [Encoding E-AC-3](encoding-eac3.md) |
| [`metadata`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/metadata.cpp) | A DRC profile, heavy compression, and a dialnorm from a BS.1770 measurement. | [Metadata](metadata.md) |
| [`custom_layout`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/custom_layout.cpp) | A layout that has no `LayoutId`, with `Plan::custom_locations`. | [Channel plans & routing](channel-plans-and-routing.md) |
| [`multi_source_assignment`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/multi_source_assignment.cpp) | Two sources in one stream, with an assignment for each channel. The `src=` and `map=` options of the CLI use this. | [Channel plans & routing](channel-plans-and-routing.md) |

## Decoding & analysis

| Example | What it shows | Discussed in |
|---|---|---|
| [`decode_stream`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/decode_stream.cpp) | Scan an unknown elementary stream, then decode it with the correct decoder. | [Decoding](decoding.md) |
| [`decode_robustness`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/decode_robustness.cpp) | Ignore a damaged frame in the middle of a stream, and continue the decode. | [Decoding](decoding.md) |
| [`decode_ac4`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/decode_ac4.cpp) | Decode an AC-4 stream that arrives in pieces, with the output settings of a television. Then read its presentations and metadata. `ctest` gives it a stream from the repository. | [AC-4 decoding](ac4.md) |
| [`stream_edit`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/stream_edit.cpp) | Find the start of each access unit. Change the metadata without a change to the audio, and cut a stream so that the parts join again byte for byte. | [Decoding](decoding.md) |
| [`level_metering`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/level_metering.cpp) | Decode and measure: the peak and the RMS of each channel, and the energy vector of the speaker ring. | [Muxing & sinks](muxing-and-sinks.md) |
| [`qc_report`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/qc_report.cpp) | Decode, measure BS.1770-4 and Tech 3342, and compare with named delivery limits. | [Metadata](metadata.md) |

## Spatial & Atmos

| Example | What it shows | Discussed in |
|---|---|---|
| [`spatial_objects`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/spatial_objects.cpp) | Pan a mono object that moves on the BS.775 ring, into ordinary 5.1 AC-3. | [Spatial & Atmos objects](spatial-and-atmos.md) |
| [`atmos_objects`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/atmos_objects.cpp) | Objects as Atmos in DD+, on a 5.1 bed that an older decoder can play. | [Spatial & Atmos objects](spatial-and-atmos.md) |
| [`scripted_object_motion`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/scripted_object_motion.cpp) | Objects that follow an `ObjectScene`, with an interpolation for each segment. The program saves the scene as JSON. | [Spatial & Atmos objects](spatial-and-atmos.md) |
| [`osc_object_control`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/osc_object_control.cpp) | Make an OSC 1.0 datagram, parse it, and apply it to an object of a `SceneCursor`, without a socket. | [Spatial & Atmos objects](spatial-and-atmos.md) |
| [`atmos_fallback`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/atmos_fallback.cpp) | The same programme with and without the EMDF container. This shows the choice for the 5.1 fallback. | [Spatial & Atmos objects](spatial-and-atmos.md) |
| [`object_signing`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/object_signing.cpp) | Sign the EMDF container of an Atmos stream with your own key. | [Object signing](signing.md) |
| [`ac4_content_signature`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/ac4_content_signature.cpp) | Read the content signature of an AC-4 stream. With your own key and chain, sign the stream and examine the result against a trust anchor. `ctest` gives it a stream without a signature. | [AC-4 content signing](signing.md#ac-4-content-signing) |
| [`station_broadcast`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/station_broadcast.cpp) | A full Atmos scene of 115 seconds, with flight paths. | [A worked scene: station broadcast](station-broadcast.md) |

## Containers

| Example | What it shows | Discussed in |
|---|---|---|
| [`mux_mkv`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/mux_mkv.cpp) | Put a stream in Matroska. A scan of the bitstream supplies the track header. | [Muxing & sinks](muxing-and-sinks.md) |
| [`mux_mp4`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/mux_mp4.cpp) | Put a stream in MP4. The bitstream supplies the `dec3` and Atmos box. | [Muxing & sinks](muxing-and-sinks.md) |
| [`mux_fmp4`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/mux_fmp4.cpp) | Make CMAF fragments, and HLS and DASH manifests. | [Muxing & sinks](muxing-and-sinks.md) |
| [`mux_ts`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/mux_ts.cpp) | Put a stream in MPEG-2 TS with the correct PMT descriptor. | [Muxing & sinks](muxing-and-sinks.md) |
| [`mux_iamf`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/mux_iamf.cpp) | Write a sequence of IAMF temporal units and put it in ISOBMFF. | [IAMF writing](iamf.md) |
| [`iamf_coded`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/iamf_coded.cpp) | Put FLAC frames in IAMF with `mux_coded()`. Then read them, and make the channels again with `reconstruct_channels()`. | [IAMF writing](iamf.md) |
| [`iamf_objects`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/iamf_objects.cpp) | Write objects in IAMF v2.0 as an ISO-BMFF file, an OBU stream and fragments, and read each of them. | [IAMF writing](iamf.md) |

## File I/O, ADM & IAB

| Example | What it shows | Discussed in |
|---|---|---|
| [`wav_roundtrip`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/wav_roundtrip.cpp) | Read a WAV file, encode it, decode it and write a WAV file, with the change of channel sequence in the two directions. | [File I/O](file-io.md) |
| [`read_adm`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/read_adm.cpp) | Open an ADM BW64 file and show its graph. It needs `-DICLFORGE_BUILD_ADM=ON`. | [ADM / BW64 reading](adm.md) |
| [`encode_adm`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/encode_adm.cpp) | From an ADM BWF master to a DD+ JOC elementary stream: `parse_bw64`, `adm::build`, then `AtmosEncoder`. It needs `-DICLFORGE_BUILD_ADM=ON`. | [ADM → Atmos bridging](adm-bridge.md) |
| [`read_iab`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/read_iab.cpp) | Parse an IAB stream and show its frames and elements. | [IAB reading](iab.md) |
| [`encode_iab`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/encode_iab.cpp) | Map an IAB master with `adm::build_iab`, and encode it as DD+ JOC. It needs `-DICLFORGE_BUILD_ADM=ON`. | [ADM → Atmos bridging](adm-bridge.md#bridging-iab) |

## C API

| Example | What it shows | Discussed in |
|---|---|---|
| [`capi_encode_decode`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/capi_encode_decode.c) | Encode and decode AC-3 with `iclforge_c/iclforge.h`. The program is in C, and thus the build shows that a C program can use the header. | [C API](c-api.md) |
| [`capi_encode_eac3`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/capi_encode_eac3.c) | Encode a 5.1.2 E-AC-3 access unit (a bed and one dependent substream) with the C API, and decode it. | [C API](c-api.md) |
| [`capi_decode_truehd`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/capi_decode_truehd.c) | Decode a TrueHD or MLP stream to raw 24-bit PCM with the C API. | [C API](c-api.md#truehd-and-mlp) |
| [`capi_encode_truehd`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/capi_encode_truehd.c) | Encode a stereo tone as TrueHD with the C API, and decode it. The codec is lossless, and thus each sample must be the same. | [C API](c-api.md#truehd-and-mlp) |

## Python

These programs are not in the build or in `ctest`. Run them directly, for example `python examples/python/encode_decode_roundtrip.py`. [Python bindings](python-api.md) describes the package.

| Example | What it shows | Discussed in |
|---|---|---|
| [`encode_decode_roundtrip.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/python/encode_decode_roundtrip.py) | The 5.1 encode of `encode_ac3.cpp`, and its decode, with the `iclforge` package. | [Python bindings](python-api.md) |
| [`encode_eac3.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/python/encode_eac3.py) | 7.1 E-AC-3 with `ac3.eac3.access_unit_config_for_layout`. You name the layout, and do not need a channel map. | [Python bindings](python-api.md) |
| [`trace_export.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/python/trace_export.py) | Decode frames, and write the trace of the implementation as CSV and JSON Lines. | [Python bindings](python-api.md#research-trace-export) |
