# Conformance vectors

This page describes the set of test streams that ICL Forge publishes. Use the set to test a different AC-3 or E-AC-3 decoder.

ATSC and ETSI publish the standards for these codecs, but they do not publish test streams. The test material of Dolby has a licence. This set gives you streams that you can use freely.

The set contains only AC-3 and E-AC-3. It has no AC-4 vector and no TrueHD vector. The TrueHD test streams in [`testdata/truehd/`](https://github.com/iainchesworthlabs/iclforge/tree/main/testdata/truehd) are from FFmpeg, and are not a release file.

## Getting it

Each [GitHub release](https://github.com/iainchesworthlabs/iclforge/releases) contains `iclforge-conformance-vectors-<version>.tar.gz`. It has a signature, a checksum and an attestation, the same as the other release files. See [Releasing](releasing.md#what-gets-published).

## What is in it

The set has 60 streams:

- AC-3 in each coding mode
- E-AC-3 in each layout
- E-AC-3 with each Annex E tool, and with the important combinations
- The two types of variable bit rate
- Each sample rate, which includes the `fscod2` half rates
- Dolby Atmos with objects

Each stream comes with its source PCM, its hashes, and a sentence that tells you which syntax it tests.

```
MANIFEST.json    every vector: what it exercises, its hashes, FFmpeg's ability to read it
README.md        the same usage notes as below, so the bundle stands alone
source/          the PCM each vector was encoded from
vectors/ac3/     AC-3 (A/52 Annex A-D)
vectors/eac3/    E-AC-3 (A/52 Annex E)
vectors/atmos/   E-AC-3 carrying Atmos objects (OAMD + JOC, ETSI TS 103 420)
paths.txt        the authored object-motion keyframes one Atmos vector was built from
```

The set has each layout and each tool at 48 kHz, and each sample rate with two typical layouts. It does not have each combination. For example, it has no 7.1.4 stream at 16 kHz. The manifest also says this.

## Using it to test a decoder

1. Read `exercises` in `MANIFEST.json`. It tells you what the vector tests.
2. Decode the vector.
3. Compare the result with the `source` file. The vectors that `silence` and `atmos` make have no source file.
4. Compare the level of each channel with `decoded_levels`.

`decoded_levels` gives the peak and the RMS of each channel in dBFS. A correct decoder agrees to a small part of a dB. A larger difference, or a level in the wrong channel, is a real error. AC-3 channel names are in the order of A/52 Table 5.8. E-AC-3 channel names are in the order of Table E2.5.

Do not compare your PCM with `decoded_pcm_sha256`. That hash is for the decoder of this project, with the toolchain in `built_with`. Two correct decoders have different last bits. Use the hash only to compare two bundles.

The `ffmpeg` field tells you if FFmpeg can give a second result:

| `support` | Meaning |
|---|---|
| `full` | FFmpeg decodes the audio. You can use it as an independent decoder. |
| `header_only` | FFmpeg reads the frames, but does not decode the audio. |
| `none` | FFmpeg cannot read the stream. |

FFmpeg does not decode four types of stream:

| Type | Limit of FFmpeg |
|---|---|
| A second dependent substream (7.1.4) | `ff_ac3_parse_header` refuses it |
| Enhanced coupling | Its Annex E parser has no syntax for it |
| Transient pre-noise processing | Its Annex E parser has no syntax for it |
| `fscod2` half rates | It reads the frames only. Dolby's Reference Player also refuses the audio. |

For these types, only the decoder of this project checks the vectors. That is a weaker check. [Validation](verification.md#where-the-oracles-dont-reach) has the details.

## What it does not prove

- **The sources are synthetic.** They are sine tones and noise in a limited band. They use each coding tool, but they cannot show an error that occurs only with speech or music. The repository also has free recordings of speech and music, but the generator does not use them.
- **Your decoder can agree with an incorrect encoder.** The vectors come from one encoder. If FFmpeg can read a vector, also compare with FFmpeg.
- **The Atmos vectors have no signature.** A licensed decoder refuses objects that have no signature, and this project has no key. A decoder that does not check the signature can decode them fully. See [Object signing](concepts/object-signing.md).
- **There is no AC-4 vector.** The generator writes only AC-3 and E-AC-3. ETSI publishes no AC-4 test streams. The AC-4 streams in `testdata/` are test inputs, and are not release files. [Validation](verification.md#ac-4) lists the AC-4 checks.

## Hashes are per-toolchain

Compare the hashes of two bundles only if the same toolchain made them.

- With the toolchain in `built_with`, you get the same hashes. `--check-determinism` makes the bundle two times and stops with an error if a hash is different.
- The hashes of decoded PCM are different on x86-64 and arm64. The arm64 decoder has a different last bit in the channels that agree best with FFmpeg. The cause is not known. See [Validation](verification.md#why-arm64-and-x86-64-disagree).
- The hashes of three encoded streams are the same with each toolchain: AC-3, E-AC-3, and E-AC-3 with coupling. `tools/checks/check_cross_platform_hash.py` checks them with SSE2, NEON and the generic code. There is no such check for the streams of this bundle, and a different compiler can change them.

## Regenerating it

```bash
cmake --preset config-linux-gcc && cmake --build --preset build-linux-gcc
python tools/generators/gen_conformance_vectors.py \
    --cli build/config-linux-gcc/bin/forge \
    --out dist/conformance-vectors \
    --check-determinism --archive
```

`--archive` writes the `.tar.gz` file with fixed times, owners and modes, so two equal bundles give two equal archives. The release workflow uses the two options.

To add a vector, add one `Vector(...)` to `build_vector_list()` in the script. Write an `exercises` sentence for it. The script calculates the FFmpeg field from the layout, the tools and the sample rate.

A person maintains the list. If you add a layout or a tool to the encoder, no check tells you that the set has no vector for it. If you change the name of an option, the Linux GCC job on `main` fails. The checks of a pull request do not run the generator.

To add the Atmos vector with a signature, supply a key:

```bash
ICLFORGE_SIGNING_KEY_FILE=/path/to/key python tools/generators/gen_conformance_vectors.py \
    --cli build/config-linux-gcc/bin/forge --out dist/conformance-vectors --sign
```

`--sign` without a key stops with an error. The project does not supply a key.

## Licensing

The encoder of this project made each stream, from PCM that this project made. The set contains nothing from `testdata/external-baseline/`, which has the output of the Dolby and FFmpeg encoders. The licence of the project applies to the bundle.

## See also

- [Validation](verification.md): the limits of each external decoder
- [Threat model](threat-model.md): how the decoder handles data that you do not trust
- [Releasing](releasing.md#what-gets-published): the other release files
