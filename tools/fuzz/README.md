# Fuzzing

These libFuzzer harnesses test each part of ICL Forge that reads data from outside: streams, files, network messages and keys. A fuzzer changes the input again and again, and finds inputs that cause a crash, a hang or incorrect memory access. The encoders have a different type of test ([below](#the-other-direction-the-encoders-input-space)).

Each harness, with its seeds, regressions and dictionary, is in the `fuzz/` directory of its library, for example `libs/ac4/fuzz/`. This page writes `fuzz/seeds/` for `libs/<library>/fuzz/seeds/`, and so on.

## Why Clang only

libFuzzer is a part of LLVM, and GCC and MSVC do not have it. Use Clang on Linux or macOS. clang-cl on Windows is not in use here (`cmake/IclforgeFuzz.cmake`).

On Debian and Ubuntu, install `libclang-rt-22-dev`. It has the runtime of the sanitizers and libFuzzer. CI installs it with the shared `setup-llvm` action.

## `-Werror` is on for this build too

The fuzz build has the same warnings as all the other builds. Each harness must link `iclforge::warnings` itself, because the library links it `PRIVATE`.

## Status at the commit that added this

The tables in these sections are results of one date, and not a guarantee. The build is `RelWithDebInfo` with ASan and UBSan. A Debug build is too slow (2 to 3 executions each second for a decoder).

The first four harnesses, with 180 s each, on Ubuntu 26.04 and LLVM 21:

| Harness | Executions | Corpus | Result |
|---|---:|---|---|
| `fuzz_scan` | ~25.9M | 116 files, 1.0 MB | No error |
| `fuzz_ac3_decode` | 3,011 | 184 files, 5.8 MB | No error |
| `fuzz_eac3_decode` | 2,796 | 166 files, 7.6 MB | No error |
| `fuzz_wav_read` | 13,370 | 56 files, 14 MB | No error |

## Status: the signing-verify fuzz walk harnesses

These harnesses ran with Clang 21 on Ubuntu 26.04 (WSL2). The last four rows are the results after the corrections below:

| Harness | Executions | Executions each second | Coverage | Result |
|---|---:|---:|---:|---|
| `fuzz_emdf_parse` | 4,982,134 | 16,551 | 120 | No error, 300 s |
| `fuzz_oamd_parse` | 49,730,651 | 165,218 | 173 | No error, 300 s |
| `fuzz_joc_parse` | 12,319,988 | 40,930 | 99 | No error, 300 s |
| `fuzz_signing_verify` | 91,865 | 218 | 1358 | No error, 420 s |
| `fuzz_adm_parse` | 47,732 | 158 | 116 | No error, 300 s |
| `fuzz_ac3_decode` | 14,724 | 43 | 827 | No error, with the mutator |
| `fuzz_eac3_decode` | 3,583 | 12 | 1231 | No error, with the mutator |

### What they found

There were seven reports. All are corrected, and each has an input in `fuzz/regressions/`:

| Code | Error |
|---|---|
| `compute_bit_allocation` | For an empty region, it read before the start of a table. For a region with more than 253 mantissas, it wrote after the end of an array. Only an `assert` examined the limits, and a release build has no `assert`. |
| `iclforge::ac3::signing` | It used more exponents than the frame had. Such a frame now sets `desynced`, and the library does not sign or verify it. |
| `iclforge::adm::parse_bw64` | It allocated the size that the file gave. A file of 104 bytes caused an allocation of 4 GB. libbw64 did the same for other chunks. `chunk_sizes_fit()` now refuses such files. |
| `verify_atmos_frame` | A Debug build stopped with an assertion for a stereo stream without objects. |

### What the mutator bought

The [mutator](#the-crc-repairing-mutator-signing-verify-fuzz-walk) gives more coverage in the same time. Each run had 300 s and the same start:

| Harness | Mutator | Executions | Corpus | `cov` | `ft` |
|---|---|---:|---:|---:|---:|
| `fuzz_eac3_decode` | Off | 3,366 | 271 | 1151 | 3851 |
| `fuzz_eac3_decode` | On | 4,546 | 233 | **1284** | **4147** |
| `fuzz_ac3_decode` | Off | 12,739 | 283 | 713 | 2384 |
| `fuzz_ac3_decode` | On | 12,860 | 295 | **787** | **2723** |

`libs/ac3/tests/core/test_crc_mutator.cpp` tests the mutator on each platform.

## Status: the IAB and AC-4 harnesses, instrumented

A library must be in the list of `cmake/IclforgeFuzz.cmake`. Without that, the sanitizers do not examine it, and libFuzzer does not see its branches. This table shows the difference, with 300 s for each run (Clang 22.1.2, WSL2):

| Harness | Library in the list | Executions | Executions each second | `cov` / `ft` on the same program |
|---|---|---:|---:|---|
| `fuzz_ac4_parse` | No | 6,980,996 | 23,192 | 1,064 / 4,399 |
| `fuzz_ac4_parse` | Yes | 377,064 | 1,252 | **1,270 / 6,423** |
| `fuzz_iab_parse` | No | 7,279,906 | 24,185 | 564 / 2,665 |
| `fuzz_iab_parse` | Yes | 4,130,921 | 13,723 | **711 / 3,424** |

### What instrumenting them found

Each error is corrected, and has a test:

| Harness | Error | Regression |
|---|---|---|
| `fuzz_ac4_parse` | `n_objects_code` and `isf_config` have 3 bits, but their tables had six entries. | `ac4-substream-size-not-transmitted` |
| `fuzz_ac4_parse` | An `int` overflow in `presentation_config_ext_info()`, because `variable_bits()` can return large numbers | `ac4-presentation-config-ext-skip-overflow` |
| `fuzz_iab_parse` | A hang: a length in the MXF file moved the position back to the start. | `mxf-klv-length-wraps-to-start` |

A review of the AC-4 code then found seven more places with such an overflow, which are also corrected.

## Status: the AC-4 decoder and encoder harnesses

`fuzz_ac4_decode` and `fuzz_ac4_encode` are in the default list. `fuzz_ac4_decode` uses the seeds of `fuzz_ac4_parse`, and has these regressions:

| Regression | Error |
|---|---|
| `asf-ext-code-past-21-bits` | A long escape code caused a shift of 32 bits. Table 40 gives a limit of 21 bits, which the decoder now uses (`libs/ac4/ERRATA.md`). |
| `ajoc-upmix-signals-runaway-count` | A frame of 391 bytes asked for 1,227,133,139 objects. The limit is now 64. |
| `toc-repeated-group-refs` | A presentation with the same group thousands of times caused about 1.2e9 loops. |
| `toc-index-overflow` | A `substream_index` near `INT_MAX` caused an overflow. |

`tools/checks/ac4_syntax_differential.py --inputs <directory>` can use the corpus of `fuzz_ac4_decode`. It compares two readers of the AC-4 syntax: our decoder and `tools/references/ac4_syntax.py`. The nightly SonarCloud workflow runs it on its own inputs, and it does not stop a merge.

## Status: the TrueHD harnesses, MAT, the demuxers and the signing harnesses

These runs were on 2026-10-29, with Clang 18 and 600 s for each harness. The two numbers for the edges and the features are from the start and the end of the run:

| Harness | Executions | Each second | Edges | Features | New files | Errors |
|---|---:|---:|---:|---:|---:|---|
| `fuzz_truehd_parse` | 3,190,685 | 5,308 | 259 to 527 | 569 to 2,985 | 803 | 0 |
| `fuzz_truehd_decode` | 114,754 | 190 | 570 to 817 | 1,314 to 4,439 | 1,011 | 0 |
| `fuzz_truehd_encode` | 27,014 | 44 | 1,531 to 1,601 | 5,469 to 9,193 | 642 | 0 |
| `fuzz_mat_unwrap` | 1,638,742 | 2,726 | 113 to 159 | 147 to 399 | 52 | 0 |
| `fuzz_matroska_demux` | 6,123,051 | 10,188 | 233 to 498 | 269 to 2,181 | 649 | 0 |
| `fuzz_mpegts_demux` | 1,138,506 | 1,894 | 185 to 281 | 254 to 1,251 | 344 | 0 |
| `fuzz_mp4_demux` | 1,163,860 | 1,936 | 713 to 1,023 | 953 to 3,060 | 741 | 0 |
| `fuzz_content_signature` | 605,132 | 1,006 | 1,395 to 2,095 | 3,686 to 7,674 | 1,253 | 0 |
| `fuzz_ac4_content_signature` | 120,110 | 199 | 1,165 to 1,703 | 1,847 to 4,076 | 505 | 0 |
| `fuzz_differential_truehd_decode` | 973,729 | 1,620 | 897 to 1,147 | 2,175 to 4,524 | 707 | 0, after the three below |

The differential harness found three differences between our decoder and FFmpeg:

| Difference | Result | Regression |
|---|---|---|
| An MLP stream with 16-bit words can have bits below the word. FFmpeg discards them, and our library returns them. | The harness now compares only the 16 bits. Question 40 in `libs/truehd/ERRATA.md` is open. | `mlp-16-bit-words-bit-7-set-in-a-channel` |
| Our decoder read `ch_assign` in the incorrect direction. | Corrected (entry 42). The decoder also refuses a value that occurs two times (question 41). | `ch-assign-repeats-an-output-channel` |
| After a change of the major sync, our library starts its filters from zero, and FFmpeg does not. | The harness ignores such a stream. Questions 18 and 42 are open. | `major-sync-format-info-changes-mid-stream` |

For `fuzz_truehd_decode`, the mutator gives 2% more edges and 5% more features in 20,000 executions.

## Status: the ADM harness, instrumented

`fuzz_adm_parse` tests `iclforge::adm` and also libbw64, which has only headers.

### First pass: instrumented against the pinned `0.10.0`

These are the errors of the first run. All are corrected, and their inputs are in `libs/adm/fuzz/regressions/fuzz_adm_parse/`:

| Error | Regression |
|---|---|
| libbw64 used `&buffer[0]` of an empty vector. | `zero-length-unknown-chunk`, `zero-length-data-chunk` |
| The size of a frame did not fit into 16 bits, so libbw64 read after the end of the buffer. | `block-align-wraps-to-zero` |
| An RF64 file with a too large `<data>` caused an allocation of 1.7 GB. | `oversized-chunk-after-escaped-data` |
| A `<ds64>` table with 4.26 billion entries | `ds64-table-length-past-chunk-end` |
| A part of a chunk header at the end of the file caused an allocation of 4 GB. | `truncated-chunk-header-fragment` |
| A hang in our own reader, which we removed later | `chunk-size-wraps-the-walk` |

### Re-pinned to a maintained fork

`libs/adm/CMakeLists.txt` now uses the fork `github.com/pwnified/libbw64`. It examines the size of each chunk in the `<ds64>` table, and can read float samples. `libs/adm/patch_libbw64.cmake` changes two things in it:

- It accepts a recording whose `<data>` chunk has no correct end.
- It accepts 64-bit float samples.

A run of 300 s with this version found no error: 575,498 executions (1,911 each second), with 1,752 edges and 3,528 features.

## Entry points covered

There are 32 harnesses. 28 are in the default list of `tools/fuzz/run.sh`. The other four are the three differential harnesses and `fuzz_adm_parse`.

**AC-3 and E-AC-3:**

| Harness | What it calls |
|---|---|
| `fuzz_scan` | `iclforge::ac3::io::scan`, which identifies the format |
| `fuzz_ac3_decode` | `split_frames` and `FrameDecoder::decode_frame`, as `forge decode` does |
| `fuzz_eac3_decode` | `split_access_units` and `Eac3Decoder::decode_access_unit` |
| `fuzz_signing_verify` | `verify_atmos_stream` and `verify_atmos_frame`, with a key from the input |
| `fuzz_differential_ac3_decode`, `fuzz_differential_eac3_decode` | The same as the two decoders above, and then a comparison with FFmpeg ([below](#differential-mode-differential-decoder-fuzzing)) |

**AC-4:**

| Harness | What it calls |
|---|---|
| `fuzz_ac4_parse` | `scan`, `SyncFrameSplitter`, `parse_raw_frame`, `build_dac4`, the CMAF rules and the manifest functions. It also reads the input as one raw frame. |
| `fuzz_ac4_decode` | `Decoder::parse` and `decode`. The last three bytes of the input select the output, the concealment, the presentation and the layout. The settings change in the middle of a stream. |
| `fuzz_ac4_encode` | `Encoder`. The first bytes select the configuration, and the others are samples, also NaN and very large values. The decoder must read each frame, and a second encoder must give the same result. It has no objects: see `tools/ci/fuzz_ac4_encoder_space.py`. |
| `fuzz_ac4_content_signature` | `locate_signature_trailer`, `signed_content_digest`, `summarise_signature`, `strip_signature` and `verify_stream` |
| `fuzz_content_signature` | The readers for Thrift, DER, X.509, PEM and base64, the keys, `validate_chain` and `verify_content_signature`. The first byte selects one. |

**TrueHD and MLP:**

| Harness | What it calls |
|---|---|
| `fuzz_truehd_parse` | `probe_stream`, `parse_major_sync`, `parse_access_unit`, `ElementaryReader`, `read_restart_header` and `read_block_header` |
| `fuzz_truehd_decode` | `Decoder::decode`, for each presentation, strict and lenient |
| `fuzz_truehd_encode` | `Encoder`, with its verification on. The first eight bytes select the configuration. |
| `fuzz_mat_unwrap` | `unwrap_mat_stream` and `MatPacker`: TrueHD in MAT bursts. Each access unit starts with its own length, and can go across a code word or the end of a burst. A second pack and unpack must give the same units. |
| `fuzz_differential_truehd_decode` | The strict decoder, and then a comparison with FFmpeg ([below](#truehd-and-mlp)) |

**Containers and files:**

| Harness | What it calls |
|---|---|
| `fuzz_matroska_demux`, `fuzz_mp4_demux`, `fuzz_mpegts_demux` | `demux` and `Reader` of each container, on the same input. The first byte gives the size of the parts for the `Reader`. |
| `fuzz_wav_read` | `iclforge::ac3::io::read_wav`, with a temporary file, because the function needs a path |
| `fuzz_iec61937_unwrap` | `BurstReader` and `unwrap_stream`, as `forge unspdif` does, and `Ac4BurstPacker` |
| `fuzz_iab_parse` | `parse_iabitstream`, `parse_mxf_iab`, `parse_iaframe`, `read_iab_track_file_info` and the XML scanner of the IMF package |
| `fuzz_iamf_parse` | `read_sequence` and `read_isobmff`, and then `write_sequence`, `write_isobmff` and `decode_pcm` |
| `fuzz_adm_parse` | `iclforge::adm::parse_bw64(std::istream&)`: BW64, RF64 and ADM XML ([optional](#the-adm-harness-is-opt-in)) |

**Object metadata:**

| Harness | What it calls |
|---|---|
| `fuzz_emdf_parse` | `iclforge::objects::emdf::parse_container` (ETSI TS 102 366, Annex H) |
| `fuzz_oamd_parse` | `iclforge::objects::oba::parse_payload` (TS 103 420, §5) |
| `fuzz_joc_parse` | `iclforge::ac3::oba::joc::parse_payload` (TS 103 420, §6) |
| `fuzz_osc_parse` | `iclforge::objects::oba::parse_osc_packet`: object positions from the network, with `positions=osc:<port>` ([threat model](../../docs/threat-model.md)) |

**Sendspin (Hearth):**

| Harness | What it calls |
|---|---|
| `fuzz_sendspin_json` | `iclforge::sendspin::json::Document::parse`, the first code that reads data from the network |
| `fuzz_sendspin_handshake` | The readers of `client/init`, `server/init`, `server/error`, `noise/handshake` and the Noise payloads |
| `fuzz_sendspin_messages` | The readers of the messages after the handshake, and of the pairing |
| `fuzz_sendspin_frames` | `Reassembler`, `parse_player_chunk` and `parse_burst_chunk` |

Each Sendspin harness for messages writes the result back to text and reads it again. The two results must be the same.

### The object and metadata layer (signing-verify fuzz walk)

The object metadata is deep in each Atmos frame. A fuzzer that starts with a full frame does not often get there. Thus the EMDF, OAMD and JOC readers each have a harness, and `tools/fuzz/metadata-seeds.py extract` takes real payloads from Atmos streams as seeds.

The input of `fuzz_signing_verify` is a length byte, the key and the stream. The key is also untrusted: it can have any length, or be empty. There is no harness for the signer, because a user signs only their own stream.

### The ADM harness is opt-in

`fuzz_adm_parse` needs `ICLFORGE_BUILD_ADM`, the vcpkg feature `adm` (Boost), and a network connection for libbw64 and libadm. To add it to the default list, use `ICLFORGE_FUZZ_ADM=1 VCPKG_ROOT=... tools/fuzz/run.sh`. A report can be in the code of these two libraries, and not in ours.

## The CRC-repairing mutator (signing-verify fuzz walk)

A changed frame usually has an incorrect CRC, and the decoder then refuses it before it reads the content. For this reason, `fuzz_ac3_decode` and `fuzz_eac3_decode` have a mutator (`libs/ac3/fuzz/crc_mutator.hpp`). After each change, it corrects the CRC words of all the frames.

crc1 comes before its data, so the mutator calculates it with `iclforge::ac3::solve_leading_crc`, as the encoder does (A/52 §7.10.1). It also makes sure that crc2 is not equal to the sync word.

- **It corrects only the CRC.** All the other fields stay as the fuzzer changed them.
- **It does not correct one input in four**, so the fuzzer also tests an incorrect CRC.

The AC-3 differential harnesses do not have the mutator, because each valid input starts an FFmpeg process.

## The TrueHD mutator

A TrueHD stream has five checks:

- The check nibble of the access unit
- The CRC-16 of the major sync
- The CRC-8 of the restart header
- The parity and CRC-8 of a segment
- The checks of the extra data

`libs/truehd/fuzz/truehd_mutator.hpp` corrects them after each change. `fuzz_truehd_parse`, `fuzz_truehd_decode` and `fuzz_differential_truehd_decode` use it.

- **It corrects only these checks.** The lengths and all the other fields stay as the fuzzer changed them.
- **It does not correct the lossless check**, because this needs a decode. The lenient mode of `fuzz_truehd_decode` continues after such an error.
- **It finds a restart header only in the first block of a segment.**
- **It does not correct one input in four.** In the others, it ignores each check one time in sixteen.

`libs/truehd/tests/fuzz/test_truehd_mutator.cpp` tests the mutator.

## Differential mode (differential decoder fuzzing)

`fuzz_differential_ac3_decode` and `fuzz_differential_eac3_decode` decode the input with our decoder and with FFmpeg, and compare the PCM (`libs/ac3/fuzz/differential_oracle.hpp`):

- The harness starts FFmpeg only if our decoder accepts the full input, with one layout and one sample rate.
- It compares the PCM only if FFmpeg also accepts the input. FFmpeg can hide an error in a different way, which is not a difference of the codec.
- The limit is `kMinAgreementDb = 6.0`. It is low, because FFmpeg adds dither to some coefficients that our decoder sets to zero.

`tools/fuzz/measure-agreement.sh` measures the SNR of each seed. Run it after you add seeds or change `compare_pcm`, and examine the limit again.

These harnesses are slow, so they are not in the default list. `fuzz-differential` runs them after each push, and `fuzz-nightly` each night. Without `ffmpeg` on `PATH`, they compare nothing. They use the seeds of the usual decoder harnesses.

### TrueHD and MLP

TrueHD is lossless, so the samples must be equal. The rules are in `libs/truehd/fuzz/differential_oracle.hpp`:

- **Our decoder** must read the full input without an error, with one format.
- **FFmpeg** must stop with exit code 0 and print **no warning**. FFmpeg prints only a warning for a failed lossless check, and then writes incorrect samples.
- **The comparison** examines the rate, the number of channels and all the samples. For 7 and 8 channels, the order can be different. For an MLP stream with 16-bit words, it compares only 16 bits.

The harness ignores all the other inputs. With `ICLFORGE_DIFF_MEASURE_ONLY=1`, it prints the result for each input and does not stop. For the seeds, 33 are equal, FFmpeg refuses one and prints a warning for two, and our decoder refuses one.

This harness uses the mutator. In 4,000 executions, it gave 124 comparisons, and only 37 without the mutator.

## The other direction: the encoder's input space

The harnesses above test the decoders with damaged streams. Three Python scripts test the **encoders**: does an encoder write a correct stream for each legal configuration and each audio input? They use the usual `forge`, and not libFuzzer.

`tools/ci/fuzz_encoder_space.py` tests `encode` (AC-3). For each case, it does these steps:

1. It selects a random configuration: the layout, the bit rate, coupling, DRC, dialnorm, the downmix levels and the transform.
2. It makes difficult audio that changes in each block of 256 samples.
3. It encodes the audio, and decodes the stream with `forge decode` and with the strict decode of FFmpeg. If one of them refuses it, the case fails.

If FFmpeg accepts the stream only with `-f ac3`, FFmpeg did not identify the container correctly. The script counts this as "misprobed", and not as an error.

The script finds errors that need a special signal. For example, pull request #186 corrected an error of `deltbaie` that occurred only when loud harmonics changed to silence in one frame. No other test found it.

```bash
ICLFORGE_CLI=build/config-linux-llvm/bin/forge python3 tools/ci/fuzz_encoder_space.py --seconds 120
python3 tools/ci/fuzz_encoder_space.py --check-envelope      # re-measure the rate floors it draws from
python3 tools/ci/fuzz_encoder_space.py --replay <case-seed>  # rerun one exact failing case
python3 tools/ci/fuzz_encoder_space.py --regressions         # replay every recorded past failure
```

The number of a case gives the full case again. The script prints it for each failure, and keeps the input in `fuzz-encoder-artifacts/`, which git ignores.

### The E-AC-3 half

`tools/ci/fuzz_eac3_encoder_space.py` tests `eac3-encode` and `atmos-encode` in the same way. Its cases have the Annex E tools, the half sample rates, CBR and VBR, all the layouts, and objects.

FFmpeg cannot read all of E-AC-3. It refuses a second dependent substream (7.1.4) and the half sample rates, and does not know enhanced coupling and transient pre-noise processing. Thus each case has a class:

| Class | Checks |
|---|---|
| `full` | The strict decode of FFmpeg, and the two framing checks |
| `header` | Only the framing checks |
| `none` | No check. The class is empty, and the script reports a case that gets it. |

These are the framing checks:

- `syncframe_walk()` reads the sync word, `strmtyp`, `substreamid` and `frmsiz` of each frame. It shares no code with the encoder, and operates for each layout.
- `ffprobe` gives the number of access units, their size and the sample rate. The script does not use it for a layout with two dependent substreams, because FFmpeg then counts incorrectly (case `4765573204069690189`).

An error that the encoder and our decoder have in common is not visible in the class `header`. `--check-oracles` examines what the installed FFmpeg can read.

**The rates also have a maximum.** `frmsiz` has 11 bits, so a frame has at most 2048 words. The maximum is 320 kbit/s at 16 kHz, 448 at 22.05 kHz and 512 at 24 kHz. `--check-envelope` measures the limits, and `eac3-encode` refuses a higher rate with a clear message.

```bash
ICLFORGE_CLI=build/config-linux-llvm/bin/forge python3 tools/ci/fuzz_eac3_encoder_space.py --seconds 120
python3 tools/ci/fuzz_eac3_encoder_space.py --check-envelope   # rate floors + the frmsiz ceiling
python3 tools/ci/fuzz_eac3_encoder_space.py --check-oracles    # what this FFmpeg can actually read
python3 tools/ci/fuzz_eac3_encoder_space.py --replay <case-seed>
python3 tools/ci/fuzz_eac3_encoder_space.py --regressions
```

The inputs of failed cases are in `fuzz-eac3-encoder-artifacts/`, which git ignores.

### The AC-4 half

`tools/ci/fuzz_ac4_encoder_space.py` tests `ac4-encode`. Its cases have these variations:

- Layouts from mono to 7.1, and the immersive layouts in one case of eight
- The codec modes, each frame rate of Part 1 Table 83 at 48 kHz, and the native rate at 44.1 kHz
- Rates from 8 kbps, in the constant, average and variable modes
- The positions of the I-frames, the metadata, and raw or MP4 output
- More than one substream and presentation, in one case of five
- Objects (`experimental=objects`), in one case of ten

| Check | Rule |
|---|---|
| Traces | The encoder, the decoder and `tools/references/ac4_syntax.py` must read the same values. |
| Framing | The sync frames must fill the file, each with a correct CRC. FFmpeg must find the same number of packets, also in the MP4 file. |
| Decode | `forge decode` must read each frame. The length must agree with the frame rate and the delay that `ac4-encode` reports. |

FFmpeg has no AC-4 decoder. The encoder must refuse a configuration outside its limits with its own message, for example a rate below 8 or above 3000 kbps. `--check-envelope` measures these limits. The script does not keep the input of a failed case: use `--replay` with the number of the case.

```bash
ICLFORGE_CLI=build/config-linux-llvm/bin/forge python3 tools/ci/fuzz_ac4_encoder_space.py --seconds 120
python3 tools/ci/fuzz_ac4_encoder_space.py --check-envelope
python3 tools/ci/fuzz_ac4_encoder_space.py --replay <case-seed>
python3 tools/ci/fuzz_ac4_encoder_space.py --regressions
```

The three scripts run for 120 seconds each in the `ffmpeg-validate` job of `_ci-core.yml`, which is a part of the nightly run. The label `ci:deep` on a pull request also starts it. `encoder-space-nightly` in `fuzz.yml` runs them for longer.

## Running locally

```bash
# One-time: Clang 23 with libFuzzer; CI installs it the way ci.yml's linux-llvm leg
# does (icl-common-infra's setup-llvm action).
tools/fuzz/run.sh                    # build, then run every default-list harness for 60s each
tools/fuzz/run.sh fuzz_scan          # just one harness
ICLFORGE_FUZZ_SECONDS=600 tools/fuzz/run.sh   # a deeper local run
tools/fuzz/run.sh regress            # replay seeds + regressions, no mutation (fast)
tools/fuzz/run.sh merge fuzz_truehd_decode <dir>...   # keep one file for each set of branches
tools/fuzz/run.sh minimize fuzz_scan fuzz/artifacts/fuzz_scan-crash-<hash>

# Differential harnesses need `ffmpeg` on PATH and are named explicitly -
# see "Differential mode" above for why they're not in the default list.
tools/fuzz/run.sh run fuzz_differential_ac3_decode fuzz_differential_eac3_decode
```

On Windows, use WSL or a Linux container. The comment at the start of `tools/fuzz/run.sh` lists the environment variables.

## Seed corpus

The seeds in `fuzz/seeds/<harness>/` are small valid inputs, so the fuzzer does not start with random bytes. `tools/fuzz/generate-seeds.sh` makes most of them with `forge`:

| Harness | Source of the seeds |
|---|---|
| The AC-3 and E-AC-3 harnesses | `forge`, with each layout, codec and Annex E tool |
| `fuzz_emdf_parse`, `fuzz_oamd_parse`, `fuzz_joc_parse` | `tools/fuzz/metadata-seeds.py extract`, from Atmos streams, with a maximum of six for each stream |
| `fuzz_adm_parse` | `metadata-seeds.py adm`, which writes BW64 and RF64 files with ADM XML |
| `fuzz_iec61937_unwrap` | `forge spdif`, and `metadata-seeds.py ac4-carrier` for AC-4 |
| `fuzz_ac4_parse`, `fuzz_ac4_decode` | 17 files: parts of DEE streams, 7.0, object streams and presentations |
| `fuzz_ac4_encode` | 15 files. Their names tell you the configuration. |
| `fuzz_signing_verify` | Atmos streams with and without a signature, and a random key |
| `fuzz_content_signature` (31 files), `fuzz_ac4_content_signature` (11 files) | `tools/fuzz/signature-seeds.py`, with temporary keys from openssl. No seed has a private key. |
| `fuzz_mp4_demux` | `tools/generators/gen_cenc_reader_fixtures.py` and `tools/fuzz/protected-seeds.py` for the protected files, and `forge mp4` |
| `fuzz_matroska_demux`, `fuzz_mpegts_demux` | Files in the repository, and `forge mkv` and `ts`. The protected files are from `tools/fuzz/protected-seeds.py`. |
| The TrueHD harnesses | `tools/fuzz/truehd-seeds.py`, from `testdata/truehd`: the start of each stream, for each rate, number of channels and function |
| `fuzz_truehd_encode` | 18 files, each with a configuration and a difficult signal |
| `fuzz_mat_unwrap` | MAT bursts from `forge spdif`, in the two byte orders |
| `fuzz_iamf_parse` | 17 files from `iclforge-iamf-seed-tool`, as `.obu` and `.mp4`, and three protected files from `tools/fuzz/protected-seeds.py` |
| `fuzz_iab_parse` | One file from `encode_iab --write-fixture` |
| `fuzz_osc_parse` and the `fuzz_sendspin_*` harnesses | Files in the repository |

The harnesses of the containers read each input without keys, and then with the keys in `libs/containers/fuzz/protected_keys.hpp`.

No seed comes from a disc or from the signed file of a different person.

**Keep the seeds small.** `tools/fuzz/run.sh merge <harness> <directory>` keeps only one file for each set of branches.

**Dictionaries.** `dictionaries/<harness>.dict` contains the fixed byte patterns of a format, such as sync words and box names. `run.sh` gives it to libFuzzer. Take the patterns from the headers of the library, and not from a stream.

`tools/checks/check_fuzz_harnesses.py` fails if a harness is not in its CMake file or in a list, has no seeds, or has an incorrect dictionary.

To make the seeds again, use any built `forge`:

```bash
ICLFORGE_CLI_BIN=build/config-windows-msvc-debug/bin/forge.exe tools/fuzz/generate-seeds.sh
```

git ignores `fuzz/corpus/`, the larger set of inputs that a run makes.

## When a fuzzer finds something

1. Make the input smaller: `tools/fuzz/run.sh minimize <target> <path>`.
2. Add it to `fuzz/regressions/<harness>/` and commit it. `run.sh regress` and `fuzz-regress` in CI then test it each time.
3. Correct the cause in the library, and use the standard as the reference. Do not only hide the error from the fuzzer.
4. Go back to the commit before the correction. Make sure that the input shows the error there.

## CI

`.github/workflows/fuzz.yml` uses Ubuntu 26.04 and LLVM 23. It has these jobs:

| Job | When | What it does |
|---|---|---|
| `fuzz-regress` | Each push to `main`, each night, and pull requests (not if `PAUSE_NONESSENTIAL_CI` is `true`) | It tests the seeds and the regressions, without changes to them. |
| `fuzz-short` | Each push to `main` | 60 seconds for each harness in the default list |
| `fuzz-differential` | Each push to `main` | 60 seconds for each differential harness. The TrueHD harness cannot fail the job, because we tested it only with FFmpeg 6.1.1. |
| `fuzz-nightly` | 03:17 UTC, or when you start it | 10 minutes for each harness (`seconds_per_target`). It keeps its corpus for the next night. |
| `fuzz-adm-nightly` | The same | `fuzz_adm_parse` |
| `encoder-space-nightly` | The same | 15 minutes for each of the three encoder scripts (`encoder_space_seconds`, `eac3_encoder_space_seconds`, `ac4_encoder_space_seconds`), with `--check-envelope` first |

`fuzz-nightly` and `fuzz-adm-nightly` have `continue-on-error: true`, so they do not fail the workflow. To change this, delete that line. No fuzz job is a mandatory check ([branch protection](../../.github/branch-protection.md)). See [CI for many agents](../../docs/ci-agentic.md) for the other workflows.
