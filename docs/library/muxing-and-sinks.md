# Muxing & sinks

This page describes the containers (`iclforge::containers`), the output to a device (`iclforge::audio`), and the level meters. The container modules know no codec. They link nothing from `iclforge::ac3`, and each frame is only bytes for them.

## Muxing: `iclforge::containers::matroska::mux`

`iclforge/containers/matroska/matroska.hpp` writes Matroska. `iclforge::ac3::io::scan` gives the correct data for the header of the track:

```cpp
// One Matroska frame per access unit. For E-AC-3 an access unit is the
// independent substream plus its dependents, which is exactly what scan
// groups — a player must receive them together.
std::vector<std::vector<std::byte>> frames;
for (const auto unit : scanned->access_units) {
    frames.emplace_back(unit.begin(), unit.end());
}

const iclforge::containers::matroska::AudioTrack track{
    .codec_id = std::string{scanned->kind == iclforge::ac3::io::StreamKind::kAc3
                                ? iclforge::containers::matroska::kCodecAc3
                                : iclforge::containers::matroska::kCodecEac3},
    .sample_rate = iclforge::ac3::sample_rate_hz(scanned->sample_rate),
    .channels = scanned->channels,
    .samples_per_frame = iclforge::ac3::kSamplesPerFrame,
};

const auto file = iclforge::containers::matroska::mux(track, frames);
```

Full program: [`examples/mux_mkv.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/mux_mkv.cpp).

`mux` returns the full file as bytes, and does not write to a disk. The file has one audio track, with one SimpleBlock for each frame, and Info with TimestampScale and Duration. It has no SeekHead, Cues, chapters or tags. These help a player to seek in large files, but it can play the file without them. Matroska has no `CodecID` for AC-4. Thus `forge mkv` refuses AC-4.

### Incremental muxing: `iclforge::containers::matroska::Writer`

The same header has a writer for a stream with an unknown length, for example a live recording:

1. Call `Writer::create(track, options)`. It examines the track as `mux` does.
2. Write `header()` one time.
3. For each frame, call `push(frame)`, and write the bytes that it returns. Most calls return none, because the writer first fills a cluster.
4. Call `finalize()` at the end, and write its bytes.

The Segment has an unknown size, and there is no Duration. This is the usual form of a Matroska stream, and players accept it. The writer keeps a maximum of one cluster in memory. The live session of Forge GUI uses it to record.

### Demuxing: `iclforge::containers::matroska::demux`, `iclforge::containers::matroska::Reader`

`iclforge/containers/matroska/reader.hpp` finds a track and gives each frame as bytes. By default, it selects the first audio track with the `CodecID` `A_EAC3`, `A_AC3` or `A_TRUEHD`. `ReadOptions::track_number` selects a different track, with any `CodecID`.

`iclforge/containers/matroska/text.hpp` reads the text tracks (`S_TEXT/…` and `D_WEBVTT/…`) in the same way as the MP4 function: `read_text_tracks` goes over the audio and the video, and reads the text only. It decompresses blocks that use zlib or header stripping. It does not read a track with a different compression, or an encrypted track. It does not take keys.

`demux` reads a full file from memory. The frames that it returns point into your buffer:

```cpp
const auto out = iclforge::containers::matroska::demux(file_bytes);
if (!out) {
    std::println(stderr, "{}", iclforge::containers::matroska::describe(out.error()));
    return 1;
}
// out->frames are views into file_bytes, which must outlive them.
const auto scanned = iclforge::ac3::io::scan(/* the elementary stream you write them to */);
```

`Reader` is for a file that is too large for the memory. It calls your function for each frame, and keeps only one chunk and one frame:

```cpp
iclforge::containers::matroska::Reader reader{};
const auto on_frame = [&](std::span<const std::byte> frame) { sink.push(frame); };
for (auto chunk = read_next_chunk(); !chunk.empty(); chunk = read_next_chunk()) {
    if (!reader.push(chunk, on_frame)) { /* ... */ }
}
if (!reader.finish(on_frame)) { /* ... */ }
```

The span is valid only during the call. If you need the data after that, copy it. `forge demux` uses this reader.

The reader also accepts files from other programs:

- the three types of lacing (Xiph, EBML, fixed size)
- `BlockGroup` and `SimpleBlock`
- more than one track
- `SamplingFrequency` with 32 or 64 bits
- clusters with an unknown size.

If a file stops in a cluster, the reader returns all the complete frames. This is not an error, because a live recording ends in this manner.

**Encrypted tracks.** If a track has a `ContentEncryption`, the reader decrypts it with your key ([Keys for protected tracks](#keys-for-protected-tracks)). Without the key, it does not select the track. It reads the encryption of WebM: AES-128 in counter mode, for the full frame or for parts of it.

**Compressed tracks.** Some programs compress the frames of a track with zlib, or remove the bytes that all the frames start with (header stripping). The reader gives you the original frames in the two cases, and `ReadTrack::compression` tells you which one it was. There are these differences for such a track:

- `demux` copies the frames into `Demuxed::storage`, with a limit of `ReadOptions::max_unpacked_bytes` (1 GiB by default).
- `Reader::push_at` gives the position of the compressed bytes. The frame is not in the file.

**Codec delay.** `ReadTrack::codec_delay_ns` is the `CodecDelay` of the track in nanoseconds, or 0 if the file has none. This time at the start of the decoded audio is the priming of the encoder. The reader does not apply it: you get all the frames, and your player must discard that audio. FFmpeg writes 5,333,333 ns (256 samples at 48 kHz) for the AC-3 and E-AC-3 that it encodes.

The reader does not decompress bzip2, LZO or Zstandard, or a track with two compressions. If there is no other track, it returns `kCompressedTrack`.

**Input that you do not trust.** `ReadOptions` sets the maximum for the size of an element, which is 16 MiB by default. It also limits the frames in a block, the number of tracks, and the depth of the structure. The reader ignores a larger element that it does not need. It does not use recursion, and thus a file cannot fill the stack. `libs/containers/fuzz/fuzz_matroska_demux.cpp` tests the two functions with random bytes under ASan and UBSan.

## Muxing: `iclforge::containers::mp4::mux`

`iclforge/containers/mp4/mp4.hpp` writes MP4. MP4 needs a configuration box for the codec: `dac3` or `dec3` (ETSI TS 102 366 Annex F). `iclforge::containers::mp4::AudioTrack::codec_config` has its contents as bytes. `iclforge::ac3::io::build_codec_config_box` (`iclforge/ac3/io/dec3.hpp`) makes them from the result of `iclforge::ac3::io::scan`. For an Atmos stream, they include the extension `flag_ec3_extension_type_a` and `complexity_index_type_a` (TS 103 420 §8.3.1, §8.3.2.2).

```cpp
// One MP4 sample per access unit. For E-AC-3 an access unit is the
// independent substream plus its dependents, which is exactly what scan
// groups — a player must receive them together.
std::vector<std::vector<std::byte>> frames;
frames.reserve(scanned->access_units.size());
for (const auto unit : scanned->access_units) {
    frames.emplace_back(unit.begin(), unit.end());
}

const iclforge::containers::mp4::AudioTrack track{
    .codec_id = std::string{scanned->kind == iclforge::ac3::io::StreamKind::kAc3 ? iclforge::containers::mp4::kCodecAc3
                                                                        : iclforge::containers::mp4::kCodecEac3},
    .sample_rate = iclforge::ac3::sample_rate_hz(scanned->sample_rate),
    .channels = scanned->channels,
    .samples_per_frame = iclforge::ac3::kSamplesPerFrame,
    // The dac3/dec3 sample-entry box, built from the same scan result -
    // see iclforge/ac3/io/dec3.hpp for why this lives in iclforge::ac3::io rather than in
    // iclforge::containers::mp4 itself.
    .codec_config = iclforge::ac3::io::build_codec_config_box(*scanned),
};

const auto file = iclforge::containers::mp4::mux(track, frames);
```

Full program: [`examples/mux_mp4.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/mux_mp4.cpp).

`mux` returns the full file as bytes. It writes `ftyp`, `moov` and `mdat` for one audio track, with one sample in each chunk.

**The edit list.** The file has one only if you set `MuxOptions::edit`, and it has one edit. `start_samples` is the number of samples that the player ignores at the start. `duration_samples` is the number that it then plays. The duration of the movie and the track is that of the edit. If an edit is longer than the frames, or plays nothing, the error is `kInvalidOptions`.

**The Atmos extension.** Older versions of FFmpeg lost it, or wrote it incorrectly, when they copied a stream from MKV to MP4. FFmpeg corrected this later ([jellyfin-ffmpeg#584](https://github.com/jellyfin/jellyfin-ffmpeg/issues/584), [FFmpeg trac #9996](https://trac.ffmpeg.org/ticket/9996)). This module makes the box from the bitstream, and thus does not have this problem.

**AC-4.** Use `codec_id = iclforge::containers::mp4::kCodecAc4` for the `ac-4` sample entry (TS 103 190-2 Annex E.4):

- `iclforge::ac4::build_dac4()` makes the `dac4` box from the TOC of the stream.
- A sample is only the `raw_ac4_frame`, without a sync word or a CRC.
- `iclforge::ac4::media_timing()` gives `samples_per_frame` and `AudioTrack::timescale` (Table E.1). For the 1000/1001 frame rates, the time scale is 240000, because the length of the frames changes at 48 kHz. A frame is then 8008, 4004 or 2002.
- If not all the frames are I-frames, give the I-frames in `MuxOptions::sync_samples` (Annex E.2).
- `AudioTrack::rfc6381` has the codec string for HLS and DASH, for example `ac-4.02.01.00`. `iclforge::ac4::rfc6381_codec_string()` gives it.

### Demuxing: `iclforge::containers::mp4::demux`, `iclforge::containers::mp4::Reader`, `iclforge::containers::mp4::demux_seekable`

`iclforge/containers/mp4/reader.hpp` has three functions to read MP4. Each reads usual files and fragmented files, from this project and from other muxers:

| Function | Source | Memory | `moov` after `mdat` |
|---|---|---|---|
| `demux` | A full file in memory. The samples point into your buffer. | The file | Yes |
| `Reader` | A stream in chunks, with a function that gets each sample | One chunk and one sample | No: `kMoovAfterMdat` |
| `demux_seekable` | A source that can read at a position, such as a file | The largest box, and one sample | Yes |

**The position of `moov`.** A `Reader` cannot go back in a stream. Some muxers write `moov` at the end. `mux()`, `fragment()` and files for the web have it at the start.

**`demux_seekable(read_at, size, on_track, on_sample)`** reads the table first, and does not read the audio for this. Then it reads each sample at its position. It calls `on_track` one time before the first sample. There, you get the codec, for example to add the sync frames of AC-4. If a sample is after the end of the file, the function stops there. `forge demux` uses it for a file, and `Reader` for a pipe.

**Text tracks.** `iclforge::containers::mp4::read_text_tracks` (`iclforge/containers/mp4/text.hpp`) reads the `tx3g`, `wvtt` and `text` tracks of a file, with the time of each sample. It gets the bytes through a function that reads at a position, and reads only `moov` and the text. The edit list changes the times. It does not read the samples of a fragmented file.

**A protected track.** A track with an `enca` sample entry has Common Encryption (ISO/IEC 23001-7). The reader decrypts it with your key ([Keys for protected tracks](#keys-for-protected-tracks)), and `ReadTrack::protection` tells you about the protection. Without the key, it does not select the track:

- If there is no other track, the error is `DemuxError::kProtectedTrack`. `describe_refusal(refused)` gives the track, its scheme, the original format and the default KID. `Reader::refused_tracks()` or `list_refused_tracks()` gives the list.
- If there is a different track, `Demuxed::skipped` has the protected one with its `Protection`.
- If a track has clear and protected parts, the reader refuses it all. If it read only the clear part, the programme would be incomplete without a message.

**The configuration box.** `ReadTrack::codec_config` is a `CodecConfig` with the fields of the `dec3` or `dac3` box. These are numbers, and not `iclforge::` types. `payload` has the bytes. The complexity index of Atmos is an `optional<int>`, which is empty if the box does not have it. Thus you can read a file, keep this index, and write a new file with the correct data.

**Edit lists.** `ReadTrack::edits` has the `elst` entries as they are in the file. `segment_duration` is in the time scale of the movie (`ReadTrack::movie_timescale`). `media_time` is in that of the track, and -1 is an empty edit. The reader does not apply them:

- `apps/shared/media/src/container_input.hpp` changes the usual form of an audio encoder into a `StreamTrim`, and Hearth plays only that part. For all other forms, Hearth plays the full stream, with a note.
- `forge` and Forge GUI do not apply the edits.
- If an `elst` is damaged or longer than `ReadOptions::max_edits`, the reader ignores it.

**The other tracks.** `Demuxed::skipped` has a maximum of 64 tracks that the reader did not select. Each has its `track_id`, its `kind` (`kAudio`, `kVideo`, `kText` or `kOther`), its `codec_id` and its `language`. The Matroska reader has the same list. `forge probe` shows it.

**Input that you do not trust.** The table of an MP4 has positions and sizes, and all of them can be incorrect. `ReadOptions` sets the maximum for the size of a box, the number of samples (`max_samples`, about 35 hours by default) and chunks, and the depth. If a position is after the end of the file, the reader ignores that sample and continues. `libs/containers/fuzz/fuzz_mp4_demux.cpp` tests this with random bytes.

## Muxing: `iclforge::containers::mpegts::mux`

`iclforge/containers/mpegts/mpegts.hpp` writes an MPEG-2 transport stream. You tell it the codec, and give it the access units as bytes:

```cpp
// One PES-wrapped access unit per TS access unit. For E-AC-3 an access
// unit is the independent substream plus its dependents, which is
// exactly what scan groups — a player must receive them together.
std::vector<std::vector<std::byte>> frames;
frames.reserve(scanned->access_units.size());
for (const auto unit : scanned->access_units) {
    frames.emplace_back(unit.begin(), unit.end());
}

const iclforge::containers::mpegts::AudioTrack track{
    .codec = scanned->kind == iclforge::ac3::io::StreamKind::kAc3 ? iclforge::containers::mpegts::AudioCodec::kAc3
                                                         : iclforge::containers::mpegts::AudioCodec::kEac3,
    .sample_rate = iclforge::ac3::sample_rate_hz(scanned->sample_rate),
    .channels = scanned->channels,
    .samples_per_frame = iclforge::ac3::kSamplesPerFrame,
    // What the PMT descriptor says about the service. Every field is a plain
    // A/52 value iclforge::ac3::io::scan already read off the bitstream.
    .service = {.bsmod = scanned->bsmod,
                .bsmod_present = scanned->bsmod_present,
                .acmod = static_cast<int>(scanned->acmod),
                .lfe = scanned->lfe,
                .channels = scanned->channels,
                .bsid = scanned->bsid,
                .dsurmod = scanned->dsurmod,
                .bit_rate_code = scanned->bit_rate_code,
                .sample_rate_code = static_cast<int>(scanned->sample_rate),
                .mix_metadata = scanned->mix_metadata,
                .independent_substreams = scanned->independent_substreams},
};

const auto file = iclforge::containers::mpegts::mux(track, frames,
                              {.profile = iclforge::containers::mpegts::BroadcastProfile::kAtsc});
```

Full program: [`examples/mux_ts.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/mux_ts.cpp).

`mux` returns the full stream as bytes. It has one programme, with a PAT, a PMT and one audio stream with a PCR in each access unit. The PAT and the PMT come again at a minimum of each 100 ms, for a receiver that starts in the middle. `MuxOptions::psi_repeat_every_au` sets a different interval.

The PCR is the time when an access unit starts to arrive. Its PTS is one access unit later, when all of the unit is there. There is no video and no second stream.

**The broadcast profile.** ATSC and DVB have different rules for AC-3 and E-AC-3. `MuxOptions::profile` selects one of them:

| | `kDvb` (default) | `kAtsc` |
|---|---|---|
| `stream_type` of AC-3 | `0x06`, PES private data | `0x81` (A/52 Annex A §A4.1) |
| `stream_type` of E-AC-3 | `0x06` | `0x87` (A/52 Annex G §G3.1) |
| Descriptor of AC-3 | `AC3_descriptor`, tag `0x6A` (EN 300 468 Table D.6) | `AC-3_audio_stream_descriptor`, tag `0x81` (A/52 Table A4.1) |
| Descriptor of E-AC-3 | `enhanced_AC-3_descriptor`, tag `0x7A` (Table D.7) | `E-AC-3_audio_descriptor`, tag `0xCC` (A/52 Table G.1) |
| What identifies the stream | The tag of the descriptor | The `stream_type` |

**AC-4** is only in the DVB profile. It has the extension descriptor `0x7F/0x15` (EN 300 468 Annex D.7) and a registration descriptor (`AC-4`). With the ATSC profile, `iclforge::containers::mpegts::AudioCodec::kAc4` is an error, because ATSC has no `stream_type` for it.

**The service.** `iclforge::containers::mpegts::ServiceInfo` has the A/52 values as numbers, and the module writes them in the form of the profile. `iclforge::ac3::io::ScannedStream` gives almost all of them: `bsmod`, `acmod`, `lfe`, `channels`, `bsid`, `dsurmod`, `bit_rate_code`, `mix_metadata`, and the substreams.

Two values are not in the bitstream, because they describe the relation between services: `mainid` and `asvc`. You must supply them, for example with `forge ts ... mainid=3` or `asvc=0,2` (or `asvc=0x05`). If you do not, the field is not in the descriptor. They must agree with the `bsmod` of the stream. `asvc=` is only for an associated service, and `mainid=` only for a main service (`iclforge::ac3::meta::is_associated_service`).

In two cases, the ATSC tables have no value for a substream, and the module writes no field. These are the service types "complete main" and "emergency" (Table G.5), and the 1+1 mode (Table G.6).

### Demuxing: `iclforge::containers::mpegts::demux`, `iclforge::containers::mpegts::Reader`

`iclforge/containers/mpegts/reader.hpp` finds the packets, the PAT, the PMT and the audio stream, and gives the contents of the PES packets.

If there is more than one programme, the reader uses the first one whose PMT has audio that it can read. `ReadOptions::program_number` selects a different one. The reader ignores a PAT or a PMT that is not current yet, and the second copy of a repeated packet. `Reader::others()` lists the audio streams of the programme that it does not read, and `ReadOptions::elementary_pid` selects one of them.

**The result is not one access unit at a time.** A PES packet can have one, more than one, or a part. If you put the contents together in sequence, you get the elementary stream:

```cpp
const auto out = iclforge::containers::mpegts::demux(file_bytes);
if (!out) {
    fmt::println(stderr, "{}", iclforge::containers::mpegts::describe(out.error()));
    return 1;
}
std::vector<std::byte> elementary_stream;
for (const auto& payload : out->payloads) {
    elementary_stream.insert(elementary_stream.end(), payload.begin(), payload.end());
}
const auto scanned = iclforge::ac3::io::scan(elementary_stream);
```

`iclforge::ac3::io::scan` then finds the access units.

**The service.** `ReadStream::service` has the `ServiceInfo` from the descriptor. It is empty if there is no such descriptor, as for AC-4. `iclforge::containers::mpegts::parse_service_descriptor` reads all the values that `mux` wrote, other than `acmod`, `channels`, `lfe` and `dsurmod`. The descriptor has only a summary of these. Get them from `iclforge::ac3::io::scan()`.

**The codec.** `ReadStream::signalling` tells you how the stream identified it:

- `kAtscStreamType`
- `kDvbDescriptor`
- `kRegistrationDescriptor`, with `'AC-3'`, `'EAC3'` or `'AC-4'`
- `kHdmvStreamType`, the Blu-ray `stream_type` for TrueHD (0x83) or E-AC-3 (0x84, or 0xA1 for secondary audio)
- `kDvbExtensionDescriptor`, for AC-4. `ReadStream::ac4` is then true. Use `iclforge::ac4::scan` or `iclforge::ac4::SyncFrameSplitter` for the bytes.

**A programme that changes.** A broadcast can send a new PMT that moves the audio to a different PID. The reader continues with the new PID if the codec is the same. If the codec is different, the payloads stop there and `ReadStream::codec_changed` is true. If the new PMT has only streams in other languages, the payloads also stop, and `ReadStream::language_changed` is true.

**The packets** can have 188 bytes, 192 (M2TS, with a time in the first 4 bytes) or 204 (with Reed-Solomon parity). The reader looks for the sync byte `0x47` at a constant interval in some packets in sequence. Thus it can start in the middle of a packet.

```cpp
iclforge::containers::mpegts::Reader reader{};
const auto on_payload = [&](std::span<const std::byte> payload) {
    elementary_stream.insert(elementary_stream.end(), payload.begin(), payload.end());
};
for (auto chunk = read_next_chunk(); !chunk.empty(); chunk = read_next_chunk()) {
    if (!reader.push(chunk, on_payload)) { /* ... */ }
}
if (!reader.finish(on_payload)) { /* ... */ }
```

`Reader::finish` also takes your function, because the end of a PES packet can be known only at the end of the input.

**Scrambled streams.** The reader descrambles DVB-CISSA and HLS SAMPLE-AES with your key ([Keys for protected tracks](#keys-for-protected-tracks)). Without the key, it stops at the first protected packet with `kScrambled` or `kSampleAes`. The data before that packet is correct. If `transport_error_indicator` is set, the packet has bit errors, and the reader ignores it.

**Input that you do not trust.** A transport stream frequently starts in the middle and has bit errors. The reader examines the CRC-32 of each PAT and PMT, and ignores a damaged one. `ReadOptions` sets the maximum size of a PES packet and a section, and of the search for the packets. `libs/containers/fuzz/fuzz_mpegts_demux.cpp` tests this with random bytes.

## Fragmented MP4/CMAF + HLS/DASH: `iclforge::containers::mp4::fragment`, `iclforge/containers/mp4/hls.hpp`, `iclforge/containers/mp4/dash.hpp`

For streaming, `iclforge::containers::mp4::fragment` writes the same track in fragments (ISO/IEC 14496-12 §8.8) in the form of CMAF (ISO/IEC 23000-19):

- an initialization segment (`ftyp` and `moov`)
- one or more media segments (`styp`, `moof` and `mdat`).

All the frames are known at the start, and thus the total duration is in the file. For a live session, use [`FragmentWriter`](#incremental-fragmenting-iclforgecontainersmp4fragmentwriter).

```cpp
const auto fragmented =
    iclforge::containers::mp4::fragment(track, frames, iclforge::containers::mp4::FragmentOptions{.frames_per_fragment = 8});
```

`FragmentedOutput::init_segment` and `::media_segments` are the files for a server (`init.mp4`, `segment1.m4s`, `segment2.m4s`). `forge fmp4` writes them, together with the manifests.

`iclforge/containers/mp4/hls.hpp` and `iclforge/containers/mp4/dash.hpp` make the HLS and DASH manifests for these segments:

```cpp
const auto media_playlist =
    iclforge::containers::mp4::build_hls_media_playlist(track, fragmented->media_segments, iclforge::containers::mp4::HlsOptions{});
const auto master_playlist = iclforge::containers::mp4::build_hls_master_playlist(
    track, fragmented->media_segments, "audio.m3u8", iclforge::containers::mp4::HlsOptions{});
const auto dash_snippet = iclforge::containers::mp4::build_dash_adaptation_set(track, fragmented->media_segments);
const auto mpd = iclforge::containers::mp4::build_dash_mpd(track, fragmented->media_segments, dash_snippet);
```

A master playlist can have more than one version of the audio in the same `#EXT-X-MEDIA` group:

```cpp
const std::array<iclforge::containers::mp4::HlsRendition, 2> renditions{
    iclforge::containers::mp4::HlsRendition{.track = joc_track,
                      .segments = joc.media_segments,
                      .media_playlist_uri = "audio.m3u8",
                      .name = "Dolby Atmos",
                      .channels_attribute = "12/JOC",
                      .is_default = true},
    iclforge::containers::mp4::HlsRendition{.track = bed_track,
                      .segments = bed.media_segments,
                      .media_playlist_uri = "bed51/audio.m3u8",
                      .name = "5.1"}};
const auto master_playlist = iclforge::containers::mp4::build_hls_master_playlist(renditions);
```

Full program: [`examples/mux_fmp4.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/mux_fmp4.cpp).

**The `CODECS` attribute.** For AC-3 and E-AC-3, this is only `ac-3` or `ec-3` (`iclforge::containers::mp4::hls_codec_string`), as in the [HLS Authoring Specification of Apple](https://developer.apple.com/documentation/http-live-streaming/hls-authoring-specification-for-apple-devices). For AC-4, put the string of `iclforge::ac4::rfc6381_codec_string()` into `AudioTrack::rfc6381`.

**The `CHANNELS` attribute.** An Atmos stream needs `CHANNELS="<N>/JOC"` in HLS, where N is the number of objects (`ScannedStream::oba_complexity_index`). The [documentation of Dolby](https://ott.dolby.com/OnDelKits/DDP/Dolby_Digital_Plus_Online_Delivery_Kit_v1.5/Documentation/Content_Creation/SDM/help_files/topics/hls_c_hls_signal_atmos_ddp.html) and that of [AWS MediaLive](https://docs.aws.amazon.com/medialive/latest/ug/feature-dolbyatmos.html) show `CHANNELS="12/JOC"`. You supply the text in `HlsOptions::channels_attribute`, as `forge fmp4` does.

**The 5.1 version.** Apple also asks for a 5.1 stream with `CHANNELS="6"` *in the same group*. A client that cannot render objects then uses it. The bed already has the full mix, and thus no new encode is necessary. [`iclforge::ac3::io::strip_objects`](decoding.md#object-layer-strip) removes the objects, and the audio of the bed does not change. `forge fmp4 … fallback-51` writes the two versions, with the second in `bed51/`, and one master playlist.

**Segment durations in DASH.** The manifest has the exact duration of each segment (`SegmentTemplate` and `SegmentTimeline`, ISO/IEC 23009-1 §5.3.9.6). The last segment can be shorter. With only one nominal duration, the `dash` demuxer of FFmpeg calculated one segment too many.

### Atmos/JOC signalling: `ceao`, and the DASH descriptors

DASH-IF IOP Part 8 v5.0.0 §5.3.2 gives the rules for E-AC-3 with JOC. It uses two descriptors from [ETSI TS 103 420](https://www.etsi.org/deliver/etsi_ts/103400_103499/103420/01.02.01_60/ts_103420v010201p.pdf) clause D.2:

| Descriptor | Value |
|---|---|
| `tag:dolby.com,2018:dash:EC3_ExtensionType:2018` | `JOC` |
| `tag:dolby.com,2018:dash:EC3_ExtensionComplexityIndex:2018` | `complexity_index_type_a` as a decimal number |

- `DashOptions::joc_complexity_index` writes the two descriptors.
- `FragmentOptions::object_audio_brand` adds the brand `ceao` to `ftyp` and each `styp` (§E.5). The brands `iso6` and `cmfc` stay (§E.2).

You supply the two values, because the module does not read the object data.

**The channel configuration.** §5.3.2 permits two schemes for E-AC-3:

- If `DashOptions::dolby_channel_configuration` is empty, the manifest has `urn:mpeg:mpegB:cicp:ChannelConfiguration` with the number of channels.
- If it has the four hexadecimal digits of TS 102 366 clause I.1.2.1, the manifest has the scheme of Dolby. For example, 5.1 is `F801`. `iclforge::ac3::io::dash_channel_configuration` calculates them. `forge fmp4`, the GUI and the live functions use this.

### AC-4 fragments: sync samples, a time scale of its own, brands and descriptors

For an AC-4 track (`iclforge::containers::mp4::kCodecAc4`), you also supply these:

- **Sync samples.** A fragment must start with an I-frame (ETSI TS 103 190-2 Annex E.2 and E.3). `FragmentOptions::sync_samples` has one flag for each frame (its `b_iframe_global`). A fragment ends when it has `frames_per_fragment` frames and the next frame is a sync sample. For live, use `FragmentWriter::push(frame, sync)`. If the first frame is not a sync sample, the error is `kInvalidOptions`.
- **The time scale.** `AudioTrack::timescale` sets it for the media, the segments and the manifests. It is 240000 at 29.97, 59.94 and 119.88 fps, and the sample rate at the others (`iclforge::ac4::media_timing()`).
- **Brands.** `FragmentOptions::brands` adds the brands of a CMAF profile: `ca4m` and `ca4s` for AC-4 (Annex H).
- **DASH descriptors.** `DashOptions::channel_configuration` replaces the AudioChannelConfiguration, from `iclforge::ac4::dash_channel_configuration()`. `DashOptions::supplemental_properties` adds descriptors, from `iclforge::ac4::dash_supplemental_properties()`.

`forge fmp4`, and `record` and `live` with `codec=ac4 container=fmp4`, use this. `iclforge::ac4::cmaf_refusal()` and `iclforge::ac4::configuration_difference()` tell you which streams cannot be in a CMAF track (Annex H.1.2).

### Incremental fragmenting: `iclforge::containers::mp4::FragmentWriter`

This is the live version of `fragment`, in the same header:

1. Call `create(track, options)`, and write `init_segment()` one time.
2. For each frame, call `push(frame)`. It returns a media segment when one is complete.
3. Call `finalize()` at the end, for the last segment.

The writer keeps only the frames of one fragment and the window of the playlist.

**The media segments are the same as those of `fragment`, byte for byte.** The initialization segment has one difference. The duration in `mvhd`, `tkhd` and `mdhd` is 0, because the total is not known. `libs/ac3/tests/test_fmp4.cpp` tests the two.

```cpp
auto writer = iclforge::containers::mp4::FragmentWriter::create(
    track, iclforge::containers::mp4::FragmentOptions{.playlist_window_segments = 20});
write("init.mp4", writer->init_segment());
for (const auto& frame : frames) {
    const auto closed = writer->push(frame);          // std::optional<MediaSegment>
    if (*closed) {
        write(std::format("segment{}.m4s", (*closed)->sequence_number), (*closed)->bytes);
        // Rebuild the manifests from the rolling window each time a segment closes.
        write("audio.m3u8", iclforge::containers::mp4::build_hls_media_playlist(track, writer->window(),
                                                          iclforge::containers::mp4::HlsOptions{.vod = false}));
        write("manifest.mpd",
              iclforge::containers::mp4::build_dash_mpd(track, writer->window(),
                                  iclforge::containers::mp4::build_dash_adaptation_set(track, writer->window()),
                                  iclforge::containers::mp4::MpdOptions{.is_static = false,
                                                  .availability_start_time = now_iso8601()}));
    }
}
```

`window()` gives a `SegmentInfo` for each segment in the window, without the bytes. `FragmentOptions::playlist_window_segments` sets the size of the window, and 0 (the default) keeps all. The functions for the manifests accept `SegmentInfo` and `MediaSegment`.

**Live manifests:**

- **HLS.** `HlsOptions::vod = false` removes `#EXT-X-PLAYLIST-TYPE:VOD` and `#EXT-X-ENDLIST`. `#EXT-X-MEDIA-SEQUENCE` is the number of the first segment in the list (RFC 8216 §6.2.2).
- **DASH.** `MpdOptions::is_static = false` writes `type="dynamic"`, `availabilityStartTime`, `minimumUpdatePeriod` and `timeShiftBufferDepth`, without `mediaPresentationDuration`. The number and the time of the first segment come from the window.
- **The time.** The module has no clock, and thus you supply the times as text.

`forge record` and `forge live` with `container=fmp4`, and the live session of the GUI with **fragmented MP4/CMAF**, use this. During the session, a server can use the folder as a live source. After it, the folder is a complete recording. `Fmp4FolderWriter` (`apps/shared/media/src`) reads the track data from the first AC-3 or E-AC-3 frame. For AC-4, the program supplies it (`Fmp4FolderWriter::Track`).

### External validation

FFmpeg decodes the fragmented file and the HLS playlist with its strict options, without errors (`ffmpeg -v error -xerror -err_detect crccheck+bitstream+buffer+explode`). The number of frames and the duration are correct. This is also true for the output of `FragmentWriter`, and for the DASH manifest. [Validation](../verification.md#where-the-oracles-dont-reach) tells you what we did not test.

## TrueHD in the containers

`iclforge::containers` puts TrueHD into MP4, Matroska and MPEG-TS, and into MAT for HDMI. You give full access units with their header of 4 bytes, as `iclforge::truehd::ElementaryReader` returns them. You also tell the container which units start with a major sync.

The TrueHD specification gives no layout for these containers (§21). Thus each layout is that of FFmpeg, and FFmpeg reads our files, as we read its files. We found no document for the MP4 and MAT layouts, and no disc player read our files. A receiver accepted MAT ([TrueHD on a device](#iclforgeaudiopassthroughsink-exclusive-mode-passthrough)). [`libs/containers/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/containers/ERRATA.md) has each layout and the open questions.

| Container | Functions | Notes |
|---|---|---|
| MP4 | `mp4::mux` and `mp4::fragment` with `kCodecTruehd` (`mlpa`). `mp4::build_dmlp_payload` makes the `dmlp` box. Set `sync_samples` for the units with a major sync. | One access unit in each sample. The rate can be 96 or 192 kHz. An `Edit` removes the padding samples at the end. The reader gives the `dmlp` fields in `ReadTrack::codec_config`. |
| Matroska | `matroska::mux` and `matroska::Writer` with `kCodecTruehd` (`A_TRUEHD`). Set `MuxOptions::key_frames` (or `Writer::push(frame, keyframe)`) for the units with a major sync. | There is no CodecPrivate. `AudioTrack::bit_depth` is optional. |
| MPEG-TS | `mpegts::mux` and `mpegts::Writer` with `AudioCodec::kTruehd` and `BroadcastProfile::kBluray` | `stream_type` 0x83 with an `HDMV` registration descriptor. The reader accepts 0x83 without it, and packets of 188 and 192 bytes. For an `.m2ts` file, see [Blu-ray files](#blu-ray-files). |
| MAT | `iec61937::MatPacker`, `wrap_mat_stream` and `unwrap_mat_stream` (`iclforge/containers/iec61937/mat.hpp`) | A burst of 61,440 bytes (IEC 61937 data type 22) lasts 24 access units. The `input_timing` of each unit sets its position, so a unit can start in one burst and end in the next. `push` returns the bursts that a unit completes: usually none or one, and more after a gap in the timing. `flush` returns the last one with padding, and FFmpeg removes it. `unwrap_mat_stream` starts at the first major sync. |

### Blu-ray files

`mpegts::m2ts_options()` gives the options for an `.m2ts` file. Use them with `mpegts::mux` or `mpegts::Writer` for AC-3, E-AC-3 or TrueHD:

- Each packet has 192 bytes. The first 4 bytes contain the time when the packet arrives.
- `Writer::finalize` adds empty packets, because the length of the file must be a multiple of 6,144 bytes. Write these bytes to the file.

On a disc, a TrueHD track also has AC-3 frames (a "core") between its access units. A player without a TrueHD decoder plays these. `mpegts::mux_with_core` or `Writer::push_core` adds them:

```cpp
auto writer = iclforge::containers::mpegts::Writer::create(
    track, iclforge::containers::mpegts::m2ts_options());
for (const auto& frame : ac3_frames) {
    if (!writer->push_core(frame)) { /* ... */ }
}
for (const auto& unit : access_units) {
    const auto packets = writer->push(unit);  // writes each core frame at its time
    /* ... */
}
const auto tail = writer->finalize();
```

The core is AC-3 at 48 kHz, and the TrueHD is at 48, 96 or 192 kHz. The writer does not look into the frames.

FFmpeg reads these files and gives back the TrueHD and the core, bit for bit. No disc player read them. The library does not write the playlist and clip information files of a disc.

**Tests.** `tools/checks/verify_truehd_containers.py` uses FFmpeg on the streams of the repository. It omits the tests in which FFmpeg reads our MAT, because the `spdif` demuxer of FFmpeg cannot read its own MAT. The `[truehd]` tests in `iclforge-containers-tests` compare the MAT bytes with those of FFmpeg by SHA-256.

## Muxer errors

Each function above returns a `std::expected`. Each module has its own `MuxError`, with a `describe()` function:

| Type | Values |
|---|---|
| `iclforge::containers::matroska::MuxError` | `kNoFrames`. `kInvalidTrack` (an incorrect number of channels or sample rate, or no codec id). `kFrameTooLarge` (for one SimpleBlock). |
| `iclforge::containers::mp4::MuxError` | `kNoFrames`. `kInvalidTrack` (as above, or an unknown codec id, or no `codec_config`). `kFileTooLarge` (the positions have 32 bits, because the module writes no `co64`). `kInvalidOptions` (refer to the list below). |
| `iclforge::containers::mpegts::MuxError` | `kNoFrames` and `kInvalidTrack` as above. `kInvalidOptions` (two equal PIDs). `kFrameTooLarge` (for the length field of 16 bits in a PES packet). |

These are causes for `kInvalidOptions` in MP4:

- `FragmentOptions::frames_per_fragment` is 0
- `sync_samples` does not have the number of the frames
- the first frame is not a sync sample
- a brand does not have four characters.

`FragmentWriter::create` never returns `kNoFrames`, because a live writer can stop before its first frame.

## Keys for protected tracks

Each reader has `ReadOptions::keys`, a `std::shared_ptr<const iclforge::base::crypto::DecryptionKeys>` (`iclforge/base/crypto/decryption_keys.hpp`). For IAMF, it is `IsobmffReadOptions::keys`. [Protected files](../concepts/protected-files.md) tells which protections the readers know, and gives the form of the list.

```cpp
#include "iclforge/base/crypto/decryption_keys.hpp"
#include "iclforge/containers/mp4/reader.hpp"

namespace mp4 = iclforge::containers::mp4;
using iclforge::base::crypto::DecryptionKeys;

// An empty path means the environment. The error text has no key in it.
auto keys = iclforge::base::crypto::load_decryption_keys("keys.txt");
if (!keys) { /* keys.error().message */ }

mp4::ReadOptions options;
options.keys = std::make_shared<const DecryptionKeys>(*std::move(keys));

const auto demuxed = mp4::demux(file, options);
if (!demuxed && mp4::is_protection_error(demuxed.error())) {
    if (const auto refused = mp4::list_refused_tracks(file, options)) {
        // "track 1 is protected (cenc, original format ec-3, default KID ...): no decryption key was given for ..."
        report(mp4::describe_refusal(*refused));
    }
}
```

`parse_decryption_keys` reads a list from memory, and `DecryptionKeys::add` takes a key that your program has.

- The library uses only the keys in the options. It does not read the environment itself, and it does not read the `pssh` boxes.
- `demux` puts the decrypted samples in `Demuxed::storage`, with a limit of `ReadOptions::max_decrypted_bytes` in MP4 and `max_unpacked_bytes` in Matroska.
- `demux_seekable_at` and `Reader::push_at` give the position of the *encrypted* bytes in the file.
- For SAMPLE-AES, a payload contains full syncframes, and can be different from the initial PES payload.
- Matroska also has `is_encryption_error`, `list_refused_tracks` and `describe_refusal`. For MPEG-TS, `describe(error)` is sufficient, because there is only one stream.

## Demuxer errors

Each module also has its own `DemuxError`:

| Type | Values |
|---|---|
| `iclforge::containers::mp4::DemuxError` | `kNotIsobmff`, `kTruncated`, `kMalformed`, `kNoAudioTrack`, `kLimitExceeded`. `kMoovAfterMdat` (only `Reader`). For a protected track: `kProtectedTrack` (no keys), `kMissingKey`, `kWrongKey`, `kUnsupportedProtection`. |
| `iclforge::containers::matroska::DemuxError` | `kNotMatroska` (no EBML header), `kTruncated` (the input stops before the first track), `kMalformed`, `kLimitExceeded`. `kNoAudioTrack` (no track, or not the one that you selected). `kCompressedTrack` (a compression that the reader does not support). For an encrypted track: `kEncryptedTrack` (no keys), `kMissingKey`, `kWrongKey`, `kUnsupportedEncryption`. |
| `iclforge::containers::mpegts::DemuxError` | `kNotTransportStream` (no packets found in `ReadOptions::max_sync_search_bytes`). `kNoProgramme` (no correct PAT or PMT). `kNoAudioStream` (no known audio stream). `kMalformed`, `kLimitExceeded`. For a protected stream: `kScrambled` or `kSampleAes` (no key), `kMissingKey`, `kWrongKey`, `kUnsupportedScrambling`. |

## Bitstream sinks (`iclforge::audio`)

These parts use the audio hardware. They are not in the installed library, and there is no example program. `iclforge::audio::audio_backend()` (`iclforge/audio/audio_backend.hpp`) tells you if capture, playback and passthrough are available on this platform, and why not. The CLI uses it for its `UNAVAILABLE HERE` messages. [Validation](../verification.md) has the tests on hardware.

### `iclforge::containers::iec61937` — S/PDIF burst packing and de-framing

`iclforge/containers/iec61937/iec61937.hpp` puts frames into IEC 61937 bursts. S/PDIF and HDMI need these, to let a receiver identify the codec. This header only makes the bytes. `PassthroughSink` sends them to a device.

- **AC-3.** The bytes are the same as those of the `spdif` muxer of FFmpeg.
- **E-AC-3** (`Eac3BurstPacker`). The data type is 0x15. A burst has 24576 bytes at four times the rate, and `Pd` is in bytes. We compared this with `spdif_header_eac3` of FFmpeg and with the documentation of Microsoft.

**AC-4** has four types of burst in IEC 61937-14, with data type 24 and subdata types 0 to 3:

| Type | Link rate |
|---|---|
| AC-4 and AC-4 LD | The rate of the content (only 48 kHz) |
| AC-4 HBR4 | Four times the rate |
| AC-4 HBR16 | 16 times the rate, on eight channels |

- `Ac4BurstPacker` puts one sync frame into each burst. The length of the burst is that of the frame. At 29.97, 59.94 and 119.88 fps, the length changes in a sequence of five bursts.
- `ac4_burst_type_for()` gives the smallest type for the largest frame of the stream.
- `last()` gives the `Pc`, `Pd`, period, position in the sequence, and link rate of the last burst. `wrap_ac4_stream` does a full stream.
- We wrote this from the text of the standard. `iclforge-containers-tests` compares it with a second copy of the tables. No device that we have accepts AC-4.

The standard is not clear on two points, and the header has our decisions. The packer finds the position in the sequence of five from the `sequence_counter` (ETSI TS 103 190-2 clause 5.11). It writes `Pd` in bits for AC-4 and AC-4 LD, and the reader accepts bits and bytes.

**A burst from its parts.** `burst_from_parts(pc, pd, payload, sequence_index)` makes a burst again from its `Pc`, `Pd` and contents. A receiver of the Sendspin bursts of Hearth uses it. It refuses data that the packers also refuse.

- `burst_period_bytes(pc, sequence_index)` gives the length of the burst.
- `null_burst(period_bytes)` makes an empty burst for a link without audio. On the one receiver that we tested, this kept the Dolby lock. With PCM silence, the receiver lost the lock after half a second.
- `iclforge-containers-tests` does this for each burst of the Dolby test streams, and compares the bytes.

**Reading bursts.** `BurstReader` reads a stream of bursts in chunks, and gives the elementary stream. It keeps only one burst and your chunk. `unwrap_stream` does a full stream. `last_header()` gives the fields and the position of each burst. The reader accepts:

- the data types 0x01 and 0x15, and the four types of AC-4
- the two byte sequences of the 16-bit words
- padding between the bursts, and `Pd` in bits or bytes.

The input can be damaged. Thus the reader never uses a `Pd` that is larger than the period of its type. If there is no syncframe after a preamble, it continues the search. An AC-4 burst must also agree with the length in its sync frame. `libs/containers/fuzz/fuzz_iec61937_unwrap.cpp` tests this with random bytes.

The tests write bursts with this project and with FFmpeg, and read them back to the same streams. This is for AC-3, E-AC-3 and AC-4 in all four types and at each frame rate. `forge unspdif` uses this reader.

**`PassthroughDetector`** tells you if a capture device gives PCM or bursts. It uses the float samples of `iclforge::audio::Capture`. `carrier_from_capture` restores the exact 16-bit words. If there are bursts, `forge record` writes the elementary stream, and `forge live` stops.

### `iclforge::audio::PassthroughSink` — exclusive-mode passthrough

`iclforge/audio/passthrough.hpp` sends a bitstream to a receiver, and not decoded PCM. `BitstreamFormat` selects AC-3, E-AC-3, AC-4 or TrueHD. The platforms use WASAPI on Windows, ALSA or PipeWire on Linux, CoreAudio on macOS, and an `AudioTrack` on Android.

**Control.** `position()` gives the position in frames of the content (1536 for a burst of AC-3 or E-AC-3). There are also `flush()`, `pause()` and `resume()`. A pause stops the link, and the receiver loses its lock. Thus there can be silence at the start after a resume.

**AC-4** has three links: `kAc4` (also for AC-4 LD), `kAc4Hbr4` and `kAc4Hbr16`.

- `submit()` takes any number of full link frames, up to the longest burst (`burst_size_fits()`).
- ALSA and Android can send it, because they accept IEC 61937 bursts of any codec.
- WASAPI, PipeWire and Core Audio need a name for the codec, and have none for AC-4. There, `start()` returns `kUnsupportedFormat`.
- No platform opens the link for `kAc4Hbr16`.
- `RenderDeviceInfo::supports_ac4_passthrough` tells you if the device accepts the usual link. No platform tells you if the receiver decodes AC-4, and we found no receiver that does.

**TrueHD** uses `kMat`: MAT bursts of 61,440 bytes on a link with eight channels of 16 bits. The rate is 192 kHz, or 176.4 kHz for the 44.1 kHz family. `RenderDeviceInfo::supports_mat_passthrough` tells you if the device accepts it. An Onkyo TX-RZ740 reported TrueHD in these tests:

| Platform | Device | Date |
|---|---|---|
| ALSA | Raspberry Pi 4B | 2026-11-01 |
| PipeWire | Raspberry Pi 4B | 2026-11-01 |
| Android | NVIDIA Shield Pro, with Hearth | 2026-11-04 |

WASAPI and CoreAudio also have the code, but there is no recorded run on a device. `forge spdif` writes the bursts to a file. `forge play` sends them to an output that accepts TrueHD, and there is no recorded run of it with a receiver. Refer to [Linux](../platforms/linux.md#truehd-mat).

**If the device goes away,** the sink stops itself. `running()` is then false, and `submit()`, `can_submit()`, `pause()` and `resume()` refuse. If you wait for space in the queue, also examine `running()`. You can call `start()` again without `stop()`. The hidden test `[passthrough-unplug]` in `iclforge-audio-tests` does this with a person and real hardware.

**Tests on real receivers** for AC-3, E-AC-3 and Atmos:

- **Windows:** an Onkyo TX-RZ740 on the HDMI output of an Nvidia GPU locks to AC-3, E-AC-3 and signed Atmos ([Windows](../platforms/windows.md#audio-backend-wasapi)).
- **Linux:** the same receiver on one Raspberry Pi 4B, over ALSA and PipeWire ([Linux](../platforms/linux.md#what-has-and-has-not-been-verified)).
- **Android:** a real receiver over HDMI with real Atmos ([Android](../platforms/android.md)).
- **macOS:** there is no recorded test.

### `iclforge::audio::sink_capabilities` — reading what a sink says it accepts

`iclforge/audio/sink_capabilities.hpp` has `read_sink_capabilities(device_id)`. It reads the data that a sink gives about itself: the codecs, the number of channels and the sample rates. These are the Short Audio Descriptors of CEA-861, in the EDID or the ELD. `enumerate_render_devices()` is different, because it opens the device and tries.

`forge play` reads this data first, and tries the device only if there is none. Then it decides if the format must become AC-3 or PCM ([Following the sink](../forge/cli/commands.md#following-the-sink)).

Two platforms have this function:

- **ALSA** reads `/proc/asound/<card>/eld#<dev>.<port>` of the HD-audio driver. The driver already decoded the bytes to text.
- **PipeWire** reads `iec958.codecs`, which WirePlumber sets from the ELD of the sink. This has the codecs, but not the number of PCM channels or the rates. If the property is missing, the result is `kNoEdid`.

On the Raspberry Pi, PipeWire gave the codec list of a real receiver. There is no recorded test of the ALSA function on HDMI hardware ([Linux](../platforms/linux.md)).

All the other platforms return `kNoBackend`. Windows and macOS have no documented function to read these descriptors.

### `iclforge::audio::MonitorSink` — shared-mode monitor playback

`iclforge/audio/monitor.hpp` plays decoded PCM on a usual output, together with other applications. Use it to listen to a stream without a receiver. It uses WASAPI, ALSA, PipeWire, CoreAudio or AAudio. `forge monitor` and `live` use it.

If its device goes away, it stops itself, as `PassthroughSink` does (hidden test `[monitor-unplug]`). If the platform moves the stream to a different output, it continues. PipeWire does this when you remove a sink.

**A refused format.** `start()` returns `MonitorError::kFormatRejected` if the device refuses the sample rate or the number of channels, and `kComFailure` for all other errors:

- Windows and ALSA know the exact cause.
- Core Audio uses `kFormatRejected` for the two settings together, because it does not tell the cause.
- PipeWire and AAudio never return it, because they convert the format.
- On Windows, the audio engine converts the rate and the channels (`AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM`). Thus a 44.1 kHz stream plays on a 48 kHz device.

**We tested this on real hardware.** It played AC-3 and E-AC-3, with the bed of an Atmos stream, through a Realtek device on Windows. A live session from a microphone through the encoder to the output was also correct ([Windows](../platforms/windows.md#audio-backend-wasapi)).

## Capture: `iclforge::audio`

`iclforge/audio/capture.hpp` records an input or the output of a device (loopback). It uses WASAPI on Windows, ALSA or PipeWire on Linux, and CoreAudio on macOS. The samples go through a queue without locks (`ring_buffer.hpp`) to your encoder or monitor. macOS has only inputs, and `start()` refuses `DeviceKind::kLoopback` there. `forge record`, `forge live` and the live session of the GUI use this.

**One process.** `Capture::start_process_loopback(pid, mode, format)` records only the output of one process, on any device. [Crucible](../crucible/index.md) uses it. There are three platforms:

| Platform | Method | Limits |
|---|---|---|
| Windows 10 build 20348 or later | Process loopback | Also the child processes. A muted application gives silence. After the process ends, there are zeros. |
| Linux with PipeWire | A stream that is linked to all the streams of one application | Only this process, with 1, 2, 4, 6 or 8 channels |
| macOS 14.2 or later | A Core Audio process tap | Only this process, mono or stereo, at its own rate. Off by default. |

- **The format.** You select it, because there is no device that has one. The default is 48 kHz float stereo. On Windows, you can also use eight channels.
- **PipeWire** makes the links by the name of the channel. A stream that the process opens later also goes into the capture. If the process has no stream, the capture gives silence.
- **The end of the playback.** On Windows, use the list of audio sessions to know when a process stops, and not the samples.
- **macOS** has this off since 2026-09-06. On the one computer that ran it, `AudioDeviceCreateIOProcID` did not return. `ICLFORGE_MACOS_PROCESS_TAP` turns it on ([macOS](../platforms/macos.md)).
- **Errors.** `kProcessLoopbackUnavailable` means that the platform or its version does not have it. `kProcessNotFound` means that there is no such process. `process_loopback_available()` and `audio_backend().process_loopback` tell you before you start.

**Changes of devices.** `DeviceWatcher` in `iclforge/audio/device_watcher.hpp` calls your function when a device appears, goes away or changes, and when the default changes:

- **Windows** uses `IMMNotificationClient`, with one event for each change. Only Windows has `kStateChanged`.
- **PipeWire** uses its registry and the keys `default.audio.sink` and `default.audio.source`.
- **macOS** uses property listeners, and compares the list of devices.
- **ALSA** looks at `/dev/snd`, where the kernel makes and removes the files of a card, and then makes a list of the cards. A display that you connect to an HDMI output is not an event, because the card does not change. `RenderDeviceWatch` also makes a list of the devices at regular intervals, and finds the display.
- **posix and Android** do not have it, and `start()` returns `kNoBackend`.

Your function runs on a thread of the platform. Do only a small quantity of work there, and never stop the watcher from it. After `stop()` returns, there are no more calls.

## Metering: `iclforge::ac3::analysis`

`iclforge/ac3/analysis/levels.hpp` measures the peak and the RMS, and calculates the energy vector of Gerzon on the ring of BS.775. `forge` and Forge GUI use the same code, and thus show the same values. One `LevelMeter` gives the moving display (`levels()`) and the exact result at the end (`summary()`).

```cpp
iclforge::ac3::analysis::LevelMeter meter{acmod, lfe, 48000};
meter.process(decoded_views);   // once per frame, planar A/52 order
```

```cpp
const auto& stats = meter.summary()[static_cast<std::size_t>(ch)];  // exact, not ballistic
fmt::printf("peak %.1f dBFS  rms %.1f dBFS\n", stats.peak_db(), stats.rms_db());

const auto energy = iclforge::ac3::analysis::energy_vector(meter.levels(), acmod);
```

Full program: [`examples/level_metering.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/level_metering.cpp). It decodes a 5.1 stream, and shows the peak and the RMS of each channel and the energy vector.

This is not the loudness of BS.1770. For that, use `iclforge::ac3::meta::LoudnessMeter` ([Metadata](metadata.md)), which gives the value for `dialnorm`. `energy_vector` uses only the full-bandwidth channels, because the LFE has no direction.

---

Refer also to:

- [Decoding](decoding.md), for `iclforge::ac3::io::scan`, which gives the access units
- [Header map](header-map.md), for all the headers.
