# Header map

This page shows the headers that a program usually includes, and their contents. The second part of the path is the library. For example, `iclforge/render/layout.hpp` is in `libs/render/include/` and is part of `iclforge::render`. `iclforge_c/iclforge.h` is the C API.

The page does not have all the headers of `libs/*/include/`. The package also installs headers with only tables (`iclforge/ac3/core/aht_tables.hpp`), basic functions (`iclforge/ac3/core/crc16.hpp`, `iclforge/dsp/fft.hpp`) and some internal parts. [API stability](api-stability.md) tells you which headers will be stable from `v1.0.0`.

## Base: `iclforge::base`

Some of these types also have a name in `iclforge::ac3`. They are the same types.

| Header | Contents |
|---|---|
| `iclforge/base/bitreader.hpp`, `bitwriter.hpp` | Bit input and output, with the most significant bit first |
| `iclforge/base/layout.hpp` | The names of the speaker positions, as in TS 103 420 and A/52 Table E2.5: `Location`, `Layout`, `kMaxChannels`, `name`. `iclforge::ac3::eac3::chanmap` has the same types. |
| `iclforge/base/boxed_optional.hpp` | `BoxedOptional`: an optional value on the heap, for the experimental parts of a configuration |
| `iclforge/base/speaker.hpp` | `Speaker`: the speaker names of TS 103 190, which AC-4 uses |
| `iclforge/base/downmix_target.hpp` | `DownmixTarget`: the §7.8 downmix of the output stage (`kAsCoded`, `kLoRo`, `kLtRt`, `kMono`) |
| `iclforge/base/dynamic_range.hpp` | The dynamic range that a listener selects, without a codec. `decoder/dynamic_range.hpp` of AC-3 and AC-4 apply it. |
| `iclforge/base/karaoke.hpp` | What a listener selects for a karaoke stream: `KaraokeReproduction` (off, aware, capable), `KaraokeVocals` (none, V1, V2, both) and `karaoke_gain_from_db`. `OutputConfig` takes these. |
| `iclforge/base/wav.hpp` | WAV files. It reads 8 to 32-bit PCM, 32 and 64-bit float, `WAVE_FORMAT_EXTENSIBLE`, RF64 and BW64. It writes float32 and raw PCM16. It operates on full files and on streams ([File I/O](file-io.md)). |
| `iclforge/base/levels.hpp` | `LevelMeter` (peak and RMS) and `energy_vector` (the Gerzon energy vector) |
| `iclforge/base/loudness.hpp` | `LoudnessMeter`: BS.1770 loudness, EBU Tech 3342 loudness range and true peak, for a list of speakers or weights |
| `iclforge/base/executor.hpp` | `Executor`: a decoder uses it to divide the work of a frame between threads |
| `iclforge/base/version.hpp` | The version of the package: `version_string`, `version_full`, `version_details()` and the `git_*` data. `iclforge/ac3/version.hpp` has the same names in `iclforge::ac3`. |
| `iclforge/base/crypto/signing_key.hpp` | `SigningKey`, `load_signing_key`, `decode_signing_key`: your key, which the program loads when it runs and sets to zero at the end. `sha256.hpp` and `hmac_sha256.hpp` have the hash and the MAC. |
| `iclforge/base/crypto/decryption_keys.hpp` | `DecryptionKeys`, `load_decryption_keys`, `parse_decryption_keys`: your keys for protected files, which the container readers take ([Protected files](../concepts/protected-files.md)). `aes.hpp` has AES-128 with the counter and CBC modes. |
| `iclforge/base/crypto/content_signature.hpp`, `credentials.hpp`, `ecdsa_p256.hpp`, `x509.hpp`, `chain.hpp`, `thrift_binary.hpp`, `der.hpp`, `pem.hpp`, `sha1.hpp` | The parts of a content signature (`pace-ccjf1`) that do not know the codec: ECDSA P-256 with RFC 6979, X.509 chains, Thrift binary, DER and PEM. The functions are `sign_content_digest` and `verify_content_signature`. You supply the key and the chain ([AC-4 content signing](signing.md#ac-4-content-signing)). |

## Signal processing: `iclforge::dsp`

| Header | Contents |
|---|---|
| `iclforge/dsp/qmf.hpp` | `QmfAnalysis`, `QmfSynthesis`, `qmf_prototype`: the complex QMF with 64 bands of TS 103 420 §7.1. JOC uses it by default (`oba::joc::Domain::kQmf`). |
| `iclforge/dsp/biquad.hpp` | `Biquad` and `LfeLowpass`, the Butterworth filter of order 4 for a full-bandwidth channel that you assign to the LFE |
| `iclforge/dsp/resampler.hpp` | `iclforge::dsp::resample` and `resample_planar`: the offline sample-rate converter. It converts a second source to the rate of the first. |
| `iclforge/dsp/stream_resampler.hpp` | The same converter, for audio that arrives in blocks |
| `iclforge/dsp/spectrum.hpp` | A third-octave spectrum with 31 bands, for a meter. It is not installed. |

## Objects: `iclforge::objects`

| Header | Contents |
|---|---|
| `iclforge/objects/placement.hpp` | `ObjectPlacement`: one object in one frame (position, gain, LFE send, extent, snap and zones). `AtmosEncoder::encode_frame` takes one for each object. |
| `iclforge/objects/motion.hpp` | `Keyframe`, `KeyframePath`, `OrbitPath`, `ObjectPath`, `evaluate_placements`: makes the placements from keyframes or an orbit. `forge atmos` and the `atmos` mode of `live` use it. |
| `iclforge/objects/reduce.hpp` | `reduce_objects`, `ReduceOptions`, `ReducedObjects`: mixes the bed channels and objects of a large master into the number that a stream carries. |
| `iclforge/objects/scene.hpp` | `ObjectScene`, `SceneObject`, `AutomationPoint`, `SceneCursor`: objects with names, automation and interpolation. A scene can be JSON (`to_json`, `scene_from_json`) or keyframe text. `SceneCursor` takes live changes. `forge atmos-path`, `atmos-encode` and the GUI use it. |
| `iclforge/objects/scene_osc.hpp` | `parse_osc_packet`, `parse_osc_packet_into`, `apply`: reads OSC 1.0 datagrams and applies them to a `SceneCursor`. It has no socket. `forge live positions=osc:<port>` and the live room of the GUI use it. |
| `iclforge/objects/oamd.hpp` | The Object Audio Metadata payload |
| `iclforge/objects/emdf.hpp` | The EMDF container of TS 102 366 Annex H |
| `iclforge/objects/joc_domain.hpp` | `oba::joc::Domain` (`kMdctBand` or `kQmf`) and `reconstruction_delay`: the domain of the JOC reconstruction and its delay |

## Rendering: `iclforge::render`

| Header | Contents |
|---|---|
| `iclforge/render/layout.hpp`, `render.hpp` | `OutputLayout`: the speakers of a player, by name (`7.1.4`) or as a list (`L,R,C,LFE,Ls,Rs`, with angles, `:small` and heights). `LayoutRenderer` changes a decoded `PcmBlock` into one block for each speaker. It pans the channels and the objects, delays the LFE to agree with them, and sends the bass of small speakers to the LFE. The ESP32 player uses it. |
| `iclforge/render/spatial.hpp` | `BedRenderer`, `pan_azimuth`, `pan_room` and `pan_constrained`: the panner, with the channel lock, zones and extent of TS 103 420 §5.2 |
| `iclforge/render/pcm_block.hpp` | `PcmBlock` and `BlockSink`: one block of decoded PCM, and the function that receives it. `iclforge::ac3` has the same types. |
| `iclforge/render/routing.hpp`, `trim_delay.hpp`, `identify.hpp`, `float_biquad.hpp` | The outputs after the renderer. `Routing` is the patch to the outputs, and `TrimDelay` sets a trim and a delay for each. `IdentifyTone` plays pink noise on one output. `FloatBiquad` is a filter. |
| `iclforge/render/speaker_trim.hpp`, `output_trim.hpp` | The level and the distance that a listener sets for each speaker, and how they become the trims of the outputs |

## AC-3 and E-AC-3: `iclforge::ac3`

**Core**

| Header | Contents |
|---|---|
| `iclforge/ac3/core/types.hpp` | `SampleRate`, `Acmod`, `ExpStrategy` and the constants of a frame. Almost all other headers include it. |
| `iclforge/ac3/core/tables.hpp` | Table 5.18: the bit rates (`kBitratesKbps`, `clamp_to_legal_ac3_bitrate`) and the frame sizes (`frame_size_bytes`) |
| `iclforge/ac3/core/eac3_tables.hpp` | Annex E: `StreamType` and the namespace `chanmap`. `chanmap::ChannelPlan` is a bed and its dependent channel maps, and `chanmap::allocate(locations)` makes one from a set of Table E2.5 locations. |
| `iclforge/ac3/core/mdct.hpp`, `window.hpp` | The MDCT with 512 points, and the KBD window |
| `iclforge/ac3/core/bitalloc.hpp`, `exponents.hpp`, `mantissas.hpp` | The bit allocation of §7.2, and the codes of §7.1 and §7.3, for the encoder and the decoder |
| `iclforge/ac3/core/coupling.hpp`, `eac3_tools.hpp` | Coupling, spectral extension and AHT, for the encoder and the decoder |
| `iclforge/ac3/latency.hpp` | `LatencyBudget`, `latency_ms`: the delay from encode to decode, in samples. `FrameEncoder::latency()`, `eac3::eac3_latency()` and `latency_samples()` of the decoders give it. |

**Encoder**

| Header | Contents |
|---|---|
| `iclforge/ac3/encoder/encoder.hpp` | `EncoderConfig`, `FrameEncoder` |
| `iclforge/ac3/encoder/eac3_frame.hpp` | `FrameConfig`, `FrameEncoder`, `AccessUnitConfig`, `AccessUnitEncoder`, `AccessUnit` |
| `iclforge/ac3/encoder/silent_frame.hpp` | `FrameError`, and silent frames |
| `iclforge/ac3/encoder/transient.hpp` | `TransientDetector` (`double`) and `BasicTransientDetector<Scalar>`: the method of §8.2.2, which sets `blksw`. There is no configuration field for block switching. |
| `iclforge/ac3/encoder/plan.hpp` | `Plan`, `Codec`, `LayoutId`, `Tools`, `Metadata`, `Routing`: the layouts, the names of the tools, the metadata defaults and the routing. Forge and Forge GUI use the same ones. For a set of channels without a `LayoutId`, use `Plan::custom_locations` ([Channel plans & routing](channel-plans-and-routing.md)). |
| `iclforge/ac3/encoder/assignment.hpp` | `Assignment`, `Destination`, `SourceShape`, `parse_assignment`, `format_assignment`, `derive_codec`: the destination of each channel, for more than one source. The `src=` and `map=` options and the GUI use it. |
| `iclforge/ac3/oba/atmos.hpp`, `joc.hpp` | The Atmos encoder and JOC |

**Decoder**

| Header | Contents |
|---|---|
| `iclforge/ac3/decoder/decoder.hpp` | `FrameDecoder`, `Eac3Decoder`, `split_frames`, `split_access_units`, `stream_bsid` |
| `iclforge/ac3/decoder/output.hpp` | `OutputConfig`, `OutputStage`, `OperatingMode`, `MixLevels`: the output stage of §7.8, for `DecoderConfig::output`. It has the dialnorm, the downmix and the two operating modes of §7.7 ([Decoding](decoding.md)). |
| `iclforge/ac3/decoder/associated_service.hpp` | Mixes a main programme with an associated service after the decode (§E3.10) |
| `iclforge/ac3/decoder/diagnostics.hpp` | `DiagnosticEvent`, `Diagnostic`, `DiagnosticSink`: the function that the decoder calls for an incorrect CRC, or for an EMDF payload that it ignores. The decode continues. |
| `iclforge/ac3/decoder/syntax_trace.hpp` | `FrameSyntax`, `BlockSyntax`: the coding tools of each block, and the exponent strategies (`DecoderConfig::syntax`) |
| `iclforge/ac3/decoder/transient_prenoise.hpp` | `apply_transient_prenoise`: the pre-echo correction of §3.7.2. [Decoding](decoding.md) describes its effect on the buffers. |
| `iclforge/ac3/decoder/serving.hpp` | `serve`, `Serving`, `ObjectsPolicy`, `configure_decoder`: selects the downmix or the renderer for a layout, and puts this into a `DecoderConfig`. Its names are in `iclforge::render`. |

**Streams and metadata**

| Header | Contents |
|---|---|
| `iclforge/ac3/io/elementary.hpp` | `scan`, `ScannedStream`, and the time of each access unit (`access_unit_timing`, `access_unit_at_seconds`) |
| `iclforge/ac3/io/stream_accumulator.hpp` | `AccessUnitAccumulator`: finds the access units in a stream that arrives in pieces. It uses your buffer and does not allocate ([Decoding](decoding.md#a-stream-that-arrives-in-pieces-iclforgeac3ioaccessunitaccumulator)). |
| `iclforge/ac3/io/metadata_edit.hpp` | `edit_frame_metadata`, `edit_stream_metadata`: change `dialnorm`, `compr`, `bsmod` and `dsurmod` without a new encode, with correct CRCs. The `insert_` functions add a missing field. An E-AC-3 frame then becomes longer, and an AC-3 frame uses its padding or moves to the next bit rate. |
| `iclforge/ac3/io/probe.hpp` | `probe`, `Prober`, `ProbeReport`, `AccessUnitReader`: a description of a stream. `forge probe` uses it. |
| `iclforge/ac3/io/object_strip.hpp` | `strip_objects`: removes the objects from a DD+ JOC stream. It reads each E-AC-3 frame that the decoder can read, and copies an AC-3 core. The bed that stays decodes to the same samples ([Spatial & Atmos objects](spatial-and-atmos.md)). |
| `iclforge/ac3/io/dec3.hpp` | `build_codec_config_box`: the `dac3` or `dec3` box for MP4 (TS 102 366 Annex F), with the Atmos extension |
| `iclforge/ac3/io/wav.hpp` | `ac3_layout_for`, `wav_channel_order`: the channel sequence of WAV and of Table 5.8 |
| `iclforge/ac3/meta/bsi.hpp`, `drc.hpp`, `loudness.hpp`, `mixing.hpp`, `qc.hpp` | The metadata: `dynrng`, `compr`, BS.1770, the downmix levels, the informational fields, the syntax of Annex D, and the named delivery limits for QC |
| `iclforge/ac3/analysis/levels.hpp` | The level meter for an `acmod`, with the channel names and directions of Table 5.8 |
| `iclforge/ac3/signing/emdf_atmos_signer.hpp` | The EMDF signer: `sign_atmos_stream`, `verify_atmos_stream`, `gate_atmos_stream` and `has_authenticity_tag`, with the same functions for one frame and for more than one key. The gate keeps the objects only if the tag is correct. No encoder or decoder calls these functions. |

**Measurements and tests**

| Header | Contents |
|---|---|
| `iclforge/ac3/quality/distortion.hpp`, `perceptual.hpp` | `iclforge::ac3::quality`: the measurements of the search in the encoder ([Measuring quality](quality.md)) |
| `iclforge/ac3/verify/mirror.hpp`, `selfcheck.hpp` | `MirrorEncoder`, `FrameTrace`, `compare`, `report`: encode, decode and compare. This is for developers, and is not in the [C API](c-api.md) or the [Python bindings](python-api.md). |
| `iclforge/ac3/verify/eac3_mirror.hpp`, `eac3_selfcheck.hpp` | The same for an E-AC-3 access unit (`Eac3MirrorEncoder`, `Eac3AccessUnitTrace`) |
| `iclforge/ac3/verify/trace_export.hpp` | `append_trace_csv`, `append_trace_json_lines`: the trace of a decode as CSV or JSON Lines. Python has it as `ac3.verify.trace_to_csv`. |
| `iclforge/ac3/verify/bap_census.hpp` | `BapCensus`: counts the bins with zero bits in a decode |

## AC-4: `iclforge::ac4`

This library links nothing from `iclforge::ac3` ([AC-4](ac4.md)).

| Header | Contents |
|---|---|
| `iclforge/ac4/core/toc.hpp` | `parse_raw_frame`, `RawFrame`, `Toc`, `Error`: the table of contents |
| `iclforge/ac4/core/syntax.hpp` | `SyntaxRecord`, `SyntaxTrace`, `SyntaxSink`: a trace of each element that the decoder reads or the encoder writes |
| `iclforge/ac4/io/elementary.hpp` | `scan`, `ScanResult`, `SyncFrame`, `SyncFrameSplitter`: the sync frames and their CRC, for a full stream or for pieces |
| `iclforge/ac4/io/carriage.hpp` | `build_dac4`, `media_timing`, `rfc6381_codec_string`, `signalled_presentation` and others: the data that MP4, CMAF, HLS and DASH need |
| `iclforge/ac4/io/content_signature.hpp` | The position of a content signature (after the last sync frame of an `.ac4` stream), and what its digest includes. TrueHD does not have this. |
| `iclforge/ac4/decoder/decoder.hpp` | `Decoder`. It includes the next three headers. |
| `iclforge/ac4/decoder/config.hpp` | `DecoderConfig`, `OutputConfig`, `DownmixTarget`, `PresentationChoice`, `select_presentation`, `ConcealmentPolicy`, `DecodingMode` |
| `iclforge/ac4/decoder/frame.hpp` | `DecodedFrame`, `FrameReport`, `PcmBlock`, `BlockSink`, `FrameInfo`, `Concealment`, `DecodeError` |
| `iclforge/ac4/decoder/presentation.hpp` | `PresentationInfo`, `PresentationMetadata`, and the data for loudness, DRC, dialogue enhancement and downmix |
| `iclforge/ac4/encoder/encoder.hpp` | `Encoder`, `EncodedFrame`, `EncodeError`, `sync_frame`. It includes `encoder/config.hpp`, which has `EncoderConfig`, `SubstreamConfig` and `PresentationConfig` ([AC-4](ac4.md#encoding-a-stream)). |

## TrueHD and MLP: `iclforge::truehd`

[TrueHD and MLP](truehd.md) describes this library.

| Header | Contents |
|---|---|
| `iclforge/truehd/core/format.hpp`, `error.hpp`, `crc.hpp`, `syntax.hpp` | The constants, `ErrorKind`, the check values, and a reader and a writer for each part of a block |
| `iclforge/truehd/io/elementary.hpp`, `access_unit.hpp`, `major_sync.hpp` | `probe_stream`, `ElementaryReader`, the header and directory of an access unit, and the major sync |
| `iclforge/truehd/io/scan.hpp` | `scan_stream`, `ScannedStream`, `ScanOptions`, `RestartPoint`: the length and timing of a stream, and the units at which a decoder can start |
| `iclforge/truehd/io/evolution.hpp` | `read_extra_data`, `read_evolution`, `EvolutionFrame`: the extra data of an access unit |
| `iclforge/truehd/io/metadata_edit.hpp` | `edit_channel_meaning`: changes the channel meaning of a complete stream |
| `iclforge/truehd/io/presentation_cut.hpp` | Removes the later substreams, for a receiver that decodes fewer channels |
| `iclforge/truehd/decoder/decoder.hpp` | `Decoder`, `DecoderConfig`, `Presentation`, `Strictness`, `DecodedAccessUnit`, `DecoderCounters` |
| `iclforge/truehd/encoder/encoder.hpp` | `Encoder`, `EncoderConfig`, `EncodedAccessUnit`, `EncoderStats`, `DownmixMode`, `EncodeError` |
| `iclforge/truehd/signing/evolution_signer.hpp` | Signs the evolution frames with your own key, verifies them, and removes the objects of a frame with an incorrect tag ([Object signing](signing.md)) |

## Containers: `iclforge::containers`

These parts do not know the codecs ([Muxing & sinks](muxing-and-sinks.md)).

| Header | Contents |
|---|---|
| `iclforge/containers/iec61937/iec61937.hpp` | Packs and unpacks S/PDIF bursts for AC-3 and E-AC-3, and the four burst types of AC-4 (IEC 61937-14). Each build has this part. |
| `iclforge/containers/iec61937/mat.hpp` | `MatPacker`, `wrap_mat_stream`, `unwrap_mat_stream`: TrueHD in MAT 1.0 bursts of 61,440 bytes (data type 22). The timing of each access unit sets its position ([TrueHD in the containers](muxing-and-sinks.md#truehd-in-the-containers)) |
| `iclforge/containers/matroska/matroska.hpp` | `mux`, `AudioTrack`, `MuxOptions`, and `Writer` for a live recording with an unknown length |
| `iclforge/containers/mp4/mp4.hpp` | `mux`, `AudioTrack` (with `codec_config` for the `dac3` or `dec3` box), `MuxOptions`. For fragmented MP4 and CMAF: `fragment`, `FragmentWriter`, `FragmentOptions`, `MediaSegment`. |
| `iclforge/containers/mp4/hls.hpp` | `HlsOptions`, `hls_codec_string`, `build_hls_media_playlist`, `build_hls_master_playlist` |
| `iclforge/containers/mp4/dash.hpp` | `DashOptions`, `build_dash_adaptation_set` |
| `iclforge/containers/mpegts/mpegts.hpp` | `mux`, `AudioTrack`, `AudioCodec`, `MuxOptions`, `BroadcastProfile`: one programme in MPEG-2 TS. `MuxOptions::profile` selects the signals of DVB (`kDvb`, the default) or ATSC (`kAtsc`). |
| `iclforge/containers/matroska/reader.hpp`, `mp4/reader.hpp`, `mpegts/reader.hpp` | `demux` for a full buffer, `Reader` for a stream, `ReadOptions`, `Demuxed` and `DemuxError`. MPEG-TS also reports which signal gave the codec (`CodecSignalling`). |

`iclforge::containers::iamf` reads and writes IAMF v2.0.0 ([IAMF](iamf.md)):

| Header | Contents |
|---|---|
| `iclforge/containers/iamf/iamf.hpp` | `mux`, `mux_objects`, `mux_coded` and the `build_` functions, `decode_pcm`, `reconstruct_channels`, `AudioTrack`, `ObjectTrack`, `CodedTrack`, `MuxError`, and the decoder configurations for Opus, AAC-LC and FLAC |
| `iclforge/containers/iamf/model.hpp` | `Sequence`, `AudioElement`, `MixPresentation`, `ParameterBlock`, `AudioFrame` and the other elements |
| `iclforge/containers/iamf/sequence.hpp` | `write_sequence`, `read_sequence`, and the same for descriptors and temporal units; `layout_info`, `codecs_string`, `Error` |
| `iclforge/containers/iamf/container.hpp` | `write_isobmff`, `read_isobmff`, `read_isobmff_tracks`, `FragmentedWriter` |

## ADM and IAB: `iclforge::adm`, `iclforge::iab`

| Header | Contents |
|---|---|
| `iclforge/adm/ac3adm.hpp`, `model.hpp` | `parse_bw64`, `AdmDocument`, `AdmError`: the BW64/RF64 and ADM reader. It needs `-DICLFORGE_BUILD_ADM=ON` ([ADM / BW64 reading](adm.md)). |
| `iclforge/adm/bridge.hpp`, `iab_bridge.hpp`, `coordinates.hpp` | `build`, `build_iab`, `write` and their types: ADM and IAB to the objects of the Atmos encoder, and objects to ADM. They need the same option ([ADM → Atmos bridging](adm-bridge.md)). |
| `iclforge/iab/ac3iab.hpp`, `model.hpp` | `parse_iabitstream`, `parse_mxf_iab`, `parse_iaframe`, `IaFrame`, `IabError`: the IAB reader. It is on by default ([IAB](iab.md)). |
| `iclforge/iab/dlc.hpp` | `decode_dlc`, `decode_audio`, `DlcAudio`: the lossless audio of IAB |
| `iclforge/iab/writer.hpp` | `write_iaframe`, `write_iabitstream`, `encode_dlc`, `WriteError` |
| `iclforge/iab/mxf.hpp` | `write_mxf_iab`, `MxfWriteOptions`, `MxfWriteError`: the IMF Track File |
| `iclforge/iab/imf_package.hpp` | `write_imf_package`, `read_iab_track_file_info`, `PackageOptions`, `PackageError`: the CPL, PKL and Asset Map of an IMF package |

## Audio devices: `iclforge::audio`

The package does not install this library. You can use these headers only in the source tree ([Using the libraries](index.md#audio-devices)).

| Header | Contents |
|---|---|
| `iclforge/audio/audio_backend.hpp` | `audio_backend()`: which functions this platform has, and the reason if one is not there. The CLI uses it for its `UNAVAILABLE HERE` messages. |
| `iclforge/audio/passthrough.hpp` | `PassthroughSink`: sends a coded stream to a receiver, with WASAPI, ALSA, PipeWire, Core Audio, or `AudioTrack` on Android |
| `iclforge/audio/monitor.hpp` | `MonitorSink`: plays PCM as an ordinary application, with WASAPI, ALSA, PipeWire, Core Audio or AAudio. `forge monitor` and `live` use it. |
| `iclforge/audio/capture.hpp`, `ring_buffer.hpp` | Capture from an input or a loopback, with WASAPI, ALSA, PipeWire, or Core Audio (inputs only), and its ring buffer. `Capture::start_process_loopback` captures one process on Windows 10 build 20348 and later, and on PipeWire. On macOS, this function is off by default ([macOS](../platforms/macos.md#per-application-capture-the-core-audio-process-tap)). `process_loopback_available()` tells you if this computer has it. |
| `iclforge/audio/device_watcher.hpp` | `DeviceWatcher`: tells you when a device appears, goes away or becomes the default, on Windows, PipeWire, ALSA and macOS. Only Windows has `kStateChanged`. The other backends give `kNoBackend`. |
| `iclforge/audio/resampler.hpp` | `DriftResampler` and `ClockDriftEstimator`: correct the clock difference between two live devices |
| `iclforge/audio/watchdog.hpp` | `SilenceWatchdog`: detects a capture device that stopped |

## C API: `iclforge::c`

| Header | Contents |
|---|---|
| `iclforge_c/iclforge.h` | The C interface to the encoders and decoders: `iclforge_encoder_t`, `iclforge_decoder_t`, `iclforge_eac3_*`, `iclforge_atmos_encoder_t`, `iclforge_ac4_*` and `iclforge_truehd_*`. It has fewer functions than the C++ headers ([C API](c-api.md)). |
