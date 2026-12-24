# AC-3: `iclforge::ac3::FrameEncoder`

The AC-3 encoder is in `iclforge/ac3/encoder/encoder.hpp`. One call makes one syncframe.

```cpp
// Heap-allocated: FrameEncoder carries several KB of MDCT scratch/history
// state (PREfast's C6262).
auto encoder = std::make_unique<iclforge::ac3::FrameEncoder>(iclforge::ac3::EncoderConfig{
    .bitrate_kbps = 448,
    .acmod = iclforge::ac3::Acmod::k3_2,  // L, C, R, SL, SR
    .lfe = true,
});

// Table 5.8 order, LFE last, exactly kSamplesPerFrame (1536) samples each.
std::vector<std::vector<float>> pcm(6, std::vector<float>(iclforge::ac3::kSamplesPerFrame));
// encode_frame takes a span of spans, so the views must outlive the call.
// Build them once and refill the buffers underneath each frame.
const std::vector<std::span<const float>> views{pcm.begin(), pcm.end()};

std::vector<std::byte> stream;
for (int frame = 0; frame < 31; ++frame) {  // 48000 / 1536, near enough
    fill_with_audio(pcm, frame, 48000.0);

    const auto encoded = encoder->encode_frame(views);
    if (!encoded) {
        fmt::printf("encode failed: %d\n", std::to_underlying(encoded.error()));
        return 1;
    }
    write(stream, *encoded);  // one complete syncframe
}
```

Full program: [`examples/encode_ac3.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/encode_ac3.cpp).

## `EncoderConfig`

| Field | Default | Notes |
|---|---|---|
| `sample_rate` | `k48000` | Also `k44100` and `k32000`. |
| `bitrate_kbps` | 192 | One of the 19 rates of Table 5.18. `iclforge::ac3::is_valid_bitrate` does the check. |
| `dialnorm` | 31 | 1 to 31 (§5.4.2.8). 31 means no attenuation. Set the correct value for your content. |
| `chbwcod` | -1 | The coded bandwidth, 0 to 60. -1 selects it from the bit rate and the content ([Coded bandwidth](#coded-bandwidth)). |
| `acmod` | `k2_0` | Table 5.8. This includes `kDualMono` (1+1). |
| `dialnorm2` | none | `std::optional<int>`. The dialnorm of Ch2 (§5.4.2.16). It is mandatory for `kDualMono`, and has no function in other modes. |
| `lfe` | `false` | Adds one channel, coded last. |
| `coupling` | `false` | §7.4. It must have two or more full-bandwidth channels. |
| `cplbegf`, `cplendf` | -1, -1 | Sub-band numbers. With -1, the encoder selects them from the rate of each channel. |
| `fgaincod` | -1 | The fast gain of §7.2.2.4 (Table 7.11). With -1, the encoder selects it from the rate. 0 to 7 sets it. |
| `fast_mdct` | `true` | The fast MDCT of §7.9.4 (refer to the text below). |
| `dither` | `true` | `dithflag` of §7.3.4 ([Dither substitution](#dither-substitution)). |
| `delta_allocation` | `true` | The delta bit allocation of §7.2.2.6 ([Delta bit allocation](#delta-bit-allocation)). |
| `drc` | none | `std::optional<meta::Profile>`. Without it, `dynrnge` is 0 in each block. |
| `heavy` | none | `std::optional<meta::HeavyConfig>`. It is independent of `drc`. |
| `drc2`, `heavy2` | none | The same for Ch2, only for `kDualMono`. If you do not set them, the encoder does not use `drc` and `heavy` for Ch2. |
| `cmixlev`, `surmixlev` | −4.5 dB, −6 dB | Tables 5.9 and 5.10. They define the downmix of §7.8 for all values of `acmod`. |
| `info` | all defaults | `meta::BsiInfo`, the informational fields (§5.4.2), such as the service type and the time code ([Bit stream information](metadata.md#bit-stream-information-iclforgeac3metabsihpp)). |
| `alternate_bsi` | none | `std::optional<meta::AlternateBsi>`: `xbsi1` and `xbsi2` of Annex D, which write `bsid` 6 ([Annex D's alternate syntax](metadata.md#annex-ds-alternate-syntax-bsid-6)). |
| `search` | `kNone` | The search for the bit allocation parameters ([Decision search](#decision-search)). |
| `trace` | `nullptr` | `verify::FrameTrace*`: the encoder part of the [mirror self-check](decoding.md#the-mirror-self-check). With null, the cost is one branch for each block. |

**The fast MDCT** uses an N/4 FFT, and not the direct calculation of §8.2.3.2. The long transform is about 25 times faster. The coefficients agree to about 3e-12, but the streams are not always the same byte for byte. `false` selects the direct calculation, which is the reference for the tests. In the CLI, this is `fast-mdct=off`.

**Coupling** makes 5.1 practical below 448 kbit/s. Above the coupling frequency, the full-bandwidth channels do not have their own coefficients. They share one coupling channel, with coordinates for each band.

### Coded bandwidth

`chbwcod` sets the top of the coded spectrum. With -1, the encoder uses the bit rate and the content. `iclforge::ac3::eac3::FrameConfig` has the same default.

**The bit rate sets a maximum.** This is two thirds of the kbit/s for each channel, from 24 to 60. Below about 90 kbit/s for each channel, the remaining spectrum has more need of the bits than the top of the band. On real programme material, AC-3 5.1 at 192 kbit/s has a MOS of 3.145 at `chbwcod` 24 (13.6 kHz). At 59 (23.4 kHz), it is 2.411.

**The content selects the value below that maximum,** for each frame. The encoder finds the highest band with a PSD (§7.2.2.3) above the hearing threshold of Table 7.15.

This is not an energy test, for a good reason. All natural signals have very little energy at the top of the band. For example, a piano recording has 3.5e-8 of its energy above 14.7 kHz. An energy test makes the band too narrow, and you can hear this, but the SNR becomes better. The hearing threshold tells the encoder if the allocator would put a bit there.

**The speed of the change.** The bandwidth decreases by a maximum of two codes in each frame. Thus a quiet passage does not move the band edge up and down. An increase is immediate, for a transient.

**Above 128 kbit/s for each channel,** the encoder uses only the maximum from the rate. There, it has sufficient bits, and a narrow band gives no advantage. These are the mean changes in our test material, compared with only the rate:

| Rate for each channel | SNR | MOS |
|---|---|---|
| 96 kbit/s | +1.80 dB | +0.013 |
| 224 kbit/s | +0.12 dB | −0.010 |

A `chbwcod` of 0 to 60 sets the value, and the encoder uses neither the rate nor the content.

### Block switching

Block switching is automatic, and has no field. A transient detector (§8.2.2) examines each block of each full-bandwidth channel. The LFE never switches.

A channel that switches in a frame is not in the coupling of that frame. The other channels continue to share the coupling channel, because `chincpl` is for each channel. The channel that switched has its own high band and its own `chbwcod`. If fewer than two channels remain, the frame has no coupling. Thus in 2/0, a transient in one channel turns coupling off.

The mantissas of the coupling channel come immediately after the first channel that is in coupling. This is not always channel 0.

### Delta bit allocation

This is also automatic (§7.2.2.6). `delta_allocation` turns it off. A decoder calculates its masking curve only from the exponents. The encoder calculates the curve a second time, from the real coefficients, and compares the two. If a band is different by one step of Table 5.17 (128 units, 6 dB) or more, the encoder sends a correction.

- **Channels.** The decision is for each channel. The coupling channel is included. The LFE is not, because the bitstream has no field for it (§5.4.3.49).
- **If the frame becomes too large,** the encoder removes the corrections and measures the frame again. It does not refuse the frame.
- **E-AC-3** fits the frame with and without the corrections. It keeps them only if the composite SNR offset does not decrease. It sends them in block 0, and the other five blocks keep them. A stream with AHT has no corrections, because of our measurements ([Capabilities](capabilities.md)).

With `delta_allocation` set to `false`, the encoder does neither the corrections nor the second fit. This is the first level of the effort setting, for a processor with little time, such as the ESP32-S3. The stream is correct, with `dbaflde` at 0. In the CLI, this is `delta=off`.

### Decision search

The search is off by default (`EncoderConfig::search`). When it is on, the encoder selects the bit allocation parameters of §7.2.2 for each frame. It uses the error that a decoder will have, which [`iclforge::ac3::quality`](quality.md) calculates without a decode. In the CLI, this is `search=distortion` or `search=perceptual`.

**The candidates** are `dbpbcod` 2 and 3 with `fgaincod` 1, 2 and 4, thus six. The usual selection of the encoder (`dbpbcod` 3, with the `fgaincod` for the rate) is always one more candidate. The other four fields of `BitAllocCodes` are constant, because of our measurements. `floorcod` has no effect at all, and `sdcycod`, `fdcycod` and `sgaincod` change the result by only some tenths of a dB.

**The criteria:**

- `kDistortion` makes the power of the reconstruction noise as low as possible. It gives a decibel the same value in each band, also where you cannot hear it.
- `kPerceptual` makes the noise-to-mask ratio as low as possible. It adds a psychoacoustic analysis, once for each frame.

**Stability.** The candidate of the previous frame stays, unless a different one is better by 0.05 dB. Without this rule, about a fifth of the frames of real material changed the candidate, and most changed back in the next frame.

When the search is on, the measured error also selects the delta bit allocation, and not the composite SNR offset.

### Measured, not assumed

We used CC0 and CC-BY material: a Bach piano recording, and the film mix of Blender's *Sintel*. FFmpeg decoded the streams. `tools/ci/quality_race.py` compared them with the original by SNR, log-spectral distance (LSD) and ViSQOL MOS-LQO. The reference is the encoder without a search and with a constant `fgaincod` of 4. We did not measure again after the encoder got its `fgaincod` for each rate.

| Material | Rate | Criterion | ΔSNR | ΔLSD | ΔMOS |
|---|---|---|---|---|---|
| film (stereo) | 192 kbit/s | `kDistortion` | +0.02 dB | +0.38 (worse) | −0.05 |
| film (stereo) | 448 kbit/s | `kDistortion` | **+0.82 dB** | **−0.03 (better)** | **+0.02** |
| piano (stereo) | 192 kbit/s | `kDistortion` | +0.50 dB | +1.22 (worse) | −0.01 |
| piano (stereo) | 448 kbit/s | `kDistortion` | **+0.36 dB** | **−0.01 (better)** | flat |
| piano (stereo) | 192 kbit/s | `kPerceptual` | −0.40 dB | +1.35 (worse) | −0.01 |
| piano (stereo) | 448 kbit/s | `kPerceptual` | −0.54 dB | flat | flat |
| film (stereo) | 192 kbit/s | `kPerceptual` | −2.18 dB | +0.46 (worse) | −0.06 |
| film (stereo) | 448 kbit/s | `kPerceptual` | −1.30 dB | flat | flat |

- **`kDistortion` at 448 kbit/s** is better, or the same, on the two materials and in all the measurements. If your material and rate are similar, you can use it.
- **`kDistortion` at 192 kbit/s** has a better SNR, but the spectral shape (LSD) and the MOS are worse. The bits go away from the quiet bands.
- **`kPerceptual`** is worse at each rate that we tested. The differences between its candidates are small, and it frequently selects the incorrect one.

Thus the two are off by default.

There are no results for 5.1. The mirror self-check shows that the search operates correctly for 3/2 with LFE, as in `libs/ac3/tests/quality/test_search.cpp` for stereo. But an alignment problem in the test tool prevented a comparison on real 5.1 material.

[Quality measurement](quality.md) describes the model, and has the commands to do these measurements again.

**Frame size.** The search does not change it, because each code has a constant size. E-AC-3 has the same search in `eac3::FrameConfig::search`. There, `fgaincod` is not free, because it adds the `fgaincode` element to each block. Thus the encoder includes this cost for each candidate ([Encoding E-AC-3](encoding-eac3.md)).

### Dither substitution

A decoder can put dither in the bins that have no bits (§7.3.4). `dithflag` is one bit for each full-bandwidth channel in each block, and is always in the stream. By default, the encoder sets it from the content:

1. It adds the energy of the real coefficients in the bins without bits.
2. It calculates the energy of the dither there (a uniform value of ±0.707 at the exponent of the bin).
3. It sets the flag only if the first is equal to the second or larger.

Thus digital silence never gets dither. There are three special cases:

- A channel that switched its block has no dither, because dither there puts noise across the transient.
- The LFE has no `dithflag` (§5.4.3.2).
- For a coupled channel, the encoder uses its own spectrum and the band of the coupling channel.

`EncoderConfig::dither` set to `false` keeps the flag at 0. In the CLI, this is `dither=off`. Use it to compare two decoders, as `tools/checks/verify_gold_reference.sh` does. Each decoder makes its own dither, and thus two correct decoders give different values there.

### Rematrixing

This is automatic, and only for 2/0 (§7.5.3). For each band of Table 7.25 in each block, the encoder compares two powers. One is the minimum power of L and R, and the other is the minimum power of their sum and difference. It codes the pair with the smaller power, and `rematflg` tells the decoder. If the two channels are almost the same, nearly all the signal is in the sum. The bits of the difference are then available for other data.

### Dual mono (`acmod` 0, "1+1")

This is not a channel layout. It is two independent mono programmes in one syncframe, for example a second language or a commentary. Each has its own level and compression.

- Set `acmod = iclforge::ac3::Acmod::kDualMono` and `dialnorm2`. `channels[0]` is Ch1, and `channels[1]` is Ch2.
- The encoder does not couple, rematrix or downmix the two channels together. `coupling` has no effect, because coupling mixes one programme into the other.
- `drc` and `heavy` are only for Ch1, and `drc2` and `heavy2` are only for Ch2. If you set only `drc` and `heavy`, Ch2 has no compression.
- The stream has `dynrng` and `compr` for Ch1, and `dynrng2` and `compr2` for Ch2.
- By convention, 1+1 has no LFE. The plan layer never makes one, but the encoder does not refuse `lfe = true`. Thus you must follow the convention in your own `EncoderConfig`.

## Latency

`iclforge/ac3/latency.hpp` gives the delay of the codec as a number:

```cpp
const auto budget = encoder->latency();
std::printf("%d samples, %.2f ms\n",
            budget.total_samples(),
            iclforge::ac3::latency_ms(budget, encoder->config().sample_rate));
// 1792 samples, 37.33 ms
```

This is the **algorithmic** delay, which is the same on a processor of any speed. It does not include the calculation time ([Performance trend](../performance-trend.md)), the transport, the buffers of a device, or a resampler.

| Part | AC-3 | Cause |
|---|---|---|
| `frame_samples` | 1536 | `encode_frame` needs one full frame of PCM for each channel. |
| `transform_samples` | 256 | The overlap of the MDCT and the IMDCT. |
| `lookahead_samples` | 0 | The encoder needs no samples after the frame. |
| `holdback_samples` | 0 | Only E-AC-3 has this (§3.7). |
| **`total_samples()`** | **1792** | 37.33 ms at 48 kHz, 40.63 ms at 44.1 kHz, 56.00 ms at 32 kHz. |

**The transform.** The window of block *b* includes the input samples from `256b - 256` to `256b + 256`. A decoder needs two blocks to complete 256 samples. Thus a frame gives the input samples `[-256, 1280)`, and the last 256 samples of the input come in the next frame. **The decoded sample `k` is the input sample `k - 256`.**

[`libs/ac3/tests/decoder/test_latency.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/ac3/tests/decoder/test_latency.cpp) tests this. It encodes and decodes an impulse, and finds it 256 samples later. A tone burst with a cross-correlation gives the same result.

**Lookahead.** `TransientDetector::detect()` reads only the 256 new samples of a block, as in §8.2.2. Thus the encoder does not wait for the subsequent audio. An encoder that waits for one more block adds 256 samples.

**A limit, and not a mean value.** A sample has a delay from `transform_samples` (the last sample of a frame) to `total_samples() - 1` (the first). The decoder adds nothing. `iclforge::ac3::FrameDecoder::latency_samples()` is zero, because `decode_frame` returns all the PCM of a frame immediately.

The [C API](c-api.md#latency) has the same data in `iclforge_encoder_latency()` and `iclforge_encoder_latency_samples()`. In [Python](python-api.md), use `FrameEncoder.latency` and `.latency_samples`.

---

Refer also to:

- [Metadata](metadata.md), for `dialnorm`, `drc`, `heavy` and the mix levels
- [Encoding E-AC-3](encoding-eac3.md), for the other encoder, which has one tool that adds a delay.
