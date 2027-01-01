# Threat model

This page is for a person who wants to link a decoder of this project into a media server, a set-top box or a browser. The decoders are AC-3, E-AC-3, AC-4 and TrueHD. The page describes what the project does with hostile input from the internet, and what it does not do.

This page is not a promise that there are no defects. It gives the trust boundary, the checks, the limits and the gaps, so that you can judge the risk.

[SECURITY.md](https://github.com/iainchesworthlabs/iclforge/blob/main/SECURITY.md) describes how to report a problem. [Reporting an issue](#reporting-an-issue) says what to send.

## Trust boundary

**Untrusted.** An attacker can control all the input in this table. For each possible input, these parsers must not crash, read out of bounds or start an endless loop. If one does, it is a defect.

| Input | Entry point | Fuzzer |
|---|---|---|
| AC-3 elementary streams | `iclforge::ac3::split_frames`, `iclforge::ac3::FrameDecoder::decode_frame` | `fuzz_ac3_decode` |
| E-AC-3 elementary streams, with dependent substreams | `iclforge::ac3::split_access_units`, `iclforge::ac3::Eac3Decoder::decode_access_unit` | `fuzz_eac3_decode` |
| AC-4 sync frames and the table of contents | `iclforge::ac4::scan`, `iclforge::ac4::SyncFrameSplitter`, `iclforge::ac4::parse_raw_frame` | `fuzz_ac4_parse` |
| AC-4 substreams: the syntax and the decode to PCM | `iclforge::ac4::Decoder::parse`, `iclforge::ac4::Decoder::decode`, `decode_by_block` | `fuzz_ac4_decode` |
| TrueHD and MLP elementary streams | `iclforge::truehd::ElementaryReader`, `iclforge::truehd::Decoder::decode` | `fuzz_truehd_parse`, `fuzz_truehd_decode`, `fuzz_truehd_encode` |
| TrueHD in IEC 61937 MAT bursts | `iclforge::containers::iec61937::unwrap_mat_stream` | `fuzz_mat_unwrap` |
| The content signature of AC-4 (Thrift, DER, X.509, PEM and the credentials) | `iclforge::base::crypto::verify_content_signature`, `iclforge::ac4` `io/content_signature.hpp` | `fuzz_content_signature`, `fuzz_ac4_content_signature` |
| The detection of the format before a decoder starts | `iclforge::ac3::io::scan` | `fuzz_scan` |
| The edit and the insert of metadata, which read and then write the header of a syncframe | `iclforge::ac3::io::edit_stream_metadata`, `iclforge::ac3::io::insert_stream_metadata` | `fuzz_scan`, with the same seeds |
| EMDF containers in a skip field (§H.2.2) | `iclforge::objects::emdf::parse_container` | `fuzz_emdf_parse`, and the E-AC-3 harnesses |
| OAMD object metadata (TS 103 420 §5.5) | `iclforge::objects::oba::parse_payload` | `fuzz_oamd_parse`, and the E-AC-3 harnesses |
| JOC payloads (TS 103 420 §6) | `iclforge::ac3::oba::joc::parse_payload` | `fuzz_joc_parse`, and the E-AC-3 harnesses |
| WAV and RIFF headers, and PCM | `iclforge::ac3::io::read_wav`, `iclforge::ac3::io::WavStreamReader` | `fuzz_wav_read` |
| IAB (SMPTE ST 2098-2) streams, MXF track files and their Header Metadata, and the CPL that `imf-base=` names | `iclforge::iab::parse_iabitstream`, `iclforge::iab::parse_mxf_iab`, `iclforge::iab::parse_iaframe`, `iclforge::iab::read_iab_track_file_info`, `iclforge::iab::detail::scan_xml` | `fuzz_iab_parse` |
| IEC 61937 bursts from S/PDIF or HDMI, and the AC-4 sync frames that the packer reads | `iclforge::containers::iec61937::BurstReader`, `iclforge::containers::iec61937::read_ac4_sync_frame` | `fuzz_iec61937_unwrap` |
| ADM XML with BW64 or RF64 (an optional build) | `iclforge::adm::parse_bw64`, with libadm and libbw64 | `fuzz_adm_parse`, only with `ICLFORGE_BUILD_ADM`. See [ADM](#adm-xml-and-bw64). |
| The removal of an object layer. It finds the fields with the frame walk or the decoder, and then writes the frame. | `iclforge::ac3::io::strip_objects` | `fuzz_scan`, with the same seeds |
| The signature of an object layer | `iclforge::ac3::signing::verify_atmos_frame` | `fuzz_signing_verify`. The key is a part of the input. |
| Matroska and WebM, with an encrypted track | `iclforge::containers::matroska::demux`, `iclforge::containers::matroska::Reader` | `fuzz_matroska_demux`, with and without keys |
| MP4 and ISOBMFF, with the boxes and the samples of a protected track (Common Encryption) | `iclforge::containers::mp4::demux`, `iclforge::containers::mp4::Reader`, `iclforge::containers::mp4::demux_seekable` | `fuzz_mp4_demux`, with and without keys, and with protected files in its seeds |
| MPEG-TS, with scrambled packets and SAMPLE-AES | `iclforge::containers::mpegts::demux`, `iclforge::containers::mpegts::Reader` | `fuzz_mpegts_demux`, with and without keys |
| IAMF: the OBU stream, and its MP4 form | `iclforge::containers::iamf` | `fuzz_iamf_parse` |
| OSC packets (UDP), a live source of object positions | `iclforge::objects::oba::parse_osc_packet` | `fuzz_osc_parse` |
| The handshake messages of Sendspin (Hearth build) | `iclforge::sendspin::handshake` | `fuzz_sendspin_handshake` |
| The Sendspin messages after the handshake, with their JSON (Hearth build) | `iclforge::sendspin::json::Document::parse`, and the readers in `iclforge::sendspin::messages`, `pairing_messages`, `iclforge` and the other roles | `fuzz_sendspin_json`, `fuzz_sendspin_messages` |
| The fragments and the binary messages of Sendspin: audio chunks, bursts, artwork, visualizer and source (Hearth build) | `iclforge::sendspin::Reassembler`, `parse_player_chunk`, `parse_burst_chunk`, `artwork::parse_message`, `visualizer::parse_frame`, `source::parse_chunk` | `fuzz_sendspin_frames` |
| mDNS packets on the local network (Hearth build) | `iclforge::sendspin::discovery::mdns_packets::parse`, with the `mdns` library of mjansson | **None.** See [Sendspin](#sendspin-hearths-server-and-its-sinks). |
| WebSocket frames (Hearth build) | cpp-httplib, behind `iclforge::sendspin::transport::websocket` | **None.** This is external code. See [Sendspin](#sendspin-hearths-server-and-its-sinks). |

**Trusted.** This is the input of your own program. An incorrect value is a defect in your program, and not an attack.

- **The configuration of the encoders**: `EncoderConfig`, `eac3::FrameConfig`, `AtmosEncoder`, `iclforge::ac4::EncoderConfig` and the `forge` command line. The library refuses an illegal combination with a `FrameError`. For AC-4 it is `EncodeError::kInvalidConfig`, and `Encoder::refusal_reason()` names the rule.
- **The PCM for the encoder.** Any `float` value is legal audio.
- **The signing key.** This code never makes a key, writes it to a disk or puts it in a log. `iclforge::base::crypto::SigningKey` clears its memory at the end.
- **The decryption keys** ([Protected files](concepts/protected-files.md)). `iclforge::base::crypto::DecryptionKeys` clears the memory of a key when it releases it. An error about the list of keys gives the number of the line, and not its text. A copy that your program makes is its own responsibility.
- **A program on the same computer.** The AES code uses tables, and thus its time can depend on the key. An attacker who runs a program on that computer can possibly measure this. We accept it, because the person who supplies the key also runs the program.
- **File paths, output destinations, and the spans** that the `_into` functions write into. See [Raw-pointer boundaries](#raw-pointer-boundaries).

The project has a reader for each container that it writes, and the table above contains them all. If you use a different container, such as Ogg or ADTS, you trust the demuxer that you use.

## Memory-safety posture

The codec libraries are C++23 code of this project. They use two external libraries:

| Library | Use |
|---|---|
| {fmt} | It makes the text that the library writes: versions, diagnostics, timecodes and JSON. |
| nlohmann/json | It reads an object scene file (`libs/objects/src/scene_json.cpp`). The library uses only its functions that do not throw, and its own code checks the members of the file. |

No file with an entry point from the table above includes one of these two. C++ is not a memory-safe language. Thus the safety comes from these properties:

- **A read of bits cannot go past the end.** The AC-3, E-AC-3 and object parsers use `iclforge::BitReader`, and the AC-4 parsers have readers of the same design. A read past the end sets a flag (`overflowed()`) and gives zeros. The parser examines the flag at the end of a frame or a payload, and returns `kTruncated`. The IAB reader is different: each read returns a `std::expected`.
- **An error is a value, not an exception.** All the entry points return `std::expected<T, DecodeError>`. The only exception that can come from the codec libraries is `std::bad_alloc`.
- **The codec libraries have no raw pointers that own memory**, no manual `new` or `delete`, and no C strings. They use `std::vector`, `std::span` and `std::string_view`.
- **A release build does not check the index of a `std::span` or a `std::vector`.** MSVC checks it in a debug build. libstdc++ and libc++ check it only with macros that this project does not set. Thus the fuzzers use ASan to find such an error.

The debug builds in CI are the two sanitizer builds, the coverage job and the build with shared libraries. They run each night, and not in the pull-request gate or after a merge. All the other builds, and all the packages, are release builds.

These tools examine the code:

| Tool | What it does | When |
|---|---|---|
| 32 libFuzzer harnesses, with ASan and UBSan (`-fno-sanitize-recover=all`) | See the list below. | On pull requests and pushes to `main`, and each night for a longer time |
| ASan and UBSan build | It runs all the tests and `tools/ci/run_codec_matrix.sh`, which uses all the layouts, all the Annex E tools, the two Atmos containers and the metadata options. | Each night |
| ThreadSanitizer build (`linux-llvm-tsan`) | It runs only the tests with the label `concurrency`: the audio layer, `forge live` and some tests of Hearth. | Each night |
| CodeQL (`security-and-quality`), MSVC PREfast and clang-tidy | A new result opens a `nightly-analysis` issue. The alerts are in Security > Code scanning. | Each night on `main` |
| SonarCloud | Its bugs and vulnerabilities go to Security > Code scanning (`tools/ci/sonar_to_sarif.py`). Its other results stay in its own dashboard. | Each night on `main` |
| OSV scan | It looks for known vulnerabilities in the dependencies. | On pull requests and pushes to `main`, and each week |
| OpenSSF Scorecard | It examines the security practices of the repository. | On pushes to `main`, and each week |

A repository variable can stop the fuzz and OSV runs of pull requests. See [Where each check runs](verification.md#where-each-check-runs).

These are the groups of the [fuzz harnesses](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/fuzz/README.md):

- **28 harnesses are in the default list of `tools/fuzz/run.sh`.** 26 of them use the entry points in the table above, and `fuzz_ac4_encode` and `fuzz_truehd_encode` use an encoder and then decode its output.
- **Three compare our decoder with FFmpeg**, to find an incorrect result that is not a crash. They are `fuzz_differential_ac3_decode`, `fuzz_differential_eac3_decode` and `fuzz_differential_truehd_decode`. The TrueHD harness compares each sample, because the codec is lossless.
- **`fuzz_adm_parse`** exists only in the ADM build.

`Fuzz Regress` decodes the seeds and the inputs that caused errors before. `Fuzz Short` and `Fuzz Differential` add a limited number of new inputs on each push. A nightly job runs for longer.

**The ThreadSanitizer build does not see all the code with threads.** The codec libraries use one thread and share no data. The audio layer shares a ring, a silence detector and a drift control between two threads, and its tests have the label. A test without the Catch2 tag `concurrency` does not run in this build. `tsan.supp` has the suppressions, and is almost empty.

One defect of this type is known, and it is corrected in commit `8386c8f`. A decoder used an exponent from the stream for a shift and did not check it. A manual audit found it, before the project had the fuzzers.

## Raw-pointer boundaries

In three places, a program that is not in C++ or that owns the memory calls the library. The type system cannot help there. The library does not check these rules in a release build.

### The C API (`iclforge_c/iclforge.h`)

This is the safest of the three:

- Each handle is opaque, and each function that can fail returns `iclforge_status_t`.
- **No function returns a result in a buffer of the caller.** A result with a variable length is a handle, and you read it with functions.
- No C++ exception leaves the library. `std::bad_alloc` becomes `ICLFORGE_ERROR_OUT_OF_MEMORY`, and each other exception becomes `ICLFORGE_ERROR_INTERNAL`.

You must obey these rules:

- **Lifetime.** Call the `_destroy` function for each `_create`. `NULL` is permitted.
- **The size of the input.** `const uint8_t* frame` and `size_t frame_size` must agree. The library cannot detect a size that is larger than the buffer. The buffer must stay valid until the function returns.
- **The index.** Read `iclforge_decoded_frame_channel_count` first, and then use a correct index in `iclforge_decoded_frame_channel_samples` and similar functions.
- **The ABI.** There is no promise of a stable ABI before v1.0. Compile your program again for a new version.

### The `_into` decode forms

`FrameDecoder::decode_frame_into` and `Eac3Decoder::decode_access_unit_into` write PCM into your spans. An `assert` checks the number of spans and their lengths, so **a release build does not check them**. If a span is too small, the library writes past its end.

Supply one span for each channel. Six spans are sufficient for all AC-3 layouts, and sixteen for E-AC-3 (§E3.8.2). Each span must have `kSamplesPerFrame` floats. If you are not sure about the sizes, use the functions that allocate the memory.

### The WASM bindings and the JNI bridge

| Binding | Input | Output |
|---|---|---|
| WASM decoder (`apps/demos/wasm/decoder_bindings.cpp`) | It copies the JavaScript array into a `std::vector`. | A `typed_memory_view` of the memory of the decoder |
| WASM AC-4 decoder (`apps/demos/wasm/ac4_bindings.cpp`) | The same | The same, for the channels and the object samples |
| WASM AC-4 encoder | The same | A new `Uint8Array` for each frame |
| Android JNI bridge (`apps/demos/android/app/src/main/cpp/`) | It accepts no byte arrays. | Strings, through `NewStringUTF` |

A `typed_memory_view` is valid only until the next `decode()` of that instance, or until you delete the instance. After that, JavaScript reads memory that is not valid.

The WASM module has `ALLOW_MEMORY_GROWTH` and a `MAXIMUM_MEMORY` of 1 GiB. If the memory is full, the module gives an error that you can read, and the browser tab continues.

The JNI bridge is a part of the demonstration, and not of the supported library.

## Resource limits

For AC-3 and E-AC-3, **a field with a fixed width limits each allocation of an access unit**. Thus one frame cannot use unlimited memory or time. The decode time is linear in the number of access units, and the parsers do not use recursion.

The OSC parser has the same property. It reads bundles inside bundles with its own stack, up to a fixed depth. AC-4 has fewer fixed limits: see [Limits for AC-4](#limits-for-ac-4).

| Quantity | Limit | Source of the limit |
|---|---|---|
| AC-3 syncframe | 3,840 bytes | Table 5.18. `frmsizecod` is an index into a fixed table, and the decoder refuses 38 to 63. |
| E-AC-3 syncframe | 4,096 bytes | `frmsiz` has 11 bits: `(frmsiz + 1) * 2` |
| E-AC-3 syncframe, minimum | 6 bytes | The decoder refuses a `frmsiz` that is shorter than the header (`kInvalidStream`). |
| Coded channels in a substream | 6 (5 full-bandwidth and the LFE) | `acmod` and `lfeon` have 3 and 1 bits |
| Rendered channels in an access unit | 16 | §E3.8.2 |
| Substream identities at one time | 32 | `strmtyp` (2 bits) × `substreamid` (3 bits) |
| Overlap memory for each identity | 12 KiB | 6 channels × 256 doubles |
| Samples in an access unit | 1,536 for each channel | `kSamplesPerFrame` |
| PCM in an access unit | 96 KiB | 16 channels × 1,536 × `sizeof(float)` |
| EMDF skip field | 511 bytes | `skipl` has 9 bits |
| EMDF payload | The bits that remain in the container | `parse_container` compares the size before it allocates memory |
| `addbsi` | 64 bytes | `addbsil` has 6 bits |
| OAMD objects | 32 | `object_count_bits` has 5 bits. The decoder refuses the extension for more objects (§5.5.2). |
| JOC objects | 16 | `kMaxObjects`, from TS 103 420 §8.3.2.2 |
| OSC receive buffer | 65,535 bytes | `kRecvBufferSize` of `LivePositionSource`. The maximum UDP payload in IPv4 is 65,507 bytes. |
| OSC bundles inside bundles | 8 levels | `kMaxBundleDepth`. The parser ignores a bundle that is deeper. |
| Live OSC updates that wait | 1 for each object, with a maximum of 15 dynamic objects | `LivePositionSource` |
| WASM heap | 1 GiB | `MAXIMUM_MEMORY` |

### A hostile `frmsiz`

`frmsiz` gives the length of an E-AC-3 syncframe, so an attacker tries it first.

| Value of `frmsiz` | Result |
|---|---|
| Larger than the bytes that remain | `DecodeError::kTruncated`. The splitter never returns a span past the end of the input. |
| Smaller than the header of six bytes | `DecodeError::kInvalidStream` |
| Incorrect, but possible | The next frame does not start with a sync word, and the decoder refuses it. No read goes past the input. |

For AC-3, `frmsizecod` is an index into a table. The decoder refuses the values 38 to 63, and `fscod == 3`. Thus the size of a frame is always one of the 38 values in the table.

### Limits for AC-4

The size of an AC-4 frame has 16 bits, or 24 bits with an escape. The syntax also has some counts without a limit. These are the limits of the libraries:

| Quantity | Limit | Source of the limit |
|---|---|---|
| AC-4 sync frame | 16,777,215 bytes, with a header of 7 bytes and a CRC of 2 bytes | `frame_size` has 16 bits, or 24 if the first value is `0xFFFF` |
| Frames that the library returns | Spans of the input, or of the memory of the caller | `iclforge::ac4::scan` does not copy a frame. `iclforge::ac4::SyncFrameSplitter` returns `kBufferTooSmall` if its memory is too small. |
| Objects in an OAMD portion | 64 | `kMaxOamdObjects`. The decoder refuses a larger count. |
| First bits with value one in an `ext_code` escape | 8 | Table 40 gives the escape a maximum of 21 bits |

The standard gives no limit for the number of groups in `variable_bits()`, and the decoder has none. The loop stops at the end flag, or at the end of the substream. The decoder compares the size with the bytes that remain, and does not use it as a loop count.

`fuzz_ac4_decode` tests the remaining cases. It fails on a read outside a substream, on a loop without data, and on each sanitizer report. It found the `ext_code` loop, which had no limit before. There is no measured value for the largest expansion of an AC-4 stream.

### Open gaps

**There is no limit for the length of a stream.** `iclforge::ac3::io::scan`, `iclforge::ac3::split_frames`, `iclforge::ac3::split_access_units` and `iclforge::ac4::scan` read the full stream from one `std::span`. They return one span for each access unit. Thus the memory is *O(size of the input)*. `forge` also reads its full encoded input into memory, but it writes the PCM in parts.

This is a decision, because the correct limit is different for each program. You can do one of these:

- Set a limit for the input before you call the library: a length, a number of packets or a memory limit of the operating system.
- Decode one unit at a time with `FrameDecoder::decode_frame`, `Eac3Decoder::decode_substream` or `decode_access_unit`. To find the units in a stream, use `iclforge::ac3::io::AccessUnitAccumulator` (AC-3 and E-AC-3) or `iclforge::ac4::SyncFrameSplitter` (AC-4). They use your own memory.

**There is no limit for the decode time.** The time is linear in the length of the input, and no single frame is slow. If a remote program can send an endless stream, stop the decode after a time that you select.

**The largest expansion.** The smallest access unit has 6 bytes, and the largest result has 96 KiB of PCM. Thus the theoretical limit is about 16,000:1. A real stream cannot get to this value, because such a short frame returns `kTruncated`. If this is important for your program, set a limit for the decoded output.

**`iclforge::ac3::io::read_wav` reads the full WAV file into memory.** `iclforge::ac3::io::WavStreamReader` reads it in blocks. It examines only a header area of a fixed size, and refuses a file with its `data` chunk after that area. A WAV file can declare 65,535 channels, which uses about 1.5 MB for the vectors. The samples cannot use more memory than the file has.

### ADM XML and BW64

`atmos-adm` and `iclforge::adm::` are **off by default** (`-DICLFORGE_BUILD_ADM=ON`). The code that reads the XML and the BW64 file is external: libadm, libbw64 and the Boost headers.

**Do not turn on the ADM build for untrusted input.** It is for professional master files that you trust. These are the reasons:

- **The fuzzer does not run on each push.** `fuzz_adm_parse` exists only with `ICLFORGE_BUILD_ADM` (`ICLFORGE_FUZZ_ADM=1` for `tools/fuzz/run.sh`). Only the job `Fuzz ADM Nightly` runs it, and a failure of this job does not stop anything.
- **There are no resource limits.** The size of a document, the expansion of entities and the number of elements have no limit.
- **The library reads the full `axml` chunk into a string**, and then parses it. Thus the memory is O(document).

An error in the parse or in the references gives a real message (`iclforge::adm::AdmError`, `iclforge::adm::BridgeError`), and not a crash.

**libbw64 comes from a fork.** The last release of the EBU library is `0.10.0`, from January 2019. Its `master` branch has corrections for buffer overruns, integer overflows and memory that is not initialized, but no release contains them. The fork `github.com/pwnified/libbw64` has these corrections and more. The build uses one fixed commit of the fork.

All the inputs that caused errors in version `0.10.0` pass with the fork. `libs/adm/patch_libbw64.cmake` adds two small patches: one for a recording that is not complete, and one for 64-bit float samples. [ADM](library/adm.md) gives the reasons for the fork, and `tools/fuzz/README.md` gives the measurements.

### Object signing is authentication, not integrity of the stream

`iclforge::ac3::signing::verify_atmos_frame` and `verify_atmos_stream` examine an HMAC tag. The forms `verify_atmos_frame_any` and `verify_atmos_stream_any` use a set of keys. The tag includes the audio of the frame and its EMDF object container. A correct tag shows that a person with a key of the set made the two together.

The tag does not include the framing words, some metadata flags, the bytes of each skip field and the CRC. Thus a frame is valid only if the container is the full object layer. A second payload in a different skip field, or bytes after the container, make the frame invalid. A stream without a container has nothing to verify.

The check is optional: use `forge decode ... verify-objects`. With `gate-objects`, the decoder plays only the bed if the check fails. Without these options, a signed stream decodes like a stream without a signature. The project does not supply a key. See [Object signing](concepts/object-signing.md).

A content signature of AC-4 that you make with your own key authenticates nothing to Dolby. The result of a check here applies only to the keys and the certificates that you give. See [Object signing](concepts/object-signing.md#sibling-ac-4).

### OSC live-position input has no authentication or encryption

`positions=osc:<port>` (`forge live mode=atmos`) and the **OSC** selection of **Move objects with** in the live room of the GUI open a UDP socket. OSC 1.0 has no authentication and no encryption, and this project adds none. Any person who can send a packet to this port can move an object with `/object/<n>/xyz`. The program does not check the source address, because an attacker can easily change it.

The default address is `127.0.0.1`, so only programs on the same computer can send packets. To accept packets from the network, use `positions=osc:any:<port>`, or the "any interface" checkbox in the GUI. These use `0.0.0.0`.

An attacker can only change the position, the gain and `lfe_send` of an object, or release the object to its automation (`/object/<n>/release`). `iclforge::objects::oba::apply` (`libs/objects/src/scene_osc.cpp`) has no path to the configuration of the encoder or to the files.

### The Tracy profiler has no authentication or encryption

Each program has the [Tracy](profiling.md) profiler in it. It is off, with no open port, until the user turns it on in the settings, with `--profile` or with `ICLFORGE_PROFILE=1`. Only a Debug build starts it without a request.

While it is on, it listens on `127.0.0.1`, on the first free TCP port from 8086. Each program on the computer, of each user, can connect. It can then read the times and the names of the steps.

The protocol sends the text at an address that the profiler gives, and the program does not check the address. Thus a hostile client can read all of the memory of the program, and can stop the program. The memory can contain the signing and pairing keys. The protocol also has a request for a source file by its name. The programs do not have that function (`TRACY_NO_CODE_TRANSFER`).

`--profile-remote` gives the same to each computer that can connect to the port. No window has a switch for `--profile-remote`, and the profiler does not announce itself on the network.

### Sendspin: Hearth's server and its sinks

`libs/sendspin` is a part of the build only with `ICLFORGE_BUILD_HEARTH`. It listens on the local network:

| Program | Port | mDNS service |
|---|---|---|
| A sink: `hearth-testsink` on a computer, or `hearth_sink` on an ESP32-S3, ESP32-C6 or ESP32-P4 board | 8928 (WebSocket) | `_sendspin._tcp` |
| The server of Hearth, only while the setting **Let web browsers on this network play** is on. This setting is off by default. Hearth connects to the players that it finds, and does not have to listen for them. | 8927 (HTTP and WebSocket) | None |

Each person on the network can open a connection to these ports, and can send mDNS packets.

**A program without a key can do little more than the handshake.** After the handshake, Noise `KKpsk2` encrypts each message with a key that the two ends have. The key is one of these:

- The long-term key of a pairing record.
- The pairing key of a device.
- The Sentinel, which has a public value.

With the Sentinel, a program can pair. It can play only on a player that permits access without pairing, and the test sink does not permit this by default. The server of Hearth starts to play on such a client only after the user approves it.

A program without a key can also do these things:

- **Try a small number of pairing codes.** The pairing uses CPace, so an attacker cannot test other codes offline after an incorrect one. A code is valid only for five minutes after an action on the device, on one connection. In that time, a dynamic code permits 20 tries, and a static code permits five.
- **Show an incorrect code to the user of the device.** A server that relays the pairing of a different device can try to show or say its code through the player. Thus a player with dynamic codes does not play or show the data of a server during these five minutes. Hearth tells its user to permit the pairing on the device before they read a code.
- **Show a sentence to the user of the server.** The text of `client/pair-pending` comes from a device that is not authenticated. The server shows a maximum of 200 bytes of it.
- **Use connections, memory and time.** The table below gives the limits. There is no limit for the number of tries from one address.

| Limit | Value |
|---|---|
| Connections to the server | 32 |
| Connections to the test sink | 4 |
| Time for a handshake, or for the first activation | 30 seconds |
| Size of a message | 4 MiB, checked before the memory is allocated |
| Data that waits for a slow receiver | 8 MiB, and then the connection closes |

**A key gives full access.** If you enter the pairing token of a device (`SP:0...`) into a server, the two pair. The test sink prints its token when it starts. A paired server can play audio and send the commands of the player: volume, mute and output delay. Through `_iclforge_player@v1` it can also change the settings that the sink permits. The sink decodes the stream of that server with the decoders above.

The test sink keeps its identity key, its pairing key and its pairing records as files. Only their owner can read them, if the file system has permissions.

**mDNS has no authentication.** A computer on the network can announce a service at any address and port, but not at a loopback or an unspecified address. The server of Hearth then tries to connect to that address every ten seconds. The handshake fails without a correct key, but the connection occurs. The browser remembers a maximum of 64 services and computers, and reads packets of a maximum of 9,000 bytes.

**A web page cannot connect to a sink.** A browser sends an `Origin` header when it opens a WebSocket, and a Sendspin server does not. A sink refuses a connection that has this header.

**A web page of a different site cannot connect to Hearth.** While the setting is on, Hearth serves the [player page](hearth/web-player.md) on port 8927 of each IPv4 network of the computer. It refuses each request from outside the local networks of the computer (`on_local_network()`). The WebSocket on this port accepts a browser only if the `Origin` header is the address of the page itself (`from_own_page()`). The address must be an IP address, or a name that only a local network has, such as `study-pc.local`. Thus a page from a different site cannot connect, also when its name resolves to this computer (DNS rebinding).

**A device that is not paired gets no audio.** The page, or a program that connects to the same port, does not have to pair before it connects. It gets the name and the public key of Hearth, and the time of its clock. It shows as a player that is not paired, with the name that it gives. It gets no titles and it cannot control the playback.

Hearth starts a pairing only when a person selects **Pair with this computer**. Devices that are not paired can use all of the 32 connections, and then a different web player cannot connect. The players that Hearth connects to are not affected.

The page comes through HTTP without encryption. A person who can change the traffic on the network can change the page before it arrives. That person can then get the key that the page makes. The key gives access to the audio that Hearth sends to this player, and not to the computer. The browser keeps the key in its local storage.

**The windows show text from outside as plain text.** Names, titles and messages can come from a network device, a stream, a file or an audio device. Hearth, Forge and Crucible do not read HTML in them, and do not get images from them. `check_qml_plain_text.py` refuses a new text element that does not obey this rule. `forge probe` and the programs of Hearth for the command line print control characters as codes, such as `\x1B`.

**No fuzzer tests the mDNS reader and the WebSocket frames.** They are not in the build of `tools/fuzz/run.sh`, because that build has no vcpkg dependencies for Sendspin. The mDNS reader has unit tests with packets that stop early and names that refer to themselves. The WebSocket frames are code of cpp-httplib.

**The page and the REST API of a board have no authentication.** `hearth_sink` has them on port 80. Each person who can connect to this port can do these things without a key:

- Play an HTTP URL, stop it, and set the volume.
- Change the name, the layout, the slot width, the pins and the network of the board. `PUT /network` sends the password as clear text over HTTP.
- Remove all the pairings, which gives the board a new identity, or remove the pairing of one server.
- Permit a pairing with a code for five minutes.
- Read the paired servers (`GET /pairing`): the name and the `server_id` of each, which is its public key.
- Read the network name, the signal, the address and the firmware version.
- Read `GET /status`, which includes the pairing code while a pairing is active.

Thus the pairing code of a board shows only that a person can open the page. A person who can open the page can pair a different server. For a board, the network is the security boundary. The board prints its pairing token only on the console.

A web page from a different site, on a computer in the same network, can send some requests to the board. These are requests without a CORS preflight, such as `POST /play` with text. To remove one server, a request must have its full `server_id`, and such a page cannot read it. The project accepts this risk. The page of the board shows each string from `/status` as text, and never as HTML.

**A board keeps its keys in NVS, without encryption.** NVS has these items:

- The X25519 identity and the pairing key of the board.
- A maximum of eight pairing records, with the names of the servers.
- The Wi-Fi password.

A person who has the board can read them with `esptool`. That person can then act as the board, or join its network. To prevent this, turn on NVS encryption and flash encryption in your own build. There is no recorded test of a build with them.

**The console is trusted.** A person at the USB port of the board can read the pairing token, set the network with Improv Wi-Fi, and use `pair forget` or `pair open`.

**These are the limits of a board:**

| Limit | Value | Result |
|---|---|---|
| Connections | 3 | |
| Size of a message (`CONFIG_ICLFORGE_EXAMPLE_SENDSPIN_MAX_CHUNK_BYTES`) | 25,600 bytes by default | The board closes the connection before it stores the message. |
| Values in a JSON message (`PlayerConfig::max_json_tokens`, from `kSinkMaxJsonTokens`) | 512. The largest message of a server has 98. | The board ignores the message before it allocates memory. |
| A chunk that is too large for the ring | | The board drops it and counts it. |
| A chunk of an incorrect type, or a unit that does not decode | | The board counts it as invalid, and the decoder starts again at the next burst. |

## What a decode failure looks like

Each decode function returns `std::expected<..., DecodeError>`. `iclforge::ac3::describe()` gives a sentence for each value.

| Decoder | Values |
|---|---|
| AC-3 and E-AC-3 (`iclforge::ac3::DecodeError`) | `kTruncated`, `kBadSyncWord`, `kBadCrc`, `kReservedValue`, `kUnsupported` (a `bsid` that the decoder does not read), `kInvalidStream`, `kNoReferenceTransform` (the build does not have the direct transform) |
| AC-4 (`iclforge::ac4::DecodeError`) | `kTruncated`, `kInvalidToc`, `kInvalidStream`, `kUnsupported` (`Decoder::refusal_reason()` gives the reason), `kMissingIFrame` (the frame needs an I-frame that did not arrive) |
| AC-4 inspector (`iclforge::ac4::Error`) | `kTruncated`, `kLostSync`, `kUnsupportedBitstreamVersion` |

By default, a frame with an error gives no audio, and your program decides what to do. The AC-3, E-AC-3 and AC-4 decoders also have error concealment (`DecoderConfig::concealment`). In `forge decode` and `monitor`, use `conceal=repeat|mute|off`. The decoder then repeats the last correct block with a fade, or gives silence. Before the first correct frame, the decoder returns the error.

**An error does not restore the earlier state of the decoder.** The overlap memory, the dither generator (§7.3.4) and the JOC state change with each block, up to the block with the error. The content of the `_into` spans is also not defined. This is not a memory-safety problem. If you need a clean state after an error, make a new decoder.

**CRC.** AC-3 and E-AC-3 check the CRC and refuse a bad frame with `kBadCrc`. AC-3 has `crc1` for the first 5/8 of the frame and `crc2` for the full frame. E-AC-3 has one CRC for all the bytes after the sync word.

**AC-4 is different.** A sync frame with the sync word `0xAC41` has a CRC-16 (Annex G). `iclforge::ac4::scan` and `iclforge::ac4::SyncFrameSplitter` calculate it and report the result in `SyncFrame::crc_ok`. `forge probe` counts the failures. The decoder does not refuse the frame, so examine `crc_ok` in your program if you need this.

## Reporting an issue

Use [GitHub Security Advisories](https://github.com/iainchesworthlabs/iclforge/security/advisories/new), which are private. [SECURITY.md](https://github.com/iainchesworthlabs/iclforge/blob/main/SECURITY.md) gives the process and the times.

Send these items if you can:

1. **The input.** Send a stream, a WAV file or an ADM file that shows the problem. A small file is better. A file from a fuzzer goes directly into the `regressions/<harness>/` directory of the harness.
2. **The entry point.** Say which function you called, and if it was an `_into` form with your own spans.
3. **The report of the sanitizer** (ASan or UBSan), which is more useful than a description.
4. **The output of `forge --version`.** It gives the version, the commit and the toolchain, and shows if the defect is already corrected.

## See also

- [Validation](verification.md) describes how the project examines the output, and the limits of the oracles.
- [Conformance vectors](conformance-vectors.md) describes the published streams and what they prove.
- [`tools/fuzz/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/fuzz/README.md) describes the harnesses and the comparison with FFmpeg.
- [Decoding](library/decoding.md) describes the decode API.
- [C API](library/c-api.md) gives the rules for ownership and errors.
