# Encoding E-AC-3

This page describes the E-AC-3 encoder. For the others, refer to [Encoding AC-3](encoding-ac3.md), [AC-4](ac4.md#encoding-a-stream) and [TrueHD and MLP](truehd.md#encoding).

## E-AC-3: `iclforge::ac3::eac3::FrameEncoder`

The encoder is in `iclforge/ac3/encoder/eac3_frame.hpp`. You use it as the AC-3 encoder, but the frame is different:

- There is no `crc1`.
- The frame size is a number of 11 bits (`frmsiz`), and not a line of a table. Thus 44.1 kHz needs no alternate padding.
- The encoder selects the exponent strategies for a full frame. It writes them in one of the two forms of Annex E: one code of Table E2.10 for each channel, or one for each block.
- A syncframe can have fewer than six blocks.

```cpp
// Heap-allocated: FrameEncoder carries several KB of MDCT scratch/history
// state (PREfast's C6262).
auto encoder = std::make_unique<iclforge::ac3::eac3::FrameEncoder>(iclforge::ac3::eac3::FrameConfig{
    .bitrate_kbps = 192,
    .acmod = iclforge::ac3::Acmod::k2_0,
});

std::vector<std::vector<float>> pcm(2, std::vector<float>(iclforge::ac3::kSamplesPerFrame));
const auto views = views_of(pcm);

std::vector<std::byte> stream;
for (int frame = 0; frame < 31; ++frame) {
    fill_tones(pcm, tones, frame, 48000.0);
    const auto encoded = encoder->encode_frame(views);
    if (!encoded) {
        return 1;
    }
    stream.insert(stream.end(), encoded->begin(), encoded->end());
}
```

`FrameConfig` has almost all the fields of `EncoderConfig`, and also the Annex E tools. These are the differences:

- **Not there:** `cplendf`, because the encoder calculates it (§E3.3.1). `mixing` replaces `cmixlev` and `surmixlev`. `alternate_bsi` is only for AC-3.
- **`chbwcod`** operates as in AC-3. The default is -1, and the encoder selects the value ([Coded bandwidth](encoding-ac3.md#coded-bandwidth)).
- **`sample_rate`** can also be `k24000`, `k22050` or `k16000`. For these, the encoder writes `fscod2` in the position of `numblkscod` (§E2.3.1.3), and the frame always has six blocks. It uses the bit allocation tables of the double rate (§E2.3.1.4). `iclforge::ac3::FrameEncoder` refuses these rates.

| Field | Default | Notes |
|---|---|---|
| `numblkscod` | `3` | The number of blocks in a syncframe ([Short syncframes](#short-syncframes-numblkscod-02)). |
| `spx`, `spxbegf` | `false`, -1 | Spectral extension (§E3.6). There are no coefficients above the extension frequency. The decoder copies a lower band, adds noise, and scales the result. It uses fewer bits than coupling, and is less accurate. You can use the two together. |
| `spx_atten`, `spxattencod` | `true`, -1 | The notch at the start of the extension (§E3.6.4.2.3). It uses six bits for each channel in each frame. |
| `aht`, `gaqmod` | `false`, -1 | The adaptive hybrid transform (§E3.4), a second DCT of 6 points across the six blocks. When it is on, the encoder decides for each channel in each frame. |
| `coupling`, `cplbegf` | `false`, -1 | §E3.3. With `spx` on, `spxbegf` gives the end of the coupling. |
| `enhanced` | `false` | Enhanced coupling (§E3.5). Refer to the text below. |
| `transient_prenoise` | `false` | Transient pre-noise processing (§3.7, `tpn`). Refer to the text below. |
| `delta_allocation` | `true` | As in AC-3 ([Delta bit allocation](encoding-ac3.md#delta-bit-allocation)). In the CLI, use `delta=off`, or `nodelta` in the `[tools]` argument of `eac3-encode`. |
| `fast_mdct` | `true` | As in AC-3, for the long transform and the two short ones. The SNR difference is 0.000 dB at 192 to 448 kbit/s. In the CLI, `tools=nofastmdct` turns it off. |
| `fgaincod` | -1 | The fast gain of §7.2.2.4. With -1, it is `0x4` (Table E1.4), and there is no `fgaincode` in the stream. A value of 0 to 7 adds that element to each block (132 bits in a frame of 5.1 with coupling). |
| `dither` | `true` | As in AC-3, but a frame with spectral extension has no dither. |
| `info` | none | `std::optional<meta::BsiInfo>`: the `infomdat` group of Table E1.2 ([Bit stream information](metadata.md#bit-stream-information-iclforgeac3metabsihpp)). |
| `search` | `kNone` | The search for the bit allocation parameters. Refer to the text below. |
| `mixing` | none | The `mixmdate` group (Table E1.2). Without it, the stream has no downmix levels. |
| `strmtyp`, `substreamid`, `chanmap`, `last_dependent` | independent, 0, none, false | The identity of the substream. `AccessUnitEncoder` sets these. |
| `oba_complexity_index` | none | The number of objects in `addbsi` (TS 103 420 §8.3). FFmpeg uses it to show "Dolby Digital Plus + Dolby Atmos". |

**Enhanced coupling** is only for use with `coupling` (`cpl+ecpl`). It has 22 sub-bands, with an amplitude, an angle and a chaos value for each. The decoder uses a full DFT to restore the phase. This encoder calculates the amplitude and the angle as an exact least-squares fit. It finds the chaos value in a search of its eight codes.

If two different channels share one narrow band, the quality decreases, because there is only one coordinate for the band.

TS 102 366 v1.3.1 and later do not use the angle and the chaos value. A decoder that follows them applies only the amplitude. The sound is then almost the same: the ViSQOL MOS-LQO was 0.02 lower on average.

**Transient pre-noise processing** replaces the pre-echo before a transient with a copy of the clean audio before it. It uses the transient detector of the block switching, and thus has an effect only where the block switches. The decoder then has an additional delay of 1536 samples, and you must call `flush()` ([Decoding](decoding.md)).

**The search** compares candidates by the error in the decoded signal, as in [AC-3](encoding-ac3.md#decision-search):

- The candidates are `dbpbcod` 3 and 2, with two values of `fgaincod`: the one for the rate, and the default of §8.2.12. An `fgaincod` that is not the default uses more bits, and the encoder includes this cost.
- Only `kDistortion` has an effect. The encoder accepts `kPerceptual`, but it does nothing.
- The search operates only at a constant bit rate. With `vbr`, it does nothing.
- On CC0 stereo material at 96 to 640 kbit/s, `dbpbcod` alone had almost no effect.
- In the CLI, use `search=distortion`, `search=perceptual` or `search=off`.

> The decoder in this project reads all these tools, alone or together, in all the layouts up to 7.1.4 ([Decoding](decoding.md)). [Validation](../verification.md#where-the-oracles-dont-reach) shows which tools an external decoder can test.

## How `auto` chooses

With `FrameConfig::auto_tools` (`tools=auto` in the CLI), the encoder selects the tools. It then does not read `coupling`, `spx` and `aht`. But `cplbegf`, `spxbegf` and `gaqmod` continue to set the details of the tools that it selects.

It uses the bit rate for each channel, and two measurements of the frame. These come from the MDCT coefficients, and need no second transform:

| Measurement | Meaning | Decision |
|---|---|---|
| Coupling fit | How much energy of the coupling region remains after the reconstruction in the decoder (§7.4.1). 1.0 is perfect, and near-mono material has this value above 8 kHz. Independent channels with the same level have `2/sqrt(n) - 1`: 0.41 for stereo, and a small negative number for five channels. | If the encoder uses coupling |
| Energy share of the extension | How much energy of the frame is above the extension frequency | The maximum rate for spectral extension. For each channel, this is 110 kbit/s if the top is almost empty, and 55 kbit/s if it has real content. |

The results are:

- **Spectral extension** is on below that maximum. Most real programme material has an almost empty top, and gets it up to 96 kbit/s for each channel. A frame with real content there does not have it at 64 kbit/s.
- **Coupling** needs a fit of 0.99 or more, and a region of four sub-bands or more. With spectral extension, only one or two sub-bands remain for coupling (§E3.3.1), which is not sufficient. Thus `auto` does not frequently use coupling.
- **AHT** is always possible. The encoder uses it for a channel if its six blocks are similar.
- **Enhanced coupling** and **transient pre-noise processing** are never selected (refer to the next section).

With VBR, there is no constant rate. `auto` then uses `VbrConfig::nominal_kbps`, or `max_kbps`, or 192.

### What `auto` will not choose

The two tools below are complete. The decoder in this project decodes them in each layout, and CI tests them.

**Enhanced coupling (§E3.5)** can sound better than standard coupling. We compared it with standard coupling on six parts, each of 12 s, of a 5.1 film mix. It had a higher ViSQOL MOS-LQO at each point:

| Layout | Rate | Difference in MOS-LQO |
|---|---|---|
| Stereo | 96 kbit/s | +0.54 |
| Stereo | 128 kbit/s | +0.31 |
| Stereo | 192 kbit/s | +0.18 |
| 5.1 | 192 kbit/s | +0.78 |
| 5.1 | 256 kbit/s | +0.55 |
| 5.1 | 384 kbit/s | +0.16 |

The SNR is lower in all the trend data. The two results are correct, because this tool keeps the sound and not the waveform. Compared with the full set of `auto`, the advantage is smaller.

The result is different for other material. In December 2026 we compared the two tools on 11 other clips (six stereo, five 5.1) at two rates each. The difference was from -0.67 to +0.92, and the mean was -0.02.

`auto` does not select it because FFmpeg cannot read it. FFmpeg does not refuse the stream, but reads it incorrectly and reports a damaged frame. `auto` must make streams that the available decoders can play. If you know that your decoder reads enhanced coupling, use `cpl+ecpl`.

**Transient pre-noise processing (§3.7)** does not make the sound better. It replaces the audio before a transient with a copy from 512 samples earlier. In those samples, we measured:

- the error of the copy: 20.7 to 22.5 dB at each bit rate
- the error of the coder: 11.9 dB at 96 kbit/s stereo, and −3.3 dB at 256 kbit/s.

Thus the result was 6.5 to 24 dB worse than without the tool, and the difference increases with the rate. The other samples are the same, bit for bit. The MOS-LQO changed by less than 0.01.

We made these measurements before we corrected an error in the decoder. The decoder put each correction one block (256 samples) too early. After that, the results of `tools/ci/quality_race.py` were better: 26.2 dB and not 24.0 dB for stereo at 192 kbit/s, and 0.1 dB better for 5.1 at 256 kbit/s. We did not do the comparison above again.

The cause is the block switching. It uses the same transient detector, and its short transforms already keep the pre-echo short. Use this tool only to examine the syntax and the reconstruction of §3.7.2. We know of no rate or content for which it gives a better result.

**Tools that are always automatic:**

- **Block switching** (§8.2.2, §7.9). A channel that switches in a frame has no coupling and no AHT in that frame.
- **Rematrixing** (§7.5.3), only for 2/0. The decision and the bands are those of [AC-3](encoding-ac3.md#rematrixing). Annex E only changes the number of bands (`nrematbd`), because coupling and spectral extension use the top of the spectrum.
- **Bit allocation parameters.** The encoder always sends them (`bamode` 1), because the defaults of Table E1.4 are not those of §8.2.12. This uses 17 bits in a frame. It makes a `dbpbcod` of 3 possible, which moves bits from the quiet bands to the bands with energy. `floorcod` stays at 0x7, and has no effect.
- **Dither** (§7.3.4), as in [AC-3](encoding-ac3.md#dither-substitution). A frame with spectral extension has none, because the encoder must know the exact output of the decoder there. A channel with AHT is not in the decision, because its empty bins are always zero.

**Dual mono** operates as in [AC-3](encoding-ac3.md#dual-mono-acmod-0-11): set `dialnorm2` for `kDualMono`. It is always one independent substream without dependents. `AccessUnitEncoder` measures Ch2 separately for its DRC and heavy compression. You can use it with CBR and VBR.

## Variable bit rate: `FrameConfig::vbr`

In E-AC-3, each frame can have a different size. With `vbr`, the size follows the content at the quality that you select. Without it, the size comes from `bitrate_kbps`.

```cpp
iclforge::ac3::eac3::FrameEncoder encoder{{
    .bitrate_kbps = 192,  // not read once vbr is set — see below
    .acmod = iclforge::ac3::Acmod::k2_0,
    .vbr = iclforge::ac3::eac3::VbrConfig{
        .quality = 0.4,
        .max_kbps = 320,  // optional ceiling
    },
}};
```

| `VbrConfig` field | Default | Notes |
|---|---|---|
| `quality` | `0.5` | 0 to 1. This is a position in the range of the SNR offset, and not a scale of what you hear. The number of bits increases quickly in the top third. Without `max_kbps`, the encoder frequently refuses multichannel material at a high quality (`FrameError::kInvalidBitrate`). The encoder does not read it if you set `abr`. |
| `min_kbps`, `max_kbps` | none, none | Limits for each frame, in the unit of `bitrate_kbps`. If a frame needs more than the maximum, the encoder uses the CBR search with the maximum. Thus the frame is as good as CBR at that rate. For the minimum, the encoder adds padding. You can use them with `abr`. |
| `nominal_kbps` | none | The rate that gives the defaults of `cplbegf` and `spxbegf`. If you do not set it, the encoder uses `abr->target_kbps`, then `max_kbps`, then `kVbrDefaultNominalKbps` (192). |
| `abr` | none | `std::optional<AbrConfig>`: a constant mean rate. Refer to the next section. |

With `vbr`, the encoder does not read `bitrate_kbps`.

### Average bit rate: `AbrConfig`

With `VbrConfig::abr`, the size of each frame follows the content, but the mean rate is constant. This is what a streaming ladder or a DVB multiplex needs. The encoder keeps one SNR offset, and moves it up or down when the stream is below or above the target. Also, a group of `window_frames` frames shares one budget, which is a hard limit.

| `AbrConfig` field | Default | Notes |
|---|---|---|
| `target_kbps` | 192 | The mean rate, in the unit of `bitrate_kbps`. |
| `window_frames` | 32 | The number of frames that share a budget. At 48 kHz, 32 frames are about one second. With `1`, the result is the same as CBR. `validate()` refuses `0`. |

`quality` has no effect here. The budget search of the first frame gives the first SNR offset.

**More than one substream.** `AccessUnitConfig` has no VBR field, because each substream has its own `FrameConfig::vbr`. `plan::eac3_config()` gives the same `VbrConfig` to all the substreams of a `plan::Plan`. For the dependents, it divides the rates by two, as it does for `bitrate_kbps`. `abr->window_frames` does not change.

**Not possible.** Silent frames (`build_silent_frame`) and AC-3 (`plan::Codec::kAc3`) refuse `vbr`. Silence has no content to measure, and an AC-3 frame has only the sizes of its table.

## Wide layouts: `iclforge::ac3::eac3::AccessUnitEncoder`

A layout wider than 5.1 has a complete 5.1 bed and *dependent substreams*. Each substream codes the same 1536 samples of the same programme. A dependent has its own channels, its `chanmap` and its part of the bit rate.

```cpp
// The bed is self-sufficient: a decoder that reads only the independent
// substream gets a complete 5.1 programme.
iclforge::ac3::eac3::AccessUnitConfig config;
config.independent = {
    .bitrate_kbps = 384,
    .acmod = iclforge::ac3::Acmod::k3_2,
    .lfe = true,
};
// Each dependent gets its own slice of the rate — substreams share a frame
// period, not a frame — and a Table E2.5 chanmap naming where its channels
// belong. Per §E3.8.2 the locations that collide with the bed replace it
// and the rest extend the layout.
config.dependents.push_back({
    .bitrate_kbps = 192,
    .acmod = iclforge::ac3::Acmod::k2_2,
    .chanmap = iclforge::ac3::eac3::chanmap::k71Rear,  // Ls, Rs, Lrs, Rrs
});
config.dependents.push_back({
    .bitrate_kbps = 192,
    .acmod = iclforge::ac3::Acmod::k2_2,
    .chanmap = iclforge::ac3::eac3::chanmap::kTopQuad,  // Vhl, Vhr, Lts, Rts
});

iclforge::ac3::eac3::AccessUnitEncoder encoder{config};
```

Give the channels in groups. First come those of the independent substream, in the sequence of Table 5.8 with the LFE last. Then come those of each dependent, in the sequence of its `chanmap`. `encoder.channel_count()` is the total, and `encode_access_unit` needs that number of spans.

```cpp
const auto unit = encoder.encode_access_unit(views);
// unit->bytes is the wire order already; substream_bytes records the
// per-substream boundaries, which crc2 is computed over.
stream.insert(stream.end(), unit->bytes.begin(), unit->bytes.end());
```

Full program: [`examples/encode_eac3.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/encode_eac3.cpp).

**Limits:**

- A maximum of 8 dependents.
- A dependent has the sample rate of its parent.
- The number of channels in a `chanmap` must agree with `acmod` and `lfeon`. If not, the error is `FrameError::kInvalidChannelMap`.
- A dependent has a maximum of 5 full-bandwidth channels. Thus 7.1.4, with six channels more than the bed, needs two.

These `chanmap` constants are in `iclforge/ac3/core/eac3_tables.hpp` (Table E2.5):

| Constant | Channels | Layout |
|---|---|---|
| `k71Rear` | Ls, Rs, Lrs, Rrs | 7.1. The surrounds replace those of the bed, and the rears are new. |
| `k512Height` | Vhl, Vhr | 5.1.2 |
| `kTopQuad` | Vhl, Vhr, Lts, Rts | 5.1.4 |
| `k71Rear` + `kTopQuad` | The channels of the two | 7.1.4, in two dependents |

`chanmap::expand(map)` changes a map into a `Layout`, and `chanmap::name` gives the short name of each location.

## Latency

The four parts are the same as in [AC-3](encoding-ac3.md#latency), because the transform, the default frame length and the block switching are the same. There are two differences: one tool, and the short syncframes.

**`transient_prenoise` adds 1536 samples in the decoder.** A correction can start 1528 samples before a transient, and the transient can be in a subsequent frame. Thus the decoder returns each frame one call later. This starts at the first frame with the tool, and continues to the end. It is 1536 samples for each syncframe length.

```cpp
iclforge::ac3::eac3::FrameConfig config{.bitrate_kbps = 448, .acmod = iclforge::ac3::Acmod::k3_2, .lfe = true};
config.transient_prenoise = true;
iclforge::ac3::eac3::FrameEncoder encoder{config};
encoder.latency_samples();  // 3328 = 1536 frame + 256 transform + 1536 hold-back
```

`eac3::eac3_latency(config)` gives the same result without an encoder, for example to calculate the size of your buffers. The other Annex E tools do not change the latency.

**Dependent substreams** do not add a delay, because they code the same samples. But if one substream holds a frame, `decode_access_unit` must wait for it. `AccessUnitEncoder::latency()` includes this.

### Short syncframes (`numblkscod` 0–2)

A syncframe can have 1, 2 or 3 blocks and not 6 (§E2.3.1.4, Table E2.4). The frame is the largest part of the latency, and thus this gives the largest decrease. `encode_frame` then needs `samples_per_frame()` samples for each channel:

| `numblkscod` | Blocks | Samples | Time at 48 kHz | `latency_samples()` |
|---|---|---|---|---|
| 0 | 1 | 256 | 5.3 ms | 512 |
| 1 | 2 | 512 | 10.7 ms | 768 |
| 2 | 3 | 768 | 16 ms | 1024 |
| 3 | 6 | 1536 | 32 ms | 1792 |

- **The cost** is more headers. At a constant bit rate, fewer bits remain for the audio.
- **Not possible with 0 to 2:** AHT, and the exponent strategies for a full frame (Table E1.3). `validate()` refuses them. It also refuses these values at the three low sample rates.
- **All the substreams** of an access unit must have the same value. If not, the constructor of `AccessUnitEncoder` refuses them.
- **The delay of `transient_prenoise`** stays at 1536 samples, which is six syncframes of one block. `libs/ac3/tests/decoder/test_latency.cpp` tests this.

## More than one programme

Dependent substreams make *one* programme wider. A stream can also have a maximum of eight **independent** substreams (I0 to I7, §E2.3.1.2). Each is a full programme with its own layout, rate and metadata, and a receiver plays one of them. Broadcasters use this for a second language, an audio description or a commentary (§5.4.2.2).

`AccessUnitConfig::additional` has these programmes. `independent` and `dependents` stay the first programme. Each entry is a `ProgrammeConfig`, with an independent substream and its dependents.

```cpp
iclforge::ac3::eac3::AccessUnitConfig config;
config.independent = {.bitrate_kbps = 448, .acmod = iclforge::ac3::Acmod::k3_2,
                      .lfe = true, .dialnorm = 27};
// I1: a mono commentary, levelled independently of the mix it plays against.
config.additional.push_back({.independent = {.bitrate_kbps = 96,
                                             .acmod = iclforge::ac3::Acmod::k1_0,
                                             .dialnorm = 20}});
```

- **Numbers.** The position gives `substreamid`: the first programme is I0, and `additional[0]` is I1. The encoder does not read `FrameConfig::substreamid`.
- **Input.** `encode_access_unit` takes the channels of all the programmes in one call, in the sequence of the substreams.
- **Rates.** The rates add. `access_unit_words` is the sum for all the programmes.
- **Metadata.** Each programme has its own measurement for DRC and heavy compression (§7.7), and its own limit of 16 channels (§E3.8.2).

**Heavy compression with dependents.** The `compr` of the last dependent is for the full programme (§E3.8.5). Thus `AccessUnitEncoder` measures it from all the channels, with the downmix of `iclforge::ac3::OutputStage` ([The output stage](decoding.md#the-output-stage)). The independent substream keeps its own `compr`, for a receiver that decodes only the 5.1 bed.

**Limits.** There is a maximum of 8 programmes, and all the substreams have the same sample rate. The Atmos data is always in the last substream of the **first** programme (TS 103 420 §8.2).

**In the CLI,** use `programme2=<file>` to `programme8=<file>`. Each has its own `programmeN-layout=`, `programmeN-bitrate=` and metadata keys (`programmeN-<field>=`). Refer to [Metadata options](../forge/cli/metadata-options.md).

**FFmpeg cannot read such a stream,** and this includes the first programme ([Validation](../verification.md#where-the-oracles-dont-reach)).

---

Refer also to:

- [Metadata](metadata.md), for the mix levels, the DRC fields and the `mixing` group
- [Encoding AC-3](encoding-ac3.md), for one substream and the full description of the latency.
