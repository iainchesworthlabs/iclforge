# TrueHD encoder and decoder against FFmpeg and DEE

!!! note "Measured on 2026-10-31, on one Windows computer"
    You can run the scripts again: [`compare_truehd_encoders.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/checks/compare_truehd_encoders.py) for the size, and [`compare_truehd_decoders.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/checks/compare_truehd_decoders.py) for the decoder speed and for damaged streams. `iclforge-bench`, `iclforge-perf` and `iclforge-membench` measure the library itself ([Performance trend](performance-trend.md)).

TrueHD is lossless. A correct stream decodes to its source, so two correct encoders are different only in size.

This page compares only the streams that decode to their source. FFmpeg's strict decode checks each stream, and the forge decoder also checks the forge streams. A `*` shows a stream that does not decode to its source. The ratios and the totals do not include it.

## Encoder size

**Method.**

| Encoder | How it makes the stream |
|---|---|
| forge | `forge truehd-encode`, with a restart interval of 128 units, a FIR order of 8 or less, pair matrices, and its own check on |
| FFmpeg | `-c:a truehd -strict -2` |
| DEE | DEE 6.5.4 made the 13 streams in `testdata/truehd-dee` on 2026-10-29. Its licence ended on 2026-11-06. |

The scripts only count the bytes of the DEE streams, and read the summary that `forge probe` prints. The ratio is the forge size divided by the other size. If it is less than 1, forge is smaller.

**Sources.** The first 13 sources are 0.08 to 0.25 s long. The other rows use audio from `testdata/audio` (`--programme`), and are 1.5 to 10 s long. It is a music recording, a speech recording and a 5.1 reference programme, all with 16 bits at 48 kHz. These rows have limits:

- The rows with 24 bits contain 16-bit audio. The encoder removes the empty bits, so the size is the same as for 16 bits.
- The 7.1 rows are the 5.1 programme with its first two channels repeated.
- FFmpeg made the 96 and 192 kHz rows from the 48 kHz recordings.

The film and concert table below has real 24-bit and 7.1 audio. There is no result for 24-bit speech ([ERRATA question 92](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md)).

| Source | Rate | Ch | Bits | s | DEE | FFmpeg | forge | forge/FFmpeg | forge/DEE | bit-exact |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| thd-fx-8ch-tones-48k24-dmx6-dmx2 (3 presentations) | 48000 | 8 | 24 | 0.25 | 108,146 | 73,664 * | 59,802 | - | 0.553 | yes |
| thd-fx-6ch-music-48k24 | 48000 | 6 | 24 | 0.25 | 58,688 | 63,254 | 56,672 | 0.896 | 0.966 | yes |
| thd-fx-2ch-music-48k24 | 48000 | 2 | 24 | 0.25 | 16,384 | 19,650 | 16,218 | 0.825 | 0.99 | yes |
| thd-fx-2ch-music-96k24 | 96000 | 2 | 24 | 0.25 | 47,602 * | 58,620 | 54,624 | 0.932 | - | yes |
| thd-fx-8ch-tones-96k24 | 96000 | 8 | 24 | 0.125 | 87,880 * | 64,248 * | 46,532 | - | - | yes |
| thd-fx-2ch-tones-48k16 | 48000 | 2 | 16 | 0.25 | 9,140 | 13,896 | 9,116 | 0.656 | 0.997 | yes |
| thd-fx-2ch-tones-48k20 | 48000 | 2 | 24 | 0.25 | 16,298 | 19,598 | 9,954 | 0.508 | 0.611 | yes |
| thd-fx-2ch-music-48k24-drc-film_standard | 48000 | 2 | 24 | 0.25 | 16,384 | 19,650 | 16,218 | 0.825 | 0.99 | yes |
| thd-fx-2ch-music-48k24-timecode (embed-timecode, timecode-frame-rate) | 48000 | 2 | 24 | 0.25 | 16,400 | 19,650 | 16,218 | 0.825 | 0.989 | yes |
| thd-len-2ch-48k-12000 | 48000 | 2 | 24 | 0.25 | 25,574 | 30,560 | 15,498 | 0.507 | 0.606 | yes |
| thd-len-2ch-48k-12001 | 48000 | 2 | 24 | 0.25 | 25,100 | 30,928 | 17,868 | 0.578 | 0.712 | yes |
| thd-len-2ch-48k-12039 | 48000 | 2 | 24 | 0.251 | 24,980 | 30,792 | 15,656 | 0.508 | 0.627 | yes |
| thd-len-2ch-48k-4001 | 48000 | 2 | 24 | 0.083 | 10,152 | 10,766 | 7,124 | 0.662 | 0.702 | yes |
| music-20-48-24 | 48000 | 2 | 24 | 10 | - | 896,644 | 759,458 | 0.847 | - | yes |
| music-20-48-16 | 48000 | 2 | 16 | 10 | - | 896,644 | 759,458 | 0.847 | - | yes |
| music-20-44-24 | 44100 | 2 | 24 | 10 | - | 1,733,984 | 1,601,200 | 0.923 | - | yes |
| music-20-96-24 | 96000 | 2 | 24 | 10 | - | 2,648,500 | 2,452,358 | 0.926 | - | yes |
| music-20-192-24 | 192000 | 2 | 24 | 5 | - | 1,754,208 | 1,865,906 | 1.064 | - | yes |
| speech-10-48-24 | 48000 | 1 | 24 | 10 | - | 550,498 | 500,996 | 0.91 | - | yes |
| speech-20-48-24 | 48000 | 2 | 24 | 10 | - | 565,948 | 501,772 | 0.887 | - | yes |
| ref-51-48-24 | 48000 | 6 | 24 | 1.5 | - | 352,378 | 298,558 | 0.847 | - | yes |
| ref-51-48-16 | 48000 | 6 | 16 | 1.5 | - | 352,378 | 298,562 | 0.847 | - | yes |
| ref-51-96-24 | 96000 | 6 | 24 | 1.5 | - | 1,210,068 | 1,159,498 | 0.958 | - | yes |
| ref-51-192-24 | 192000 | 6 | 24 | 1.5 | - | 1,699,984 | 1,953,462 | 1.149 | - | yes |
| ref-71-48-24 | 48000 | 8 | 24 | 1.5 | - | 731,874 * | 469,266 | - | - | yes |
| ref-71-96-24 | 96000 | 8 | 24 | 1.5 | - | 1,111,560 * | 1,449,674 | - | - | yes |

\* The stream does not decode to the source.

| Total | forge | Other encoder | Ratio |
|---|---:|---:|---:|
| 22 rows with a correct FFmpeg stream | 12,386,406 bytes | 12,978,598 bytes | 0.954 |
| 11 rows with a correct DEE stream | 240,344 bytes | 327,246 bytes | 0.734 |

**Film, concert and speech audio.** The owner measured these 24-bit excerpts on a local computer. The audio has a copyright, so it is not in the repository. FFmpeg decoded all the sources. Each forge stream decodes to its source, in the forge decoder and in FFmpeg's strict decode.

| Rows | Source |
|---|---|
| film 5.1, film 7.1 | Six excerpts of 45 s at 48 kHz, from the DTS-HD MA track of one disc and the TrueHD tracks of two discs |
| film 96 kHz | Eight excerpts of 40 s from the 7.1 TrueHD track of a disc. The stereo and 5.1 rows use some of its channels. There is almost no audio above 24 kHz. |
| concert | Excerpts of 40 s from a concert release. The 5.1 and stereo rows at 48 kHz use some channels of its TrueHD 7.1 track. The rows at 96 and 192 kHz use its FLAC stereo tracks. |
| animated film | Excerpts of 30 s from the 5.1 TrueHD tracks of a disc |
| concert film music | Excerpts of 40 s from a lossless DTS-HD MA 5.1 track and a FLAC stereo track |
| interview speech | Excerpts of 40 s from a lossy AC-3 commentary track. This is a test signal, not a 24-bit recording. |

The command is `compare_truehd_encoders.py --set none --corpus DIR`.

| Source | Ch | s | FFmpeg | forge | forge/FFmpeg | forge, of the 24-bit PCM |
|---|---:|---:|---:|---:|---:|---:|
| film 5.1 (DTS-HD MA) a | 6 | 45 | 18,641,394 | 17,670,578 | 0.948 | 45.4% |
| film 5.1 (DTS-HD MA) b | 6 | 45 | 18,179,952 | 17,334,296 | 0.953 | 44.6% |
| film 7.1 (TrueHD) F a | 8 | 45 | 17,681,218 * | 11,647,988 | - | 22.5% |
| film 7.1 (TrueHD) F b | 8 | 45 | 17,525,586 * | 11,332,580 | - | 21.9% |
| film 7.1 (TrueHD) G a | 8 | 45 | 16,358,580 * | 13,383,746 | - | 25.8% |
| film 7.1 (TrueHD) G b | 8 | 45 | 17,919,668 * | 14,573,614 | - | 28.1% |
| film 96 kHz stereo H a | 2 | 40 | 7,302,522 | 6,516,698 | 0.892 | 28.3% |
| film 96 kHz stereo H c | 2 | 40 | 4,882,172 | 4,120,022 | 0.844 | 17.9% |
| film 96 kHz 5.1 H a | 6 | 40 | 16,900,140 | 15,899,768 | 0.941 | 23.0% |
| film 96 kHz 5.1 H c | 6 | 40 | 12,129,056 | 10,969,150 | 0.904 | 15.9% |
| film 96 kHz 7.1 H a | 8 | 40 | 32,347,542 * | 20,764,856 | - | 22.5% |
| film 96 kHz 7.1 H b | 8 | 40 | 33,913,138 * | 23,047,752 | - | 25.0% |
| film 96 kHz 7.1 H c | 8 | 40 | 25,857,542 * | 13,769,546 | - | 14.9% |
| film 96 kHz 7.1 H d | 8 | 40 | 28,795,906 * | 16,848,970 | - | 18.3% |
| concert stereo 192 kHz a | 2 | 40 | 27,209,944 | 27,711,254 | 1.018 | 60.1% |
| concert stereo 192 kHz b | 2 | 40 | 26,556,322 | 27,527,458 | 1.037 | 59.7% |
| concert stereo 48 kHz a | 2 | 40 | 7,248,272 | 6,834,960 | 0.943 | 59.3% |
| concert stereo 48 kHz b | 2 | 40 | 7,351,392 | 6,806,874 | 0.926 | 59.1% |
| concert 5.1 48 kHz a | 6 | 40 | 16,016,666 | 15,242,040 | 0.952 | 44.1% |
| concert 5.1 48 kHz b | 6 | 40 | 16,198,998 | 15,280,502 | 0.943 | 44.2% |
| concert 7.1 48 kHz a | 8 | 40 | 20,693,566 * | 20,369,902 | - | 44.2% |
| concert 7.1 48 kHz b | 8 | 40 | 20,944,280 * | 19,535,482 | - | 42.4% |
| concert stereo 96 kHz a | 2 | 40 | 16,336,062 | 15,901,132 | 0.973 | 69.0% |
| concert stereo 96 kHz b | 2 | 40 | 16,381,882 | 15,936,542 | 0.973 | 69.2% |
| animated film 5.1 192 kHz a | 6 | 30 | 31,039,412 | 30,960,312 | 0.997 | 29.9% |
| animated film 5.1 192 kHz b | 6 | 30 | 33,532,106 | 33,852,302 | 1.010 | 32.7% |
| animated film 5.1 48 kHz a | 6 | 30 | 5,985,704 | 5,439,014 | 0.909 | 21.0% |
| animated film 5.1 48 kHz b | 6 | 30 | 6,657,122 | 6,009,284 | 0.903 | 23.2% |
| concert film music stereo a | 2 | 40 | 9,481,444 | 8,911,356 | 0.940 | 77.4% |
| concert film music stereo b | 2 | 40 | 8,756,348 | 8,195,840 | 0.936 | 71.1% |
| concert film music 5.1 a | 6 | 40 | 23,602,014 | 22,430,872 | 0.950 | 64.9% |
| concert film music 5.1 b | 6 | 40 | 21,438,178 | 20,327,922 | 0.948 | 58.8% |
| interview speech stereo (lossy source) a | 2 | 40 | 7,163,690 | 6,153,936 | 0.859 | 53.4% |
| interview speech stereo (lossy source) b | 2 | 40 | 6,879,108 | 5,751,694 | 0.836 | 49.9% |

A 7.1 file with the standard channel mask has BL and BR before SL and SR. TrueHD has Ls and Rs before Lrs and Rrs. `forge decode` writes the order of the mask, as FFmpeg does, so its output has the order of the source. If a source has no mask, forge reads it in the TrueHD order. Then the last four channels of the output are in a different order. The script knows this order.

**What it shows.**

| Audio | forge size, compared with FFmpeg |
|---|---|
| The 13 short sources | 0.507 to 0.932 |
| The programme rows, 44.1 to 96 kHz | 0.85 to 0.96 |
| Film 5.1 at 48 kHz | 0.95 |
| Film at 96 kHz, stereo and 5.1 | 0.84 to 0.94 |
| Concert at 48 kHz, stereo and 5.1 | 0.93 to 0.95 |
| Concert at 96 kHz | 0.97 |
| Concert at 192 kHz | 1.02 and 1.04 |
| Programme at 192 kHz | 1.064 stereo, 1.149 for 5.1 |
| Animated film 5.1 | 0.90 to 0.91 at 48 kHz, 0.997 and 1.010 at 192 kHz |
| 7.1 | No ratio, because the FFmpeg streams do not decode to the source |

- **At 192 kHz, forge is larger than FFmpeg.** The specification limits the filter order to 4 at that rate, and FFmpeg uses order 7 ([ERRATA entries 35 and 96](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md)).
- **Compared with DEE, forge is smaller on each row with a correct DEE stream** (0.553 to 0.997). Most of that difference comes from the tone and length sources. On the two real music sources, forge is 1% and 3.4% smaller. The rows at 0.997 and 0.990 are almost equal.
- **The DEE streams at 96 kHz do not decode to their source.** The difference is about -47 dB ([ERRATA entry 50](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md)). Do not compare their size.
- **Each channel has its own shift and step.** On the 5.1 music source, some channels have 16 bits and others have 24 bits. The encoder does not send the empty bits of the 16-bit channels ([ERRATA entry 90](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md)). A test checks this. The checks of a pull request fail if one of the 13 sources becomes larger than the FFmpeg or the DEE stream.
- **At 192 kHz with three or more channels, forge writes two substreams.** FFmpeg 8.0.1 refuses such a stream with one substream. This is provisional until the owner confirms it (ERRATA entry 90).

Two other methods are not in the encoder, because they give almost no improvement:

| Method | Result |
|---|---|
| A FIR filter from the covariance method | The 96 kHz music changed by 0.04% |
| The IIR filter of the format | 99.7% to 100.0% of the bits on 13 real recordings (`tools/checks/estimate_truehd_iir_gain.py`, [ERRATA question 91](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md)). It saves 3.7% at 96 kHz and 11% at 192 kHz only on audio that FFmpeg made from 48 kHz. |

**Against the encoder of a disc.** forge encoded the two TrueHD tracks of the animated film again. The forge access unit is 0.990 of the size on the disc at 192 kHz, and 0.995 at 48 kHz. The two tracks have two substreams, of 2 and 6 channels, the same as forge writes ([ERRATA entry 97](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md)).

## Decoder speed

The table compares `forge decode IN OUT.wav` with `ffmpeg -f truehd -i IN -f null -`, on the forge streams. Each value is the fastest of 9 runs. The times include the start of the program. For the short streams, that is most of the time. forge also writes a WAV file, and FFmpeg does not.

| Stream | Audio s | forge ms | FFmpeg ms | forge x real time | FFmpeg x real time |
|---|---:|---:|---:|---:|---:|
| music-20-48-24 | 10 | 50.1 | 128.8 | 199.7 | 77.6 |
| music-20-96-24 | 10 | 77.6 | 134.1 | 128.8 | 74.6 |
| ref-51-48-24 | 1.5 | 33.7 | 67 | 44.6 | 22.4 |
| ref-51-96-24 | 1.5 | 46 | 75.2 | 32.6 | 19.9 |
| music-20-192-24 | 5 | 68.3 | 106.6 | 73.2 | 46.9 |
| ref-71-48-24 | 1.5 | 36.4 | 69.7 | 41.2 | 21.5 |

`iclforge-bench` measures the decoder and the encoder with no file and no program start. Each value is the fastest of five runs. Other programs used the computer, so a value can change by a third from run to run.

| Workload | Microseconds an access unit | Times real time |
|---|---:|---:|
| `truehd_stereo_decode` | 1.44 | 578 |
| `truehd_51_decode` | 4.04 | 206 |
| `truehd_71_decode` (the rear surrounds repeat two channels) | 5.55 | 150 |
| `truehd_51_96k_decode` | 7.60 | 110 |
| `truehd_stereo_192k_decode` | 4.87 | 171 |
| `truehd_stereo_encode` | 21.4 | 39 |
| `truehd_51_encode` | 57.3 | 14.5 |
| `truehd_71_encode` | 77.2 | 10.8 |
| `truehd_51_96k_encode` | 97.2 | 8.6 |
| `truehd_stereo_192k_encode` | 53.7 | 15.5 |

The rear surrounds of `truehd_71_decode` repeat two channels.

FFmpeg decoded the same 5.1 stream 40 times (`-stream_loop 40`) at about 140 times real time. This is not the same measurement as `iclforge-bench`. Use the first table to compare the two decoders. The values for Windows, macOS and ARM in CI are on [Performance trend](performance-trend.md).

## Damaged streams

This test makes one change to a 5.1 stream of 72,000 frames, and then decodes it.

| Column | Decoder |
|---|---|
| forge | `forge decode`. It stops at the first error. |
| forge lenient | `truehd-check=lenient`. It counts the error and continues. |
| FFmpeg | The usual options |
| FFmpeg strict | `-xerror -err_detect crccheck+bitstream+buffer+explode` |

The stream is `ref-51-48-24`. Each cell has four values:

1. The exit status
2. The frames written
3. The frames equal to the source
4. The longest run of incorrect or missing frames

| Damage | forge | forge lenient | FFmpeg | FFmpeg strict |
|---|---|---|---|---|
| drop-unit | exit 2, 2,560, 2,560, 69,440 | exit 0, 69,520, 69,440, 2,560 | exit 0, 69,840, 69,440, 2,560 | exit 3199971767, 2,560, 2,560, 69,440 |
| drop-unit-late | exit 2, 10,200, 5,240, 66,760 | exit 0, 71,960, 67,000, 5,000 | exit 0, 71,960, 67,000, 5,000 | exit 0, 71,960, 67,000, 5,000 |
| zero-unit | exit 2, 2,560, 2,560, 69,440 | exit 0, 69,440, 69,440, 2,560 | exit 0, 71,960, 69,440, 2,560 | exit 3199971767, 2,560, 2,560, 69,440 |
| flip-payload | exit 2, 2,560, 2,560, 69,440 | exit 0, 72,000, 69,455, 1,523 | exit 0, 72,000, 69,455, 1,523 | exit 0, 72,000, 69,455, 1,523 |
| flip-sync | exit 2, 5,120, 5,120, 66,880 | exit 0, 66,880, 66,880, 5,120 | exit 0, 66,880, 66,880, 5,120 | exit 0, 66,880, 66,880, 5,120 |
| insert-junk | exit 2, 2,560, 2,560, 69,440 | exit 0, 69,440, 69,440, 2,560 | exit 0, 69,440, 69,440, 2,560 | exit 0, 69,440, 69,440, 2,560 |
| junk-prefix | exit 0, 72,000, 72,000, 0 | exit 0, 72,000, 72,000, 0 | exit 0, 72,000, 72,000, 0 | exit 0, 72,000, 72,000, 0 |
| truncate | exit 2, 5,240, 5,240, 66,760 | exit 0, 5,240, 5,240, 66,760 | exit 0, 5,240, 5,240, 66,760 | exit 0, 5,240, 5,240, 66,760 |

**What it shows, and what it does not.**

- **The two decoders recover equally well.** If forge continues after the error, it recovers the same frames as FFmpeg in each case.
- **A changed bit in the audio data gives different results.** FFmpeg shows a warning, writes 2,545 incorrect frames, and exits with status 0. The strict options do not change this. forge stops at that unit and exits with status 2. In lenient mode, forge does the same as FFmpeg and counts the error. A test changes 48 bits in a real stream, and forge refuses all 48.
- **The exit status is different.** forge refuses each type of damage except data before the first unit, which all the decoders ignore. FFmpeg exits with status 0 for all of them. FFmpeg strict refuses only a missing unit and a unit of zeros.

You can select how forge handles an error, with `truehd-check`.

## What is not measured

- 24-bit speech from a lossless source
- The speed of DEE ([ERRATA question 94](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md))
- Memory. The TrueHD rows of `iclforge-membench` are on [Performance trend](performance-trend.md).
- Other computers, macOS, ARM and small devices
- Float or fixed-point versions. The decoder uses only exact integers. The analysis of the encoder uses `double`, and one AVX2 function counts the bits. A test shows that this function gives the same bits.

## Run it again

```
python tools/checks/compare_truehd_encoders.py --forge build/bin/forge --programme
python tools/checks/compare_truehd_encoders.py --forge build/bin/forge --set D:/ac3bld/dee-gold   # the full set, on the owner's machine
python tools/checks/compare_truehd_decoders.py --forge build/bin/forge
```

| Tool | Version |
|---|---|
| forge | 0.10.0-beta.1+5866 |
| FFmpeg | 8.0.1, gyan.dev full build |
| DEE | 6.5.4 |
| Computer | Windows 11, MSVC 14.51 Release, AMD Ryzen 9 5950X (16 cores) |
