# IAB (SMPTE ST 2098-2) reading and writing: `iclforge::iab`

The library `iclforge::iab` reads and writes the Immersive Audio Bitstream (IAB, SMPTE ST 2098-2:2022). Dolby Atmos cinema masters use this format, and the IMF pipeline of Netflix (SMPTE ST 2067-201) has it in MXF track files. The library links nothing from `iclforge::ac3`, and does not know AC-3, E-AC-3 or JOC.

| Part | Header |
|---|---|
| Read the bitstream | `iclforge/iab/ac3iab.hpp` |
| Read and write MXF Track Files | `iclforge/iab/mxf.hpp` |
| Write the IMF package around a Track File | `iclforge/iab/imf_package.hpp` |
| Write the bitstream | `iclforge/iab/writer.hpp` |
| Decode and encode lossless audio (DLC) | `iclforge/iab/dlc.hpp` |

To encode the beds and objects as Atmos, use `build_iab()` from `iclforge::adm` ([ADM → Atmos bridging](adm-bridge.md#bridging-iab)). The command `forge atmos-iab` does all the steps ([Commands](../forge/cli/commands.md)).

```cpp
const auto frames = iclforge::iab::parse_iabitstream(path);   // a bare elementary .iab file
// or:
const auto frames = iclforge::iab::parse_mxf_iab(path);       // a real IAB Track File (MXF)
if (!frames) {
    fmt::printf("parse failed: %.*s\n", static_cast<int>(iclforge::iab::describe(frames.error()).size()),
                iclforge::iab::describe(frames.error()).data());
    return 1;
}
for (const auto& entry : *frames) {
    fmt::printf("frame: %u Hz, %u-bit, %zu bed(s), %zu object(s)\n", entry.frame.sample_rate,
                entry.frame.bit_depth, entry.frame.beds.size(), entry.frame.objects.size());
}
```

Full program: [`examples/read_iab.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/read_iab.cpp). It writes the same small IAB stream as an elementary file and in an MXF Track File. Then it reads the two, and shows that they are the same.

**The build.** `ICLFORGE_BUILD_IAB` is **on** by default, because the library needs no other library:

```bash
cmake --preset config-windows-msvc-debug   # ICLFORGE_BUILD_IAB=ON by default
```

The vcpkg port and the Conan recipe have it off by default. To add it, use `vcpkg install iclforge[iab]`, or `-o "iclforge/*:iab=True"` ([Using the libraries](index.md)).

`forge atmos-iab` needs a build with `-DICLFORGE_BUILD_ADM=ON`. It writes E-AC-3, or AC-4 objects with `codec=ac4`. Forge GUI does not read IAB.

## What gets parsed

**The elements** (§9 Table 4, and the fields of §10). An `IaFrame` contains these:

- `BedDefinition`, which can contain other `BedDefinition` and `BedRemap` elements
- `ObjectDefinition`, which can contain other `ObjectDefinition` and `ObjectZoneDefinition19` elements
- `AudioDataPCM`, `AuthoringToolInfo` and `UserData`.

The reader converts the positions (§5.4), the gains and the spreads (§5.5) to their final values. [`iclforge/adm/model.hpp`](adm.md) does the same for ADM. [`iclforge/iab/model.hpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/iab/include/iclforge/iab/model.hpp) names the clause for each structure.

**Lossless audio: `AudioDataDLC`** (§9.6, §10.7, Annex B). The reader keeps the coded bytes, and `decode_dlc()` decodes them.

- It has the lattice predictor, with a residual in Rice/Golomb code or direct PCM.
- At 96 kHz, the decoder upsamples a base layer of 48 kHz and adds the extension layer. `DlcDecodeOptions::base_layer_only` decodes the base layer only.
- It uses the integer arithmetic of Annex B, and thus the output is bit-exact. You get 32-bit samples after the `ShiftBits`, or floats from `DlcAudio::normalized()`.
- `decode_audio()` gives the `AudioDataPCM` and the `AudioDataDLC` of a frame together, as `AudioDataPcm`. `build_iab()` uses this.
- In Table 10, the braces of the Rice branch are different for 96 kHz and 48 kHz. `libs/iab/ERRATA.md` tells you which interpretation we use.

**The MXF file** (`mxf.hpp`). ST 2098-2 does not describe MXF. **SMPTE ST 2067-201:2021** ("IMF — Immersive Audio Bitstream Level 0 Plug-in") does, with the MXF standards ST 377-1, ST 379-1, ST 379-2 and ST 336. All five are free from [pub.smpte.org](https://pub.smpte.org).

ST 2067-201 §5.5 puts the full bitstream into **one** KLV value (ST 379-2 §8.4.2). The bytes of this value are the same as those of an elementary `.iab` file. Thus `parse_mxf_iab` does not need the Index Tables:

1. It reads the KLV triplets from the start of the file. It does not accept a Run-In (ST 377-1 §7.2.1).
2. It uses the length of each KLV to go to the next one. It stops at the key of ST 2067-201 Table 4.2.
3. It gives the value to `parse_iabitstream`.

It does not read the Header Metadata, because the key is sufficient to find the audio. The comment at the top of [`libs/iab/src/mxf_reader.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/iab/src/mxf_reader.cpp) has each clause.

## Writing an IMF Track File

`write_mxf_iab(frames, options)` and `write_mxf_iab(path, frames, options)` write the IMF IAB Track File of ST 2067-201. The structure is that of an Essence Component in ST 2067-5:

1. a header partition, with the Primer Pack, the Header Metadata and 8 KiB of fill
2. a body partition with the Index Table
3. a body partition with the audio
4. a footer partition
5. a Random Index Pack.

All partitions are closed and complete, with KAG size 1 and OP1a.

**The Header Metadata** has these parts:

- one Material Package and one File Package, each with a timecode track and the sound track
- the IAB Essence Descriptor, with its IAB Soundfield Label SubDescriptor, and one IAB Channel SubDescriptor for each bed channel (ST 2067-201 Annexes C and E)
- the `ConformsToSpecifications` entry for IMF IAB Track File Level 0.

The Edit Rate is the frame rate of the IAB. One Edit Unit is one Preamble and one IAFrame, and thus the Index Table has one entry for each frame. The Stream Offset of an entry includes the key and the length (5.7.2), and thus the first is 25.

**What the writer refuses.** ST 2067-201 permits less than ST 2098-2. For an incorrect input, the writer gives an error and writes no file:

| Rule | Error |
|---|---|
| The audio is 24 bits | `kBadBitDepth` |
| The audio is `AudioDataPCM` only | `kDlcNotAllowed` |
| There is no `BedRemap` | `kBedRemapNotAllowed` |
| There are no child elements | `kChildElement` |
| A conditional element has the UseCase `0xFF` | `kConditionalElement` |
| The sample rate, bit depth, frame rate, beds and objects do not change | `kInconsistentFrames` |

```cpp
iclforge::iab::MxfWriteOptions options;
options.title = "Feature";                // IAB Soundfield Label SubDescriptor items
options.spoken_language = "en-US";
const auto written = iclforge::iab::write_mxf_iab("feature_iab.mxf", frames, options);
```

`MxfWriteOptions` can also set these:

- the Identification strings and the timestamp
- the reference image edit rate and the audio alignment level of ST 2067-2 Annex E. The defaults are the frame rate and -20 dBFS.
- whether the file has the Channel SubDescriptors (`channel_sub_descriptors`) and the IAB Maximum Object Count (`max_object_count`). Only the 2026 edition of ST 2067-201 has these items. Set the two to `false` for a tool that knows the 2021 edition only.
- a seed for the UUIDs and the package identifier. With a seed, the same input gives the same bytes.

`libs/iab/ERRATA.md` has the interpretations that the writer uses.

**What we examined:**

- `parse_mxf_iab()` reads the files.
- FFmpeg reads the partitions, the Header Metadata, the timecode and the duration. It does not know the IAB Essence Descriptor, and thus shows the audio stream as unsupported.
- The Photon IMF validator of Netflix (5.1.0-rc.3, for ST 2067-201:2026) opens a file with no error. [Validation](../verification.md#imf-iab-track-files) tells you what this includes.

## Writing an IMF package

`write_imf_package(directory, track_file, options)` writes the documents of an Interoperable Master Package (IMP) adjacent to a Track File:

| File | Standard |
|---|---|
| `CPL_<id>.xml`, the Composition Playlist | ST 2067-3:2016, with the `IABSequence` of ST 2067-201 |
| `PKL_<id>.xml`, the Packing List, with the size and the SHA-1 of each file | ST 2067-2:2020 |
| `ASSETMAP.xml`, the Asset Map | ST 429-9:2014. This edition has no `VOLINDEX.xml`, and thus the function does not write one |

The function reads the duration, the rate, the ID and the essence descriptor from the MXF file. Thus the file can come from `write_mxf_iab()` or from a different tool. `read_iab_track_file_info()` gives you the same data. In the CPL, the descriptor is a RegXML fragment (ST 2001-1).

**Pictures.** ST 2067-2 permits a composition only with one sequence of pictures, and this project does not write pictures. Thus there are two types of package:

- **With `base_cpl`,** the CPL is a new version of a composition that has pictures. The function adds the IAB track to each segment, and changes no other sequence. The package has only the new CPL and the IAB file. The pictures stay in their first package. The IAB must have the same length as the pictures.
- **Without `base_cpl`,** the CPL has the IAB track only. An IMF tool can read each document, but the composition is not complete. `PackageResult::has_main_image` is then `false`.

```cpp
iclforge::iab::PackageOptions options;
options.content_title = "Feature";
options.base_cpl = "original/CPL_original.xml";
const auto package = iclforge::iab::write_imf_package("out", "feature_iab.mxf", options);
if (!package) {
    fmt::println(stderr, "{}", iclforge::iab::describe(package.error()));
}
```

The function refuses a directory that has an `ASSETMAP.xml`. It writes this file last. If it cannot write a document, it removes the documents that it wrote before. The name of the Track File can have a maximum of 100 characters. ST 429-9 permits only a-z, A-Z, 0-9, `-`, `_` and `.` in it.

It does not sign the documents. A new version of a signed CPL has no signature, because the signature was for the original.

The command `forge imf-package` does all the steps from an `.iab` file ([Commands](../forge/cli/commands.md#imf-packages)). [Validation](../verification.md#imf-packages) tells you which tools examined the packages.

## Consulted, never copied

Each table and algorithm is from the published standards, and the code gives the clause number. This is the clean-room rule in CONTRIBUTING.md. We used these only to compare the results:

- `DTSProAudio/iab-validator` (MIT), for the bitstream reader. It has no MXF code or files.
- A separate reader from ST 377-1 and the other standards, for the Track File writer.
- The SMPTE Metadata Registers, for the labels.

## API

```cpp
enum class IabError : std::uint8_t {
    kCannotOpen, kTruncated, kBadEscape, kBadPreambleTag, kBadFrameTag, kReservedVersion,
    kReservedSampleRate, kReservedBitDepth, kReservedFrameRate, kUnterminatedString,
    kBadDlc, kMxfBadKlv, kMxfNoIabEssence,
};
std::string_view describe(IabError error);

struct IABitstreamFrame { std::vector<std::byte> preamble; IaFrame frame; };

std::expected<std::vector<IABitstreamFrame>, IabError> parse_iabitstream(const std::string& path);
std::expected<std::vector<IABitstreamFrame>, IabError> parse_iabitstream(std::istream& in);
std::expected<IaFrame, IabError> parse_iaframe(std::span<const std::byte> payload);

std::expected<std::vector<IABitstreamFrame>, IabError> parse_mxf_iab(const std::string& path);
std::expected<std::vector<IABitstreamFrame>, IabError> parse_mxf_iab(std::istream& in);

enum class MxfWriteError : std::uint8_t {
    kNoFrames, kInconsistentFrames, kBadBitDepth, kDlcNotAllowed, kBedRemapNotAllowed,
    kChildElement, kConditionalElement, kBitstream, kTooLarge, kCannotOpen,
};
std::expected<std::vector<std::byte>, MxfWriteError> write_mxf_iab(std::span<const IABitstreamFrame> frames,
                                                                   const MxfWriteOptions& options = {});
std::expected<void, MxfWriteError> write_mxf_iab(const std::string& path,
                                                 std::span<const IABitstreamFrame> frames,
                                                 const MxfWriteOptions& options = {});
```

```cpp
// imf_package.hpp
std::expected<IabTrackFileInfo, PackageError> read_iab_track_file_info(const std::string& path);
std::expected<PackageResult, PackageError> write_imf_package(const std::string& directory,
                                                             const std::string& track_file,
                                                             const PackageOptions& options = {});
```

```cpp
// dlc.hpp
struct DlcAudio { std::uint32_t sample_rate; std::vector<std::int32_t> samples; std::vector<float> normalized() const; };
struct DlcDecodeOptions { bool base_layer_only = false; };
std::expected<DlcAudio, IabError> decode_dlc(const AudioDataDlc& element, std::uint8_t frame_rate_code,
                                             const DlcDecodeOptions& options = {});
std::expected<std::vector<AudioDataPcm>, IabError> decode_audio(const IaFrame& frame);
```

`parse_iabitstream` and `parse_mxf_iab` use the same type of error, because the two read a sequence of IAB frames. `parse_iaframe` takes the payload of one `IAElement(IA_FRAME)`, without a header. The other two functions use it after they remove their own headers.

## Writing

`write_iaframe()` and `write_iabitstream()` in `writer.hpp` are the inverse of `parse_iaframe()` and `parse_iabitstream()`. `write_iabitstream(path, frames)` writes an `.iab` file (§7). For an IMF Track File, use `write_mxf_iab()`.

The writer converts the values to codes with the inverse of the formulas in §5.4 and §5.5. If you write what the reader gave you, you get the same bytes as the input. The format cannot have a gain above 1, and the writer changes such a gain to 1.

```cpp
std::expected<std::vector<std::byte>, WriteError> write_iaframe(const IaFrame& frame);
std::expected<std::vector<std::byte>, WriteError> write_iabitstream(std::span<const IABitstreamFrame> frames);
std::expected<void, WriteError> write_iabitstream(const std::string& path, std::span<const IABitstreamFrame> frames);

struct DlcEncodeOptions {
    std::uint32_t sample_rate = 48000;       // the IAFrame's SampleRate
    std::uint32_t bit_depth = 24;            // 16 or 24
    unsigned max_prediction_order = 8;       // 0 is Annex B.11's minimal encoder
};
std::expected<AudioDataDlc, WriteError> encode_dlc(std::uint32_t audio_data_id, std::span<const float> samples,
                                                   std::uint8_t frame_rate_code, const DlcEncodeOptions& options = {});
```

**`encode_dlc()`** makes an `AudioDataDLC` element with lossless audio:

- It calculates one linear predictor for each layer, with the Levinson-Durbin recursion. The codes have 10 bits.
- It writes each sub block as direct PCM or in Rice/Golomb code, whichever is smaller.
- At 96 kHz, it writes a base layer of 48 kHz and the extension layer of B.3.

`decode_dlc()` gives exactly the same integers as the quantized input. The encoder in Annex B is informative, and thus this encoder makes its own selections.

## Bridging to Atmos

`build_iab()` in `iclforge::adm` changes the beds and objects into the input of `iclforge::ac3::oba::AtmosEncoder`. For each bed channel or object, you get one `iclforge::objects::oba::ObjectPath` and one mono buffer of PCM. `iclforge::adm::build()` gives the same for ADM.

[ADM → Atmos bridging](adm-bridge.md#bridging-iab) tells you what it converts:

- Each channel of Table 19 gets a position, and the MetaID identifies an object from frame to frame.
- The spread becomes the object size, and the zone control becomes a zone constraint. These are metadata only. If the zones are not one of the six presets, the smallest preset that contains them applies.

[`examples/encode_iab.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/encode_iab.cpp) and `forge atmos-iab` do all the steps from the file to the encoded stream.

---

See also: [ADM → Atmos bridging](adm-bridge.md) and [ADM / BW64 reading](adm.md), the library with a similar structure for ADM.
