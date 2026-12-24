# Measuring quality: `iclforge::ac3::quality`

The headers are `iclforge/ac3/quality/distortion.hpp` and `iclforge/ac3/quality/perceptual.hpp`. With them, an encoder can answer two questions before it makes a selection:

- **How much error will the decoder make?**
- **How much of that error can the signal hide?**

Only two options in the library use these headers: `EncoderConfig::search` for AC-3 and `eac3::FrameConfig::search` for E-AC-3. The two are `kNone` by default. Refer to [Encoding AC-3 § Decision search](encoding-ac3.md#decision-search) and to the `search` row in [Encoding E-AC-3](encoding-eac3.md). The E-AC-3 search is for CBR only, and `kDistortion` only.

## Why this exists

The bit allocation of A/52 §7.2.2 is a masking model, but it uses only the exponents: `psd[bin]` is `3072 - (exp << 7)`. This is necessary, because each decoder must calculate the same result from the transmitted values. Thus two bands with the same energy get the same bits. It makes no difference that one is a steady violin note and the other is the noise of a cymbal.

The encoder can know the difference, but before this module it could not measure it. Its only quality number was the composite SNR offset, which the search makes as large as possible. That number is only comparable between candidates with the *same* masking curve. If you change `dbpbcod`, an exponent strategy or a delta segment, the curve also changes. Two earlier searches for each frame failed for this reason.

## `distortion.hpp` — what the decoder will reconstruct

`accumulate_block()` gives the signal power and the noise power of each band. It does not need a decode, because the quantizers of §7.3 give a known result from three inputs:

- the fixed-point coefficients
- the decoded exponents, which are the same as in the decoder (§8.2.10)
- the bit allocation pointers.

```cpp
iclforge::ac3::quality::BandNoise measured;
for (int block = 0; block < iclforge::ac3::kBlocksPerFrame; ++block) {
    iclforge::ac3::quality::accumulate_block(fixed, exponents, bap, start, end, measured);
}
const double snr = iclforge::ac3::quality::snr_db(measured);
```

The bands are the 50 bands of A/52 Table 7.13. The allocator uses the same bands, and a delta segment (§7.2.2.6) can correct them.

| Symbol | Function |
|---|---|
| `BandNoise` | The signal power and the noise power of each band, in normalised coefficient power. It adds up over the blocks. |
| `accumulate_block` | Adds one block of one stream. The index of `fixed` starts at the first coded bin of the stream. The index of `exps` and `bap` starts at bin 0, as in `compute_bit_allocation`. |
| `reconstruction_error` | One bin, for diagnostics and the equivalence test |
| `snr_db`, `band_snr_db` | Ratios in dB. The maximum is `kMaxSnrDb`, and not infinity. |
| `Criterion` | What a search makes as small as possible: `kNone`, `kDistortion` or `kPerceptual` |

`accumulate_block` uses a direct formula for `dequantize_mantissa(quantize_mantissa(m, bap), bap)`, which is fast enough for each candidate in the frame loop. This is a second copy of the quantizer arithmetic, and thus a test compares the two. `libs/ac3/tests/quality/test_distortion.cpp` uses each `bap`, the limits of the quantizer, the full range of the mantissa and each exponent. The results must be the same to the **last bit**.

!!! note "More bits is not always less error"
    The levels of the symmetric quantizers (bap 1 to 5) are not subsets of each other. With 3 levels,
    the values are ±2/3. With 5 levels, they are ±0.8 and ±0.4, and none of these is near 2/3. Thus a
    mantissa of 0.62 has *less* error with bap 1 than with bap 2. On average, the squared error
    decreases with each step of `bap`. The measurement uses that average.

## `perceptual.hpp` — what the signal can hide

For each band, `PerceptualModel` gives the noise power that the band can hide. It uses the perceptual entropy of Johnston, with the tonality from MPEG-1 psychoacoustic model 2:

1. **Band energy**, in the same 50 bands.
2. **Tonality**. The model extrapolates the spectrum of the previous two blocks, and compares the result with this block. A steady tone is near 1, and noise and transients are not.
3. **Spreading** between bands, with the function of Schroeder and Bark distances.
4. **A signal-to-mask ratio** between two limits, as a function of the tonality. The limits are 14.5 + *z* dB (a tone masks noise) and 5.5 dB (noise masks a tone).
5. **The absolute threshold** of Terhardt, with an upper limit. You can set it to off.
6. **Perceptual entropy** for each block, which is an estimate of the bits for a transparent code.

```cpp
iclforge::ac3::quality::PerceptualModel model(iclforge::ac3::SampleRate::k48000, channels);
iclforge::ac3::quality::BlockAnalysis analysis;
model.analyse(channel, coefficients, endmant, analysis);   // once per block, in block order

const auto nmr = iclforge::ac3::quality::noise_to_mask(measured, threshold);
// nmr.mean_db > 0 means the reconstruction noise is above what the signal can hide.
```

`noise_to_mask` calculates the average of the *ratios* of the bands, and does not divide the sums. If it divided the sums, a loud band could hide the excess noise of a quiet band. The composite SNR offset has that problem.

### What is approximate, and why it is said out loud

**The tonality.** MPEG-1 uses the magnitude **and** the phase of a complex FFT. The encoder has an MDCT, which is real, and its phase does not extrapolate. Thus this model uses only the magnitude, with a smooth over three bins. Without the smooth, the MDCT magnitude of a steady tone changes from block to block, and the tone would look unpredictable.

This is a smaller version of the published model, and not the model itself. The tests make sure of these results:

- A steady tone is above 0.7.
- White noise is below 0.35 on average.
- A tone burst with no previous blocks is below 0.5.

**The absolute threshold.** The curve of Terhardt goes to 160 dB SPL at 20 kHz. The default limit is 60 dB SPL. Without it, the encoder could remove the highest bands from all types of audio. We had such a change before, and it had good measurements for the wrong reason (refer to the comment on `chbwcod` in `encoder.cpp`).

**The SPL calibration.** This is a measurement. A full-scale sine, with the window and the MDCT of this project, has a block energy of 0.25. `libs/ac3/tests/quality/test_perceptual.cpp` compares `kFullScaleBlockEnergy` with it. Thus a change in the scale of the transform cannot move the threshold without a failed test. Full scale is 96 dB SPL by convention, and `PerceptualConfig` has a field for it.

## Validation

**AC-3** (`EncoderConfig::search`). [Encoding AC-3 § Decision search](encoding-ac3.md#decision-search) has the table of measurements.

| Criterion | Result |
|---|---|
| `kDistortion`, 448 kbit/s and above | Better, and repeatable |
| `kDistortion`, 192 kbit/s | Its own measurement is better. External ones (log-spectral distance, ViSQOL) show a better SNR but a worse spectral shape. |
| `kPerceptual` | Worse at each rate that we tested. The calibration of the model is not correct for real audio. |

**E-AC-3** (`eac3::FrameConfig::search`). It changes the same two values, `dbpbcod` and `fgaincod`. In E-AC-3, `fgaincod` has a cost, because `baie` has no fast gain, and a different code adds the `fgaincode` element to each block. Thus the search fits each candidate again with its side information, and then compares them. On real CC0 stereo audio from 96 to 640 kbit/s, `dbpbcod` alone made almost no difference.

**To do the measurements again,** you need two things that the repository does not have. The first is real programme material with a CC0 or CC-BY licence, because the fixtures in the repository are synthetic narrow-band noise.

The second is `visqol-python`, which CI does not install by default:

```
pip install visqol-python
python tools/ci/quality_race.py ac3            # this project's own scoring machinery
```

1. Encode the material without `search`, with `search=distortion` and with `search=perceptual`.
2. Decode the streams with FFmpeg.
3. Calculate the scores with `quality_race.aligned_snr`, `spectral_scores` and `perceptual_score`.

## References

<!-- ste-off -->
- J. D. Johnston, "Transform Coding of Audio Signals Using Perceptual Noise Criteria",
  *IEEE Journal on Selected Areas in Communications* **6**(2), February 1988, pp. 314–323.
- ISO/IEC 11172-3:1993, Annex D.2 — MPEG-1 psychoacoustic model 2 (the unpredictability measure
  and its mapping to tonality).
- M. R. Schroeder, B. S. Atal, J. L. Hall, "Optimizing digital speech coders by exploiting masking
  properties of the human ear", *JASA* **66**(6), 1979, pp. 1647–1652.
- E. Zwicker, E. Terhardt, "Analytical expressions for critical-band rate and critical bandwidth
  as a function of frequency", *JASA* **68**(5), 1980, pp. 1523–1525.
- ATSC A/52:2018 §7.2.2 (bit allocation), §7.2.2.6 (delta bit allocation), §7.3 (quantization).
<!-- ste-on -->
