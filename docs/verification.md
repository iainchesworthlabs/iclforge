# Validation

This page tells you how we test the output, and where the tests have limits.

The codecs do not have the same references. AC-3 and E-AC-3 have the decoder of FFmpeg and the encoder of Dolby. AC-4 has the encoder of Dolby, but no reference decoder. FFmpeg does not decode AC-4, and the decoder of Dolby gave no audio when we tried it.

The sections before [AC-4](#ac-4) are about AC-3 and E-AC-3, if they do not tell you differently. For the CI stage of each check, refer to [Where each check runs](#where-each-check-runs).

## Six independent checks

The strongest check is first:

| Check | What it finds |
|---|---|
| 1. The decoder of this project | Errors that only one of the encoder and the decoder has |
| 2. FFmpeg | Streams that a different decoder refuses or decodes differently |
| 3. Python versions of the calculations | Errors when we copied the standard into C++ |
| 4. The tools of Dolby | Differences in the syntax and the object data |
| 5. Fuzz tests | Crashes, and errors with unusual input |
| 6. The mirror check | Differences between the model of the encoder and that of the decoder |

**1. The decoder of this project.** It is a full decoder, and uses the same core as the encoder. Its PCM agrees with FFmpeg to the precision of `float`. The largest difference is 7.9e-6 (about −102 dBFS) for AC-3, and 1.4e-5 for E-AC-3. It also reads streams from the encoders of FFmpeg and Dolby, and from commercial encoders ([Third-party bitstreams](#third-party-bitstreams)).

**2. FFmpeg.** The CI checks decode our streams with `-err_detect crccheck+bitstream+buffer+explode`, and with `-xerror` where the script reads the exit status. FFmpeg then stops at a CRC error, a bitstream error or a buffer problem. The gold-reference check runs for each pull request, and the others run at night. For AC-4, FFmpeg examines only the frames.

**3. Python versions.** `tools/` has a second version of some calculations, from the text of the standard. These are the bit allocation (§7.2.2), the DRC tables (7.29 and 7.30) and the MDCT. This check is weaker than a decoder. But it finds errors that the encoder and the decoder have in common.

**4. The tools of Dolby.** We compared each field of our output with the Reference Player and the Dolby Media Encoder. This found four errors, which we corrected:

- the position of the EMDF container
- the value of `codecdatae`
- the LFE in a programme with only dynamic objects
- the order of the metadata flags.

The repository also has three Atmos streams from the Dolby Encoding Engine (DEE), in `testdata/object-fixture/`:

| File | Contents | What it tests |
|---|---|---|
| `dee_joc_514.ec3` | A 5.1.4 bed with a different tone in each channel | The decoder for the object data of a different encoder, and the order of the channels (TS 103 420 §5.6.1.1.4) |
| `dee_joc_714.ec3` | A 7.1.4 bed, one channel at a time | The order of twelve channels |
| `dee_joc_916.ec3` | A 9.1.6 bed, one channel at a time | The order of sixteen channels, which is not the order of the input |

`libs/ac3/tests/oba/test_dee_joc_fixture.cpp` uses them, and `tools/generators/gen_object_fixture.py` makes them on a computer with DEE. The files have two limits:

- They have no dynamic objects, because DEE refuses an ADM master from this project. Our own encoder and decoder test the size, the zones and the channel lock.
- We have no permission to distribute commercial Atmos discs, and we do not use them here.

**5. Fuzz tests.** There are 32 libFuzzer programs for the decoders and parsers, with ASan and UBSan ([Threat model](threat-model.md#memory-safety-posture)):

- Three of them compare our PCM with that of FFmpeg, for AC-3, E-AC-3 and TrueHD. For TrueHD, the samples must be equal.
- The object data, the signatures, the ADM reader and the OSC messages have their own programs. The input is thus not stopped by the CRC of the frame.
- For AC-3, E-AC-3 and TrueHD, the program corrects the checksums after it changes the data. It keeps one change in four without a correction, to test the refusal also. AC-4 does not need this, because its decoder does not refuse a frame with an incorrect CRC.
- The TrueHD comparison found three differences from FFmpeg. One was our error, and is corrected (`libs/truehd/ERRATA.md` entry 42). Questions 40 to 42 there tell you about the others.

`Fuzz Regress`, `Fuzz Short`, `Fuzz Differential` and `Fuzz Nightly` run them in CI ([`tools/fuzz/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/fuzz/README.md)).

The encoders also have a search. It uses random settings with difficult PCM, for example sudden changes, clipping and dense harmonics:

| Script | Codec | Check |
|---|---|---|
| `tools/ci/fuzz_encoder_space.py` | AC-3 | The two decoders |
| `tools/ci/fuzz_eac3_encoder_space.py` | E-AC-3, with all the tools, layouts and objects | The decoders that can read each stream |
| `tools/ci/fuzz_ac4_encoder_space.py` | AC-4 | Three traces of the syntax, the frames in FFmpeg, and our decoder ([The encoder](#the-encoder)) |

Each search runs for 120 seconds in FFmpeg Validate, and for 900 seconds in `Encoder Space Nightly`. It is the only check here that changes the *input audio*. It found an encoder error that no other check found.

**6. The mirror check** (`iclforge::ac3::verify`, optional). The encoder has a model of the decoder: the exponents, the bit allocation, the delta corrections, the AHT gains and the coordinates. `MirrorEncoder` (AC-3) and `Eac3MirrorEncoder` (E-AC-3) decode each frame immediately and compare the two models for each block.

- It finds a difference that you do not hear and that the SNR does not show. It also tells you the correct block.
- It cannot find an error in code that the two sides use together, for example `compute_bit_allocation`. Only checks 2 to 4 find that.
- Use it with `forge eac3-encode … verify`. `tools/ci/run_codec_matrix.sh` runs it at night.
- AC-4 has no mirror. Its three syntax traces have the same function ([The encoder](#the-encoder)).

For the commands and the CI jobs, refer to [Oracles](https://github.com/iainchesworthlabs/iclforge/blob/main/CONTRIBUTING.md#oracles).

## Where each check runs

CI has three stages ([CI for many agents](ci-agentic.md)):

1. **The pull request:** a build with GCC on Linux, all the `ctest` tests, and the gold-reference check. The merge queue adds Windows, the Qt GUI, and for a change in `src/` the [performance and memory comparisons](performance-trend.md).
2. **After a merge:** the other compilers, operating systems and architectures.
3. **At night:** the sanitizers, the coverage and FFmpeg Validate.

The fuzz tests and the other scheduled workflows are separate.

| Check | Codecs | When |
|---|---|---|
| `ctest`: the Catch2 tests, the example programs and the Qt Quick tests. A test that needs a local stream or `ICLFORGE_CONTENT_SIGNATURE_SAMPLE` does not run without it | AC-3, E-AC-3, AC-4, TrueHD | All the stages |
| The tests of the scripts in `tools/checks` and `tools/ci` | All | Pull request |
| The gold-reference check, `tools/checks/verify_gold_reference.sh`: our decode compared with FFmpeg, with a limit for each channel. Also the hashes of 19 streams, and TrueHD bit for bit | AC-3, E-AC-3, TrueHD | Pull request (Linux GCC), merge queue (Windows), after a merge (a maximum of six builds), at night (nine) |
| FFmpeg Validate: the codec matrix, `quality_race.py ci`, the encoder searches, the AC-4 scores and the TrueHD checks | All | At night, or with the `ci:deep` label or `gh workflow run ci.yml` |
| The AC-4 gains in the engine of Hearth (`gain_ac4_decode.py --engine`) | AC-4 | After a merge, at night |
| ASan and UBSan with the codec matrix, and TSan | All | At night |
| `Fuzz Regress` | All | Each push to `main`. Also each pull request, if `PAUSE_NONESSENTIAL_CI` is not `true` |
| `Fuzz Short`, and `Fuzz Differential` (only AC-3 and E-AC-3) | All | Each push to `main` |
| `Fuzz Nightly`, `Fuzz ADM Nightly`, `Encoder Space Nightly` | All | Each day |
| `Interop`: eight FATE streams | AC-3, E-AC-3 | Each day, and for a pull request that changes the decoder |
| `tools/checks/ac4_syntax_differential.py`: 3,000 changed DEE frames and 800 TOCs | AC-4 | Each day, in the SonarCloud workflow. It cannot stop a merge |
| `tools/checks/check_install_consumer.sh`, and the ABI check (only advice at this time) | All | At night |
| DEE, MediaInfo, librempeg, the Reference Player, `check_ac4_encode_readers.py`, `race_ac4_presentations.py`, `check_ac4_kit_streams.py`, `check_dolby_spott_streams.py`, `score_truehd_decode.py`, and tests by ear | Mostly AC-4 | By hand, on one computer. The licence of DEE ends on 2026-11-06 |
| The tools of the Dolby Online Delivery Kit, `check_dolby_*.py` ([below](#dolbys-online-delivery-kit-tools)) | AC-3, E-AC-3 and AC-4 containers | By hand |

`PAUSE_NONESSENTIAL_CI` is a temporary variable of the repository. While it is `true`, pull requests do not run `Fuzz Regress`, OSV Scanner and Zizmor. It does not change the runs on `main`.

After a failure on `main` or at night, [Main health](ci-agentic.md#after-the-merge) runs a known unstable test again, or opens the `main-red` issue. For the data of the trend pages, refer to [Where the data lives](quality-trend.md#where-the-data-lives).

## Quality

`tools/ci/quality_race.py` encodes the same stereo audio with ICL Forge and with FFmpeg, at the same bit rate. FFmpeg decodes the two streams, and the script compares each one with the source:

| Bit rate | ICL Forge | FFmpeg | Difference |
|---|---|---|---|
| 192 kbit/s | 41.23 dB | 40.98 dB | +0.25 |
| 256 kbit/s | 44.00 dB | 42.85 dB | +1.15 |
| 320 kbit/s | 45.09 dB | 44.15 dB | +0.94 |
| 448 kbit/s | 51.05 dB | 47.60 dB | +3.46 |

We measured this on 2026-08-09 with FFmpeg 8.0.1 (`python tools/ci/quality_race.py ac3`). No CI run repeats it. [Tool comparison trend](tool-comparison-trend.md) has a similar series, with the encoders of FFmpeg and Dolby.

**What the numbers mean.** A higher SNR tells you that the signal is nearer to the source, and not that it sounds better. No listening test with people was done. The script and the pages [Tool comparison trend](tool-comparison-trend.md) and [Landscape](landscape.md) also give the MOS-LQO of [ViSQOL](https://github.com/google/visqol), which predicts the opinion of a listener. On your computer, `visqol-python` is optional. Without it, the column shows `-`.

**The test audio** is in `testdata/audio/`, with hashes (`tools/checks/check_corpus.py`). Two files are synthetic, and two are recordings of speech and music of 30 seconds (CC0). The synthetic files have constant noise in the top octave, which real audio does not have. Thus, do not use them to set the bandwidth of an encoder. Refer to [tools/generators/README.md](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/generators/README.md).

**The series:**

- [Quality trend](quality-trend.md) shows how well our decoder agrees with FFmpeg for each channel. It also has the [AC-4 decode quality](quality-trend.md#ac-4-decode-quality).
- [Object quality trend](object-quality-trend.md) shows a scene with five objects each night, with our encoder and decoder. AC-4 objects have no series.

### One floor per channel, not one per file

Each SNR limit is for one channel, because the channels of a file are very different. For example, this is the comparison of our decoder and FFmpeg on `ac3-51-448/dee.ac3`, from the encoder of Dolby:

| L | R | C | LFE | Ls | Rs |
|---|---|---|---|---|---|
| 57.5 dB | 63.8 dB | 58.1 dB | 82.2 dB | 22.8 dB | 22.7 dB |

The low values of Ls and Rs are correct. The standard permits any random values for the bins without bits (§7.3.4), and thus two correct decoders are different there. In this file, 59.7% of the bins of the coupling channel have no bits. The same dither goes to each coupled channel, and it has the largest effect in the channels with the lowest level (`forge decode … bap-census=`).

One limit for the full file must be below 22.7 dB. Then the centre channel can become 36 dB worse without a failure. With a limit for each channel, the check finds a change of 1 dB.

`tools/checks/derive_channel_floors.py` calculates each limit as `floor(min_observed − 1.0)`. `min_observed` is the lowest value of the channel in all the CI builds and all the recorded commits. The 1.0 dB is for the usual variation, which is less than 0.5 dB in 495 of 520 series. If a new platform is below a limit, examine it before you change the limit. `tools/checks/test_compare_wav.py` makes sure that there is a limit for each channel.

### Why arm64 and x86-64 disagree

On channels with a high SNR, the arm64 builds are about 6.02 dB below the x86-64 builds.

**The cause is the architecture, and not the operating system or the compiler.** `macos-llvm` (arm64) agrees with the other arm64 builds, and `macos-llvm-x64` agrees with the x86-64 builds.

**The difference is one bit of the arithmetic, and not an error of the codec.** An error in an exponent gives the same difference at each level. Here, the difference is only in channels where almost nothing else is different:

| SNR of the channel on x86-64 | Difference on arm64 |
|---|---|
| 18.3 to 66.7 dB (32 pairs) | **0.00 to 0.11 dB** |
| 67.8 to 88.3 dB (20 pairs) | **5.85 to 6.05 dB** |

**The encoder gives the same bytes on the two architectures.** The hashes of the streams are the same for `aarch64-neon` and `x86_64-sse2`. Thus the difference is in the decoder.

- In our own gold-reference streams, all the channels show the difference, because they have no dither (`dither=off`, `nodither`).
- In the streams of other encoders, only the LFE shows it, because the dither hides it in the other channels.

The limits above include this difference, because `min_observed` is the lowest value of all the builds. We do not know why arm64 is the one that is less near to FFmpeg. The encoder, FFmpeg, contraction and the mathematics library are not the cause. The remaining possible cause is the decoder on real arm64 hardware.

`tools/ci/append_quality_history.py` also compares each channel with its own mean value.

### What would make these numbers excellent

The dither is a part of the measurement. The surround channels have about 22 dB because §7.3.4 permits different values, and not because a decoder is incorrect. A comparison without the bins that have no bits can remove this effect. The decoder already records the `bap` values (`DecoderConfig::trace`, `iclforge/ac3/verify/trace_export.hpp`).

This needs a comparison in the MDCT domain, with the correct blocks and coupling. It also makes a new scale, and thus it must be an additional series.

The other open item is the cause of the arm64 difference above. These two are limits of the measurement, and not errors of the codec.

## Performance and reference modes

The forward MDCT (§8.2.3.2) and the inverse transform (§7.9.4) each have two versions:

- The **reference** version is the formula of the standard.
- The **fast** version uses an FFT, and is the default.

The tests compare the two:

| Comparison | Result |
|---|---|
| Forward transform, largest relative error | 1.3e-13 |
| Inverse transform, largest relative error | 7.8e-14 |
| `dft512` | 1.7e-15 |
| Full encode | 331 dB |
| Full decode, 180 seconds: AC-3 | 232.1 dB |
| Full decode: E-AC-3 with all the Annex E tools | 208.2 dB |
| Full decode: E-AC-3 with enhanced coupling | 217.9 dB |

The FFT is radix-4, with a radix-2 step at the end where it is necessary. It has code for the three sizes of the codec (64, 128 and 512). It is 1.6 to 1.75 times as fast as the general radix-2 version before it.

CI tests the two versions. The `linux-gcc` build runs `tools/checks/verify_gold_reference.sh` a second time with `TRANSFORM_MODE=reference`, and `tools/ci/run_codec_matrix.sh` has tests with `fast-mdct=off` and `fast-imdct=off`.

**In `forge`:**

| Option | Function |
|---|---|
| `mode=performance` | The fast versions (default) |
| `mode=reference` | The formulas of the standard. Use it to make test files, to compare samples with a different decoder, or to find an error in a transform |
| `fast-mdct=off`, `fast-imdct=off` | Only one of the two transforms |

Refer to [Options & grammars](forge/cli/metadata-options.md#command-specific-notes).

**In the library,** use `EncoderConfig::fast_mdct` or `eac3::FrameConfig::fast_mdct` for the forward transform, and `DecoderConfig::fast_imdct` for the inverse. The fast version in the encoder also includes the inverse transform of enhanced coupling. The encoded bytes were the same with the two versions, on all our test audio.

**`joc-domain=qmf|mdct` is not a part of `mode=`.** Its two values give different results, about 5 dB apart. The default is the domain of TS 103 420 §6.6.6 ([Atmos & JOC](concepts/atmos-joc.md#which-domain-the-matrix-lives-in)). With `joc-domain=mdct`, the decoder also uses the forward transform, for the bed:

- `DecoderConfig::fast_mdct` selects its version, and the default is the fast one.
- The two versions agree to 321 to 325 dB (`libs/ac3/tests/oba/test_atmos.cpp`).
- The fast version is 11 times as fast (238 and 2628 microseconds for a block), and saves about 2.4 ms for each frame.

## Test suite

Each project has a Catch2 test program (`iclforge-<project>-tests`), and `iclforge-perf` measures the speed. Each example program is also a `ctest` test.

- The Qt Quick tests have one entry for each `tst_*.qml` file: `apps/forge/gui/tests/qml/`, `apps/hearth/ui/tests/qml/` and `apps/crucible/ui/tests/qml/`. They need a build with the application.
- `iclforge-audio-tests` includes the tests of the audio system of your build (`libs/audio/tests/backend/<backend>/`), without a device. With ALSA, `libs/audio/tests/test_alsa_null_backend.cpp` also uses software devices.

```bash
ctest --preset test-windows-msvc-debug
```

`examples/CMakeLists.txt` adds the example programs. The examples for ADM need `ICLFORGE_BUILD_ADM`, and those for C need `ICLFORGE_BUILD_CAPI`. An example that writes a file uses a different name in each run. Thus two runs at the same time do not change the files of the other.

## Third-party bitstreams

**There are no free conformance bitstreams for AC-3 or E-AC-3.** ATSC and ETSI publish only the documents. The verification streams of Dolby come with a licence for its professional tools. As a replacement, we use streams from other encoders. They have no official decode for a comparison.

| Group | Contents | In CI |
|---|---|---|
| **Committed** | `testdata/external-baseline/`: 14 streams from DEE 6.5.4 and FFmpeg 8.0.1, with their scores (`manifest.json`). It also has a stream with transient pre-noise processing, and 16 AC-4 streams (`ac4-manifest.json`) | Six of the 14 are in the gold-reference check. The [tool comparison trend](tool-comparison-trend.md) uses all of them |
| **Downloaded** | `tools/checks/verify_fate_interop.py`: eight streams from the FATE archive of FFmpeg, with their SHA-256. They are parts of commercial films, and thus we do not commit them | In `Interop`, each night and for changes to the decoder |
| **Local** | `tools/generators/gen_dee_gold.py`: 1,086 streams of DEE | No |

**The downloaded streams** have settings that our encoder and that of FFmpeg do not use. Examples are spectral extension at 128 and 256 kbit/s, 1536 kbit/s, a 3/1 mode, and an AC-3 core with an extension. If the archive is not available, a pull request gives a warning, and the nightly run fails.

**The local streams** have all the layouts and bit rates of DEE for AC-3, E-AC-3, JOC and TrueHD, and all its metadata options:

- Our decoder reads all the AC-3 and E-AC-3 streams. FFmpeg gives errors in 67 of the E-AC-3 streams.
- DEE uses coupling, spectral extension and AHT, and never enhanced coupling.
- At 48 kHz, the TrueHD streams have the samples of the source, but for one LSB at −1 dBFS. At 96 kHz, they agree up to 24 kHz, and are 14 dB lower at 30 to 40 kHz.

**These streams found five errors in our decoder** that our own encoder could not show:

- the three AHT flags
- `cplfgaincod` and `cplfsnroffst`
- the default band tables
- the `first*` values of the coordinates
- the reset of the coupling.

All five are corrected.

**An AC-3 core with an E-AC-3 extension.** Each unit of `the_great_wall_7.1.eac3` is an AC-3 frame and then an E-AC-3 *dependent* substream with two more channels. A/52 §E2.3.1.2 permits this. The library reads it:

- `iclforge::ac3::io::scan()` gives `kAc3CoreEac3Extension`, and `iclforge::ac3::has_eac3_extension_substreams()` finds it.
- `Eac3Decoder` decodes the core and adds the channels (§E3.8.2). The lowest channel agrees with FFmpeg to 41.69 dB.
- `forge mp4`, `fmp4` and `ts` write it. The `dec3` box has the `bsid` of the core (ETSI TS 102 366 F.6.2.5). FFmpeg 8.0.1 opens the files as 7.1, and `forge demux` returns the same bytes.
- FFmpeg does not read `chan_loc`, and thus only our test compares it with Table F.6.1.
- Matroska has no codec ID for it, and refuses it.

**The channel order of 2/1 and 3/1.** `wav_channel_order` puts each channel in its WAV position. The one surround channel is `SPEAKER_BACK_CENTER`, as in FFmpeg. With `millers_crossing_4.0.ac3`, the left channel agrees with FFmpeg to 48.93 dB. The surround channel is almost silent, and its largest difference is −55.31 dBFS (the limit is −46.0 dBFS).

**Karaoke (Annex C).** No other encoder writes a karaoke stream. The tests are:

- Each coefficient of Tables C.2.2 and C.2.3, in each mode, with an impulse and with a coded stream.
- The reference decoder of Dolby, which plays karaoke for AC-3 and also for E-AC-3. `tools/checks/verify_karaoke_oracle.py` compares the ratios of the channels. It runs only on a computer with the player, and `libs/ac3/tests/decoder/test_eac3_karaoke.cpp` contains the results.
- The table of parts and speakers in the Karaoke page of the Forge GUI, with a tone in each part.

**The four modes without a short name.** We compared our decode with FFmpeg at 192 kbit/s, with a tone in each channel:

| Mode | Lowest and highest channel |
|---|---|
| 3/0 | 98.7 to 101.1 dB |
| 2/1 | 98.7 to 101.1 dB |
| 3/1 | 86.6 to 94.8 dB |
| 2/2 | 86.6 to 94.8 dB |
| 3/0 with LFE | 97.5 to 140.4 dB |

FFmpeg and `decode` write the same channel masks, but not for 2/2. There, `decode` uses the back pair (`0x33`), and FFmpeg the side pair.

**Two differences stay:**

- **FFmpeg cannot decode the first frame of the stereo E-AC-3 stream of DEE** (`exponent 25 is out-of-range`). It repeats a block as a replacement. Compared with the source, FFmpeg has 14.30 dB, and `forge` has 33.72 dB. Thus we compare this stream with the source, and not with FFmpeg. `manifest.json` has 33.32 dB, because that script ignores the first 0.2 seconds.
- **The object data of `the_great_wall_7.1.eac3` does not decode.** `iclforge::objects::oba::parse_payload` refuses some of its values. Thus the check uses only the eight audio channels.

## Where the oracles don't reach

FFmpeg refuses each substream with a `substreamid` other than 0. Thus it cannot read 7.1.4 or a second programme. Our decoder reads all the streams, but then we compare our encoder only with our decoder.

| Stream | FFmpeg | Our decoder |
|---|---|---|
| AC-3, each mode | Yes | Yes |
| E-AC-3 up to 5.1.4, without Annex E tools | Yes | Yes |
| E-AC-3 7.1.4 (two dependents) | No | Yes |
| E-AC-3 with coupling, spectral extension or AHT | Yes (98 dB or more, and 62 to 89 dB for AHT) | Yes |
| E-AC-3 7.1.4 with Annex E tools | No | Yes |
| E-AC-3 with enhanced coupling (`ecpl`) | No | Yes |
| E-AC-3 with transient pre-noise processing (`tpn`) | Yes, but without the correction | Yes |
| E-AC-3 at 24, 22.05 and 16 kHz (`fscod2`) | Only the header | Yes |
| E-AC-3 substream of type 2 (`strmtyp` 2) | Yes | Yes |
| E-AC-3 with a second *independent* substream | No, and also not the first programme | Yes |
| E-AC-3 with JOC objects (Atmos) | Only the 5.1 bed | Yes, with the objects |
| TrueHD and MLP, 1 to 6 channels, from the encoders of FFmpeg | Yes | Yes |
| TrueHD with an IIR filter, LSB bypass, noise, a negative output shift, a different `ch_assign` or the block data check | Yes, on streams that we made | Yes ([TrueHD and MLP](#truehd-and-mlp)) |
| TrueHD with 16 channels (restart sync `0x31EC`) | No | Yes, on streams that we made |
| TrueHD 7.1 from our encoder | Yes | Yes |
| A TrueHD MAT burst | No | Yes, it returns the same units |
| The objects of TrueHD Atmos, and the evolution frame | No | Yes, provisional |

**AC-4** is not in the table, because FFmpeg has no AC-4 decoder ([AC-4](#ac-4)).

**The TrueHD containers.** `tools/checks/verify_truehd_containers.py` compares them with FFmpeg in the two directions, bit for bit. This includes `.m2ts` files with an AC-3 core. FFmpeg is the only reference, and cannot read MAT. One receiver played MAT, and no disc player read the files ([`libs/containers/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/containers/ERRATA.md)).

**The AC-4 content signature.** OpenSSL examines the certificates, the chain and the ECDSA signature, and refuses a change of one bit (`tools/checks/check_content_signature_openssl.py`). We use a signature from `forge` and one sample, which is not in the repository (`ICLFORGE_CONTENT_SIGNATURE_SAMPLE`). The library tests examine the other rules of CS spec v2.5 and v2.6. These limits stay:

- We do not know if a verifier of Dolby accepts our signature ([open questions](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/ac4/ERRATA.md)).
- FFmpeg reads the signature as five more packets. Thus we compare our own decode of the two streams.
- TrueHD has no content signature here. The tag for its evolution frame is our own method, and a Python version tests it ([Object signing](concepts/object-signing.md#sibling-truehd-evolution)).

**A substream of type 2** (§E2.3.1.1) has different fields. FFmpeg 8.0.1 decodes our stream to the same samples as type 0, to 2e-6. `tools/references/eac3_parse.py` also reads it. The conversion to and from AC-3 is not available.

**The frames of streams that FFmpeg cannot decode.** [`tools/ci/fuzz_eac3_encoder_space.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/ci/fuzz_eac3_encoder_space.py) finds the correct row of the table for each stream. Then it examines the positions of the frames with its own code, and with `ffprobe` where this is possible. `ffprobe` is not correct for two dependents: it found 19 units where there are 18. With `--check-oracles`, the script tests this table with your FFmpeg.

**7.1.4 has no external reference.** Only our decoder and the mirror check examine it:

```
$ forge eac3-sine out.ec3 1 384 1000 50 714
$ ffmpeg -v error -i out.ec3 -f null -
[dec:eac3] Error submitting packet to decoder: Error number -84085770 occurred
$ forge decode out.ec3 out.wav
decoded 32 E-AC-3 access units (3 substreams each) -> out.wav
  12 channels, 48000 Hz: L R C LFE Lrs Rrs Ls Rs Vhl Vhr Lts Rts
```

The stream has fourteen coded channels, and twelve are played. The Ls and Rs of the dependent replace those of the bed (§E3.8.2).

**A stream with two programmes has no external reference for the full stream.** FFmpeg gets the two programmes in one packet, and refuses it. This is the result with FFmpeg 8.0.1 for a 5.1 programme and a mono commentary:

```
$ forge eac3-encode main51.wav two.ec3 448 none 51 off       programme2=commentary.wav programme2-layout=mono programme2-bitrate=96
$ ffmpeg -v error -f eac3 -i two.ec3 -f null -
[dec:eac3] Error submitting packet to decoder: Error number -84085770 occurred
    Last message repeated 124 times
[dec:eac3] Decode error rate 1 exceeds maximum 0.666667
```

FFmpeg can decode each programme after you separate them with `iclforge::ac3::split_access_units(stream, programme)`. `forge mkv` writes the first programme, and `forge mp4 programme=N` writes one of them. `tools/ci/run_codec_matrix.sh` decodes these files with FFmpeg. An MP4 with all the programmes gets a different check: `forge demux` must return the same bytes.

**Enhanced coupling has no external reference decoder.** FFmpeg has no code for its syntax, and does not even refuse these streams correctly. The CI check in `tools/ci/quality_race.py` uses our decoder (`decode_scores_ours`). Thus it cannot find an error that the encoder and the decoder have in common.

A comparison with a different encoder found such an error in December 2026. [FFmpeg ticket 10958](https://trac.ffmpeg.org/ticket/10958) gives two stereo streams of one song from a Dolby encoder. The stream at 88 kbit/s uses enhanced coupling. The stream at 96 kbit/s uses standard coupling, and FFmpeg decodes it.

- **The error.** In the coupled band, our decoder was 6 dB too quiet and our encoder was 6 dB too loud. A round trip did not show this.
- **After the correction.** The two streams agree to 0.33 dB from 1.3 to 9 kHz. For the stream at 96 kbit/s, our decoder agrees with FFmpeg to 0.04 dB in the coupled band.

We cannot distribute the song, so CI does not do this comparison again. `libs/ac3/tests/encoder/test_enhanced_coupling.cpp` compares the level with the formula of the standard, and `testdata/bitalloc_goldens.hpp` has the bit allocation for a coupling channel that starts at bin 13.

**Transient pre-noise processing has a partial reference.** FFmpeg decodes these streams without the correction, and agrees with our decoder to 37 to 40 dB below 4 kHz. The Reference Player of Dolby applies the correction, and agrees to about 70 dB. This comparison found an error in the position of the correction, which is now correct (`iclforge/ac3/decoder/transient_prenoise.hpp`). The gold-reference check has five seconds of the DEE stream. `libs/ac3/tests/decoder/test_eac3_transient_prenoise.cpp` tests the positions.

**The mirror check helps with these two tools.** The code that writes and the code that reads are separate, and thus it finds an error in one of them. It cannot find an error that they have in common. `tools/ci/run_codec_matrix.sh` runs it for the two tools.

**The audio at the `fscod2` rates has no external reference.** `ffprobe` reads the headers and the frames correctly at the three rates. But FFmpeg does not decode the audio ("Not yet implemented"), and the Reference Player finds no valid frames. Our tests are the encoder with the decoder, the mirror check (`libs/ac3/tests/verify/test_eac3_selfcheck.cpp`), and the Python parser `tools/references/eac3_parse.py`.

**The decode of objects has no external reference.** FFmpeg plays only the bed. The decoder of Dolby needs a key that this project does not have ([Atmos & JOC](concepts/atmos-joc.md#two-limitations)). [Object quality trend](object-quality-trend.md) measures five objects each night, but it cannot find an error that the encoder and the decoder have in common. AC-4 objects have the same problem ([The decoder's objects](#the-decoders-objects)).

**Containers and manifests:**

- FFmpeg 8.0.1 decodes the fragmented MP4 output with its strict options. It also reads the HLS and DASH manifests with the correct number of units, for a live session also.
- `tools/checks/verify_dash_schema.py` compares five manifests with the schema of ISO/IEC 23009-1, and one incorrect manifest, which it must refuse. All were correct on 2026-10-10, with .NET and with `xmllint`.
- **No player examined the Atmos data** in the DASH descriptors (`EC3_ExtensionType`, `EC3_ExtensionComplexityIndex`) and in the HLS `CHANNELS="<N>/JOC"`. FFmpeg ignores them. `libs/ac3/tests/test_fmp4.cpp` compares them with TS 103 420 D.2 and TS 102 366 I.1.2.1.
- `iclforge::containers::mp4::FragmentWriter` writes the same bytes as `fragment`, but for three durations that a live session does not know. `iclforge::containers::mpegts::Writer` writes the same bytes as `mux`.

**`compr` in E-AC-3 has no external reference,** because FFmpeg reads past it. The tests examine it bit by bit ([libs/ac3/tests/meta/test_drc.cpp](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/ac3/tests/meta/test_drc.cpp), [tools/references/eac3_parse.py](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/references/eac3_parse.py)).

### IMF IAB Track Files

Three readers examine the output of `write_mxf_iab()`:

- our own reader, written separately from ST 377-1 (`libs/iab/tests/test_mxf_writer.cpp`)
- the MXF reader of FFmpeg, which reads the structure but not the audio
- **Netflix Photon**, a free IMF validator. It is the only tool that we found with the rules of ST 2067-201 and ST 2067-2.

Photon found two errors, which are corrected (`libs/iab/ERRATA.md`): the material type in the Package UID, and the text format of `RFC5646SpokenLanguage`. Now, `IMPAnalyzer` and `IMFTrackFileReader` give no error. Without the optional MCA labels, Photon gives a warning, which is correct. `IMFTrackFileCPLBuilder` makes a playlist with the correct frame rate, number of frames and ID.

For these checks, we used Photon 5.1.0-rc.3, and compiled it from its source.

```
java -cp "<photon>/build/libs/*" com.netflix.imflibrary.app.IMPAnalyzer track.mxf
java -cp "<photon>/build/libs/*" com.netflix.imflibrary.app.IMFTrackFileReader track.mxf <empty working dir>
```

### IMF packages

Three references examined the output of `write_imf_package()` and `forge imf-package` on 2026-12-31:

- **The XML schemas of SMPTE** for the CPL, the PKL and the Asset Map, with `xmllint`. All the documents were correct.
- **Netflix Photon 5.0.1**, as Netflix supplies it. `IMPAnalyzer` found no error in a package of `forge imf-package`. It gave three warnings about optional MCA labels.
- **`regxmllib` 1.2.0.** For the same file, its RegXML fragment and ours are the same. `libs/iab/tests/test_imf_package.cpp` has this fragment.

**The edition of ST 2067-201.** Photon 5.0.1 knows only the 2021 edition. It gives errors for the Channel SubDescriptors and the IAB Maximum Object Count of the 2026 edition. The library writes these items by default. `forge imf-package` does not write them.

**What nobody examined.** No commercial IMF tool read a package. We had no real package with pictures, and thus the test of `base_cpl` used a composition that we made. Photon then found errors only in the descriptor of the pictures in that composition.

```
java -cp "<photon jars>/*" com.netflix.imflibrary.app.IMPAnalyzer <package directory>
```

## Dolby's Online Delivery Kit tools

Dolby has free kits for the online delivery of Dolby Digital Plus and AC-4 on ott.dolby.com. The AC-4 kit (1.5) has two programs that read our files:

| Program | Function |
|---|---|
| `streamdemuxer` (1.0.0.5519896, 14 September 2020) | Gets the audio from MP4, fragmented MP4, DASH, HLS and MPEG-2 TS. Has an option for keys (`--decryption-keys <kid>:<key>`) |
| `mp4drop` | Shows the boxes of an MP4 file as XML |

They do not decode audio. But they are from the owner of the format, and thus are the best external readers for our containers.

The programs are optional. Nothing from the kit is in the repository, and CI does not download it. We did not read its full licence, and the owner of the project must decide if CI can use it. Without the programs, a check stops with status 77.

```
python3 tools/checks/dolby_odk.py fetch dolby-odk-tools
export ICLFORGE_DOLBY_ODK_TOOLS=$PWD/dolby-odk-tools
python3 tools/checks/check_dolby_mp4_boxes.py --cli build/bin/forge
python3 tools/checks/check_dolby_demux_roundtrip.py --cli build/bin/forge
python3 tools/checks/check_dolby_cenc.py --cli build/bin/forge
```

Only `fetch` uses the network. It gets the two programs (1.3 MB) from the kit of 1.1 GB, and compares their SHA-256. `dolby-odk-tools/` is in `.gitignore`. The first two checks also accept MP4 files from the kit (`--samples DIR` or `ICLFORGE_DOLBY_ODK_SAMPLES`). The scripts run the programs with an empty environment, without a network where this is possible, and with limits for the time and the output.

| Check | What it compares | Result, 2026-10-29 |
|---|---|---|
| `check_dolby_mp4_boxes.py` | The `dac3`, `dec3` and `dac4` boxes in our files, in mp4drop and in `forge probe`. Also the two sample files of Dolby | 10 pass, 1 note |
| `check_dolby_demux_roundtrip.py` | Our MP4, fragmented MP4 and MPEG-2 TS in streamdemuxer, compared with the initial stream. Also the two sample files of Dolby in `forge` | 23 pass, 2 not run (the tool does not read AC-3 in TS) |
| `check_dolby_cenc.py` | 108 protected files from `tools/generators/cenc_make_protected.py` and GPAC: the boxes in mp4drop, and the decryption in streamdemuxer | The boxes of all 108 pass. The decryption did not run |

### Findings from Dolby's tools

None of these is an error in `forge`. The tools of Dolby are the only reference for each of them.

**Agreement.** streamdemuxer returned the initial stream in 21 of 21 tests, and mp4drop read the correct boxes in 8 of 8 files. `forge` also reads the two sample files of Dolby correctly.

**AC-4 has two types of frame.** streamdemuxer writes the sync word 0xAC40, without a CRC, and with a 24-bit length. `forge` writes 0xAC41, with a CRC-16 and a 16-bit length. ETSI TS 103 190-1 Annex G permits the two. The checks compare the raw frames, which are the same.

**The number of channels of a JOC entry.** For 5.1 JOC, `forge` writes 6 in the `channelcount` of the `ec-3` entry, and the sample of Dolby has 2. We do not know which value ETSI TS 103 420 asks for. Read the text before you change the writer.

**The encryption is not tested.** For 76 of the 108 files, streamdemuxer gave "Need a key for decryption". The correct key in different formats made no difference. Thus the check does not run the decryption tests.

With `--require-decrypt`, this is an error. The other programs in [Protected files](#protected-files) are the references for the decryption. A newer streamdemuxer, or a protected stream from Dolby with a public key, can answer this question.

**Files that the tool does not read.** streamdemuxer writes nothing for the 32 files with a clear entry beside an `enca` entry. It also crashes on an MP4 with fragments from GPAC (`MP4Box -frag`), but it reads those of `forge`.

**The protection boxes.** mp4drop reads `enca`, `sinf`, `frma`, `schm`, `schi` and `tenc` correctly in all 108 files, and the number of `senc` entries. This confirms the layout of the boxes, and not the encryption.

### StreamValidator

Dolby also has a StreamValidator on ott.dolby.com, for a browser. It reads `.mpd`, `.m3u8`, `.mp4`, `.m4a`, `.ts` or a zip file, and accepts keys. Our automatic tools could not open it:

| Address | Answer |
|---|---|
| `https://ott.dolby.com/OnDel_Tools/validator/Start_Here.html` | HTTP 403, AccessDenied |
| `https://ott.dolby.com/OnDelKits_dev/StreamValidator/Start_Here.html` | HTTP 403, AccessDenied |

You can use it by hand:

1. Run `python3 tools/checks/dolby_validator_bundle.py --cli build/bin/forge --out DIR`. It writes `validator-bundle.zip`, with test files, test keys (`keys.txt`) and a list of steps.
2. Open the file with the validator in your browser.
3. Add one line to this table for each run. Write PASSED or FAILED, and copy the error.

| File | Version and date of the validator | Result | Error |
|---|---|---|---|
| (not run) | | | |

## Protected files

The readers decrypt a protected track with the key of the operator ([Protected files](concepts/protected-files.md)). A test that encrypts and decrypts with the same code can only agree with itself. Thus the committed files in `testdata/protected/` come from other programs, or were read by them:

| Protection | Reference |
|---|---|
| AES-128 | The vectors of FIPS 197 and NIST SP 800-38A |
| Common Encryption in MP4 | Files from Shaka Packager 3.9.3 (four schemes, a clear start, a change of key) and GPAC 2.2.1 (a file without fragments) |
| Common Encryption with subsamples | Files from `cenc_make_protected.py`, which Shaka Packager, GPAC and FFmpeg 6.1.1 decrypt. Not each program reads each file. |
| IAMF in protected MP4 | A file from GPAC. The two other files are from this project. |
| WebM encryption | A file from Shaka Packager |
| HLS SAMPLE-AES | Files from Shaka Packager: AC-3, 7.1 E-AC-3 and E-AC-3 with two programmes |
| DVB-CISSA | The vectors in ETSI TS 103 127 Annex B. No program that we have writes such a stream. |
| TrueHD and AC-4 | Files from this project only. FFmpeg decrypts the TrueHD files with `cenc` and `cbcs` to the same bytes. |

Each test compares the decrypted stream with the clear stream, byte for byte. It also tries an absent and an incorrect key, and examines the text of the error for a key. Where the programs do not agree, [`libs/containers/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/containers/ERRATA.md#common-encryption) gives the interpretation that we selected.

We had no file from a commercial service, and no text of ISO/IEC 23001-7.

## Going the other way: published conformance vectors

Each release has a set of 60 AC-3 and E-AC-3 streams from our encoders, for each tool, layout and sample rate. Each stream has its source PCM, the hashes of the decode, the levels and a description. The file is `iclforge-conformance-vectors-<version>.tar.gz`, with a signature. There is no AC-4 stream in it.

The `ffmpeg` field of each stream comes from the table above: `full`, `header_only` for the `fscod2` rates, or `none` for 7.1.4 and the two tools without a full reference.

The set has two limits:

- The source audio is synthetic. `tools/generators/gen_conformance_vectors.py` does not use the recordings of speech and music yet.
- The hashes of the PCM are different on x86-64 and arm64 ([the reason](#why-arm64-and-x86-64-disagree)). With the toolchain in the manifest, you get the same hashes. The generator examines this with `--check-determinism`.

Refer to [Conformance vectors](conformance-vectors.md).

## AC-4

`iclforge::ac4` reads and writes AC-4 (ETSI TS 103 190-1 and -2). It has an inspector, a decoder and an encoder, which use the same transforms and tools ([AC-4](library/ac4.md)).

There is no reference decoder. Thus we use more than one check, and each of them is weaker than a comparison with a reference:

| Reference | For the decoder | For the encoder | Where |
|---|---|---|---|
| Two versions of the syntax: C++, and `tools/references/ac4_syntax.py` | Each element of all the streams | Each stream, also with the trace of the encoder | Pull request |
| Dolby Encoding Engine (DEE) | Its streams, compared with their sources | The same sources at the same settings | On one computer. The licence ends on 2026-11-06 |
| librempeg, an experimental decoder | The same streams | The streams of the encoder | On one computer |
| MediaInfo | The table of contents, the metadata, the EMDF payloads and the CRC | Each value that we wrote | On one computer |
| FFmpeg 8.0.1 | Only the frames | The frames, raw and in MP4 | FFmpeg Validate |
| The MP4 muxer of DEE | None | It accepts our raw output, and writes the same `dac4` box | On one computer |
| The decoder of this project | None | PCM from each stream | Pull request, FFmpeg Validate |
| Tests by ear | The render and the objects | The objects | On one computer |

**The streams.** No free encoder writes AC-4, and ATSC and ETSI publish no test streams. We use DEE 6.5.4, which writes 2.0, 5.1, 5.1.4 and immersive stereo. `tools/generators/gen_ac4_baseline.py` makes `testdata/external-baseline/ac4-*/dee.ac4`. Its A-JOC encoder accepts only a Dolby Atmos master, and refuses the masters of this project.

**The inspector** has these checks:

1. **The CRC-16 of Annex G**, on each frame of the DEE streams.
2. **MediaInfo.** `libs/ac4/tests/core/test_toc.cpp` compares our fields with its output.
3. **`tools/references/ac4_parse.py`**, a second version in Python. It found three errors in our C++ code.

**The decoder of Dolby.** The `dlbac4dec` element of the Reference Player reads the frames of a DEE stream correctly, but gives no PCM. We do not know the cause. Possibly, it needs a licence.

**Parts of the table of contents without a DEE stream:**

| Part | How we test it |
|---|---|
| A-JOC, direct-coded objects and OAMD (clauses 6.3.2.8 to 6.3.2.12) | Streams that we made by hand in `test_toc.cpp`, the A-JOC file of Chromium, and the streams of our encoder. This found two errors |
| `oamd_common_data()` (§6.2.8.1) | The same. The decoder, and not the inspector, reads the OAMD substream |
| `bitstream_version` 0 and 1 | Only a comparison with the text of the standard |
| Presentations with only EMDF (`presentation_config` 6) | Streams that we made. The two versions of the code had the same error here, which is corrected |

### The decoder's syntax

The decoder (`libs/ac4/src/decoder`) reads each element of the presentation, the audio substreams, the HSF extension, the immersive element, the objects and the EMDF payloads. It refuses these with a reason:

- core decoding of 22.2, and a render of 22.2 to a different layout
- an intermediate spatial format for channels without a matrix in Annex A.2.1
- at 96 and 192 kHz, all but the SIMPLE mode
- an HSF extension that it cannot find, and a substream that no element names.

**Two versions.** We wrote the syntax two times from the text, in C++ and in Python (`tools/references/ac4_syntax.py`). Each writes a trace, and we compare the traces. This does not find an error that the two have in common. Thus `libs/ac4/ERRATA.md` records each place where the text is not clear.

**The trace.** There is one record for each element, with its bit position in the substream, its width and its value:

| Element | Width | Value |
|---|---|---|
| A field with a fixed or calculated width | Its width | The bits, with the most important first |
| An element with a variable width, for example `aspx_int_class` | The bits that it read | The code |
| `variable_bits(n)` | All the bits | The decoded value, modulo 2^64 |
| A Huffman code | Its length | Its index in the table, before `cb_off` |
| `quad_sign_bits`, `pair_sign_bits` | One bit for each line that is not zero | The bits |
| `ext_code` | All of it | 2^(N_ext+4) + ext_val |
| `add_data`, `extensions_bits`, `drc2_bits` | The width, in records of a maximum of 65535 bits | The last 64 bits |
| A byte, for example `emdf_payload_byte` or `presentation_name` | 8 | The byte |

The trace does not contain `byte_align`, `fill_bits`, ignored bits, or elements after the end of the substream.

**The digests in CI.** Each frame and substream has one line: the frame, the substream, the type, the number of records, the last bit and a CRC-32. The CRC is for the records in the format `struct.pack('<IHQ', offset, width, value)`. `testdata/ac4/` contains the digests of the Python version for the DEE streams. `libs/ac4/tests/decoder/test_syntax.cpp` and `tools/checks/test_ac4_syntax_digests.py` compare the two versions with them. Thus you cannot change only one version.

**The sources of the DEE streams.** `ac4-manifest.json` has the source of each stream with its SHA-256. The loudness correction of DEE is off, because it changes the audio. Only `ac4-stereo-64` has it on. A larger set of streams is on one computer, with all the layouts and bit rates of DEE and its metadata.

### The decoder's output

The decoder has a delay of 1,313 samples at `frame_rate_index` 13. The delay is the same in all the codec modes, because the audio always goes through the QMF banks. These are the checks:

**1. Each transform and its formula** (`libs/dsp/tests/tiered/test_dsp.cpp`). The FFT, the MDCT, the windows and the QMF banks agree to 1e-12. The two QMF banks together return their input after 577 samples, to 78 dB.

**2. The parts of A-SPX** (`test_aspx.cpp`). The tests compare the tables with values that we calculated by hand, for all 2,811 configurations. They also use data for the functions that DEE does not use.

**3. The parts of A-CPL** (`test_acpl.cpp`). The three decorrelators agree with their equation to 1e-12. The tests also examine the ducker, the tables and the interpolation.

**4. The channel matrices and the layouts that DEE does not write** (`test_multichannel.cpp`, `test_constructed.cpp`):

- The matrices are the same as Tables 178 and 179.
- We made streams with one tone in each channel, for 3.0, 5.X and 7.X in each configuration and codec mode. Each tone comes back in its own channel, 60 dB above the others.

**5. The DEE streams and their sources** (`tools/checks/score_ac4_decode.py`). FFmpeg Validate runs this on 15 streams, and compares the results with fixed limits. The [AC-4 decode quality trend](quality-trend.md#ac-4-decode-quality) has the data.

| Measurement | Result |
|---|---|
| Delay | 4,385 samples for each stream, and 2,337 for immersive stereo |
| Level | Within 0.2 dB of the source |
| LFE | 0.25 to 0.31 dB low up to 100 Hz, because DEE has a low-pass filter |
| A-SPX energy above the crossover | 0.5 to 1.0 dB below the source for music at 48 kbit/s, and for speech at 48, 64 and 128 kbit/s |
| Immersive stereo and the Lo/Ro downmix of the source | A correlation of 0.977 to 0.984 |
| A-CPL, SNR of the coded downmix | 21 to 25 dB for music, 17 to 25 dB for film |
| A-CPL, mean difference of the level and of the correlation in each band | 1.8 to 4.0 dB, and 0.18 to 0.47 |

On one computer, the same script also runs on 99 more streams.

**6. librempeg on the same streams:**

| Streams | Agreement |
|---|---|
| SIMPLE | 83 to 90 dB |
| A-SPX below the crossover, without companding | 83 dB |
| A-SPX below the crossover, with companding | 33 to 35 dB. Our decoder is 0.5 to 0.9 dB nearer to the source |
| A-SPX above the crossover | Different. librempeg is 2.3 to 7.5 dB below the source, and our decoder 0.5 to 0.9 dB |
| ASPX_ACPL_2 | Not possible, because librempeg makes no surround channels |

**Noise fill** (`b_snf_data_exists`) is in no stream from a different encoder. `test_noise_fill.cpp` compares it with Pseudocodes 22 and 23. With our encoder, a band comes back to within 2 dB of its source level.

**More streams on one computer.** The two syntax versions agree on 107 DEE streams (50,728 frames) and on a second set of 527 (162,813 frames). They also agree on the public streams of DASH-IF, CTA WAVE and Chromium (6,670 frames). Use `AC4_GOLDEN_DIR` and `AC4_STREAM_DIR` for your own streams, and `AC4_TRACE_DIR` to write the trace.

**Syntax without a stream.** The DEE streams do not contain, for example, noise fill, VARVAR, 3.0, 7.X, ASPX_ACPL_1 or sent DRC gains. `tools/checks/ac4_syntax_differential.py` changes the DEE frames and makes random tables of contents, and then compares the two versions. This and `fuzz_ac4_decode` found errors, which are corrected.

### The decoder's output processing

`iclforge::ac4::OutputConfig` controls the output. `libs/ac4/ERRATA.md` ("Output processing") records our interpretations.

| Function | Test | Result |
|---|---|---|
| Sample rate converter | `libs/dsp/tests/tiered/test_resampler.cpp` | The number of samples is exact for 100,000 frames at each ratio (Part 2 Table 47). The pass band is flat to 0.001 dB, and the other signals are 100 dB lower |
| The `float` tables of the converter | `test_portable_math.cpp` | The same as the C library, bit for bit |
| Output level | `test_drc.cpp` | 2^((Lout − dialnorm) / 6), to 0.01 dB, for a dialnorm of −31 to −17 |
| DRC | `test_drc.cpp` | Each curve is correct to 0.5 dB, with the correct attack and release times |
| Dialogue enhancement | `test_de.cpp` | At 0 dB, the samples do not change. At the maximum, the gains are correct to 0.01 dB |
| Downmix | `test_downmix.cpp` | Tables 149, 217, 218 and 219, to 0.01 dB |
| Level and downmix on DEE streams | `tools/checks/gain_ac4_decode.py` | Levels to 0.01 dB, and downmixes to 80 dB. FFmpeg Validate runs the committed streams, and 115 more run on one computer |

**The start, joins and damaged frames** (`test_decoder.cpp`):

- A decode can start at each I-frame. After one frame, the output agrees with that of the full stream: to −100 dBFS in SIMPLE, and to −50 dBFS in A-SPX. A-CPL is within −54 dBFS after four frames.
- Two streams that join at an I-frame give their own output, without a gap.
- A damaged frame has the correct length, and the result tells you about it. A repeat fades by more than 20 dB for each frame. The output is correct again from the second good frame.

### Dolby's Online Delivery Kit streams

The AC-4 kit (1.5) of Dolby has test streams in `Test_Signals/elementary_streams/Audio`. They are not in the repository. `tools/checks/check_ac4_kit_streams.py` reads them from `ICLFORGE_DOLBY_AC4_KIT_STREAMS`, and prints SKIP without this variable.

| File | Bytes | SHA-256 |
|---|---|---|
| `Audio_ID_2ch_64kbps_25fps_ac4.ac4` | 263,586 | `cb6c8cd2fa7a6ac3225e98663a84088b0df52bc89ba8754b540f30c5b34d5b4e` |
| `Audio_ID_2ch_64kbps_2997fps_ac4.ac4` | 265,240 | `68a99f710967fb8fe007ac3bae9696cbf6851220ab74afafaa56ebf5743b9663` |
| `Audio_ID_514ch_192kbps_25fps_ac4.ac4` | 773,600 | `aacf8e50363def6ae7d2d89e595ff4d3319096a8209b74ddbe4d78fa2b35faff` |
| `Audio_ID_514ch_192kbps_2997fps_ac4.ac4` | 775,488 | `958b18e481ed88bd1ecbd5f772076920f8259ca8c3f14ffbe2a4c29f854ffdc3` |
| `Audio_ID_6ch_128kbps_25fps_ac4.ac4` | 520,816 | `5634921ddb5b14e32dce026f13a80b1e31d349059eb898f369c9350ac5616855` |
| `Audio_ID_6ch_128kbps_2997fps_ac4.ac4` | 522,319 | `6de4fb2662a3122d377f66df47f8566b3221eba8053d5c3653f867d7ce510a11` |
| `Audio_ID_ims_112kbps_25fps_ac4.ac4` | 452,800 | `714b599950526c207144c57915dbf2e2dcf58c5c675cf47bab984c1755cb7ebf` |
| `Audio_ID_ims_112kbps_2997fps_ac4.ac4` | 454,208 | `772c24599837598879f60316f1c496191e4a71515dd0d0c776a63e61ad779292` |
| `Holi_en_6ch_128kbps_25fps_ac4.ac4` | 1,374,688 | `1b43b761e10909da9b1b16d4c1f8433cd26b73ebbf00aee04153795e867eded5` |
| `Holi_en_6ch_128kbps_2997fps_ac4.ac4` | 1,377,740 | `8c3451f20fc4b916e80ae375b21188ddf35e3f65b1068da26770845b70fbd6be` |
| `Holi_fr_6ch_128kbps_25fps_ac4.ac4` | 1,374,688 | `33f4c6331485e773ad96bcb9a53a156b7710c82ba8486d57b84178ed552779fc` |
| `Holi_fr_6ch_128kbps_2997fps_ac4.ac4` | 1,377,740 | `83484674fa8389b3ab01dcac25e753c91490d243c6a8674c13bff084e30dbc0c` |
| `Audio_ID_6ch_256kbps_ddp.ec3` (E-AC-3) | 1,024,000 | `62b463a20ab6ef89562c198ad451f3ae5badb80049f7293cc8312029b1bf764e` |
| `Audio_ID_2ch_64kbps_aac.aac` (AAC, not read) | 256,238 | `c81f7b3d189150fdd5a505ba27c01596850130b35dc9f06b1f643e21202184c7` |

`Audio_ID_*` is a programme of 32 seconds. `Holi_en` and `Holi_fr` are the same 5.1 programme in two languages. The kit has no PCM, and thus there is no reference. The script makes 134 tests on the 12 AC-4 streams, and all pass:

- Each frame decodes, with a correct CRC and the correct number of samples. No sample is above full scale.
- The channels of the WAV are those that `probe` shows.
- The LFE has a maximum of 0.04 % of its energy above 200 Hz, and the height channels have a signal.
- The loudness of the 2.0 and 5.1 streams is within 0.2 LU of the declared value.
- The versions at 25 and 29.97 fps agree to 0.5 dB for each channel. `Holi_en` and `Holi_fr` agree above 0.98 in all the channels but the centre.
- The E-AC-3 version agrees with the 5.1 AC-4 version. The correlation is 0.9967 in the centre and 0.87 to 0.92 in the other full-bandwidth channels, because the two codecs have loss.

These streams found one error: the decoder did not read the `channel_mode` 0b1111001 as immersive stereo. This is corrected (`libs/ac4/ERRATA.md`).

**No signature and no protection.** None of the streams has a content signature after its last frame. None of the 538 DASH, HLS and MP4 files of the kit has a protection box. Thus these files do not test the verifier or the encryption.

**The containers.** `forge` decodes the DASH, HLS and MP4 versions of each stream to the same samples as the elementary stream. The 12 HLS packed-audio files (`HLS/Audio_ID3/*_sub.ac4`) have ID3v2 tags. Without the tags, the frames are the same. Since v0.12.0-beta.1, `forge decode` and `probe` remove the tags.

**A second source: the Spott files of Dolby.** These are 13 MP4 files from a public test application of Dolby. They are not in the repository:

| File | SHA-256 |
|---|---|
| `OTT00232_ac-4-02-01-03.mp4` | `5be9f9cd8a3677ae57aa764b851ea6e000e50b31c709aa30229649c326dda4fd` |
| `OTT00234_ac-4-02-01-01.mp4` | `fbff5c71109be23f887f515540754a0f29587080fb2289daf6b77f16d84c0738` |
| `OTT00236_ac-4-02-01-02.mp4` | `7c11949f25ca7c3a34ed7858d66876ef0987945f8ad00381b636ecd26a57290e` |
| `OTTEP00104_ec-3.mp4` | `3094de6b7b70e1be7a8175d7368d265ef0247afc082672adbaa52bbf2dec1dd0` |
| `OTTEP00105_ec-3.mp4` | `150f99900ecbe00e5ceab707387689f9d50b2a87bcbe0f535b76b84e81fe5d5e` |
| `OTTEP00106_ec-3.mp4` | `49bba472ab6b6e77e263766334d7b17a9a2d6170a68360b851c4cb7b5754d96e` |
| `OTTEP00107_ec-3.mp4` | `9f901a50d1e8d86935ae55bc9ceb1af1df8f38f3c6a042bbae2bbdc3e296f15b` |
| `OTTEP00124_ac-4-02-02-00.mp4` | `2476c74cf1571fdd317d3c784e3170782992b39186fd7555405a6713ed92f012` |
| `OTTEP00125_ac-4-02-01-02.mp4` | `8f52849d67cfde99ea002709d5ae9511fa7d82c1922a48fafe7687737289f716` |
| `OTTEP00126_ac-4-02-01-00.mp4` | `62714617e177366413afbe41f2ed05a8dddc131934dcd7e6b5a24df96dcd1943` |
| `OTTEP00127_ac-4-02-01-01.mp4` | `08d7efce67fcbd4652603263f972cd6877229aa4bdb45a1ea71f3c89306b8f2e` |
| `OTTEP00128_ac-4-02-01-03.mp4` | `6ac2f5887a5122e83849d160233cfa7fa480dad50363e86fcd76ac7cc6b76d42` |
| `OTTEP00129_ac-4-02-01-04.mp4` | `deb68aa1d5f60b8f7ef4edddc7ce1a192d1b05fc15c0e34a7fef61c7cd42376d` |

| AC-4 stream | Frames that decode | Notes |
|---|---|---|
| `OTTEP00124` (immersive stereo), `OTTEP00125` (5.1.4), `OTTEP00126` (2.0), `OTTEP00127` (5.1) | 800 of 800 | The levels are plausible |
| `OTT00236` (5 presentations) | 2,000 of 2,000 | The levels are plausible |
| `OTT00232` (A-JOC, 7 downmix and 9 upmix) | 2,000 of 2,000 | Since 2026-10-29 |
| `OTTEP00128` (16 objects) | 750 of 750 | Since 2026-10-29. The two syntax versions agree |
| `OTTEP00129` (level 4, 5 downmix and 20 upmix) | 4,450 of 4,450 | Since 2026-10-29. The render to 7.1.4 has a peak of +1.5 dBFS, and the check gives only a note |
| `OTT00234` (4 presentations with a pair of dialogue objects) | 1,861 of 1,861 | Since 2026-10-29 (`libs/ac4/ERRATA.md`) |

The four E-AC-3 files also decode in full. Without DRC, the stereo and 5.1 files agree with FFmpeg to 31.7 and 33.1 dB, which is usual for streams with dither. The `channelcount` in their MP4 entries is always 2. Thus, read the number of channels from the stream. `tools/checks/check_dolby_spott_streams.py` reads the files from `ICLFORGE_DOLBY_SPOTT_STREAMS`.

### The decoder's presentations

DEE does not write a stream with more than one presentation. Thus a test program (`libs/ac4/tests/decoder/mux.hpp`) makes them from the DEE streams and those of our encoder, with different tones in each substream. `libs/ac4/ERRATA.md` ("Presentations") records our interpretations.

- **The selection:** 30 cases in `testdata/ac4/presentations/presentation-selection.tsv`. The decoder and `tools/references/ac4_presentations.py` give the same result.
- **The streams** (`testdata/ac4/presentations/`): music and effects with dialogue, main with associated audio, both, dialogue enhancement substreams, and version 0. The two syntax versions and MediaInfo read them.
- **The mixes:** each gain is correct to 0.01 dB. `tools/checks/mix_ac4_decode.py` tests 68 mixes in FFmpeg Validate, and the remainder is 110 dB lower.
- **A lost frame:** all the substreams of the presentation use concealment, and the decode continues.
- **librempeg** decodes only the first group of a presentation, and agrees to 85 dB there. It refuses more than 16 presentations and `bitstream_version` 1.

### The decoder's 9.X.4 modes

No other stream or decoder uses these modes. Five streams that we made (`testdata/ac4/constructed/9_*.ac4`) have a different tone in each channel. The two syntax versions agree on them, and each tone comes back in its own channel in full and core decoding. The differential check compares 600 more streams. Unit tests examine each tool and the renderer.

These tests show that the decoder agrees with our interpretation in `libs/ac4/ERRATA.md` ("The 9.X.4 element"). They cannot show that the interpretation is correct.

### The decoder's 22.2 element

No other stream or decoder uses this element. The checks are:

- **The syntax** (`test_channel_elements.cpp`, `test_syntax.cpp`): two streams that we made, in SIMPLE and A-SPX, with the digests of the Python version.
- **The channels** (`test_constructed.cpp`): the 24 tones come back in the order of Table A.27, 60 dB above the others. The refusals are also tested.
- **DRC** (`test_drc.cpp`): the four groups of Table 69.

As for 9.X.4, these tests cannot show that our interpretation is correct (`libs/ac4/ERRATA.md`, "The 22.2 element").

### The decoder's immersive element

This is the element for 7.0.4 and 7.1.4, in full and core decoding, with the channel renderer of Part 2 (5.10.2).

- **The syntax:** three DEE streams and five that we made, with the digests of the Python version, and 3,000 changed streams.
- **The 5.1.4 streams of DEE** (`test_pcm.cpp`, `score_ac4_decode.py`): in SCPL and ASPX_SCPL, each tone is correct to 0.02 dB. It is 50 dB above the others. In ASPX_ACPL_2, a height tone goes to the two channels of its pair, and the sum has the correct level. On 57 streams, each channel is within 0.25 dB of the source.
- **The streams that we made** (`test_immersive.cpp`): all five codec modes and all the groupings, with each tone in its own channel.
- **A-JCC:** the results agree with Pseudocodes 8 and 12 to 1e-9.
- **The renderer** (`test_renderer.cpp`): all the matrices of Tables 38 to 43, 45 and 46, with the custom downmix data and the loudness corrections.
- **The renders of DEE streams** (`gain_ac4_decode.py`): they agree with the matrices to 0.01 dB in all the layouts. FFmpeg Validate runs the committed streams, and 77 more run on one computer.
- **librempeg** does not decode this element correctly.
- **The kit of Dolby:** the two 5.1.4 streams decode without an error, in full and core decoding.

### The decoder's API and packaging

The tests are in `libs/ac4/tests/decoder/test_api.cpp`, if the text does not tell you differently ([AC-4 decoding](library/ac4.md)).

- **The public API:** a test decodes each committed stream through `iclforge/ac4/decoder/decoder.hpp`, as the engine of Hearth does, and changes settings during the stream. The output is the same as that of `decode()`. Use `AC4_API_STREAM_DIR` for your own streams.
- **Blocks:** `decode_by_block()` gives the same samples in blocks of 256.
- **Changes during a stream:** `set_output()` loses no frame, and has its full effect after two frames. `set_presentation()` starts at the next frame. A new decoder must wait for an I-frame, and thus Hearth does not start a new one for a change.
- **Reports:** `presentations()`, `metadata()` and `latency_samples()` agree with the syntax trace and the encoder.
- **Names in parts** (Part 2 6.3.3.1.4): 14 cases in `presentation-names.tsv`, also in Python.
- **The splitter** (`libs/ac4/tests/io/test_splitter.cpp`): the same frames as `scan`, with parts from 1 byte to 64 KiB.
- **The package** (`tools/checks/check_install_consumer.sh`, at night): a C++ program uses the installed library with CMake and with pkg-config, static and shared.

More tests keep these corrections:

- `iclforge::ac4::SyntaxTrace` keeps its own copy of your function.
- A Huffman code that the end of the substream cuts gives `kTruncated` in all the tools.
- The report shows each substream, also one that no element names.
- `tools/checks/test_ac4_build_configurations.py` examines the AC-4 setting of the Android, WebAssembly, Python and minimum-footprint builds.

### The decoder's objects

These are A-JOC in full and core decoding, direct-coded objects, their metadata, and the renderer for the intermediate spatial format. `libs/ac4/ERRATA.md` records our interpretations.

- **The syntax:** the two versions agree on streams of each type, and on all 64 frames of the `ac4-ajoc.ac4` file of Chromium.
- **A-JOC** (`test_ajoc.cpp`): each step agrees with its formula.
- **The streams that we made** (`test_objects.cpp`): each object has its own tones, to 0.1 dB, in full and core decoding. The metadata has the correct positions and times. Dialogue enhancement changes only the dialogue.
- **The intermediate spatial format:** each tone has the correct level in each speaker, for eight layouts.
- **The file of Chromium** (`AC4_AJOC_STREAM`, on one computer): all the frames decode, with 17 objects in full decoding and 10 in core decoding.
- **The render** (`test_object_render.cpp`): the levels are correct in each speaker for an object that moves. For a test by ear, `AC4_DECODER_WRITE_LISTENING` writes the audio.
- **No second decoder:** librempeg refuses objects, and DEE does not accept our masters.

### The decoder in float, and on small targets

`ICLFORGE_DECODE_SCALAR` selects `double` (default), `float` or `fixed` for the decoder. The encoder always uses `double`.

| Comparison with `double` | Below the A-SPX crossover | Above it |
|---|---|---|
| `float`, all the streams | 109.4 to 136.0 dB | 37.5 to 102.1 dB |
| `float`, DEE streams | 132.1 to 136.0 dB | 47.2 to 102.1 dB |
| `fixed` | 105.7 to 132.1 dB | 34.2 to 97.2 dB |

- `tools/checks/check_ac4_decode_scalar_snr.py` makes this comparison in FFmpeg Validate. The limits are 3 dB below the values (`testdata/ac4/scalar-agreement.json`, `scalar-agreement-fixed.json`). We do not know why the high band is more different. The comparison shows that the builds agree, and not that one of them is correct.
- FFmpeg Validate also runs the two score scripts with the `float` and `fixed` builds.

**On microcontrollers:**

- **Cortex-M3 (QEMU):** `tools/checks/run_baremetal_probe.sh --ac4` decodes six streams. The PCM is the same as on x86-64, bit for bit (`testdata/ac4-probe-pcm-hashes.json`, and `ac4-fixed-probe-pcm-hashes.json` for `fixed`). The size, the memory, the stack and the number of instructions have limits ([Performance trend](performance-trend.md#the-ac-4-decoder)).
- **ESP32-P4:** CI only builds it, because QEMU does not have this processor. On a board, twenty streams gave the same PCM as on a computer ([ESP32-P4](platforms/bare-metal/esp32-p4.md#ac-4) has the times).
- **ESP32-S3:** CI runs the six streams in QEMU, and the twenty streams ran on a board ([ESP32-S3](platforms/bare-metal/esp32-s3.md#ac-4)).
- **ESP32-C6:** the `fixed` build agrees with the hashes. With the Hearth sink, there is not sufficient memory for the decoder ([ESP32-C6](platforms/bare-metal/esp32-c6.md#ac-4)).

### The encoder

The encoder (`libs/ac4/src/encoder`) writes mono, stereo, 5.0, 5.1, 5.0.4 and 5.1.4. It uses the same codec modes as DEE at each bit rate:

| Bit rate | Codec mode |
|---|---|
| Mono and stereo, 96 kbit/s or more for each channel | SIMPLE |
| Mono and stereo, below 96 kbit/s for each channel | ASPX, with companding below 64 |
| 5.X, below 76.8 kbit/s for each channel | ASPX |
| 5.X, below 33.6 kbit/s for each channel | ASPX_ACPL_2 |
| 5.X, below 22.4 kbit/s for each channel | ASPX_ACPL_3 |
| 5.0.4 and 5.1.4, from 640 kbit/s | SCPL |
| 5.0.4 and 5.1.4, from 480 kbit/s | ASPX_SCPL |
| 5.0.4 and 5.1.4, below 480 kbit/s | ASPX_ACPL_2 |

More layouts and tools are experimental: 7.X, 7.X.4 with a back pair, 9.X.4, 22.2, objects, noise fill, A-JCC and the high frame rate mode. These are the checks:

**1. Three traces agree.** The trace of the encoder must be the same as those of the decoder and of `ac4_syntax.py`. The tests, `fuzz_ac4_encode` and `tools/ci/fuzz_ac4_encoder_space.py` examine this.

The last script uses random settings: all the layouts, codec modes, frame rates, metadata, presentations and objects. It runs at night for 120 seconds, and in a second job for 900 seconds. It found two errors in the size of a frame, which are corrected.

**2. One tone in each channel** (`test_encoder.cpp`, `test_twenty_two_two.cpp`, `test_nine_x_four.cpp`):

| Layout | Result |
|---|---|
| 5.0, 5.1, 7.0 and 7.1 | Each tone at the correct level, 60 dB or more above the others |
| 22.2 | The same, to 0.2 dB. With noise similar to music, the SNR of a pair is 11 to 12 dB in SIMPLE and 6 to 8 dB in A-SPX |
| A-CPL modes | Within 0.5 dB, 40 dB above the others |
| 9.0.4 and 9.1.4 | Each tone in its own channel, and a correct render to 7.X.4, 5.X.4 and 5.X |

**3. Other programs:**

- FFmpeg finds each frame, raw and in MP4.
- `tools/checks/check_ac4_encode_readers.py` compares the trace of MediaInfo with our settings, field by field. The MP4 muxer of DEE writes the same `dac4` box as we do, byte for byte. It does not accept a stream with more than one presentation.
- For the 3/2/2 layout, the muxer does not write channel group 4 (`libs/ac4/ERRATA.md`).
- librempeg decodes the coded channels of ASPX_ACPL_2 and 3 to 69 dB, and refuses ASPX_ACPL_1.

**4. The decode and the source** (`tools/checks/score_ac4_encode.py`, in FFmpeg Validate). There are 72 tests with music, film, tones, a sweep, noise and sudden sounds, from 24 to 384 kbit/s.

- The delay is always 4,385 samples, and the level is within 0.2 dB.
- SNR, spectral distance and ViSQOL are compared with limits.
- librempeg agrees with our decoder to 82.5 dB or better in SIMPLE and in A-SPX without companding. With companding, the value is 35 to 36 dB. It does not agree on the experimental layouts.
- 24 of the tests are in the [AC-4 encode quality](quality-trend.md#ac-4-encode-quality) trend. The trend gives only a warning.

**5. Frame rates and metadata:**

- Each frame gives the correct number of samples, for 100,000 frames at each rate (`test_frame_rates.cpp`).
- Up to 60 fps, the quality is almost the same as at the usual frame rate. The spectral distance is within 0.17 dB, and ViSQOL within 0.012. At 100 to 120 fps, music at 128 kbit/s is 0.09 to 0.18 lower in ViSQOL.
- A stream with an average rate is never larger than the buffer that it declares (`test_rates.cpp`).
- The levels, downmixes and dialogue gains are correct to 0.01 dB (`gain_ac4_decode.py --encoder`). MediaInfo reads all the fields correctly in 23 more configurations.

**6. Presentations** (`test_presentations.cpp`):

- Four committed streams, with their configurations as JSON (`testdata/ac4/presentations/encoder-*.ac4`). One is a broadcast with 15 presentations in three languages.
- The decoder selects each presentation correctly, and each mix is correct to 0.01 dB. `mix_ac4_decode.py` tests 46 mixes.
- MediaInfo shows the presentations, languages, levels and names correctly.
- librempeg decodes only the first group, and gives silence for the broadcast stream.

**7. Presentations compared with DEE** (`tools/checks/race_ac4_presentations.py`, on one computer). We use music, dialogue and associated audio from DEE, and the same sources from our encoder. With music at 128 kbit/s, our SNR is the same as DEE to 0.1 dB, or better. At 192 kbit/s, it is 5.5 to 6.3 dB better. ViSQOL is within 0.03.

**8. The API, the command and the package:**

- `Encoder::refusal_reason()` gives the correct rule for each refused configuration.
- Each option of `forge ac4-encode` has a test (`test_cli_ac4_encode.cpp`, `test_cli_options.cpp`).
- `check_install_consumer.sh` encodes with the installed library, and the ABI check examines `libiclforge_ac4.so`. The two run at night.

**9. The immersive element** (`test_immersive.cpp`). The tones are in the correct channels in each codec mode. `score_ac4_encode.py` has 12 immersive tests in FFmpeg Validate. Compared with DEE from 192 to 768 kbit/s, ViSQOL is within 0.035 or better. The SNR is up to 10.5 dB lower from 192 to 320 kbit/s, and within 1.4 dB or better from 384 kbit/s.

**10. The comparison with DEE** (`score_ac4_encode.py --gold`, on one computer):

| Layout and bit rate | SNR, compared with DEE | ViSQOL, compared with DEE |
|---|---|---|
| 2.0, 48 kbit/s | 1.4 to 3.6 dB lower | 0.06 to 0.09 lower |
| 2.0, 64 kbit/s | 1.4 to 3.6 dB lower | Within 0.03, and 0.05 higher for music |
| 2.0, 96 kbit/s | Lower for music, higher for speech | Within 0.03 or higher |
| 2.0, 128 and 144 kbit/s | 0.6 to 8.2 dB higher | Within 0.03 or higher |
| 2.0, 192 kbit/s | 5.6 dB higher for music, 14.9 dB for speech | Within 0.01 |
| 5.1, 96 to 144 kbit/s (A-CPL) | 3.4 to 9.5 dB lower | 0.01 to 0.06 higher, but 0.12 lower for film at 128 |
| 5.1, 192 kbit/s | 7.3 to 11.6 dB lower | The same or higher |
| 5.1, 256 kbit/s | 1.9 to 3.7 dB lower | The same or higher |
| 5.1, 288 to 768 kbit/s | Within 1.6 dB at 288, up to 19 dB higher at 768 | A maximum of 0.05 lower |

- On sweeps, ViSQOL is higher than DEE at each bit rate: 0.15 to 0.28 at 2.0, 0.05 to 0.48 at 5.1, and 0.13 to 0.66 at 5.1.4.
- Above 256 kbit/s, the 2.0 audio of DEE does not change. That of our encoder becomes better, up to 74 dB at 768 kbit/s.

**What we changed because of this comparison:**

- The encoder first uses its bits where the noise is loudest, and has no threshold in quiet.
- At low bit rates, it limits the noise of each band to 0.7 to 2 times its energy.
- For A-CPL, it uses only the part of the spectrum that each subband has. This gives a better separation of the tones.
- It sends a noise level for a band that A-SPX cannot fill.

**Objects** (experimental). Only our decoder can read them:

- `libs/ac4/tests/encoder/test_objects.cpp` codes A-JOC with a computed downmix and with a 5.1 bed, and direct-coded objects. The SNR of each object is 40 to 75 dB. The updates of a moving object are correct to 32 samples.
- The three traces agree on the four committed streams (`testdata/ac4/objects/encoder-*.ac4`).
- MediaInfoLib 26.05 reads the number of objects and the bed correctly (2026-10-10).
- For a test by ear, `AC4_ENCODER_WRITE_LISTENING` writes the audio.

**The high frame rate mode** (experimental). Only our decoder can read it. `libs/ac4/tests/decoder/test_ehfr.cpp` tests the decoder with DEE streams that we cut into fragments. MediaInfo reads the table of contents at 120 fps, and gives no data about the audio. The MP4 muxer of DEE crashes on these streams (2026-10-10).

### IEC 61937

There is no reference for the AC-4 bursts (IEC 61937-14), because no receiver or other program that we found uses them. `libs/containers/tests/iec61937/test_iec61937_ac4.cpp` has a second version of the tables from the text, and compares the library with it. A stream that we pack and read back has the same frames, at each frame rate and for each burst type.

`apps/hearth/engine/tests/test_group.cpp` sends a DEE stream through `_iclforge_player@v1` to a test sink. The output of the sink is the same as the local decode.

`libs/containers/src/iec61937/iec61937.cpp` records two places where Part 14 is not clear: the frame that starts a sequence, and the unit of `Pd`.

### Hearth's engine

The tests are in `apps/hearth/engine/tests/test_ac4_engine.cpp`, if the text does not tell you differently.

- **Each committed stream:** the output of the engine is the same as that of `iclforge::ac4::Decoder`, sample for sample. The engine refuses a stream without a presentation that it can decode. After a seek, the output is correct to 1e-6.
- **Each control:** the levels, the downmixes, the presentation, dialogue enhancement, the audio description and the DRC modes. All are correct to 0.01 dB. A change during playback loses nothing.
- **The page:** `apps/hearth/ui/tests/qml/tst_decoder_ac4.qml` operates each control on the AC-4 tab, and measures the output to 0.1 dB.
- **The gain script:** `hearth-render` writes a WAV through the player, and `gain_ac4_decode.py --engine` examines it. This runs after each merge and at night.
- **A network group** (`test_engine_network_group.cpp`): one sink gets PCM, and a second gets the AC-4 frames. The two start within 1 ms. If a sink cannot select your presentation, it gets PCM.

## TrueHD and MLP

`iclforge::truehd` ([TrueHD and MLP](library/truehd.md)) has no loss. Thus a decode is the same as that of FFmpeg, sample for sample, or it is incorrect. There are three types of check:

**1. The strict decode of FFmpeg.**

- **The decoder:** 25 committed streams from the encoders of FFmpeg (`testdata/truehd/`), with 1 to 6 channels, at 44.1 to 192 kHz. The library, `forge decode` (`tools/checks/verify_truehd_interop.py --forge`) and a Python version (`tools/references/truehd_syntax.py`) must give the SHA-256 of FFmpeg.
- **The encoder:** `tools/checks/verify_truehd_encode_interop.py` encodes 54 cases (11 of them MLP) with music, speech and difficult signals, from stereo to 7.1. FFmpeg must return each sample. This added nine entries to `libs/truehd/ERRATA.md` (30 to 38).
- **The search:** `tools/ci/fuzz_truehd_encoder_space.py` does the same with random settings, about 800 cases in 100 seconds. It found one error, which is corrected.
- **The containers:** `tools/ci/run_codec_matrix.sh` reads the streams from Matroska, MP4 and MPEG-TS.

From 44.1 to 96 kHz, the streams have 0.85 to 0.96 times the size of those of FFmpeg. At 192 kHz, they are larger ([the table](truehd-comparison.md)).

**2. Streams that we made** (`tools/references/truehd_writer.py`, `testdata/truehd/handbuilt/`), for the functions that the encoders of FFmpeg do not use. The library and the Python version read all of them. This is the result with FFmpeg (`verify_truehd_interop.py --handbuilt`):

| Function | FFmpeg |
|---|---|
| IIR filters, LSB bypass, matrices with a different `ch_assign`, a positive output shift, noise generators 0 and 1 | Returns the correct signal |
| Block data length, the marker in the last unit, extra data, the DRC word, 7.1 | Returns the correct signal |
| The marker in each unit | Returns two of twenty units |
| 16 channels (restart sync `0x31EC`), and a terminator after the last block | Refuses the stream |
| A negative output shift, and the low bits of a 16-bit MLP word | Does not apply them |

Some of our interpretations come from this comparison, and are provisional (`libs/truehd/ERRATA.md`, entries 21 and 44, and questions 5, 6 and 18). There is no external reference for the extra data, the values of the DRC word, the CRC of the block data and the 16 channels. `tools/checks/check_truehd_coverage.py` makes sure that the committed streams contain all of 72 functions.

**3. Streams of DEE with a known source** ([Scoring DEE's TrueHD streams](#scoring-dees-truehd-streams)).

**Not tested or not available:**

- the presentations with 2 and 6 channels, because FFmpeg returns only the last substream
- heavy DRC, and the CRC of the block data
- in the encoder: the IIR filter, LSB bypass and a negative output shift.

### Scoring DEE's TrueHD streams

The licence of DEE ends on 2026-11-06, and after this date we cannot make more streams. The set has 2, 6 and 8 channels, at 48 and 96 kHz, with 16 and 24 bits, and different audio and settings. Run these commands on the computer with the set:

```sh
python tools/generators/gen_dee_gold.py --gold-set D:/ac3bld/dee-gold --cli build/config-windows-msvc/bin/forge.exe --only thd-
python tools/checks/score_truehd_decode.py --set D:/ac3bld/dee-gold --forge build/config-windows-msvc/bin/forge.exe --report truehd-scores.json
```

The first command makes the streams, and needs DEE. The second needs only the set. It decodes each stream with all the checks on, and compares the samples with the source:

| Result | Meaning |
|---|---|
| **PASS** | The samples are the same as the source |
| **ALTER** | An option of DEE changed the audio, for example the loudness correction. The decode must only be successful |
| **UNEXPLAINED** | The samples are different, but the lossless check of the stream is correct in each interval. Thus the change was before the encode |
| **FAIL** | A check failed, or the samples are different without a reason |
| **SKIP** | A file is not available, or is longer than `--max-seconds` (120) |

The results of 2026-10-31, with `forge` from `1e4ee5c3e`:

| Set | PASS | ALTER | UNEXPLAINED | FAIL |
|---|---|---|---|---|
| All, 142 streams | 87 | 9 | 46 | 0 |
| `testdata/truehd-dee`, 13 streams | 11 | 0 | 2 | 0 |

- All 34,600 lossless checks were correct. The three programmes of 300 seconds also pass.
- The UNEXPLAINED results are 25 streams at 96 kHz and 21 streams with tones at 48 kHz. The decode of FFmpeg is also not the same as the source there (ERRATA question 50).
- Five Atmos streams have no PCM source, and are SKIP.

**What the set tells us about our interpretations** (`forge decode truehd-reading=`, ERRATA question 101):

- It confirms the output shift, the lossless check and noise generator 1. With a different interpretation, many streams fail.
- It does not test the 16-bit `seed_shr7` and the filter data after a restart, because no stream uses them.

The exit status is 1 if a stream has the result FAIL. To test a different decoder, use `--decoder 'PROGRAM [ARGS]'`. The script has its own test (`python -m unittest tools.checks.test_score_truehd_decode`).

We use these streams only as test input (decision of 2026-09-26). Nobody examines a stream to learn how DEE works. Thus, do not change the decoder only because one stream fails. Record it in `libs/truehd/ERRATA.md`.

### Checking your own Blu-ray soundtracks

`tools/checks/verify_truehd_local_streams.py` compares `forge decode` with FFmpeg on the TrueHD tracks of your own discs. It only reads your files, and does not copy them to the repository.

1. Put the tracks in one directory (`.m2ts`, `.ts`, Matroska, MP4 or `.thd`).
2. Make sure that `ffmpeg` and `ffprobe` are on your `PATH`.
3. Run this command with a `forge` from this repository:

```sh
ICLFORGE_TRUEHD_STREAMS=/path/to/tracks ICLFORGE_CLI=build/bin/forge \
    python3 tools/checks/verify_truehd_local_streams.py --anonymous --report truehd-local.txt
```

Without the variable, the script prints SKIP. With `--self-test`, it uses streams from the repository.

**What it does.** For each track, the script compares the two decodes, sample for sample. For a file that is not larger than `--max-container-mib` (2048), it also tests the container. The table shows the format, the rates, the errors, and if the track has objects. A track with objects decodes as its 7.1 bed, and FFmpeg can refuse it.

**The space that it uses.** The script writes temporary copies and removes them. A 5.1 film of two hours needs some gigabytes of disk space, and almost the same memory. The report contains names, numbers and rates, and never audio. With `--anonymous`, it contains no names.

**What to send.** Send the table (`--report`), the "Transport stream layout" lines, and the first lines of `ffmpeg -version` and `forge --version`. The layout lines show how the disc contains its AC-3 core (`libs/containers/ERRATA.md`, question 9). If a row has DIFFERENT or a lossless error, one of the decoders is incorrect. Send the row, and not the audio.

## What untrusted input is checked against

This page is only about correct output. For dangerous input, the memory safety and the limits, refer to the [Threat model](threat-model.md).

## What's confirmed against real hardware, and what isn't

Only the audio input and output use hardware. These are the recorded tests:

| Platform | Status |
|---|---|
| [Windows](platforms/windows.md#audio-backend-wasapi) | The monitor output, and AC-3, E-AC-3 and signed Atmos to an Onkyo TX-RZ740 over HDMI |
| [Linux](platforms/linux.md#what-has-and-has-not-been-verified) | Tests without a device. The only recorded runs with a receiver are on the Raspberry Pi |
| [Raspberry Pi](platforms/raspberry-pi.md#verified-configuration) | All the tests on a Pi 4B, and [each format to an Atmos receiver](platforms/raspberry-pi.md#live-hdmi-passthrough-to-a-real-receiver), with signed Atmos |
| [macOS](platforms/macos.md#audio-backend-coreaudio) | Tests without a device, in CI. There is no recorded run with a receiver |
| [Android](platforms/android.md#what-has-and-has-not-been-verified) | E-AC-3 and Atmos from one Shield to one receiver, with the objects |
| [TrueHD](#truehd-and-mlp) | MAT from Hearth to an Onkyo TX-RZ740: from a Raspberry Pi 4B with ALSA and PipeWire, and from a Shield Pro. There is no recorded run on Windows or macOS |
| [AC-4 output](library/muxing-and-sinks.md) | None, because no receiver that we found accepts AC-4 |
| ESP32 ([S3](platforms/bare-metal/esp32-s3.md), [P4](platforms/bare-metal/esp32-p4.md), [C6](platforms/bare-metal/esp32-c6.md)) | The decoders and the Sendspin sink ran on boards. The pages give the measurements |

The decoder of Dolby plays objects only with a correct tag, and this project supplies no key ([Atmos & JOC](concepts/atmos-joc.md#two-limitations)).
