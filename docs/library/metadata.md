# Metadata

The headers are in `iclforge/ac3/meta/`. All the metadata on this page is optional. Without it, the stream is the same, bit for bit, as a stream from an encoder without this layer. An AV receiver uses these bits to set the level, compress the dynamics, and fold the programme to fewer speakers.

This page is about AC-3 and E-AC-3. The other codecs have their own metadata:

| Codec | Metadata | More information |
|---|---|---|
| TrueHD | The dialogue norm, mix level, source format and DRC start-up gains are in the major sync. The decode is lossless and does not apply them. `forge probe` shows them, and `forge metadata` changes them. | [TrueHD and MLP](truehd.md#encoding) |
| AC-4 | Loudness values, DRC decoder modes, downmix values, dialogue enhancement and presentations. The configuration is in `iclforge::ac4::EncoderConfig`, and `iclforge::ac4::Decoder::metadata()` reads it. | [What the decoder reports](ac4.md#what-the-decoder-reports), [Encoding a stream](ac4.md#encoding-a-stream) |

## Loudness and `dialnorm`

You cannot calculate `dialnorm` from one frame, because the gates of BS.1770 apply to the full programme. Measure first, and then configure the encoder. `forge ac4-encode loudness=` also uses this meter.

```cpp
// BS.1770 Annex 1's basic algorithm: weights follow its Table 3 - unity
// front, +1.5 dB surrounds, LFE excluded outright - keyed on the Table 5.8
// acmod, whose CODED order (L, C, R, Ls, Rs, LFE) push() then expects. That
// is not WAV order (FL, FR, FC, LFE, BL, BR) for anything wider than
// stereo; iclforge::ac3::io::ac3_layout_for()'s wav_index is the permutation between
// them.
iclforge::ac3::meta::LoudnessMeter meter{iclforge::ac3::SampleRate::k48000, kAcmod, kLfe};
for (int frame = 0; frame < kFrames; ++frame) {
    fill(pcm, frame);
    meter.push(views);
}
```

**Layouts wider than 5.1.** An `acmod` of Table 5.8 cannot name 7.1, 5.1.2, 5.1.4 or 7.1.4. For these, the second constructor takes an `eac3::chanmap::Layout`. It uses the algorithm for advanced sound systems of **ITU-R BS.1770-5 (11/2023) Annex 3**. The position of a channel sets its weight (Table 4):

| Position | Weight |
|---|---|
| Azimuth from 60° to 120°, and elevation below 30° | 1.41 (+1.5 dB) |
| All other positions | 1.00 |
| LFE channels | Not included |

The filter, the gates and the true peak do not change.

```cpp
// Straight from the decoder: decode_access_unit reports the assembled
// program's Table E2.5 layout, and push() takes its channels in that order.
const auto unit = decoder.decode_access_unit(access_unit);
iclforge::ac3::meta::LoudnessMeter meter{unit->sample_rate, unit->layout};
meter.push(views);

// The per-location weight on its own, if you need it: nullopt for LFE/LFE2,
// which Annex 3 drops from the sum rather than weighting zero.
const auto g = iclforge::ac3::meta::position_weight(iclforge::ac3::eac3::chanmap::Location::kLrs);  // 1.0 - M+135
```

Do not use the name of a channel to find its weight:

- The rear pair of 7.1 (`Lrs`/`Rrs`, M±135) does **not** have the surround weight.
- The height channels (`Vhl`, `Vhr`, `Lts`, `Rts`, `Vhc`, `Ts`) do not have it.
- The wide channels (`Lw`/`Rw`, M±060) *have* it, because the limit of 60° is included.

For a layout with only channels from Table 5.8, the two constructors give the same weights.

```cpp
// nullopt until at least one 400 ms block has passed the absolute gate:
// silence has no meaningful loudness, and inventing one would put a wrong
// dialnorm on the stream.
const auto lkfs = meter.integrated_lkfs();
const int dialnorm = lkfs ? iclforge::ac3::meta::dialnorm_from_lkfs(*lkfs) : 31;
```

The meter also gives the other values of EBU R 128, from the same signal:

```cpp
// Momentary (400 ms) and short-term (3 s) loudness: the same un-gated block
// power integrated_lkfs() gates internally, read directly instead. nullopt
// until the respective window has elapsed.
const auto momentary = meter.momentary_lkfs();
const auto short_term = meter.short_term_lkfs();

// EBU Tech 3342 §3.1 Loudness Range: the 95th minus 10th percentile of
// short-term loudness values, gated at -70 LUFS absolute and -20 LU relative
// to their own gated mean - a different relative gate to integrated
// loudness's -10 LU, and over a different (short-term) population.
const auto lra = meter.loudness_range();

// ITU-R BS.1770-4 Annex 2: the highest sample found in a 4x-oversampled
// reconstruction of every pushed channel, LFE included - true peak is about
// physical overload headroom, not perceived loudness, so it is the one
// measure here that does not drop the LFE channel or apply the surround
// weighting.
const auto true_peak = meter.true_peak_dbtp();
```

```cpp
// Heap-allocated: FrameEncoder carries several KB of MDCT scratch/history
// state (PREfast's C6262).
auto encoder = std::make_unique<iclforge::ac3::FrameEncoder>(iclforge::ac3::EncoderConfig{
    .bitrate_kbps = 448,
    .dialnorm = dialnorm,
    .acmod = kAcmod,
    .lfe = kLfe,
    // §7.7.1. A/52 fixes the wire format and the intent but never the
    // curve. The profiles are Dolby's, as TS 103 190-1 Table 162 prints them.
    .drc = iclforge::ac3::meta::profile(iclforge::ac3::meta::ProfileId::kFilmStandard),
    // §7.7.2, independent of drc: the two answer different questions, so a
    // stream may carry either, both or neither. Both levels are stated at
    // the output of an RF-mode decode, which normalises dialnorm and adds
    // 11 dB with each word, so a -20 dBFS dialogue target needs no make-up.
    .heavy = iclforge::ac3::meta::HeavyConfig{.dialogue_target_dbfs = -20.0,
                                    .peak_ceiling_dbfs = -0.5},
    // Tables 5.9 / 5.10. These always define the §7.8 downmix, whatever
    // acmod is, so the heavy-compression peak detector consults them too.
    .cmixlev = iclforge::ac3::meta::CentreMixLevel::kMinus4_5dB,
    .surmixlev = iclforge::ac3::meta::SurroundMixLevel::kMinus6dB,
});
```

Full program: [`examples/metadata.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/metadata.cpp).

**DRC profiles.** `meta::Profile` is the curve, and `meta::ProfileId` is its name. `meta::profile(id)` gives the curve for a name. The names are `kFilmStandard`, `kFilmLight`, `kMusicStandard`, `kMusicLight` and `kSpeech`.

**Accuracy.** `iclforge/ac3/meta/loudness.hpp` calculates the K-weighting filter, and does not use a table. Thus it also operates at 44.1 and 32 kHz. A tone of 1 kHz at −20 dBFS gives −19.99 LKFS, which agrees with the `ebur128` filter of FFmpeg to 0.01 LU.

**Downmix levels.** `iclforge/ac3/meta/mixing.hpp` has `CentreMixLevel` and `SurroundMixLevel` for AC-3, and `MixMetadata` for the `mixmdate` group of E-AC-3. If `MixMetadata` has no `lfemixlevcod`, the LFE is *not* in the downmix (§E2.3.1.10). This is different from code 31.

## Programme mixing (`mixmdate`, Table E1.2)

The five levels at the start of `MixMetadata` are for the downmix of *this* programme. The other fields tell a receiver how to mix it with a *second* programme. This can be an audio description, a commentary or a different language. §E2.3.1.17 calls this second stream the "external program". It is a separate stream or independent substream. Only an independent substream (`strmtyp == 0x0`) has these fields.

```cpp
iclforge::ac3::meta::MixMetadata mix;
// §E2.3.1.13: 0 is mute, 1..63 are -50 dB to +12 dB in 1 dB steps. An absent
// scale factor is 0 dB stated in one bit rather than seven.
mix.pgmscl = 45;                                   // -6 dB on this programme
mix.extpgmscl = 54;                                // +3 dB on the external one
// Table E2.6's mixing option 4: the flexible one, sized by mixdeflen.
mix.mixing.mixdef = iclforge::ac3::meta::MixDefinition::kExtended;
mix.mixing.external = iclforge::ac3::meta::ExternalScales{
    .premix = {.premixcmpscl = 0},                 // §E2.3.1.21's recommended value
    .left = 0, .centre = 6, .right = 0,            // Table E2.8 codes
    // std::nullopt is §E2.3.1.31's cleared flag: the external programme has
    // NO such channel, which is not a scale factor of 0 (that is -1 dB).
    .left_surround = std::nullopt,
};
// §E2.3.1.59-61: one 5-bit word per block, each independently optional.
mix.blkmixcfginfo = std::array<std::optional<int>, iclforge::ac3::kBlocksPerFrame>{3, {}, 7, {}, {}, 31};
config.mixing = mix;
```

`MixDefinition` has the four options of Table E2.6:

| Option | Contents |
|---|---|
| `kNone` | Nothing |
| `kPremix` | `premixcmpsel`, `drcsrc` and `premixcmpscl` (five bits) |
| `kReserved` | Twelve reserved bits, which the library does not change |
| `kExtended` | All the fields, with a length in `mixdeflen` |

`mixdeflen` is the length of the full element with its fill bits. The encoder measures the contents before it writes the length. The decoder uses the length to find the next field. Thus it can read a stream with a field that this library does not know.

`PanInfo` (§E2.3.1.53-58) is the position of a mono or 1+1 programme (`acmod < 0x2`). `panmean` is an angle in steps of 1.5 degrees, clockwise from the centre speaker. The values 0 to 239 are 0 to 358.5 degrees.

## Bit stream information (`iclforge/ac3/meta/bsi.hpp`)

These fields describe the programme, and do not change the samples. For example, they tell a receiver these things:

- The stream is a full main programme, or an audio description.
- A stereo pair is a Dolby Surround matrix, for a Pro Logic decoder.
- The mix engineer listened at this acoustic level.

The two codecs use the same structure, `BsiInfo`. In AC-3, the fields are in the bsi (§5.4.2). In E-AC-3, they are in the optional `infomdat` element (Table E1.2, §E2.3.1.62). The codec and the `acmod` set which fields the stream has. Thus you can set all of them, and the encoder writes the applicable ones:

```cpp
config.info.bsmod = iclforge::ac3::meta::BitstreamMode::kVisuallyImpaired;   // Table 5.7
config.info.dsurmod = iclforge::ac3::meta::SurroundMode::kDolbySurround;     // 2/0 only
config.info.audprod = iclforge::ac3::meta::AudioProduction{
    .mixlevel = 25,                                                // 80 + 25 = 105 dB SPL
    .roomtyp = iclforge::ac3::meta::RoomType::kLargeRoomXCurve,
    // Annex E's audprodie carries this third field; AC-3's stops at roomtyp
    // and puts adconvtyp in Annex D's xbsi2 instead.
    .adconvtyp = iclforge::ac3::meta::AdConverterType::kHdcd,
};
config.info.copyrightb = true;
config.info.timecod1 = iclforge::ac3::meta::TimeCodeCoarse{.hours = 17, .minutes = 43, .eight_seconds = 5};
config.info.timecod2 = iclforge::ac3::meta::TimeCodeFine{.seconds = 6, .frames = 21, .sixty_fourths = 39};
```

- The time code has two structures, because Table 5.13 permits a stream with only the coarse part.
- `langcod` is only a flag. In §5.4.2.12, its value is reserved and is always 0xFF. The language is now in the container, as an ISO 639-2 code.

### Annex D's alternate syntax (`bsid` 6)

Annex D uses the 28 bits of the two `timecod` fields for other data, because these fields were never used as planned (§D1). With `EncoderConfig::alternate_bsi`, the encoder writes `bsid` 6, and puts `xbsi1` and `xbsi2` in these bits:

```cpp
config.alternate_bsi = iclforge::ac3::meta::AlternateBsi{
    // xbsi1 (§D2.3.1.1-6): the same five quantities mixmdate carries, which is
    // why it reuses MixMetadata. Annex D has no LFE mix level and none of
    // mixmdate's programme-mixing depth, so nothing past the levels is read.
    .mix = iclforge::ac3::meta::MixMetadata{
        .dmixmod = iclforge::ac3::meta::DownmixMode::kLtRt,
        .ltrtcmixlev = iclforge::ac3::meta::MixLevel::kMinus1_5dB,
        .lorocmixlev = iclforge::ac3::meta::MixLevel::kMinus4_5dB,
        .ltrtsurmixlev = iclforge::ac3::meta::MixLevel::kMinus3dB,
        .lorosurmixlev = iclforge::ac3::meta::MixLevel::kMinus6dB,
    },
    // xbsi2 (§D2.3.1.7-12).
    .extended = iclforge::ac3::meta::ExtendedBsi{
        .dsurexmod = iclforge::ac3::meta::SurroundExMode::kSurroundEx,
        .dheadphonmod = iclforge::ac3::meta::HeadphoneMode::kDolbyHeadphone,
        .adconvtyp = iclforge::ac3::meta::AdConverterType::kHdcd,
    },
};
```

**The sequence of the levels.** Table D2.1 has the same five values as Table E1.2, but in a different sequence. The first has Lt/Rt and then Lo/Ro. The second has the centre and then the surround. The library uses the correct sequence for each.

**Errors.**

| Condition | Error |
|---|---|
| Annex D and a time code together, because they use the same bits | `FrameError::kInvalidBsi`, or `PlanError::kTimecodeNeedsBsid8` from `plan::validate` |
| A value that is too large for its field, for example a mixing level above 31 (§5.4.2.14) | `kInvalidBsi` |
| `dmixmod` with the reserved code `11`, in Annex D | `FrameError::kInvalidBsi` |
| `dmixmod` with the reserved code `11`, in `mixmdate` | `kInvalidMixLevel` |

**Reserved fields.** The encoder sets the reserved byte of `xbsi2` to zero (§D2.3.1.11), and the decoder reports the value that it read. `encinfo` is for the encoder (§D2.3.1.12).

**`dmixmod`.** Table D2.2 has three codes, and a reserved `11`. `mixmdate` in E-AC-3 uses the same table (§E2.2, and ETSI TS 102 366 V1.4.1, Table D.1.1 and clause E.1.2.0). No standard gives `11` a meaning.

- If a stream has it, the decoder reports `DownmixMode::kReserved`, and `meta::describe()` gives `"reserved"`.
- The two encoders refuse to write it (`meta::valid_downmix_mode()`), because a receiver can read it as "not indicated".

### On decode

`DecodedFrame` reports `bsid`, `cmixlev`, `surmixlev`, `info` and, for `bsid` 6, `alternate_bsi`. `DecodedSubstream` and `DecodedAccessUnit` report `mixing` and `info`. These are `std::nullopt` if the stream does not have them. A field that the layout does not have keeps its default. For example, a 3/2 frame has no `dsurmod`, and `info.dsurmod` is "not indicated".

## Delivery limits for QC

`iclforge/ac3/meta/qc.hpp` compares the measurements of a decoded stream with the loudness and true-peak limits of a named specification:

```cpp
const auto preset = iclforge::ac3::meta::qc_preset(iclforge::ac3::meta::QcPresetId::kEbuR128S2);
const auto verdict = iclforge::ac3::meta::evaluate_qc_gate(preset, meter.integrated_lkfs(),
                                                 meter.true_peak_dbtp());
if (!verdict.pass()) { /* ... */ }
```

`QcPresetId` has five specifications. The comment on `qc_preset()` gives the clause for each:

| `QcPresetId` | CLI name | Loudness | Max true peak | Source (version, date) |
|---|---|---|---|---|
| `kEbuR128S2` | `ebu-r128-s2` | −23.0 LUFS ±1.0 LU | −1.0 dBTP | EBU R 128 s2 v3 + EBU R 128 v5 (November 2023) |
| `kAtscA85` | `atsc-a85` | −24.0 LKFS ±2.0 dB | −2.0 dBTP | ATSC A/85:2026-07 §6 (8 July 2026) |
| `kAtscA85Streaming` | `atsc-a85-streaming` | −25.0 LKFS ±2.0 LU (the −23…−27 band) | −2.0 dBTP | ATSC A/85:2026-07 Annex L.5 (8 July 2026) |
| `kNetflix` | `netflix` | −27.0 LKFS ±2.0 LU | −2.0 dBTP | Netflix Sound Mix Specs v1.6 / Atmos Home Mix v2.3 |
| `kAppleMusicAtmos` | `apple-music-atmos` | ≤ −18.0 LKFS (ceiling) | −1.0 dBTP | Apple Immersive Audio Source Profile (BS.1770-4) |

- `QcPreset::loudness_limit` is the type of limit. Most specifications have a target with a tolerance (`QcLoudnessLimit::kBand`). Apple has only a maximum (`kCeiling`), and a quieter master is correct.
- `QcPreset::source` has the document, the version and the date, for your report.
- `QcVerdict::loudness_delta_lu` and `true_peak_margin_dbtp` give the distance from the limits. `pass()` is true if the two are correct.

`forge qc` uses this API on an encoded file. [`examples/qc_report.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/qc_report.cpp) uses only the library. It encodes with an incorrect dialnorm, decodes, measures, and shows the difference and the results.

---

See also: [Encoding AC-3](encoding-ac3.md) and [Encoding E-AC-3](encoding-eac3.md), which use `dialnorm`, `drc`, `heavy` and the mix levels.
