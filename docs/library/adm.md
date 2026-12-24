# ADM / BW64 reading and writing: `iclforge::adm`

`iclforge/adm/ac3adm.hpp`, in the library `iclforge::adm`, reads and writes BW64/RF64 files with the Audio Definition Model (ADM). Netflix and Apple use this format for the delivery of Atmos masters. This part of the library does not use `iclforge::ac3`, and does not know AC-3, E-AC-3 or JOC.

| Task | Where |
|---|---|
| Read a file and examine its graph | This page, and [`examples/read_adm.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/read_adm.cpp) |
| Write a file | [Writing](#writing) |
| Map ADM to the Atmos encoder, or decoded objects to ADM | [ADM → Atmos bridging](adm-bridge.md) |
| All the steps from a master to a DD+ JOC stream | `forge atmos-adm` ([Commands](../forge/cli/commands.md)), and [`examples/encode_adm.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/encode_adm.cpp) |
| From a decoded stream to an ADM file | `forge decode ... adm_out` |

**The library is off by default.** It needs `ICLFORGE_BUILD_ADM=ON`, and the vcpkg feature `adm` for Boost ([`vcpkg.json`](https://github.com/iainchesworthlabs/iclforge/blob/main/vcpkg.json)):

```bash
cmake --preset config-windows-msvc-debug -DICLFORGE_BUILD_ADM=ON -DVCPKG_MANIFEST_FEATURES=adm
```

The other targets do not need it, and their build is the same with and without it. [Why opt-in](#why-opt-in) gives the reason.

```cpp
const auto document = iclforge::adm::parse_bw64(fixture_path);
if (!document) {
    fmt::printf("parse_bw64 failed: %.*s\n", static_cast<int>(iclforge::adm::describe(document.error()).size()),
                iclforge::adm::describe(document.error()).data());
    return 1;
}
```

```cpp
for (const auto& programme : document->model.programmes) {
    fmt::printf("  programme %s (%s) -> %zu content(s)\n", programme.id.c_str(), programme.name.c_str(),
                programme.content_refs.size());
}
for (const auto& object : document->model.objects) {
    fmt::printf("  object %s (%s), start=%.5fs, %zu track UID ref(s)\n", object.id.c_str(), object.name.c_str(),
                object.start_s, object.track_uid_refs.size());
}
```

Full program: [`examples/read_adm.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/read_adm.cpp). It writes a small BW64 file, reads it, and shows the contents. The file is from the "Car" example of ITU-R BS.2076-2, because we do not have a licence to distribute a real master.

## What gets parsed

**The container** (ITU-R BS.2088-1, Annex 1):

- `<fmt >` and `<data>`, with integer PCM (8, 16, 24 and 32 bits) and IEEE float (32 and 64 bits)
- `<ds64>`, the table of 64-bit sizes in `RF64` and `BW64` files
- `<chna>`, which connects track numbers to ADM IDs
- `<axml>`, the ADM document in XML.

A file with a `RIFF` header is also correct. Many masters are below 4 GB and have this header.

**The graph** (ITU-R BS.2076-2, Annex 1):

- `audioProgramme`, `audioContent` and `audioObject`
- `audioPackFormat` and `audioChannelFormat`, with the `audioBlockFormat` elements
- `audioStreamFormat`, `audioTrackFormat` and `audioTrackUID`.

An `audioBlockFormat` has the position, the gain and the size, `channelLock`, `jumpPosition`, `zoneExclusion`, `objectDivergence`, `screenRef` and `headLocked`. It also has the HOA fields, and the output channel and coefficients of a Matrix block.

[`iclforge/adm/model.hpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/adm/include/iclforge/adm/model.hpp) lists the elements that the model has. It leaves out these, because no Atmos or AC-4 encode uses them:

- the loudness metadata, because `iclforge::ac3::meta::loudness` measures the loudness
- the time and reference screen of `audioProgramme`, the dialogue, the interaction ranges, the labels, `headphoneVirtualise`, `frequency`, and the position limits of DirectSpeakers.

**Elements that this library reads itself.** libadm does not read or write some elements. Thus `parse_bw64` reads the `<axml>` text a second time (`libs/adm/src/adm_xml_extras.cpp`), after libadm accepts the document. It adds these to the model:

| Element | Contents |
|---|---|
| `<zoneExclusion>` | The `zone` elements of each block, with the label and the six Cartesian limits |
| Matrix blocks (`AC_0002xxxx`) | The time, the gain, the importance, the output channel, `jumpPosition` and the coefficients. The reader also accepts the older `outputChannelIDRef`, as BS.2076-3 Table A1-15 specifies. |
| References of a Matrix pack (Table A1-24) | `encodePackFormatIDRef`, `decodePackFormatIDRef`, `inputPackFormatIDRef` and `outputPackFormatIDRef` |
| HOA packs (Table A1-25) | `normalization`, `nfcRefDist` and `screenRef`, as elements (the standard) or as attributes (libadm) |

- A Matrix coefficient names the `audioChannelFormatID` that it reads. Its `gain` is linear, its `phase` is in degrees and its `delay` is in milliseconds. A `*Var` value is the name of a variable for a renderer, and the library does not replace it.
- This second read does not validate the elements, and the library does not apply a matrix ([the bridge](adm-bridge.md#what-does-not-get-mapped)).
- `write_bw64` adds the same elements to the output of libadm.

**The common definitions.** The model always includes the "common definitions" of BS.2076-2 Annex A. libadm starts each document with about 940 of these standard formats. Thus a file can refer to `AP_00010002` and not define it. As a result, `model.pack_formats`, `channel_formats`, `stream_formats` and `track_formats` have more than the contents of the file. `model.programmes`, `contents`, `objects` and `track_uids` have only the contents of the file.

**The result.** An `AdmDocument` has three parts:

- `model`: the graph
- `chna`: one `ChnaEntry` for each row of the table
- `audio`: the PCM, with one `std::vector<float>` for each channel, from -1 to 1.

**Errors.** `AdmError` has these values. The two libraries below this one give few details, and thus most errors are one of the first four:

| Error | Cause |
|---|---|
| `kCannotOpen` | The container is incorrect or too short |
| `kNotRiff` | The file is not a RIFF, RF64 or BW64 file |
| `kMalformedXml` | The `axml` is not correct XML |
| `kMalformedAdm` | The XML is not a correct ADM document |
| `kOther` | All other errors |

[`iclforge/adm/ac3adm.hpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/adm/include/iclforge/adm/ac3adm.hpp) has the full list. The comments in [`libs/adm/src/adm.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/adm/src/adm.cpp) show which exception becomes which error.

## Writing

`write_bw64(path, document)` is the inverse of `parse_bw64`. It builds a libadm document from the `AdmModel`, writes it as XML, and writes the BW64 file with libbw64.

- The default is 24-bit integer PCM (`iclforge::adm::kWriteBitDepth`).
- `AdmWriteOptions{.bit_depth, .float_samples}` selects 16, 24 or 32-bit integers, or 32 or 64-bit float. For other values, the error is `AdmWriteError::kInvalidOptions`, and there is no file.
- The sample rate has its full 32 bits.

```cpp
iclforge::adm::AdmDocument document;
// ... populate document.model / document.chna / document.audio ...
const auto written = iclforge::adm::write_bw64(path, document);
if (!written) {
    fmt::printf("write_bw64 failed: %.*s\n", static_cast<int>(iclforge::adm::describe(written.error()).size()),
                iclforge::adm::describe(written.error()).data());
    return 1;
}
```

**The IDs in the file are not your IDs.** The `id` and `uid` strings of the model only connect the elements. You can use any strings that are different from each other. libadm makes the correct BS.2076-2 IDs (`adm::reassignIds()`), and `write_bw64` puts them into `<chna>`. Thus you can leave `ChnaEntry::track_ref` and `pack_ref` empty.

**`bitDepth` and `sampleRate`.** The writer sets the `bitDepth` of each `audioTrackUID` to the value of the `<fmt >` chunk, and ignores `AudioTrackUid::bit_depth`. The Dolby Atmos Master ADM Profile wants these two to agree, and Dolby Encoding Engine refuses a master without `bitDepth`. The writer takes `sampleRate` from the model if `has_sample_rate` is set. In a file that you read, the two attributes are optional (BS.2076-2 §5.9). `has_sample_rate` and `has_bit_depth` show if they were there.

**What it writes.** It writes all of the model:

- `audioObject` and `audioPackFormat` elements, which can contain others of the same type
- all the types: `DirectSpeakers`, `Objects`, `HOA`, `Binaural` and `Matrix`
- polar and Cartesian positions.

`iclforge::adm::write()` always writes the full sequence of `audioStreamFormat` and `audioTrackFormat`. BS.2076-2 has a shorter form for PCM, but libadm then gives each channel the ID `AC_00000000`, which means "ignore this element".

libadm does not write the full Matrix blocks and HOA packs. This library adds the missing parts to the text after each element has its final ID.

**Errors.** `AdmWriteError::kInvalidDocument` has these causes:

- a reference, a Matrix coefficient or a Matrix pack that names an element that does not exist
- `audioObject` or `audioPackFormat` elements that contain each other in a loop
- the type `kUnknown` or `kUserCustom`
- an HOA block without its order or degree
- a value that libadm refuses, for example an azimuth above 180 degrees or an importance above 10
- an `audioTrackUID` that names an `audioTrackFormat` and also an `audioChannelFormat`.

An `AudioBlockFormat` with only default values is not an error. Its position is azimuth 0, elevation 0, distance 1. If libadm or libbw64 throws an exception after this step, the error is `kOther`. An example is the 256th `audioTrackFormat` on one `audioStreamFormat`.

## Built on the EBU's own reference implementations

We did not write this library from the standard only, as we did for the others in this project. It is a thin layer on two libraries, which CMake gets with `FetchContent` ([`libs/adm/CMakeLists.txt`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/adm/CMakeLists.txt)):

| Library | Function | Source |
|---|---|---|
| [libbw64](https://github.com/pwnified/libbw64) (Apache-2.0, headers only) | The BW64/RF64 chunks and the PCM | A maintained fork of `github.com/ebu/libbw64`, at a fixed commit |
| [libadm](https://github.com/ebu/libadm) (Apache-2.0) | The ADM model: the parser and the validation | The repository of the EBU |

- The team of the EBU, the BBC and the IRT wrote the two libraries. The same team wrote the ITU-R recommendations BS.2088-1 and BS.2076-2.
- `libs/adm/CMakeLists.txt` gives the reason for the fork. [The threat model](../threat-model.md#adm-xml-and-bw64) tells you what the fixed commit protects.
- [`libs/adm/patch_libbw64.cmake`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/adm/patch_libbw64.cmake) makes two changes to it. It can then read a file that is too short up to its end, and it can decode 64-bit float.

With these libraries, our code only changes the graph into our own types ([`libs/adm/src/adm_model.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/adm/src/adm_model.cpp)). An earlier version had its own container and XML code, and we replaced it.

The public headers do not show the types of the two libraries. The namespace of libadm is `adm`, and ours is `iclforge::adm`. The two have some of the same names, for example `AudioObject`. Thus the code in this project writes `::adm::` for libadm.

## Why opt-in

libadm needs these header libraries from Boost: Optional, Variant, Range, Iterator, Functional, Format, Integer and Rational. (The README of libadm 0.14.0 does not name Integer and Rational, but its headers include them.) The other dependencies of this project are small, and Boost is much larger. Thus `ICLFORGE_BUILD_ADM` is `OFF` by default. Such a build does not look for Boost, and does not get libbw64 or libadm.

- `iclforge::adm` is in the installed package, but **only as a shared library** ([the library overview](index.md)). A static library would leave unresolved symbols from libbw64 and libadm.
- The Android build does **not** have it. `libs/adm/CMakeLists.txt` gives the details.

## PCM formats

The library reads integer PCM (8, 16, 24 and 32 bits) and IEEE float (32 and 64 bits). The two become `float` samples from -1 to 1 in `PcmAudio::channels`. `bits_per_sample` is the width in the file, and does not tell you which of the two it was.

If libbw64 opens a file and then refuses it, the error is `AdmError::kCannotOpen`. Its exceptions do not give more information (refer to the comment on `AdmError` in [`ac3adm.hpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/adm/include/iclforge/adm/ac3adm.hpp)).

Most ADM masters have 16 or 24-bit integers (EBU Tech 3306, and BS.2088-1 Annex 2 §2). There are also masters in float.

---

See also: [File I/O](file-io.md) for ordinary WAV files, which have a different reader. [ADM → Atmos bridging](adm-bridge.md) maps this graph to `iclforge::ac3::oba::AtmosEncoder`, and [Spatial & Atmos objects](spatial-and-atmos.md) describes that encoder.
