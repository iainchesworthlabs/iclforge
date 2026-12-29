# AC-4 (ETSI TS 103 190): `iclforge::ac4`

`iclforge::ac4` is an AC-4 decoder and encoder. We wrote it from ETSI TS 103 190-1 V1.4.1 (channels) and TS 103 190-2 V1.3.1 (immersive and personalized audio). It uses nothing from `iclforge::ac3`, because the bitstream of AC-4 is fully different. The main headers are:

- `iclforge/ac4/decoder/decoder.hpp`
- `iclforge/ac4/encoder/encoder.hpp` ([Encoding a stream](#encoding-a-stream))
- `iclforge/ac4/core/toc.hpp`, the table of contents (TOC).

For the format, refer to the [AC-4 concepts page](../concepts/ac4.md).

The decoder decodes:

- mono, stereo, 3.0, 5.X and 7.X in all the codec modes of Part 1 (SIMPLE, ASPX and three A-CPL modes) at each frame rate
- 7.0.4, 7.1.4, 9.0.4 and 9.1.4, with full and core decoding, and with the renderer of Part 2 ([9.X.4](#9x4-channel-elements))
- 22.2 with full decoding, as 24 coded channels ([22.2](#222-channel-element))
- objects with their metadata: A-JOC with full and core decoding, and direct-coded objects ([Objects](#objects))
- streams with more than one presentation, where it mixes all the substreams of the selected one
- the output level, DRC, dialogue enhancement and the downmix.

If you ask for it, the decoder also conceals a damaged frame.

It refuses these, with `DecodeError::kUnsupported` and a reason:

- core decoding of 22.2, and a render of 22.2 to a different layout
- some tools at 96 and 192 kHz ([96 and 192 kHz](#96-and-192-khz)).

**The speech spectral frontend** (Part 1 clause 5.2) is in the decoder, from the text of the standard. We have no stream that uses it.

**The efficient high frame rate mode** (`frame_rate_fraction` 2 or 4, Part 2 clause 5.1.3) divides one codec frame into that number of `raw_ac4_frame()` units. `decode()` returns nothing until the last one arrives. The frame that it returns has the audio frame rate of Part 2 Table 18. If a part is missing, the decoder conceals the frame as it does a damaged one.

[Development status](development-status.md) has the details of each function, and [Validation](../verification.md#ac-4) the tests.

## Decoding a stream

`iclforge::ac4::SyncFrameSplitter` finds each complete sync frame in a stream that arrives in parts. `iclforge::ac4::Decoder::decode_by_block` then decodes one presentation to PCM, in blocks of 256 samples. The configuration has the settings that a television has:

```cpp
iclforge::ac4::DecoderConfig config;
config.output.output_level_dbfs = -24.0;     // Lout: the dialogue level the output is taken to
config.output.drc = iclforge::ac4::DrcMode::kDefault;  // the mode that output level selects
config.output.downmix = iclforge::ac4::DownmixTarget::kStereo;
config.output.dialogue_enhancement_db = 6.0;  // up to the stream's cap
config.presentation.language = "en";          // where the stream offers a choice
iclforge::ac4::Decoder decoder(config);

// The splitter owns no memory: this holds the frame being assembled.
std::vector<std::byte> storage(iclforge::ac4::kSplitterRecommendedBuffer);
iclforge::ac4::SyncFrameSplitter splitter{storage};
std::size_t frames = 0;
for (;;) {
    const auto next = splitter.next();
    if (next.status == iclforge::ac4::SyncFrameSplitter::Status::kNeedMoreInput) {
        const std::span<std::byte> space = splitter.writable();
        const std::size_t want = std::min<std::size_t>(space.size(), 4096);
        in.read(reinterpret_cast<char*>(space.data()), static_cast<std::streamsize>(want));
        const auto got = static_cast<std::size_t>(in.gcount());
        if (got == 0) {
            splitter.finish();
        } else {
            splitter.commit(got);
        }
        continue;
    }
    if (next.status != iclforge::ac4::SyncFrameSplitter::Status::kFrame) {
        break;  // kEndOfStream, or kTruncated at a cut-off last frame
    }
    ++frames;
    const auto info = decoder.decode_by_block(next.frame.raw_ac4_frame, sink);
    if (!info) {
        const std::string_view reason = decoder.refusal_reason();
        fmt::printf("frame %zu: %.*s\n", frames, static_cast<int>(reason.size()),
                    reason.data());
        return 1;
    }
}
decoder.flush(sink);  // the samples held back short of a block, as one shorter block
```

Full program: [`examples/decode_ac4.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/decode_ac4.cpp). It decodes a stream to stereo, and then prints the presentations and the metadata. `ctest` runs it on a DEE stream from the repository.

- **`sink`** is a function that takes a `const iclforge::ac4::PcmBlock&`. This has one span for each channel, the speakers, the sample rate and the position in the output. `iclforge::ac4::BlockSink` does not copy your function. Thus give the function a name before the loop.
- **Blocks.** A frame does not usually have a multiple of 256 samples (2002 at 23.976 fps, for example). The decoder keeps the remainder for the next frame, and `flush()` gives it at the end. After the layout is set, this method allocates no memory for each frame.
- **Frames.** `decode()` returns a full frame at a time, as an `iclforge::ac4::DecodedFrame` with planar channels.
- **No output.** A stream can start before its first I-frame. The decoder then returns nothing, and this is not an error.
- **Errors.** A damaged frame returns an error, and `refusal_reason()` gives the cause. If `DecoderConfig::concealment` is `kRepeatFade` or `kMute`, you get a replacement frame, with a mark.

## The controls

`OutputConfig` has the settings of the listener. `Decoder::set_output()` changes them from the next frame, while a stream plays. After a change of the layout, the new channels start from silence.

| `OutputConfig` field | Function | Default |
|---|---|---|
| `output_level_dbfs` | Lout (Part 1 clause 5.7.9.3.3). The decoder moves the dialnorm of the stream to this level, by 2^((Lout − dialnorm) / 6). | Not set: the coded level, without compression |
| `drc` | The DRC mode (Table 161). `kDefault` selects it from the output level (clause 5.7.9.2). You can also select `kHomeTheatre`, `kFlatPanelTv`, `kPortableSpeakers` or `kPortableHeadphones`. `kOff` applies only the level. | `kDefault` |
| `headphones` | From −16 to 0 dBFS, `kDefault` uses portable headphones and not portable speakers | `false` |
| `dialogue_enhancement_db` | G_DE (clause 5.7.8): the increase of the dialogue. The maximum in the stream is 3, 6, 9 or 12 dB. | 0, which is off |
| `downmix` | The layout (refer to the list below) | `kAsCoded` |
| `mix_lfe` | Adds the LFE to a stereo or mono downmix, at the `lfe_mixgain` of the stream | `true` |
| `dialogue_gain_db` | g_dialog (clause 6.2.16.1): the level of the dialogue relative to the music and effects. The maximum is `g_dialog_max`. | 0 |
| `associated_gain_db` | g_assoc (clause 6.2.16.2): the level of the associated audio, 0 or less | 0 |
| `target_device` | The type of device (Part 2 Table 67: `k1D`, `k2D`, `k3D`, `kPortable`). It selects the target of an alternative presentation. The target sets the loudness correction (clause 4.8.5.4) and the substreams that play. It also sets the alternative gains and positions of the objects (clause 6.3.9.4). | Not set: from the layout (stereo 1D, 5.X and 7.X 2D, height channels 3D). Objects alone are 3D. It is never portable. |

The values of `downmix` (clause 6.2.17) are:

- `kAsCoded`
- `k5X`, for a 7.X element
- `kStereo` (the method that the stream prefers), `kLoRo`, `kLtRt` and `kMono`
- `k7X4`, `k7X2`, `k7X0`, `k5X4` and `k5X2`, for the immersive element and an intermediate spatial format (Part 2 clauses 5.10.2 and 5.10.3).

A 22.2 source has only `kAsCoded`, and no 9.X layout is a target.

### 22.2 channel element

The 22.2 element (Part 2 clause 6.2.4.3) has two LFE tracks and eleven channel pairs, in the SIMPLE and ASPX modes. The decoder gives 24 channels in the sequence of Part 2 Table A.27: L, R, C, Ls, Rs, Lb, Rb, Tfl, Tfr, Tbl, Tbr, LFE, Tsl, Tsr, Tfc, Tbc, Tc, LFE2, Bfl, Bfr, Bfc, Cb, Lw, Rw. Thus the LFE is not the fourth channel here. `DecodedFrame::speakers` has the names, and `iclforge::ac4::Speaker` has a value for each speaker of the table.

Part 2 has no renderer or downmix for 22.2 (Tables 35 to 43), and only full decoding (Table 8). Thus:

- The decoder refuses each `downmix` other than `kAsCoded`, and also `decoding = kCore`.
- Dialogue enhancement changes L, R and C.
- DRC uses the channel groups of Part 2 Table 69.

We have no real stream with this element, and no other decoder to compare with. The tests use streams that we made from the tables of the standard ([Validation](../verification.md#the-decoders-222-element)). `libs/ac4/ERRATA.md` has our interpretation, under "The 22.2 element".

### 9.X.4 channel elements

9.0.4 and 9.1.4 (`ch_mode` 13 and 14) are the immersive element with `b_5fronts` (Part 2 clause 6.2.4.1). They have the 7.X.4 channels and the screen pair, Lscr and Rscr. The modes are SCPL, ASPX_SCPL, ASPX_ACPL_1, ASPX_ACPL_2 and ASPX_AJCC.

- **Full decoding** gives 13 or 14 channels: L, R, C, Ls, Rs, Lb, Rb, Tfl, Tfr, Tbl, Tbr, LFE, Lscr, Rscr.
- **Core decoding** gives 5.X.2 without the screen pair, as for 7.X.4: L, R, C, LFE, Ls, Rs, Tsl, Tsr.
- **The renderer** (Part 2 Tables 38 to 43) puts the screen pair into L and R, or into C. The gains are `gain_f1` and `gain_f2` (6.2.9.4). The targets are `k7X4` to `k5X2`.
- **Dialogue enhancement** changes Lscr, Rscr and C with full decoding (Table 15). With core decoding, the A-JCC and A-CPL modes use the tools of clauses 5.8.2.1 and 5.8.2.2. `b_de_simulcast` selects the second `de_data()`.
- **DRC** puts Lscr and Rscr in the group of L and R (Table 69).

**In the players.** Hearth has no position for the screen pair, because A/52 Table E2.5 has none. Thus it uses `k7X4` if you did not select a layout. The ESP32 player refuses such a presentation.

We have no real stream with these modes, and no other decoder. The tests use streams that we made from the standard. `libs/ac4/ERRATA.md` has our interpretation, under "The 9.X.4 element".

**The other fields of `DecoderConfig`:**

| Field | Function |
|---|---|
| `output` | The `OutputConfig` above |
| `presentation` | [Choosing a presentation](#choosing-a-presentation) |
| `concealment` | The replacement of a damaged frame |
| `level` | The maximum `md_compat` that the decoder accepts. The default is 7, without a limit. |
| `decoding` | Full (the default) or core decoding (Part 2 clause 4.7) |
| `syntax` | An `iclforge::ac4::SyntaxTrace`, a `std::function` that gets each syntax element ([Validation](../verification.md#the-decoders-syntax)). The decoder keeps a copy. Data that the function uses by reference must stay valid. |
| `executor` | A second processor core for the calculation (refer to the next paragraph) |

**A second core.** An `iclforge::ac4::Executor` (`iclforge/ac4/decoder/executor.hpp`) divides the work for the channels between two threads. It has two functions. `lanes()` gives the number of threads. `run(count, task, context)` calls `task(context, index, lane)` one time for each index, and returns when all are complete.

- The tasks do not use the same data, and thus the PCM is always the same, bit for bit.
- Without an executor (the default), all the work is on the calling thread.
- The executor is yours, and must stay valid longer than the decoder.
- The ESP32 player uses a task on the other core (`CONFIG_ICLFORGE_EXAMPLE_AC4_PARALLEL`).
- `libs/ac4/tests/decoder/test_executor.cpp` decodes each stream of the repository with two threads, and compares the bits.

**The next frame.** `decode(frame, next)` and `decode_by_block(frame, next, sink)` also take the subsequent frame. The second thread reads its syntax while the first calculates the audio (`Executor::run_async()` and `wait_async()`). The results are the same as without `next`.

- The next call must use that frame. The decoder interprets a different one as a new source.
- After `set_presentation()`, the change is one frame later.
- The decoder does not read ahead with objects, a new source, the efficient high frame rate mode, or a syntax trace.
- The ESP32 player keeps one frame for this purpose.

`forge decode` has an option for each control, for example `output-level=`, `drcmode=`, `dialogue-enhancement=` and `conceal=` ([Commands](../forge/cli/commands.md#the-output-stage-channels-downmix-drcmode)).

### 96 and 192 kHz

A substream with `sf_multiplier` (Part 1 Table 89) is at 96 or 192 kHz. An `ac4_hsf_ext_substream()` has the lines above 24 kHz (clause 4.2.4.3). The decoder uses transforms that are two or four times longer (Tables 99 to 105, 186, and B.2 to B.7).

- `DecodedFrame::sample_rate_hz` is then 96000 or 192000, and each frame has two or four times the samples of 48 kHz.
- `decode_by_block()` continues to give blocks of 256 samples.
- `PresentationInfo::sample_rate_hz` gives the rate before the decode. Use it to open the output of a player.

The standard does not permit the QMF tools at these rates (clauses 5.4 and 6.2.5.2). Thus the decoder decodes only the SIMPLE mode of mono, stereo, 3.0, 5.X and 7.X. Only the output level and the downmix are available. It refuses these, with a reason:

- the A-SPX and A-CPL modes, and the speech spectral frontend
- the immersive and 22.2 elements, and objects
- the mix of more than one substream
- dialogue enhancement, if the stream has it and you ask for a gain
- the compression of DRC (`DrcMode::kOff` keeps the output level)
- a substream at 96 or 192 kHz without an extension substream.

We have no real stream at these rates, and no other decoder. The tests decode streams that we made from the text (`testdata/ac4-hsf/`, `libs/ac4/tests/decoder/hsf.hpp`). Each channel is a tone above 24 kHz, and the tests examine its frequency, level and shape. `libs/ac4/ERRATA.md` has our interpretation, under "96 and 192 kHz".

## Choosing a presentation

A stream can have more than one presentation, for example with dialogue in different languages, or with an audio description (Part 2 clause 4.8). `PresentationChoice` selects one, and `Decoder::set_presentation()` changes it from the next frame. The decoder reads all the presentations of each frame. Thus no I-frame is necessary, and the new one starts from silence.

- `presentation_id` selects a presentation by its id, which stays the same if the TOC changes.
- `index` selects the position in the TOC.
- If you set neither, the decoder uses your preferences, in the sequence of clause 4.8.2:
    1. `language`, a BCP 47 tag. A full match is better than a match of only the language.
    2. `associated`, the type of associated audio (Part 1 Table 91), with `associated_type` for the details (Table 92).
    3. `headphones`, which prefers a presentation that is already rendered for headphones (`b_pre_virtualized`).

The decoder uses only the presentations that it can decode, that the stream enables, and with an `md_compat` in its level. If two are equal, it takes the first one. `iclforge::ac4::select_presentation(toc, choice, level)` gives the same result from only a TOC. `libs/ac4/ERRATA.md` has our decisions where the text is not clear.

In `forge decode`, use `presentation=` (the position), `presentation-id=`, `language=`, `associated=` and `headphones`.

## What the decoder reports

- **`presentations()`** gives an `iclforge::ac4::PresentationInfo` for each presentation of the last frame:
    - its `presentation_id`, version, configuration and `md_compat`
    - if it is enabled, alternative or pre-virtualized
    - its name (complete after the decoder has all the parts) and its language
    - its channels, its sample rate, and its substreams with their function
    - if this decoder can decode it, and can select it.
- **`metadata()`** gives the metadata of the selected presentation. This is the loudness, the DRC modes and the one in use, the dialogue enhancement, and the downmix gains. The decoder keeps the values that come only in I-frames until the source changes.
- **`parse()`** reads a frame and does not decode it. The `iclforge::ac4::FrameReport` has each substream, its type and its number of bits. If the decoder cannot read a substream to the end, it gives the error and the reason. The report also has the `oamd_common_data` and the `emdf_payloads` (the id and the bytes), which the decoder does not interpret.
- **`latency_samples()`** gives the delay at the output rate. This is 1313 samples at `frame_rate_index` 13. At the others, the sample rate converter adds its own delay. `decode_by_block()` keeps a maximum of 255 samples more.
- **`drain()`** gives the samples that the decoder still holds, at the end of a stream. To play items with no gap, discard `latency_samples()` samples at the start of each one, and call `drain()` at its end.

`forge probe json=1` writes the same data ([Commands](../forge/cli/commands.md#ac-4)).

## Objects

For a presentation with objects (Part 2 clause 4.8.3), the decoder gives the objects in `DecodedFrame::objects`, and your program renders them. Each has its PCM and the properties of Part 2 Annex F.

- **`DecodedObject`** has the `kind` (dynamic or bed), the `lfe` flag, the `speaker` of a bed object, and the samples. It also has the properties at the first sample, and the changes in the frame.
- **`ObjectProperties`** has these values:

    | Value | Range |
    |---|---|
    | Active, gain and priority | The gain is in dB, and −infinity is silence |
    | X | 0 (left wall) to 1 (right wall) |
    | Y | 0 (front wall) to 1 (back wall) |
    | Z | −1 (floor) to 1 (ceiling) |
    | Zone constraint, elevation, snap | |
    | Width, screen factor, depth exponent, distance, divergence | |
    | Trim and headphone data | From `add_per_object_md()` |

- **`ObjectUpdate`** has the sample where a change starts (clause 5.9.2), and the length of the ramp in samples.
- **`DecodedFrame::object_common`** has the common data of the group (clause 6.3.9.2), such as the trim.

**A-JOC.** Full decoding gives the objects, which the decoder calculates from the downmix (clause 5.7). Core decoding gives the signals of the downmix or its static 5.X bed. Dialogue enhancement raises the dialogue objects, up to the maximum of the stream.

**Channels.** The decoder renders only an intermediate spatial format into `channels`, as 7.X.4 or as the `downmix` layout. A presentation with only objects has no channels.

**Objects in blocks.** `decode_by_block()` gives the objects in `PcmBlock::objects`, for the same samples as the channels of the block. Each `BlockObject` has the kind, the `lfe` flag, the speaker and the samples. It also has the properties at the first sample of the block, and the changes that start in the block. If your program places the objects in a block, it does not need memory for a full frame of each one. The ESP32 player does this with `iclforge::render::LayoutRenderer::render_with()` and `iclforge::render::ObjectGlide`.

**Without objects.** If your player does not render objects, set `DecoderConfig::skip_objects`. The decoder then does not calculate them, and the channels are the same, bit for bit. If a presentation has only objects, `decode()` refuses it. We measured a 5.1 bed with an A-JOC substream of five signals, in a Debug build on a computer:

| Objects | Time for a frame | With `skip_objects` |
|---|---|---|
| 4 | 54 ms | 29 ms |
| 8 | 60 ms | 28 ms |
| 16 | 84 ms | 43 ms |

**In `forge decode`,** the objects go to speakers through `iclforge::render::LayoutRenderer`, which Hearth also uses for E-AC-3 (`apps/shared/media/src/ac4_object_render.hpp`). `speakers=`, `channels=` or `downmix=` gives the layout, and the default is 7.1.4. It uses the position, the gain and the ramps. It does not use the width, the divergence, the zones or the screen factor of AC-4 objects.

## Encoding a stream

`iclforge::ac4::Encoder` writes these at 48 kHz at each frame rate of Part 1 Table 83, or at 44.1 kHz with frames of 2048 samples:

- mono, stereo, 5.0, 5.1, 5.0.4 and 5.1.4
- as experimental options, 7.0, 7.1, 7.0.4, 7.1.4, 9.0.4, 9.1.4, 22.2, and a 3.0 dialogue substream.

The codec modes are SIMPLE, ASPX and A-CPL, and also S-CPL in the immersive layouts. The bit rate can be constant, average or variable. The input is planar, with a full scale of 1.0, in the channel sequence of the decoder. The output is raw AC-4 frames:

```cpp
iclforge::ac4::EncoderConfig config{
    .channels = 6,          // 5.1: L R C LFE Ls Rs
    .frame_rate_index = 2,  // 25 fps; 13, the default, is the 2 048-sample frame
    .bitrate_kbps = 384,
    .dialnorm_db = -24.0,
    .drc = iclforge::ac4::DrcConfig{.profile = iclforge::ac4::DrcProfile::kFilmStandard},
};
auto encoder = iclforge::ac4::Encoder::create(config);
if (!encoder) {
    const std::string_view why = iclforge::ac4::Encoder::refusal_reason(config);
    fmt::println("refused: {}", why);  // e.g. "a rate outside 8 to 3 000 kbps"
    return 1;
}
for (const auto& block : input) {  // any number of samples at a time
    auto frames = encoder->encode(block.channels);
    for (const iclforge::ac4::EncodedFrame& frame : *frames) {
        write(iclforge::ac4::sync_frame(frame.raw_ac4_frame, true));  // a raw .ac4 file's sync frame
    }
}
for (const iclforge::ac4::EncodedFrame& frame : *encoder->flush()) {
    write(iclforge::ac4::sync_frame(frame.raw_ac4_frame, true));
}
```

Each field has a default. Thus you give only the fields that you change, in the sequence of the header. `create()` refuses an incorrect configuration with `EncodeError::kInvalidConfig`, and `refusal_reason()` gives the rule.

| `EncoderConfig` field | Function | Default |
|---|---|---|
| `channels`, `sample_rate_hz` | The number of channels (refer to the table below), and 48000 or 44100 Hz | 2, 48000 |
| `frame_rate_index`, `bitrate_kbps`, `rate_mode` | The frame rate of Part 1 Table 83. The bit rate, 8 to 3000 kbit/s. `kConstant`, `kAverage` (in the limits of the decoder buffer, clause 6.2.4) or `kVariable`. | 13, 192, `kConstant` |
| `codec_mode` | `kAuto` selects from the bit rate, as DEE does. The others are `kSimple`, `kAspx` and the A-CPL modes. The immersive layouts also have `kScpl`, `kAspxScpl` and, with `experimental.ajcc`, `kAspxAjcc`. | `kAuto` |
| `iframe_interval`, `iframes`, `fragment_starts` | The interval of the I-frames, special I-frames, and the starts of the container fragments | 24 |
| `dialnorm_db`, `loudness` | The dialogue level, 0 to -31.75 dBFS, and the other loudness values of Part 1 | -31, none |
| `drc`, `downmix`, `dialogue` | The DRC modes, the values for the stereo downmix, and the dialogue enhancement from marked channels or a separate signal | none |
| `substreams`, `presentations` | More than one substream, and their presentations (Part 2 Table 53) | One of each |
| `trace`, `experimental` | A record of each syntax element, and the experimental functions | none |

| Channels | Layout | Experimental option |
|---|---|---|
| 1, 2, 5, 6 | Mono, stereo, 5.0, 5.1 | |
| 9, 10 | 5.0.4, 5.1.4 | |
| 7, 8 | 7.0, 7.1 | `seven_x` |
| 11, 12 | 7.0.4, 7.1.4 | `back_pair` |
| 13, 14 | 9.0.4, 9.1.4 | `nine_x_4` |
| 24 | 22.2 | `twenty_two_two` |

**Experimental** means that we could not test the result with a decoder outside this project. Two more options are in this group:

- `noise_fill` sends a noise level for each band that has only zeros.
- `frame_rate_fraction` 2 or 4 is the efficient high frame rate mode. It is for `frame_rate_index` 5 to 12 (4 only from 10), at a constant bit rate.

**9.0.4 and 9.1.4.** The channels are L R C Ls Rs Lb Rb Tfl Tfr Tbl Tbr, then the LFE of 9.1.4, then Lscr and Rscr. The modes are SCPL, ASPX_SCPL and ASPX_ACPL_2, and with `experimental.acpl` also ASPX_ACPL_1. The encoder refuses ASPX_AJCC, dialogue enhancement and the height downmix for them. The `md_compat` is 7, because the thirteen tracks are above level 3 of Table 55. The decoder accepts this with its default level.

**The output.** `encode()` returns the frames that are complete. `flush()` adds silence to the end of the last frame, and returns the remainder. Each `EncodedFrame` has the raw frame, its number of samples, and an I-frame flag. `delay_samples()` and `decoder_delay_samples()` give the delay, for example for the edit list of an MP4. At `frame_rate_index` 13, they are 3072 and 1313 samples.

### The 22.2 element

With `experimental.twenty_two_two` and 24 channels, the encoder writes the `22_2_channel_element()` of Part 2 (clause 6.2.4.3). This has two LFE tracks and eleven pairs, in the SIMPLE and ASPX modes. The input has the sequence of Table A.27, as the decoder: L R C Ls Rs Lb Rb Tfl Tfr Tbl Tbr LFE Tsl Tsr Tfc Tbc Tc LFE2 Bfl Bfr Bfc Cb Lw Rw.

- **Coding.** Each pair has its own transform, stereo processing and, in ASPX, its own `aspx_data_2ch()`. The LFEs go up to 120 Hz.
- **Not possible.** The encoder refuses the A-CPL, S-CPL and A-JCC modes, dialogue enhancement, DRC gains, and the downmix values. The standard does not have them for 22.2.
- **The mode.** `kAuto` uses ASPX below 76.8 kbit/s for each full-band channel (1690 kbit/s for the 22 channels), and SIMPLE above.
- **The minimum rate** is 17 kbit/s for SIMPLE and 49 for ASPX (15 and 45 at 44.1 kHz). It is higher at the higher frame rates.
- **The level.** A 22.2 presentation has an `md_compat` of 7 (Part 2 Table 55). The decoder accepts it at `DecoderConfig::level` 7, which is the default. At level 3, `decode()` finds no presentation.

### Substreams and presentations

A stream can have more than one substream, each with its own input. Presentations play them together, with the functions of Part 2 Table 53:

```cpp
iclforge::ac4::EncoderConfig config{.bitrate_kbps = 448};
config.substreams = {
    {.channels = 6, .content = iclforge::ac4::ContentClassifier::kMusicAndEffects},
    {.channels = 1, .content = iclforge::ac4::ContentClassifier::kDialogue, .language = "en"},
    {.channels = 1, .content = iclforge::ac4::ContentClassifier::kDialogue, .language = "de"},
};
config.presentations = {
    {.config = 0, .substreams = {0, 1}},  // music and effects with English dialogue
    {.config = 0, .substreams = {0, 2}},  // and with German
};
```

`encode()` then takes the channels of all the substreams in sequence. In this example, there are eight.

- Each presentation gets the lowest possible `md_compat` and its own `presentation_id`, if you do not set them. It can have its own dialnorm, loudness, DRC and downmix.
- The substreams share the bit rate by their number of full-band channels, if you do not set the rates.
- With a hybrid dialogue enhancement, a substream has the dialogue of a different one.
- The header and `libs/ac4/ERRATA.md` have the configurations that the encoder refuses.

### Encoding objects

With `experimental.objects`, a substream has objects and not channels. Each object has one input channel, and the `ObjectProperties` of the decoder (`iclforge/ac4/core/toc.hpp`). The library reads no scene format. The applications convert scenes, ADM BWF and IAB into objects (`apps/shared/media/src/ac4_objects_core.hpp`). These are `forge atmos-encode`, `atmos-adm` and `atmos-iab` with `codec=ac4`, and the encoder page of Forge GUI.

```cpp
iclforge::ac4::EncoderConfig config{.bitrate_kbps = 256};
config.experimental.objects = true;
iclforge::ac4::ObjectsConfig objects;
objects.objects = {
    {.properties = {.position = {0.0, 0.0, 0.0}}},  // a dynamic object at the front left
    {.bed = iclforge::ac4::BedChannel::kCentre},              // a bed object on C
    {.lfe = true},                                  // the LFE
};
config.substreams = {{.objects = objects}};
auto encoder = iclforge::ac4::Encoder::create(config);
// Object 0 moves to the front right over 2 048 samples from input sample 48 000 on.
const iclforge::ac4::ObjectMetadataUpdate move{
    .object = 0, .sample = 48000, .ramp_samples = 2048,
    .properties = {.position = {1.0, 0.0, 0.0}}};
auto frames = encoder->encode(channels, std::span(&move, 1));
```

**The screen factor.** The stream has one group of fields for the screen factor and the depth exponent, and it cannot contain a factor of 0. Thus, if the exponent is not 1, the factor must be 1/8 or more. If not, `Encoder::create()` refuses the object, and `encode()` refuses the update (`EncodeError::kInvalidInput`).

**`ObjectsConfig::coding`** selects one of two methods:

- **A-JOC** (Part 2 clause 5.7) is the default. It codes a downmix and the matrices that make the objects from it.
    - `downmix` is a downmix of `downmix_signals` signals, or a static 5.0 or 5.1 bed. The default is one signal for each 32 kbit/s, with a maximum of ten. Each signal is the sum of objects that are near each other.
    - For each frame, the encoder tries some matrices with the calculation of the decoder, and uses the best one.
    - `decorrelation`, `parameter_bands` and `coarse` set the details.
- **Direct-coded objects** use the elements of Part 1, with one, two, three or five objects in each substream. The LFE is in the first, and an OAMD substream has the metadata.

**The time of an update.** An update at input sample n is in the decoded output at n + `delay_samples()` + `decoder_delay_samples()`, to within 32 samples.

**Limits.** The object substream is the only one in the stream, and `frame_rate_index` is 13. An A-JOC presentation has an `md_compat` of 3, or 7 with more than 17 objects.

`forge ac4-encode objects=` takes a scene file ([Commands](../forge/cli/commands.md#ac4-encode)).

### Containers

- **Raw `.ac4` and MPEG-2 TS.** `iclforge::ac4::sync_frame()` adds the sync word, with or without the CRC of Part 2 Annex G.
- **MP4.** A sample is the raw frame. `iclforge::ac4::build_dac4(encoder->toc())` makes the `dac4` box for all the presentations, and `iclforge::ac4::media_timing()` gives the time scale.
- **CMAF.** `iclforge::ac4::cmaf_refusal()` examines the rules of TS 103 190-2 Annex H.1.2. For example, a presentation of configuration 6 (only EMDF payloads) is not possible, because it has no `presentation_id`.
- **MPEG-TS** has AC-4 only in the DVB profile.
- **Matroska** has no codec ID for AC-4, and `forge mkv` refuses it.

`forge ac4-encode` has an option for each setting. The name of the output file selects raw or MP4 ([Commands](../forge/cli/commands.md#ac4-encode)). `forge mp4`, `ts` and `fmp4` put a completed stream into a container ([Muxing & sinks](muxing-and-sinks.md#muxing-iclforgecontainersmp4mux)).

## The inspector

You can use these functions without the decoder, for example in a muxer:

- **`iclforge::ac4::scan(data)`** finds the sync frames of a full buffer, and examines each CRC (Annex G). The results point into `data`. Thus keep the buffer.
- **`iclforge::ac4::SyncFrameSplitter`** does the same for a stream that arrives in parts, in your memory. `kSplitterRecommendedBuffer` is sufficient for all frames below 64 KiB. If there is other data between the frames, it goes to the next sync word that has another one after it. `resynchronised_bytes()` counts the bytes that it ignored.
- **`iclforge::ac4::parse_raw_frame()`** reads the TOC of a frame: the presentations, the substream groups and the substream index table.
- **`iclforge::ac4::frame_rate(toc)`** gives the frame rate, the frame length and the internal sample rate (Part 1 Tables 83 and 84).

**For an MP4:**

- `iclforge::ac4::build_dac4(toc)` makes the `dac4` box for all the presentations (Part 2 Annex E.10). If the box cannot describe the stream, it is empty, and `iclforge::ac4::dac4_refusal(toc)` gives the reason.
- `iclforge::ac4::rfc6381_codec_string(toc)` gives the codec string for HLS and DASH.
- `iclforge::ac4::cmaf_refusal(toc)` gives the rule of Annex H.1.2.1 that the stream does not follow.

**For a manifest** (Part 2 Annex G):

| Function | Result |
|---|---|
| `iclforge::ac4::signalled_presentation(toc)` | The presentation that the manifest describes, which has the lowest `md_compat` (G.2.3) |
| `iclforge::ac4::presentation_channel_count(toc)` | Its channels, for `CHANNELS` in HLS |
| `iclforge::ac4::dash_channel_configuration(toc)` | The AudioChannelConfiguration of DASH (Table G.1, or the Dolby 2015 scheme) |
| `iclforge::ac4::dash_supplemental_properties(toc)` | The frame rate, and the descriptors of a pre-virtualized presentation (G.3) |
| `iclforge::ac4::configuration_difference(a, b)` | The first parameter of Annex H.1.2.4 that is different. It is empty if the two can be in one CMAF track. |

`libs/ac4/ERRATA.md` has our interpretation, under "Manifests and CMAF tracks".

## Content signature and protected files

An AC-4 stream can have a content signature after its last sync frame. You make it and examine it with your own key and certificate chain (`iclforge/ac4/io/content_signature.hpp`, `forge ac4-sign` and `ac4-verify`). It is optional, and the frames do not change. Refer to [AC-4 content signing](signing.md#ac-4-content-signing).

If the AC-4 track of an MP4 has Common Encryption, the library decrypts it with your key. Without the key, it refuses the track and gives the scheme, the original format and the key ID ([Protected files](../concepts/protected-files.md)).

## Errors

The library throws no exception for a stream or a configuration. Each part has its own error type for `std::expected`, with a `describe()` function:

| Type | Values |
|---|---|
| `iclforge::ac4::Error` (the inspector) | `kTruncated`, `kLostSync`, `kUnsupportedBitstreamVersion` |
| `iclforge::ac4::DecodeError` | `kTruncated`, `kInvalidToc`, `kInvalidStream`, `kUnsupported`, `kMissingIFrame` |
| `iclforge::ac4::EncodeError` | `kInvalidConfig`, `kInvalidInput` |

`iclforge::ac4::DecodeError` is not the same type as `iclforge::ac3::DecodeError`. `Decoder::refusal_reason()` and `Encoder::refusal_reason()` give the cause as text.

## Linking

**In-tree:**

```cmake
target_link_libraries(your_target PRIVATE iclforge::ac4)
```

**Installed package** (`find_package(iclforge)`, refer to [Using the libraries](index.md)):

```cmake
find_package(iclforge REQUIRED)
target_link_libraries(your_target PRIVATE iclforge::ac4_static)   # or iclforge::ac4_shared
```

The inspector, the decoder and the encoder are one library. If a package has only one type of library, as from vcpkg or Conan, it also has the name `iclforge::ac4`. In pkg-config, the name is `iclforge-ac4`:

```bash
c++ -std=c++23 player.cpp $(pkg-config --cflags --libs iclforge-ac4)
```

`ICLFORGE_BUILD_AC4` builds the library, and is on by default. In vcpkg and Conan, it is off by default. Use `vcpkg install iclforge[ac4]`, or `-o "iclforge/*:ac4=True"`.

**Bindings.** The [C](c-api.md#ac-4), [Python](python-api.md#ac-4), [Rust](rust-api.md#ac-4) and [WebAssembly](../platforms/wasm.md#ac-4-module) bindings have the decoder and all the configuration of the encoder. That includes the objects, the substreams and the presentations.

**Android.** The build of the Shield application compiles the library, but the application does not use it.

**ESP-IDF.** `CONFIG_ICLFORGE_AC4` (off by default) adds the inspector and the decoder, but not the encoder. A chip with a floating-point unit uses single precision, and the ESP32-C3 and ESP32-C6 use fixed point.

The maximum memory of the decoder is 0.29 MB for 2.0 and 1.50 MB for 5.1.4. Thus the S3 and P4 use PSRAM. On the C6, there is not sufficient memory for this together with Wi-Fi. Refer to:

- [ESP32-P4](../platforms/bare-metal/esp32-p4.md#ac-4)
- [ESP32-S3](../platforms/bare-metal/esp32-s3.md#ac-4)
- [ESP32-C6](../platforms/bare-metal/esp32-c6.md#ac-4).
