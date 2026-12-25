# Generators

The scripts in this directory make the files that the tests and the measurements use: audio, tables and reference streams. You run each script yourself, and the result goes into the repository through a pull request. **A change to such a file changes the reference for all the measurements**, so review it carefully.

These scripts do not write into the repository:

| Script | Result |
|---|---|
| `gen_dee_gold.py` and `gen_ac4_baseline.py --gold-set` | Large sets of streams on a local disk. Only some TrueHD streams are in the repository (`testdata/truehd-dee/`). |
| `gen_conformance_vectors.py` | The conformance vectors of a release. CI runs this script in the `linux-gcc` build, and a release runs it two times with `--check-determinism`. |

Some scripts read the text of the standards, which are not in the repository. See [The standards documents](../../docs/building.md#the-standards-documents).

## The fixture corpus

`testdata/audio/corpus.json` describes all the files in `testdata/audio/`: the channels, the sample rate, the bit depth, the length and the SHA-256. For the recordings, it also has the source, its SHA-256, its licence and the position of the excerpt. `tools/checks/check_corpus.py` compares the files with it, and fails if a file is not in the list.

If the content of a file changes, increase `CORPUS_VERSION` in `gen_programme_fixtures.py`. A changed file causes a step in the graphs of [Landscape](../../docs/landscape.md), [Quality trend](../../docs/quality-trend.md) and [Tool comparison trend](../../docs/tool-comparison-trend.md). Without a new version, that step looks like a change of the encoder.

| File | Type | Content | Length | Made by |
| --- | --- | --- | --- | --- |
| `reference_51.wav` | Synthetic | 5.1, 16-bit | 2.50 s | `gen_gold_reference_wav.py` |
| `reference_stereo.wav` | Synthetic | Stereo, 16-bit | 3.00 s | `gen_stereo_reference_wav.py` |
| `reference_objects.wav` | Synthetic | Five mono objects, one in each channel, 16-bit | 2.00 s | `gen_object_scene_wav.py` |
| `reference_objects.paths` | Positions | Text, in the keyframe format of `atmos-path`, with a gain of 1 | - | `gen_object_scene_wav.py` |
| `programme_speech_stereo.flac` | Speech | Stereo, 16-bit | 30.00 s | `gen_programme_fixtures.py` |
| `programme_music_stereo.flac` | Music | Stereo, 16-bit | 30.00 s | `gen_programme_fixtures.py` |
| `reference_51_eac3_448k_cplbndstrce0.ec3` | Stream | E-AC-3 5.1 | - | FFmpeg |

The last file is a stream from FFmpeg with `cplbndstrce == 0`, the default coupling bands of Annex E. Our encoder never writes this. `tools/checks/verify_gold_reference.sh` uses it to test our decoder.

### Synthetic and programme material are both kept, on purpose

The synthetic files contain sines and filtered noise. Their noise has a **constant level from 12 kHz to the Nyquist frequency**, which real recordings do not have. This table shows the mean power in each band, in dB, compared with the band from 200 Hz to 2 kHz:

| Fixture | 4–8k | 8–12k | 12–14.7k | 14.7–16k | 16–18k | 18–20k | 20–24k |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `reference_51` | −39.3 | −43.5 | −46.1 | −45.6 | −47.0 | −47.6 | −47.7 |
| `reference_stereo` | −10.5 | −35.4 | −38.6 | −37.5 | −39.9 | −40.8 | −40.2 |
| `programme_music` | −27.9 | −43.3 | −75.9 | −85.6 | −90.2 | −91.3 | −91.3 |
| `programme_speech` | −19.6 | −35.4 | −44.6 | −60.1 | −87.8 | −89.0 | −89.1 |

This difference is important when you adjust the encoder. With the synthetic files, a smaller bandwidth gave **2.1 dB more SNR** at 448 kbit/s, because it removed only noise. With real recordings, it removes a part of the sound. See the comment above `chbwcod` in [`libs/ac3/src/encoder/encoder.cpp`](../../libs/ac3/src/encoder/encoder.cpp).

We keep the synthetic files, because all the graphs start with them. A change of the material would make the old results useless. The recordings are additional.

- Above 17 kHz, the recordings contain only **16-bit quantisation noise**, at about −90 dB. The noise of the synthetic files is at −47 dB. In the 24-bit sources, these bands have −96, −110 and −118 dB (music), and −91, −93 and −94 dB (speech).
- The source of `programme_speech_stereo.flac` has a filter at about 16 kHz. For the frequencies above it, use the music file.
- The two recordings are stereo. There is no native 5.1 recording with a free licence, so the 5.1 tests use the synthetic file.

### Licences and provenance

The two recordings have the licence **CC0 1.0 Universal** (public domain), so an attribution is not necessary.

| File | Source | Licence |
| --- | --- | --- |
| `programme_speech_stereo.flac` | ["Sally Mann at VMFA 2024-12-05"](https://commons.wikimedia.org/wiki/File:Sally_Mann_at_VMFA_2024-12-05.flac), Wikimedia Commons. FLAC, 48 kHz, 24-bit, stereo, 31.25 s of speech in a room. | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |
| `programme_music_stereo.flac` | Mendelssohn, Symphony No. 4 "Italian", IV. Saltarello (Presto), from the [Kickstarter recordings of Musopen](https://archive.org/details/MusopenKickstarterRecordingsLossless). ALAC, 48 kHz, 24-bit, stereo, 367.5 s. | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |

The sources are not in the repository because of their size (60 MB and 2.2 MB). `corpus.json` has their URL and SHA-256, and `gen_programme_fixtures.py` refuses a source with a different hash.

The excerpts are FLAC files, because they are smaller than WAV files. `materialise_fixture()` in `quality_race.py` converts them to WAV files in `build/`.

## Running them

Run all the scripts from the root of the repository. "Python only" means that the script needs no other package. `--forge` and `--cli` give the path of a built `forge`.

**Audio and streams:**

| Script | Result | What it needs |
| --- | --- | --- |
| `gen_gold_reference_wav.py` | `testdata/audio/reference_51.wav` | Python only |
| `gen_stereo_reference_wav.py` | `testdata/audio/reference_stereo.wav` | Python only |
| `gen_object_scene_wav.py` | `reference_objects.wav` and `reference_objects.paths`, for the object quality test | Python only |
| `gen_gui_speaker_mask_wavs.py` | `apps/forge/gui/tests/fixtures/speakers-*.wav`, for the GUI tests of the channel mask | Python only |
| `gen_truehd_ffmpeg.py` | The TrueHD and MLP streams in `testdata/truehd/`, and their `manifest.json` | `ffmpeg` |
| `gen_gui_resample_test_wav.py` | `libs/base/fuzz/seeds/fuzz_wav_read/resample-44100.wav`, which a GUI test also uses | Python only |
| `gen_programme_fixtures.py` | The two recordings and `corpus.json` | `--source-dir`, `ffmpeg` |
| `gen_external_baseline.py` | `testdata/external-baseline/` | **Dolby DEE**, `ffmpeg`, `forge` |
| `gen_dee_gold.py` | A local set of AC-3, E-AC-3, E-AC-3 JOC and TrueHD streams from DEE | **Dolby DEE**, `ffmpeg` |
| `gen_dee_tpn_fixture.py` | `testdata/external-baseline/eac3-transient-stereo-128/` | The local DEE set (`--gold`) |
| `gen_object_fixture.py` | `testdata/object-fixture/`: `dee_joc_514.ec3`, `dee_joc_714.ec3` and `dee_joc_916.ec3` | **Dolby DEE**, numpy |
| `gen_ac4_baseline.py` | `testdata/external-baseline/ac4-*/dee.ac4`, `ac4-manifest.json` and the digests in `testdata/ac4/` | **Dolby DEE**, numpy, `ffmpeg`, `--cli` |
| `gen_ac4_presentation_sources.py` | Six substreams in `testdata/ac4/presentations/sources/` | `--cli` |
| `gen_baremetal_fixture.py` | `testdata/baremetal/fixture.hpp`, for the small decoder. `atmos_height_scene.txt` has the object positions. | `--forge` |
| `gen_baremetal_ac4_fixture.py` | `firmware/baremetal/ac4_fixture.hpp` | `--forge` |
| `gen_device_streams.py` | `firmware/hearth-sink/www/` and its `streams.json`. `tools/checks/check_stream_set.py` examines them. | `--forge`, numpy |
| `gen_conformance_vectors.py` | The conformance vectors in `--out`, and a `.tar.gz` with `--archive` | `--cli` |
| `gen_karaoke_example.py` | `examples/karaoke/auld-lang-syne/`. `--check` compares the files. | Python only. The stream needs `--forge`. |
| `gen_karaoke_duet_example.py` | `examples/karaoke/leave-her-johnny/`. `--check` compares the files. | Python only. The stream needs `--forge`. |
| `gen_atmos_demo_track.py` | A free Atmos piece of 72 s (E-AC-3 JOC, 768 kb/s, nine objects), as `.ec3` and `.m4a`. It is not in the repository. | numpy, scipy, `ffmpeg`, `--forge` |

**Protected files:**

| Script | Result | What it needs |
| --- | --- | --- |
| `cenc_make_protected.py` | A protected MP4 (Common Encryption) from a clear one, with all four schemes. `--profile dolby-ott` uses the layout of the public OTT audio of Dolby. It is not a reference for the standard. | `cryptography` |
| `gen_cenc_reader_fixtures.py` | Seven small MP4 files in `libs/containers/fuzz/seeds/fuzz_mp4_demux/`: three with `--set refusal`, and four with `--set dolby-ott`. `--check` compares the files. | `--forge`, `cryptography` |
| `gen_protected_fixtures.py` | `testdata/protected/`: MP4, IAMF, WebM and MPEG-TS files that Shaka Packager, GPAC and this project encrypted, with their clear streams. `keys.txt` in the same directory has the keys, which are test values. | **Shaka Packager**, **GPAC**, `ffmpeg`, `--forge`, `cryptography` |

**Tables and text:**

| Script | Result | What it needs |
| --- | --- | --- |
| `gen_aht_tables.py`, `gen_bitalloc_tables.py` | `aht_tables.hpp` and `bitalloc_tables.hpp` in `libs/ac3/include/iclforge/ac3/core/` | The text of the standard |
| `gen_joc_tables.py` | `joc_tables.hpp` in `libs/ac3/include/iclforge/ac3/oba/` | The text and the archive of the standard |
| `gen_ac4_tables.py` | `libs/ac4/src/core/tables/` | The text and the archives of TS 103 190 (`--spec-dir`) |
| `gen_ac4_reference_tables.py` | `tools/references/ac4_tables.py`. We wrote it separately from `gen_ac4_tables.py`, so an error in one of them causes a difference. | The same |
| `gen_mdct_goldens.py` | `testdata/mdct_goldens.hpp` | numpy |
| `gen_qmf_prototype.py` | `libs/dsp/src/qmf_prototype.hpp`, a filter of our own design | numpy |
| `gen_ac4_qmf_twiddles.py` | `libs/dsp/src/tiered/tables/qmf_twiddles.hpp`. `--check` compares it. | Python only |
| `gen_ac4_fixed_tables.py` | `libs/dsp/src/tiered/tables/qmf_tables_fixed.hpp`, from the `float` tables. `--check` compares it. | Python only |
| `gen_ac4_transform_tables.py` | `libs/dsp/src/tiered/tables/transform_tables.hpp`. `--check` compares it. | Python only. Run it on the platform that wrote the file, because it uses `cos` and `sin` of the C library. |
| `gen_esp_idf_notices.py` | `notices/licences/ESP-IDF-components.txt`, the licences of the parts in the ESP32 images | The ESP-IDF components |
| `gen_pseudo_locale.py` | `apps/forge/gui/assets/translations/forge_gui_xx.ts` | Python only |

To make the recordings again:

```bash
python tools/generators/gen_programme_fixtures.py --source-dir /path/to/sources
```

If a source is not there, the script prints its URL. If the result is different, increase `CORPUS_VERSION` and run `python tools/checks/check_corpus.py`.

**Do not run the DEE scripts in CI.** DEE is commercial software, and its licence for this project ended on 2026-11-06. `gen_external_baseline.py`, `gen_dee_gold.py`, `gen_ac4_baseline.py` and `gen_object_fixture.py` stop if `GITHUB_ACTIONS` is set.

`gen_dee_gold.py` made about 1,100 streams on a local disk, with a manifest. These groups are special:

| Group | Content |
|---|---|
| `truehd-fixtures`, and four short streams | They are in the repository, in `testdata/truehd-dee/`, with their sources and the logs of DEE. `--fixtures-out DIR` writes this copy for `tools/checks/score_truehd_decode.py --set`. |
| `truehd-long` | Programmes of 300 s, in a second directory |
| `truehd-last` | Impulses and tones at 96 kHz, tones with and without `--optimize-data-rate`, and the dialnorm and DRC profiles |
