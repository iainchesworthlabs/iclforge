# C API

The library `iclforge::c` is a small, stable C interface for bindings, and for programs that cannot link C++23. It includes AC-3, E-AC-3, Atmos (OAMD and JOC), AC-4, and TrueHD and MLP. All of it is in one header, [`iclforge_c/iclforge.h`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/capi/include/iclforge_c/iclforge.h). This is C11, with only opaque handles and simple structures. Link `iclforge::c` and not `iclforge::ac3`:

```cmake
target_link_libraries(your_target PRIVATE iclforge::c)
```

[`examples/capi_encode_decode.c`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/capi_encode_decode.c) is a full program in C, and some of the code blocks below are from it. `libs/capi/tests/test_capi.cpp` tests all the functions, with their errors.

**Static or shared.** In the source tree, `BUILD_SHARED_LIBS` selects the library. An installed package has `iclforge::c_static` and `iclforge::c_shared` ([Using the libraries](index.md)).

**One library.** The two variants contain the codecs, and also AC-4 and TrueHD if `ICLFORGE_BUILD_AC4` and `ICLFORGE_BUILD_TRUEHD` are on. Thus a program that uses `dlopen` or `ctypes` needs only one file. On Linux, the shared library exports only the C API. If a program also links `libiclforge_ac3.so`, its C++ calls go to that library.

**The build.** This library is on by default (`ICLFORGE_BUILD_CAPI`) and needs no other library.

**A static link from C.** The archive contains C++ objects. Use one of these methods:

- In CMake, enable the two languages: `project(your_project LANGUAGES C CXX)`. If only C is enabled, the link stops at symbols such as `operator new`. `iclforge::c_shared` does not need this.
- With pkg-config, use `pkg-config --static --cflags --libs iclforge-c`. The result includes the other archives and the C++ runtime ([pkg-config](index.md#pkg-config)).

## Conventions

**Errors.** Each function that can fail returns an `iclforge_status_t`. `ICLFORGE_OK` is always zero. `iclforge_status_message()` gives a short text for a log.

| Codes | Cause |
|---|---|
| `ICLFORGE_ERROR_INVALID_ARGUMENT` (1) | An incorrect argument |
| `ICLFORGE_ERROR_OUT_OF_MEMORY` (2), `ICLFORGE_ERROR_INTERNAL` (3) | An exception in the library. No exception goes to your program. |
| `ICLFORGE_ERROR_UNSUPPORTED` (4) | The library does not contain this codec or container |
| `ICLFORGE_ERROR_ENCODE_*`, `ICLFORGE_ERROR_DECODE_*` | `iclforge::ac3::FrameError` and `iclforge::ac3::DecodeError` |
| `ICLFORGE_ERROR_SCAN_*`, `ICLFORGE_ERROR_EDIT_*` | `iclforge::ac3::io::ScanError` and `EditError` |
| `ICLFORGE_ERROR_AC4_DECODE_*`, `ICLFORGE_ERROR_AC4_ENCODE_*` | `iclforge::ac4::DecodeError` and `iclforge::ac4::EncodeError` |
| `ICLFORGE_ERROR_TRUEHD_*`, `ICLFORGE_ERROR_TRUEHD_ENCODE_*` | `iclforge::truehd::ErrorKind` and `EncodeErrorKind` |
| `ICLFORGE_ERROR_MUX_*`, `ICLFORGE_ERROR_DEMUX_*` | A container that the library cannot write or read |
| `ICLFORGE_ERROR_BURST_*` | An IEC 61937 burst |

**Handles.** Each `..._t` handle, such as `iclforge_encoder_t`, is a pointer to a hidden structure:

- You own it, and must release it with its `_destroy` function. `NULL` is permitted there, as for `free()`.
- A result with a variable size is also a handle, for example a decoded frame. Thus you do not have to know the size before the call. Read it with its functions, and then destroy it.
- If a call fails, it does not change the output pointer.

**Configurations.** Each configuration structure has an `_init()` function, which sets the same defaults as C++. Always call it, because a structure with only zeros is not correct (for example, a `dialnorm` of 0). Do not change the `reserved` fields: a `_create()` function refuses a value that is not 0. A `has_*` flag tells the library to read the related field.

**Versions.** Before v1.0, the ABI can change. For a newer version, compile your program again ([API stability](api-stability.md)). `iclforge_version()` gives the version of the library that is loaded.

## Encoding

```c
iclforge_encoder_config_t encoder_config;
iclforge_encoder_config_init(&encoder_config);   // same defaults as EncoderConfig{}
encoder_config.bitrate_kbps = 192;
encoder_config.acmod = ICLFORGE_ACMOD_2_0;        // L, R

iclforge_encoder_t* encoder = NULL;
iclforge_status_t status = iclforge_encoder_create(&encoder_config, &encoder);
```

The other fields of `iclforge_encoder_config_t` are:

| Field | Meaning |
|---|---|
| `sample_rate`, `lfe` | The sample rate and the LFE |
| `dialnorm` | 1 to 31 |
| `chbwcod`, `fgaincod` | The bandwidth code and the fast gain code. -1 selects them from the bit rate. |
| `coupling`, `cplbegf`, `cplendf` | Coupling. -1 selects the value automatically. |
| `fast_mdct` | The fast transform |
| `cmixlev`, `surmixlev` | The downmix levels |
| `drc_profile` | One of five DRC profiles (`ICLFORGE_DRC_FILM_STANDARD`, `..._SPEECH` and others), as in `forge` ([Metadata](metadata.md)). Special curves are only in C++. |
| `has_heavy`, `heavy` | Heavy compression (§7.7.2), as an `iclforge_heavy_config_t` |
| `has_drc2`, `drc2_profile`, `has_heavy2`, `heavy2` | The same for the second channel of dual mono |
| `dither`, `delta_allocation` | Dither and delta bit allocation. The two are on by default. |
| `search` | `ICLFORGE_ENCODER_SEARCH_NONE` (the default), `_DISTORTION` or `_PERCEPTUAL` |
| `info`, `alternate_bsi` | The service metadata ([below](#service-metadata)), or `NULL` |

`iclforge_encoder_encode_frame` takes one pointer for each of the `iclforge_encoder_channel_count(encoder)` channels. Each channel has exactly `ICLFORGE_SAMPLES_PER_FRAME` (1536) samples. The result is one syncframe:

```c
const float* channels[2] = {left, right};
iclforge_bytes_t* encoded = NULL;
status = iclforge_encoder_encode_frame(encoder, channels, 2, ICLFORGE_SAMPLES_PER_FRAME, &encoded);
/* iclforge_bytes_data(encoded) / iclforge_bytes_size(encoded), then iclforge_bytes_destroy(encoded) */
```

## E-AC-3 encoding (multiple substreams, Annex E tools)

`iclforge_eac3_encoder_t` and `iclforge_eac3_access_unit_encoder_t` are the same as `FrameEncoder` and `AccessUnitEncoder` in `iclforge::ac3::eac3`. [Encoding E-AC-3](encoding-eac3.md) describes the fields. `iclforge_eac3_frame_config_t` has these:

- the sample rate (also the three reduced rates of `fscod2`), the bit rate, `acmod` and `lfe`
- the Annex E tools (`auto_tools`, and flags such as `coupling`, `spx` and `aht`)
- the substream (`strmtyp`, `substreamid`, `chanmap`, `ac3_frmsizecod`)
- the length of the frame (`numblkscod`) and a variable bit rate (`has_vbr`, `vbr`)
- the bit allocation, the search, DRC and heavy compression, as in `iclforge_encoder_config_t`
- the service metadata (`mixing`, `info`).

```c
iclforge_eac3_frame_config_t config;
iclforge_eac3_frame_config_init(&config);   // same defaults as FrameConfig{}
config.bitrate_kbps = 192;
config.acmod = ICLFORGE_ACMOD_2_0;           // L, R

iclforge_eac3_encoder_t* encoder = NULL;
iclforge_status_t status = iclforge_eac3_encoder_create(&config, &encoder);
```

`iclforge_eac3_encoder_encode_frame` has two optional inputs. One is an `iclforge_eac3_frame_metadata_t*` (with `NULL`, the encoder calculates the values of §7.7). The other is an EMDF payload. With the default `numblkscod`, a frame has `ICLFORGE_SAMPLES_PER_FRAME` samples. A smaller value gives 256, 512 or 768 samples. `iclforge_eac3_encoder_samples_per_frame()` and `iclforge_eac3_access_unit_encoder_samples_per_frame()` give the number for your configuration.

```c
const float* channels[2] = {left, right};
iclforge_bytes_t* encoded = NULL;
status = iclforge_eac3_encoder_encode_frame(encoder, channels, 2, ICLFORGE_SAMPLES_PER_FRAME,
                                             NULL, NULL, 0, &encoded);
```

For a layout wider than 5.1, use `iclforge_eac3_access_unit_encoder_t`. It takes one independent configuration and a maximum of 8 dependent ones. `ICLFORGE_CHANMAP_71_REAR`, `_512_HEIGHT` and `_TOP_QUAD` are the channel maps for 7.1, 5.1.2 and 5.1.4:

```c
iclforge_eac3_frame_config_t independent, dependent;
iclforge_eac3_frame_config_init(&independent);
independent.bitrate_kbps = 448;
independent.acmod = ICLFORGE_ACMOD_3_2;
independent.lfe = 1;

iclforge_eac3_frame_config_init(&dependent);
dependent.bitrate_kbps = 192;
dependent.acmod = ICLFORGE_ACMOD_2_0;
dependent.has_chanmap = 1;
dependent.chanmap = ICLFORGE_CHANMAP_512_HEIGHT;   // Vhl, Vhr -> 5.1.2

iclforge_eac3_access_unit_encoder_t* au_encoder = NULL;
status = iclforge_eac3_access_unit_encoder_create(&independent, &dependent, 1, &au_encoder);
```

`iclforge_eac3_access_unit_encoder_encode` takes the channels of all the substreams. First come those of the independent one, with the LFE last. Then come those of each dependent, in the sequence of its `chanmap`. The result is an `iclforge_eac3_access_unit_t`. `..._data` and `..._size` give the bytes, and `..._substream_count` and `..._substream_bytes` give the substreams.

Full program: [`examples/capi_encode_eac3.c`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/capi_encode_eac3.c).

## Atmos encoding

`iclforge_atmos_encoder_t` encodes mono objects into a 5.1 E-AC-3 bed with OAMD and JOC. An older decoder plays the bed. The number of objects is constant. For each frame, give one signal of 1536 samples and one position for each object:

```c
iclforge_atmos_config_t config;
iclforge_atmos_config_init(&config);

iclforge_atmos_encoder_t* encoder = NULL;
status = iclforge_atmos_encoder_create(&config, 1, &encoder);

iclforge_object_placement_t placement;
iclforge_object_placement_init(&placement);
placement.x = 0.75;  /* right side of the room */
const float* objects[1] = {mono_object};

iclforge_bytes_t* unit = NULL;
status = iclforge_atmos_encoder_encode_frame(
    encoder, objects, 1, ICLFORGE_SAMPLES_PER_FRAME, &placement, 1, &unit);
/* write iclforge_bytes_data(unit), iclforge_bytes_size(unit) */
iclforge_bytes_destroy(unit);
iclforge_atmos_encoder_destroy(encoder);
```

The positions are relative to the room. `x` and `y` are from 0 to 1, and `z` is from -1 to 1 ([Spatial & Atmos objects](spatial-and-atmos.md)). The C API does not sign the objects. For that, use C++ or the CLI ([Object signing](signing.md)).

## Decoding

`iclforge_decoder_t` is for AC-3, and `iclforge_eac3_decoder_t` is for E-AC-3 and Atmos. Read the result with its functions, and then destroy it:

```c
iclforge_decoder_config_t decoder_config;
iclforge_decoder_config_init(&decoder_config);   // drc_scale 0.0, heavy_compression 0
iclforge_decoder_t* decoder = NULL;
status = iclforge_decoder_create(&decoder_config, &decoder);

iclforge_decoded_frame_t* decoded = NULL;
status = iclforge_decoder_decode_frame(decoder, data, size, &decoded);
int channels = (int)iclforge_decoded_frame_channel_count(decoded);
const float* left = iclforge_decoded_frame_channel_samples(decoded, 0);
iclforge_decoded_frame_destroy(decoded);
iclforge_decoder_destroy(decoder);
```

- **The configuration** is the same for the two. `drc_scale` (0.0 to 1.0) is the quantity of DRC (§7.7.1), and `heavy_compression` turns on heavy compression.
- **A decoded frame** also gives its sample rate, bit rate, `acmod`, `lfe`, `dialnorm`, `compr`, `dynrng`, `samples_per_channel` and `block_switched`. `has_compr` tells you if the stream has a `compr`. For 1+1, there is a second set (`..._dialnorm2`, `..._compr2`, `..._dynrng2`).
- **E-AC-3 can hold a frame.** If the result is `ICLFORGE_OK` and the pointer is `NULL`, the transient pre-noise processing holds the PCM ([Decoding](decoding.md)). This is not an error. At the end of the stream, call `iclforge_eac3_decoder_flush()`.

- **Short frames.** An E-AC-3 frame can have less than 1536 samples. `iclforge_decoded_substream_samples_per_channel()` and `iclforge_decoded_access_unit_samples_per_channel()` give the length of the PCM.

### Caller-buffer decode (no per-call allocation)

`iclforge_decoder_decode_frame_into` and `iclforge_eac3_decoder_decode_access_unit_into` write the PCM into your memory. Use them if your program cannot allocate during a decode. The handle has all the other data of the frame:

```c
float* channels[ICLFORGE_DECODER_MAX_CHANNELS];
float storage[ICLFORGE_DECODER_MAX_CHANNELS][ICLFORGE_SAMPLES_PER_FRAME];
for (size_t i = 0; i < ICLFORGE_DECODER_MAX_CHANNELS; i++) channels[i] = storage[i];

iclforge_decoded_frame_t* decoded = NULL;
status = iclforge_decoder_decode_frame_into(decoder, data, size, channels,
                                             ICLFORGE_DECODER_MAX_CHANNELS,
                                             ICLFORGE_SAMPLES_PER_FRAME, &decoded);
/* decoded's own channel_count() is 0 - the samples are already in `storage` */
```

- Always supply the maximum number of channels, because the header of the frame gives the correct number. This is `ICLFORGE_DECODER_MAX_CHANNELS` (6) or `ICLFORGE_EAC3_DECODER_MAX_CHANNELS` (16). Each has `ICLFORGE_SAMPLES_PER_FRAME` samples. The decoder does not change the channels that it does not need.
- If the E-AC-3 decoder holds a frame, it returns `ICLFORGE_OK` and `NULL`, and does not change your memory.
- `iclforge_eac3_decoder_flush()` always returns memory of the library. It gives the result for each substream, and not for a full programme.

## Service metadata

The encoders write these structures, and the decoders fill the same ones. [Metadata](metadata.md) describes the fields.

| Structure | Contents | AC-3 encoder | E-AC-3 encoder | Decoders |
|---|---|---|---|---|
| `iclforge_bsi_info_t` | The type of service, Dolby Surround, the mixing room, copyright, the time code | `info` | `info` | `iclforge_decoded_frame_info()`, `..._substream_info()`, `..._access_unit_info()` |
| `iclforge_mix_metadata_t` | The downmix levels, the programme gains, the mixing data, pan | No | `mixing` | `iclforge_decoded_substream_mixing()`, `..._access_unit_mixing()` |
| `iclforge_alternate_bsi_t` | Annex D: the downmix levels, Surround EX, headphones | `alternate_bsi` | No | `iclforge_decoded_frame_alternate_bsi()` |

```c
iclforge_mix_metadata_t mixing;
iclforge_mix_metadata_init(&mixing);
mixing.dmixmod = ICLFORGE_DOWNMIX_MODE_LORO;
mixing.has_lfemixlevcod = 1;
mixing.lfemixlevcod = 10;                    /* 0 dB */

iclforge_bsi_info_t info;
iclforge_bsi_info_init(&info);
info.bsmod = ICLFORGE_BITSTREAM_MODE_COMMENTARY;

config.mixing = &mixing;                     /* read only while _create() runs */
config.info = &info;
```

- **Not sent.** With `NULL`, an E-AC-3 stream does not have that group. An AC-3 stream always has the information fields, and `NULL` gives the defaults.
- **Errors.** `_create()` returns `ICLFORGE_ERROR_INVALID_ARGUMENT` for a value that an enumeration does not have. A number out of its range gives `ICLFORGE_ERROR_ENCODE_INVALID_BSI` or `..._INVALID_MIX_LEVEL` at the first frame.
- **Reading.** A function for an optional group returns 1 and fills your structure, or returns 0 and does not change it.

## Karaoke streams (Annex C)

An AC-3 stream with `bsmod` 7 and more than one channel is an Annex C karaoke stream (ETSI TS 102 366). It has L and R, a guide melody M in the centre, and one or two vocals V1 and V2 in the surrounds ([Karaoke](../karaoke/index.md)). A decoder from `iclforge_decoder_create` plays the vocals in the rear speakers. `iclforge_decoder_create_with_karaoke` plays them correctly:

```c
iclforge_decoder_config_t decoder_config;
iclforge_decoder_config_init(&decoder_config);

iclforge_karaoke_config_t karaoke;
iclforge_karaoke_config_init(&karaoke);          // off, both vocals, every level 0 dB
karaoke.reproduction = ICLFORGE_KARAOKE_CAPABLE; // C.2.3.2, Table C.2.3
karaoke.vocals = ICLFORGE_KARAOKE_VOCALS_V1;     // NONE, V1, V2 or BOTH
karaoke.melody_db = -6.0;                        // the guide melody 6 dB under the table

iclforge_decoder_t* decoder = NULL;
status = iclforge_decoder_create_with_karaoke(&decoder_config, &karaoke, &decoder);

iclforge_decoded_frame_t* decoded = NULL;
status = iclforge_decoder_decode_frame(decoder, data, size, &decoded);
if (iclforge_decoded_frame_karaoke_reproduced(decoded)) {
    /* three channels (four with the LFE): L, C, R in coded order, where five were coded.
       iclforge_decoded_frame_output_acmod() is ICLFORGE_ACMOD_3_0 and
       iclforge_decoded_frame_acmod() still says 3/2. */
}
```

| Reproduction | Result |
|---|---|
| `ICLFORGE_KARAOKE_OFF` | The same as `iclforge_decoder_create` |
| **`ICLFORGE_KARAOKE_AWARE`** (C.2.3.1, Table C.2.2) | L, C and R, with M in the centre and the vocals at the surround level of the stream |
| **`ICLFORGE_KARAOKE_CAPABLE`** (C.2.3.2, Table C.2.3) | The listener selects the vocals and the level of each part |

**Levels.** `melody_db`, `vocal1_db` and `vocal2_db` are only for the capable decoder. They are in dB relative to Table C.2.3, from `ICLFORGE_KARAOKE_MIN_LEVEL_DB` (-24, which is off) to `ICLFORGE_KARAOKE_MAX_LEVEL_DB` (+12).

- 0 gives exactly the values of the table.
- A value out of the range becomes the nearest limit, and a value that is not a number becomes 0 dB.
- If one part is very loud, the others become quieter, because the sum of the coefficients of an output is a maximum of 1.

**What the channels are.** The output has fewer channels than the stream. Do not use `iclforge_decoded_frame_acmod()` for the output layout. Use these functions:

- `iclforge_decoded_frame_output_acmod()` and `..._output_lfe()` give the layout of the output.
- `..._is_karaoke()` and `..._bsmod()` give the type of the stream.
- `..._karaoke_reproduced()` tells you if the decoder changed the layout.

`iclforge_decoder_decode_frame_into` also writes the channels of the output. A frame that is not karaoke does not change. The output is 3/0. There is no stereo or mono output, and no karaoke for E-AC-3 and AC-4.

## Lyrics

`iclforge_lyrics_parse` reads the bytes of a lyrics file. Your program reads the file. The function identifies the format from the contents:

- LRC in UTF-8, or in UTF-16 with a byte-order mark. It can have word times (`<mm:ss.xx>`) and the `V1:` and `V2:` marks of a duet.
- SubRip `.srt`, Advanced SubStation Alpha `.ass` with karaoke tags, and MIDI karaoke `.kar`.

```c
iclforge_lyrics_t* lyrics = NULL;
status = iclforge_lyrics_parse(bytes, size, /* duration_ms, or -1 */ -1, &lyrics);
if (status == ICLFORGE_ERROR_LYRICS_UNREADABLE) {
    fprintf(stderr, "%s\n", iclforge_lyrics_error_message());   /* "... is not UTF-8 or UTF-16" */
}

for (size_t i = 0; i < iclforge_lyrics_line_count(lyrics); i++) {
    printf("%lld %s\n", (long long)iclforge_lyrics_line_start_ms(lyrics, i),
           iclforge_lyrics_line_text(lyrics, i));
}

iclforge_lyrics_position_t at;
iclforge_lyrics_position(lyrics, playing_ms, /* the singer's nudge */ 0, &at);
if (at.has_line && at.in_line) { /* line at.line, and at.word when at.has_word, at.fraction through it */ }
iclforge_lyrics_destroy(lyrics);
```

- Times are in milliseconds from the start of the song, with the `[offset:]` of the file.
- `iclforge_lyrics_position` has no state, and thus a seek is only a new position. A positive `delay_ms` shows the words later.
- `iclforge_lyrics_word_state` tells you if the singer sang the word, sings it now, or did not sing it yet.
- A code page (Latin-1, Windows-1255) or UTF-32 is an error with a text. The text is for the calling thread, and is valid until its next parse. The other strings are valid until you destroy the lyrics.
- The writer, the editor functions, the CD+G picture and the search for a file are only in C++.

## Object audio (OAMD + JOC)

A decoded substream or access unit can have Atmos objects. `iclforge_decoded_substream_has_object_metadata()` and `iclforge_decoded_access_unit_has_object_metadata()` tell you this. Other functions give the data:

| Function | Result |
|---|---|
| `program_dynamic_only`, `program_lfe`, `program_bed` | The structure of the programme |
| `..._dynamic_object` | The position and the gain of an object |
| `..._object_audio`, `..._object_audio_count` | The audio that JOC reconstructed |

In a programme with only dynamic objects, which our encoder writes, the audio and the objects have the same sequence. In a programme with a bed, the audio is that of the bed channels. Only C++ tells you which channel is which (`DecodedSubstream::object_indices`, `iclforge::objects::oba::joc_object_indices`). For the meaning of the values, refer to [Spatial & Atmos objects](spatial-and-atmos.md).

## Latency

`iclforge_latency_t` has the four parts of the delay ([Encoding AC-3](encoding-ac3.md#latency)): `frame_samples`, `transform_samples`, `lookahead_samples` (always zero) and `holdback_samples`. The last is one frame or zero, for the transient pre-noise processing of E-AC-3 (§3.7).

- **Encoders.** `iclforge_encoder_latency`, `iclforge_eac3_encoder_latency`, `iclforge_eac3_access_unit_encoder_latency` and `iclforge_atmos_encoder_latency` fill this structure. Each also has a `..._latency_samples` function for the sum. `iclforge_atmos_encoder_bed_latency` is for the 5.1 bed that an older decoder plays.
- **Conversion.** `iclforge_latency_total_samples` adds the parts. `iclforge_latency_ms(samples, sample_rate)` gives the time. For all AC-3 configurations, it is 1792 samples, or 37.33 ms at 48 kHz.
- **Decoders.** `iclforge_decoder_latency_samples` is always 0. `iclforge_eac3_decoder_latency_samples` is 0 until the decoder holds a frame, and then one frame.
- **AC-4.** Use `iclforge_ac4_encoder_delay_samples`, `iclforge_ac4_encoder_decoder_delay_samples` and `iclforge_ac4_decoder_latency_samples` ([AC-4](#ac-4)).

## Stream scan

These functions divide a stream, and do not examine its contents:

- `iclforge_split_frames` finds the syncframes, and `iclforge_split_access_units` finds the access units. The result is an `iclforge_spans_t`, with an offset and a length for each. Read it with `iclforge_spans_count` and `iclforge_spans_get`, and release it with `iclforge_spans_destroy`.
- `iclforge_stream_bsid` reads the `bsid` of one frame.

`iclforge_scan` reads the contents, but does not decode the audio. It gives the sample rate, the layout, and each programme (a maximum of eight in E-AC-3, §E2.3.1.2). It also gives the fields that a container needs for its DVB and ATSC descriptors:

```c
iclforge_scanned_stream_t* scanned = NULL;
status = iclforge_scan(stream, stream_size, &scanned);

iclforge_acmod_t acmod = iclforge_scanned_stream_acmod(scanned);
int channels = iclforge_scanned_stream_channels(scanned);  /* RENDERED, dependents folded in */

for (size_t i = 0; i < iclforge_scanned_stream_access_unit_count(scanned); i++) {
    iclforge_span_t unit = iclforge_scanned_stream_access_unit(scanned, i);
    /* stream + unit.offset, unit.length -> that access unit's bytes */
}
iclforge_scanned_stream_destroy(scanned);
```

- The offsets are positions in your buffer. Keep the buffer, and do not change it, while you use the result.
- The usual functions describe the first programme. For the others, use `iclforge_scanned_stream_programme_*`.
- **Timing.** There are functions for the access unit at a sample or a second, for the total duration, and for a constant unit length. In E-AC-3, the length can change (`numblkscod`). To get the start in seconds, divide the start sample by the sample rate.

## Loudness, level and QC metering

There are three independent groups. `forge` and Forge GUI use the same C++ functions.

**`iclforge_loudness_meter_t`** measures BS.1770 loudness (integrated, momentary and short-term), the loudness range of EBU Tech 3342, and the true peak:

- `iclforge_loudness_meter_create` takes an `acmod` and an LFE flag. For a wider layout, `iclforge_loudness_meter_create_for_chanmap` takes a Table E2.5 channel map (BS.1770-5 Annex 3).
- `iclforge_loudness_meter_push` takes any number of samples.
- Each measurement has a `has_*` function and a value function, because it needs a minimum quantity of audio.
- `iclforge_dialnorm_from_lkfs` changes the result into a dialnorm (§5.4.2.8).

**`iclforge_level_meter_t`** measures the peak, the RMS and the clipping of each channel:

- `iclforge_level_meter_create` takes the `acmod`, the LFE flag, the sample rate and the number of channels (0 for that of the `acmod`). It also takes optional `iclforge_level_meter_ballistics_t` settings. The defaults are 300 ms for the RMS, 20 dB/s for the decay, and 1200 ms for the hold.
- `iclforge_level_meter_process` takes planar channels, and `..._reset` starts again.
- `iclforge_level_meter_level` is the live value (`peak_db`, `hold_db`, `rms_db`, `clipped`). `iclforge_level_meter_summary` is the exact result for the full run. The minimum is `ICLFORGE_LEVEL_METER_FLOOR_DB` (-120 dB).
- Interleaved input, the names of the channels and the energy vector are only in C++.

**The QC limits** are the five specifications of `forge qc`: `ebu-r128-s2`, `atsc-a85`, `atsc-a85-streaming`, `netflix` and `apple-music-atmos`.

- `iclforge_qc_preset`, `iclforge_qc_preset_name` and `iclforge_parse_qc_preset` give the limits. `iclforge_qc_preset_count` is the number of specifications.
- An `iclforge_qc_preset_t` has `target_lkfs`, `tolerance_lu`, `max_true_peak_dbtp`, `loudness_limit` (a band or a maximum) and the `source` document.
- `iclforge_evaluate_qc_gate` compares the measurements with the limits. If a measurement is not available, that part does not pass.
- `iclforge_qc_verdict_pass` is 1 if the two parts pass.

## AC-4

`iclforge_ac4_decoder_t` and `iclforge_ac4_encoder_t` are the same as `iclforge::ac4::Decoder` and `iclforge::ac4::Encoder` (ETSI TS 103 190-1 V1.4.1, TS 103 190-2 V1.3.1). [AC-4](ac4.md) describes the C++ library, and the [header](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/capi/include/iclforge_c/iclforge.h) has all the functions.

**A library without AC-4.** The header always declares these functions. If the library was built with `ICLFORGE_BUILD_AC4` off, each function returns `ICLFORGE_ERROR_UNSUPPORTED` (4), and `_create()` leaves the pointer `NULL`. `ICLFORGE_HAS_AC4` in `iclforge_c/version.h` tells you which library you compiled against.

**Status codes:**

| Codes | Names |
|---|---|
| `ICLFORGE_ERROR_AC4_DECODE_*` (60 to 64) | `TRUNCATED`, `INVALID_TOC`, `INVALID_STREAM`, `UNSUPPORTED`, `MISSING_IFRAME` |
| `ICLFORGE_ERROR_AC4_ENCODE_*` (80, 81) | `INVALID_CONFIG`, `INVALID_INPUT` |
| `ICLFORGE_ERROR_AC4_SIGNING` (82) | An error in the content signature |

**The encoder** writes mono, stereo, 5.0, 5.1, 5.0.4 and 5.1.4, and objects ([Encoding objects](#encoding-objects)):

```c
iclforge_ac4_encoder_config_t config;
iclforge_ac4_encoder_config_init(&config);  // channels 2, 48000 Hz, frame_rate_index 13, 192 kbps
config.channels = 6;                         // 5.1: L R C LFE Ls Rs
config.bitrate_kbps = 256;

iclforge_ac4_encoder_t* encoder = NULL;
iclforge_status_t status = iclforge_ac4_encoder_create(&config, &encoder);
```

`iclforge_ac4_encoder_encode` takes one pointer for each channel, with any number of samples. The encoder divides them into frames, and the result has the frames that are complete:

```c
const float* channels[6] = {l, r, c, lfe, ls, rs};
iclforge_ac4_encoded_frame_t** frames = NULL;
size_t count = 0;
status = iclforge_ac4_encoder_encode(encoder, channels, 6, samples_per_channel, &frames, &count);
/* iclforge_ac4_encoded_frame_data(frames[i]) / ..._size(frames[i]): one raw AC-4 frame each */
iclforge_ac4_encoded_frame_array_destroy(frames, count);
```

- `iclforge_ac4_encoder_flush` completes the last frame and returns the remaining output.
- An `iclforge_ac4_encoded_frame_t` gives `_data`, `_size`, `_samples` (for each channel) and `_iframe`.
- `iclforge_ac4_encoder_codec_mode` is the mode that `ICLFORGE_AC4_CODEC_AUTO` selected.
- `iclforge_ac4_encoder_delay_samples` is the silence before the input. `iclforge_ac4_encoder_decoder_delay_samples` is the additional delay of a decoder. The two are at the input rate.
- `iclforge_ac4_encoder_refusal_reason()` gives the first rule that a configuration does not follow, or an empty string.

**For a container,** `iclforge_ac4_encoder_toc` returns an `iclforge_ac4_toc_t`:

- `iclforge_ac4_build_dac4` writes the `dac4` box. If it cannot describe the stream, the box is empty, and `iclforge_ac4_dac4_refusal` gives the reason.
- `iclforge_ac4_media_timing` and `iclforge_ac4_samples_per_frame` give the timing of the track.
- `iclforge_ac4_sync_frame` adds the sync word of Annex G.3.1 and an optional CRC, for an `.ac4` file or MPEG-2 TS.

**More fields.** `iclforge_ac4_encoder_config_t` also has these. The library reads the arrays and the structures only during `iclforge_ac4_encoder_create()`.

- `iframes`: the numbers of the frames that must be I-frames, from 0
- `fragment_starts`: the starts of the MP4 fragments, in samples of the output
- `experimental`: the flags `aspx_balance`, `aspx_varvar`, `aspx_interleave`, `coding_configs`, `seven_x`, `acpl`, `back_pair`, `ajcc`, `objects`, `nine_x_4`, `drc_gains`, `three_zero`, `noise_fill`, `frame_rate_fraction` and `twenty_two_two`
- `loudness`, `drc`, `downmix` and `dialogue`: the metadata of the stream. The stream has a group only if its pointer is not `NULL`.
- `substreams` and `presentations`: the parts of the programme, and the mixes that a player can select.

**Substreams and presentations.** This stream has music and effects, and a dialogue in two languages. The player selects the language:

```c
iclforge_ac4_substream_config_t parts[3];
for (size_t i = 0; i < 3; ++i) {
    iclforge_ac4_substream_config_init(&parts[i]);
    parts[i].channels = i == 0 ? 2 : 1;
    parts[i].has_content = 1;
    parts[i].content = i == 0 ? ICLFORGE_AC4_CONTENT_MUSIC_AND_EFFECTS : ICLFORGE_AC4_CONTENT_DIALOGUE;
}
parts[1].language = "en";
parts[2].language = "de";

static const int english[] = {0, 1};  /* indices into `parts` */
static const int german[] = {0, 2};
iclforge_ac4_presentation_config_t mixes[2];
for (size_t i = 0; i < 2; ++i) {
    iclforge_ac4_presentation_config_init(&mixes[i]);
    mixes[i].has_config = 1;
    mixes[i].config = 0;  /* music and effects with dialogue */
    mixes[i].substreams = i == 0 ? english : german;
    mixes[i].substream_count = 2;
}

config.bitrate_kbps = 384;
config.substreams = parts;
config.substream_count = 3;
config.presentations = mixes;
config.presentation_count = 2;
/* encode() now takes four channels: L, R, English, German */
```

Each structure has an `_init` function. Each optional value has a `has_` field, and the library ignores the value if that field is 0. [AC-4](ac4.md#encoding-a-stream) describes the same fields in C++.

**Dialogue as a separate signal.** With `ICLFORGE_AC4_DIALOGUE_SOURCE_STEM`, use `iclforge_ac4_encoder_encode_dialogue()`. It takes the programme, and the dialogue in it.

**Content signature.** `iclforge_ac4_sign_stream` and `iclforge_ac4_verify_stream` are for a raw `.ac4` stream. You supply the private key, the certificates and the trust anchors in memory, as PEM or DER. The library reads no files, and contains no key.

- If the verification *ran*, the result is `ICLFORGE_OK`. The `iclforge_ac4_signature_outcome_t` then gives its result, and only `_VALID` is correct. The others are `_UNTRUSTED`, `_NONE`, `_UNREADABLE`, `_CHAIN_REJECTED`, `_INVALID`, `_CONTENT_ALTERED`, `_METADATA_ALTERED` and `_REFUSED_BY_POLICY`. `out_detail` has the first error as text.
- `ICLFORGE_ERROR_AC4_SIGNING` has three causes: the stream is not raw AC-4, it has a signature, or the key does not agree with the certificates.
- `ICLFORGE_ERROR_INVALID_ARGUMENT` means that the library cannot read a key, a certificate or a date.
- A signature with your own key does not connect to the root of Dolby or PACE ([Signing](signing.md#in-the-c-api)).

### Encoding objects

With an objects configuration, the stream is one object substream. Each object has one channel of PCM and one `iclforge_ac4_object_config_t`. It is a bed object (`iclforge_ac4_bed_channel_t`), a dynamic object or the LFE.

**Properties.** `iclforge_ac4_object_properties_t` has the metadata at the first sample, and the decoder returns the same structure. The fields are the position, gain, priority, size, zone mask, screen factor, depth exponent, distance, divergence and headphone render mode. The header gives the range and the steps of each.

- Call `iclforge_ac4_object_properties_init()`. The encoder refuses a structure with only zeros.
- The stream has one group of fields for the depth exponent and the screen factor. Thus, if the depth exponent is not 1, the screen factor must be 1/8 or more. If not, the error is `..._INVALID_CONFIG`, or `..._INVALID_INPUT` for an update.

**The code.** The default is A-JOC, with a downmix of `downmix_signals` signals or a static 5.0 or 5.1 bed. `coding` can also select direct-coded objects. The object substream is experimental, and you must also set `experimental.objects`:

```c
iclforge_ac4_object_config_t objects[3];
for (int i = 0; i < 3; ++i) iclforge_ac4_object_config_init(&objects[i]);  // dynamic, room centre
objects[0].properties.x = 0.1;
objects[0].properties.y = 0.2;
objects[0].properties.gain_db = -3.0;
objects[1].lfe = 1;
objects[2].has_bed = 1;
objects[2].bed = ICLFORGE_AC4_BED_LEFT;

iclforge_ac4_objects_config_t scene;
iclforge_ac4_objects_config_init(&scene);  // A-JOC over a computed downmix
scene.objects = objects;
scene.object_count = 3;

iclforge_ac4_encoder_config_t config;
iclforge_ac4_encoder_config_init(&config);
config.bitrate_kbps = 256;
config.experimental.objects = 1;
config.objects = &scene;
```

**Updates.** `iclforge_ac4_encoder_encode_objects` takes one array of PCM for each object, and the changes of the metadata in any sequence. An `iclforge_ac4_object_metadata_update_t` starts at an input sample of that call. It moves the object to the new properties during `ramp_samples` (0 to 2047, or 2048). In the decoder, the time of the update is correct to 32 samples.

```c
iclforge_ac4_object_metadata_update_t move;
iclforge_ac4_object_metadata_update_init(&move);
move.object = 0;
move.sample = 5000;
move.ramp_samples = 1024;
move.properties.x = 0.75;
move.properties.gain_db = -12.0;
status = iclforge_ac4_encoder_encode_objects(encoder, pcm, 3, samples, &move, 1, &frames, &count);
```

**The limits:**

- 1 to `ICLFORGE_AC4_MAX_OBJECTS` (64) objects. A maximum of one is the LFE, and one or more are not.
- Only `frame_rate_index` 13 (frames of 2048 samples).
- The A-JOC downmix has 1 to `ICLFORGE_AC4_MAX_DOWNMIX_SIGNALS` (11) signals, and not more than the number of full-band objects. It can also be a static bed.
- Direct-coded objects are dynamic objects and the LFE, without bed objects.
- The codec mode is `AUTO`, `SIMPLE` or `ASPX`.

The error is `ICLFORGE_ERROR_AC4_ENCODE_INVALID_INPUT` if an update names an unknown object, is before the first sample, or has a property out of its range.

### Decoding

`iclforge_ac4_decoder_config_t` has these parts, each with an `_init()`:

- `output` (`iclforge_ac4_output_config_t`): the level, the DRC mode, headphones, dialogue enhancement, the downmix, the LFE mix and the two mix gains ([the controls](ac4.md#the-controls))
- `presentation` (`iclforge_ac4_presentation_choice_t`)
- `concealment`, `level` and `decoding`.

```c
iclforge_ac4_decoder_config_t config;
iclforge_ac4_decoder_config_init(&config);
config.output.has_output_level_dbfs = 1;
config.output.output_level_dbfs = -24.0;      /* Lout: the level the stream's dialnorm is taken to */
config.output.downmix = ICLFORGE_AC4_DOWNMIX_STEREO;
config.presentation.language = "en";          /* read during the call, not kept */

iclforge_ac4_decoder_t* decoder = NULL;
iclforge_status_t status = iclforge_ac4_decoder_create(&config, &decoder);

iclforge_ac4_decoded_frame_t* decoded = NULL;
status = iclforge_ac4_decoder_decode(decoder, frame, frame_size, &decoded);
if (status == ICLFORGE_OK && decoded != NULL) {
    size_t samples = iclforge_ac4_decoded_frame_samples_per_channel(decoded);
    for (size_t ch = 0; ch < iclforge_ac4_decoded_frame_channel_count(decoded); ++ch) {
        const float* pcm = iclforge_ac4_decoded_frame_channel_samples(decoded, ch);
        iclforge_ac4_speaker_t speaker = iclforge_ac4_decoded_frame_speaker(decoded, ch);
        /* `samples` floats in `pcm`, for `speaker` */
    }
    iclforge_ac4_decoded_frame_destroy(decoded);
} else if (status != ICLFORGE_OK) {
    /* iclforge_ac4_decoder_refusal_reason(decoder) says why, in words */
}
```

**The input** of `iclforge_ac4_decoder_decode` is one `raw_ac4_frame`: an MP4 sample, or the payload of a sync frame. The C API has no function to divide a stream into sync frames.

**The output** is an `iclforge_ac4_decoded_frame_t*`. If it is `NULL` with `ICLFORGE_OK`, there is no output yet. This is not an error.

- The length of a frame changes with the frame rate. Read it with `iclforge_ac4_decoded_frame_samples_per_channel()`.
- The frame also gives `_sample_rate_hz`, `_sequence_counter`, `_presentation_index`, `_has_presentation_id` and `_presentation_id`.
- If the decoder replaced a damaged frame, `_has_concealed`, `_concealment_action` and `_concealment_error` tell you.

**More functions of the decoder:**

| Function | Use |
|---|---|
| `iclforge_ac4_decoder_set_output`, `_set_presentation` | Change the output or the presentation from the next frame. No I-frame is necessary. |
| `iclforge_ac4_decoder_presentation_count`, and the functions with an index | Read the presentations of the last frame: the id, the name, the language, the speakers, and if the decoder can decode it. The strings are valid until the next decode. |
| `iclforge_ac4_decoder_metadata_loudness` | Reads the loudness of the selected presentation |
| `iclforge_ac4_decoder_reset` | Removes all the state |
| `iclforge_ac4_decoder_latency_samples` | The delay of the decoder at the output rate. It is 0 before the first frame. |
| `iclforge_ac4_decoder_refusal_reason` | The reason why the last call failed, gave nothing, or gave a replacement frame |

**Objects.** `iclforge_ac4_decoded_frame_object_*` gives the type, the LFE flag, the speaker, the samples and the properties at the first sample. `iclforge_ac4_decoded_frame_object_update_count` and `_update` give the changes in the frame. The sequence is: the LFE, the bed objects, and then the dynamic objects. In each group, it is that of the configuration.

**Tests.** `libs/capi/tests/test_capi.cpp` encodes an A-JOC scene and a direct-coded one with the C API and with C++, and the bytes must be the same. It decodes them and compares the objects and the time of an update. It also tests the limits, the refusals, the I-frames, each experimental flag and `NULL` arguments.

## TrueHD and MLP

`iclforge_truehd_decoder_t` and `iclforge_truehd_encoder_t` are the same as the classes in `iclforge::truehd` ([TrueHD and MLP](truehd.md)). The [header](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/capi/include/iclforge_c/iclforge.h) has all the functions.

- If the library was built with `ICLFORGE_BUILD_TRUEHD` off, each function returns `ICLFORGE_ERROR_UNSUPPORTED` (4). `ICLFORGE_HAS_TRUEHD` in `iclforge_c/version.h` tells you.
- The codes 100 to 114 (`ICLFORGE_ERROR_TRUEHD_*`) are those of the decoder.
- The codes 120 to 125 (`ICLFORGE_ERROR_TRUEHD_ENCODE_*`) are those of the encoder: `INVALID_CONFIG`, `BAD_INPUT`, `UNSUPPORTED`, `RATE_EXCEEDED`, `VERIFY_FAILED` and `INTERNAL`.
- `iclforge_truehd_decoder_last_error_detail()` and `iclforge_truehd_encoder_last_error_detail()` give a text for the last error.

**The samples are integers,** because the codec is lossless. `iclforge_truehd_decoded_pcm()` is interleaved `int32_t`. Each value has 24 bits, and those of a 16-bit stream are multiples of 256.

**Access units.** The decoder takes one full access unit at a time. `iclforge_truehd_scan()` finds the units in a `.thd` or `.mlp` file, as offsets in your buffer. In MP4 and Matroska, each sample is one unit.

**Length and seek.** `iclforge_truehd_scanned_stream_create()` gives the sample rate, the number of samples, the duration, and the units at which a decoder can start. The structure has only numbers, and any number of threads can read it. To go to a sample:

1. Call `iclforge_truehd_scanned_stream_restart_for_sample()`. It gives the number and the offset of a unit.
2. Decode from that offset. The first sample is the number of the unit multiplied by `iclforge_truehd_scanned_stream_samples_per_unit()`.

```c
iclforge_truehd_stream_info_t info;
iclforge_status_t status = iclforge_truehd_probe(stream, size, &info);  /* rate, substreams, channels */

iclforge_truehd_units_t* units = NULL;
status = iclforge_truehd_scan(stream, size, &units);

iclforge_truehd_decoder_config_t config;
iclforge_truehd_decoder_config_init(&config);  /* the best presentation, strict checks */
iclforge_truehd_decoder_t* decoder = NULL;
status = iclforge_truehd_decoder_create(&config, &decoder);

for (size_t i = 0; i < iclforge_truehd_units_count(units); ++i) {
    iclforge_truehd_decoded_t* decoded = NULL;
    status = iclforge_truehd_decoder_decode(decoder, stream + iclforge_truehd_units_offset(units, i),
                                            iclforge_truehd_units_size(units, i), &decoded);
    if (status != ICLFORGE_OK) {
        /* iclforge_truehd_decoder_last_error_detail(decoder) says why, in words */
        break;
    }
    if (decoded == NULL) {
        continue;  /* no restart header yet: a stream joined part way gives nothing first */
    }
    size_t values = (size_t)iclforge_truehd_decoded_samples(decoded) *
                    (size_t)iclforge_truehd_decoded_channels(decoded);
    const int32_t* pcm = iclforge_truehd_decoded_pcm(decoded);  /* `values` of them */
    /* iclforge_truehd_decoded_channel_name(decoded, c): "L", "R", "C", "LFE", "Ls", ... */
    iclforge_truehd_decoded_destroy(decoded);
}
```

**The result** is an `iclforge_truehd_decoded_t*`. It is `NULL` with `ICLFORGE_OK` if the unit gives no samples yet. It has its own copy of the samples, and stays valid after the next decode. It also gives `_sample_rate`, `_substream`, `_restarted`, `_padding_samples` and `_extra_data`. For an Atmos stream, see [TrueHD Atmos](#truehd-atmos).

**After an error,** you can continue to use the decoder. The substream with the error waits for its next restart header, and gives no samples until then. If you lost data, call `iclforge_truehd_decoder_lost_data()`, because the decoder cannot know this.

**The configuration:**

- `presentation` selects the substreams: stereo, 5.1, 8 channels, the best of them (the default), or all.
- With `lenient`, the decoder counts a failed check (`iclforge_truehd_decoder_counters()`) and continues. Without it, the decoder discards the unit. The samples of a unit with a failed check can be incorrect.
- The lossless check of a restart interval is in the next restart header. Thus the last interval of a stream has no check.

**Threads.** Use each handle from one thread at a time. You can use different handles from different threads at the same time. A decoded unit and the output of an encode own their data, and stay valid after you destroy the decoder or the encoder.

[`examples/capi_decode_truehd.c`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/capi_decode_truehd.c) writes the PCM of a `.thd` or `.mlp` file. `libs/capi/tests/test_capi_truehd.cpp` decodes the fixtures and compares them with the strict decode of FFmpeg. In a build without TrueHD, `test_capi_truehd_absent.cpp` replaces it.

### TrueHD encoding

The input is interleaved `int32_t` PCM. Each value has 16, 20 or 24 bits (`bits`), and is not shifted to the left. The output is a group of complete access units. The encoder keeps one restart interval (128 units, 107 ms at 48 kHz by default). Thus most calls give `NULL`. `iclforge_truehd_encoder_flush()` encodes the remaining samples and ends the stream.

```c
iclforge_truehd_encoder_config_t config;
iclforge_truehd_encoder_config_init(&config);  /* 48 kHz stereo, 24 bit, 128-unit restart intervals */
config.verify = 1;                             /* the library decodes every unit as it writes it */
iclforge_truehd_encoder_t* encoder = NULL;
iclforge_status_t status = iclforge_truehd_encoder_create(&config, &encoder);
/* on ICLFORGE_ERROR_TRUEHD_ENCODE_INVALID_CONFIG, iclforge_truehd_encoder_refusal_reason(&config) says why */

iclforge_truehd_encoded_t* encoded = NULL;     /* NULL while a restart interval is filling */
status = iclforge_truehd_encoder_encode(encoder, pcm + at * 2, frames, &encoded);
for (size_t i = 0; i < iclforge_truehd_encoded_count(encoded); ++i) {
    /* one whole access unit: a .thd file is these one after another, and a container takes each as a sample */
    const uint8_t* unit = iclforge_truehd_encoded_data(encoded, i);
    size_t size = iclforge_truehd_encoded_size(encoded, i);
    /* iclforge_truehd_encoded_has_major_sync(encoded, i): a sync sample */
}
iclforge_truehd_encoded_destroy(encoded);      /* NULL is fine */
status = iclforge_truehd_encoder_flush(encoder, &encoded);
```

These are the fields of `iclforge_truehd_encoder_config_t`:

| Field | Meaning |
|---|---|
| `kind` | `ICLFORGE_TRUEHD_STREAM_TRUEHD`, or `_MLP` for the format of DVD-Audio: 1 to 6 channels, with no downmix, stereo mode, channel meaning or objects. An MLP stream has no end marker. Thus the zeros that fill its last unit stay in the decoded samples. |
| `channel_assignment` | 0 is the default layout for the number of channels (`iclforge_truehd_default_channel_assignment()`) |
| `restart_interval_units` | The length of a restart interval |
| `major_sync_interval_units` | 0 is a major sync at each restart header |
| `peak_data_rate_bps`, `allow_rate_violations` | The peak rate. If a stream does not fit, the error is `ICLFORGE_ERROR_TRUEHD_ENCODE_RATE_EXCEEDED`. If you accept violations, `iclforge_truehd_encoder_stats()` counts them. |
| `target_bitrate_bps` | A limit below the peak rate, for each 75 ms. 0 is the peak rate. |
| `channel_meaning` | The dialogue norms, the mix levels, the source formats, the control bits and the DRC gains of the presentations |
| `atmos` | The object channels ([TrueHD Atmos](#truehd-atmos)), or `NULL` |
| `downmix` | `ICLFORGE_TRUEHD_DOWNMIX_NONE` or `_STANDARD`, with four gains |
| `stereo_mode`, `max_fir_order`, `matrix_search` | The search of the encoder |

If a sample is out of the range of `bits`, the error is `ICLFORGE_ERROR_TRUEHD_ENCODE_BAD_INPUT`, and you can continue. After a different error, destroy the encoder.

[`examples/capi_encode_truehd.c`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/capi_encode_truehd.c) encodes a tone, decodes it and compares the two. The tests encode the PCM of each TrueHD fixture and decode it again.

### TrueHD Atmos

An Atmos stream has a 7.1 bed and 1 to 16 object channels. This part is experimental: we have no record of a different decoder that reads the objects of a stream from this encoder.

```c
iclforge_truehd_atmos_config_t atmos;
iclforge_truehd_atmos_config_init(&atmos);     /* 12 channels, the LFE first */
config.channels = 8;                           /* the bed: L R C LFE Ls Rs Lrs Rrs */
config.atmos = &atmos;
status = iclforge_truehd_encoder_create(&config, &encoder);

iclforge_object_placement_t placements[11];    /* the object channels less the LFE */
/* iclforge_object_placement_init(), then x, y, z and gain */
status = iclforge_truehd_encoder_place_objects(encoder, placements, 11);
status = iclforge_truehd_encoder_encode(encoder, pcm, frames, &encoded);  /* 8 + 12 values a frame */
```

- `iclforge_truehd_encoder_place_objects()` sets the positions from the next sample. The stream has a position every 1536 samples, and the objects move to it in that time.
- With `ICLFORGE_TRUEHD_OBJECTS_BED_MATRICES`, you give only 9 to 16 object channels, and the encoder makes the bed. `iclforge_truehd_encoder_input_channels()` gives the number of values in a frame.
- With `max_shape_bits`, the objects can lose low bits to agree with the rate. `iclforge_truehd_encoder_atmos_stats()` tells you where. The bed stays lossless.

To read the objects, decode with `ICLFORGE_TRUEHD_PRESENTATION_ALL`. The channels are first the bed channels of the metadata, then the dynamic objects. If `iclforge_truehd_decoded_has_object_metadata()` is not 0, `iclforge_truehd_decoded_object_state()` gives the position, gain and dimensions of each object, for each update in the unit.

### TrueHD metadata edits

`iclforge_truehd_edit_channel_meaning()` changes the channel meaning of a complete TrueHD stream in place. It does not change the samples. `fields` selects the values to change:

```c
iclforge_truehd_channel_meaning_t values = {0};
values.sixch_dialogue_norm = 24;
iclforge_truehd_edit_summary_t summary;
status = iclforge_truehd_edit_channel_meaning(stream, size, ICLFORGE_TRUEHD_MEANING_SIXCH_DIALOGUE_NORM,
                                              &values, &summary);
```

If a value is too large for its field, the stream does not change. `iclforge_truehd_channel_meaning_problem()` gives the reason.

## Containers

These functions write and read a Matroska, MP4, fragmented MP4 or MPEG-2 transport stream file with one audio track. A frame is one access unit, and the library does not change it. [Containers and sinks](muxing-and-sinks.md) has the details of each format.

Write a file in one call:

```c
iclforge_container_track_t track;
iclforge_container_track_init(&track);           /* E-AC-3, 48 kHz, 2 channels, 1536 samples */
track.channels = 6;

iclforge_bytes_t* config_box = NULL;             /* only an MP4 needs it */
status = iclforge_scanned_stream_codec_config(scanned, &config_box);
track.codec_config = iclforge_bytes_data(config_box);
track.codec_config_size = iclforge_bytes_size(config_box);

iclforge_bytes_t* file = NULL;
status = iclforge_mux(ICLFORGE_CONTAINER_MP4, &track, NULL, frames, frame_sizes, frame_count,
                      NULL, &file);
```

- **Configuration box.** For TrueHD, use `iclforge_truehd_codec_config()`. For AC-4, use `iclforge_ac4_build_dac4()`.
- **Options.** `iclforge_mux_options_init(&options, container)` sets the defaults for one container. These are the edit list of an MP4, the length of a cluster or segment, and the PIDs and service of a transport stream.
- **Frame by frame.** `iclforge_muxer_create()`, `iclforge_muxer_header()`, `iclforge_muxer_push()` and `iclforge_muxer_finish()` give the bytes as they become complete. A full MP4 needs all the frames, so use `ICLFORGE_CONTAINER_FRAGMENTED_MP4` here.
- **Blu-ray.** With `ICLFORGE_CONTAINER_M2TS` and TrueHD, `iclforge_muxer_push_core()` adds the AC-3 frames that a disc has beside the TrueHD units.

Read a file in one call:

```c
iclforge_demuxed_t* demuxed = NULL;
iclforge_bytes_t* detail = NULL;                 /* a sentence, if the call fails */
status = iclforge_demux(ICLFORGE_CONTAINER_MATROSKA, file, file_size, NULL, &demuxed, &detail);
for (size_t i = 0; i < iclforge_demuxed_frame_count(demuxed); ++i) {
    size_t size = 0;
    const uint8_t* frame = iclforge_demuxed_frame(demuxed, i, &size);   /* points into `file` */
}
iclforge_demuxed_destroy(demuxed);
```

- **The track.** `iclforge_demux_options_t` selects the track, the codecs that you accept, and the programme of a transport stream. `iclforge_demuxed_contents()` gives the codec, language, configuration box, edit list, service and other tracks.
- **Encrypted tracks.** Put the text of a key file in `keys`. The frames are then decrypted.
- **Transport streams.** A frame here is the payload of a PES packet, which can hold a part of a unit or more than one. Join the payloads, then split them with `iclforge_scan()` or `iclforge_truehd_scan()`.
- **In pieces.** `iclforge_demuxer_push()` takes the file in pieces of any size, and does not keep it. An MP4 with its index at the end gives `ICLFORGE_ERROR_DEMUX_INDEX_AT_END`, and only `iclforge_demux()` can read it.

### IEC 61937 bursts

`iclforge_burst_packer_t` puts AC-3, E-AC-3, AC-4 or TrueHD units into bursts for S/PDIF or HDMI. The result is 16-bit little-endian words. `iclforge_burst_unwrap()` gives the coded stream back:

```c
iclforge_burst_packer_t* packer = NULL;
status = iclforge_burst_packer_create(ICLFORGE_BURST_TRUEHD, &packer);
status = iclforge_burst_packer_push(packer, unit, unit_size, &bytes);  /* empty until a burst is full */
status = iclforge_burst_packer_finish(packer, &bytes);
```

## AC-3 and E-AC-3 metadata edits

These functions change the metadata of a complete stream and calculate the CRCs again. The coded audio does not change.

```c
iclforge_metadata_edit_t edit = {0};
edit.has_dialnorm = 1;
edit.dialnorm = 27;
iclforge_metadata_edit_summary_t summary;
status = iclforge_metadata_edit_stream(stream, size, &edit, &summary);   /* in place */
```

- **Fields.** `dialnorm`, `compr`, `bsmod` and `dsurmod`, with `dialnorm2` and `compr2` for dual mono.
- **A field that the stream does not have.** `iclforge_metadata_edit_stream()` returns `ICLFORGE_ERROR_EDIT_FIELD_ABSENT`. `iclforge_metadata_insert_stream()` adds the field and gives a new stream. An AC-3 frame must have sufficient padding for it, or use `next_ac3_bit_rate`.
- **Reading.** `iclforge_read_frame_metadata()` gives the metadata of one syncframe, with no decode.
- **Errors.** If an edit fails, the stream does not change.

## What is deliberately out of scope

These functions are only in C++:

**General.** The trace of the encoder (`iclforge::ac3::verify::FrameTrace`, [Header map](header-map.md)), special DRC curves (`iclforge::ac3::meta::Profile`), and internal functions such as `iclforge::ac3::oba::band_energy`.

**E-AC-3.** `iclforge_eac3_frame_config_t` does not have these fields:

| Field | Result |
|---|---|
| `oba_complexity_index` | `iclforge_atmos_encoder_t` sets it |
| `last_dependent` (§E3.8.5) | `iclforge_eac3_access_unit_encoder_t` sets it. `iclforge_decoded_substream_last_dependent()` reads it. |

An access unit with more than one programme (`AccessUnitConfig::additional`) is also only in C++.

**AC-4.** The C API has all the configuration of the encoder. These are not in it:

- the syntax trace of the encoder
- in the decoder: the syntax trace, `Decoder::parse()`, `decode_by_block()`, `select_presentation()`, and the metadata other than loudness
- the functions that examine a stream (`iclforge::ac4::scan`, `SyncFrameSplitter`, `parse_raw_frame`, `rfc6381_codec_string`, `cmaf_refusal` and the manifest functions).

**TrueHD.** These are not in the C API:

- your own source of extra data, the signatures of evolution frames, and the research settings of the object matrices (paths, slopes and a general downmix)
- the details of a stream other than `iclforge_truehd_probe()`, and the cut of a stream to its lower presentations.

**Containers.** HLS and DASH manifests, IAMF, and reading a file through a callback.

**Scenes.** `iclforge::objects::oba::ObjectScene` is not here ([Spatial & Atmos objects](spatial-and-atmos.md#the-scene-iclforgeobjectsobaobjectscene)). We do not want to make an experimental type part of a stable interface. Read and write the JSON in your own language, and give the placements to the encoder.
