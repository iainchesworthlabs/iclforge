# Roadmap

This page lists the work that is in progress, proposed or blocked. It is not a promise.

For the functions of a release, see [CHANGELOG.md](https://github.com/iainchesworthlabs/iclforge/blob/main/CHANGELOG.md) and the index page of each product. For the library, see [`docs/library/capabilities.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/capabilities.md). The `design/` pages of each product have the detailed designs.

The last full review was on 2026-10-13. The review of the rows for TrueHD, AC-4 content signing and Common Encryption was on 2026-10-29.

## How to read this

| Status | Meaning |
|---|---|
| **In progress** | There is active work on `main`, or on a branch that this page names. |
| **Partial** | Some of the work is in a release. The row gives the other part. |
| **Proposed** | We want to do it, but the work did not start, or is only a study. |
| **Blocked** | The work waits for something outside the project. |
| **Out of scope** | We will not do it. The row gives the reason. |

Some rows have a size: **S** (some hours), **M** (one or two days), **L** (one week) or **XL** (more than one pull request).

---

## In progress

### Hearth

[`docs/hearth/index.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/index.md) gives the status of each part.

| Part | Complete | Not complete | More information |
|---|---|---|---|
| Desktop player | The queue, gapless playback, passthrough, the seven pages, and the packages for Windows, macOS and Linux. The `.dmg` of a macOS release does not contain Hearth. | See the list below. | [Hearth](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/index.md), [user guide](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/desktop-player.md) |
| Karaoke (Annex C) | The Karaoke page of Hearth, with the lyrics and a microphone score. The Karaoke flow of the Forge GUI, and the commands of `forge`. The browser demo, the lyric strip of Crucible, and the ESP32 sinks. | See the list below. | [User guide](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/karaoke/index.md) |
| Network output | Sendspin discovery, pairing and groups. In a group, each sink gets the coded stream, PCM or Opus. You can update the firmware of a sink from Hearth. CI tests this with aiosendspin 14.0.0, the version that Music Assistant uses. Its server refuses a sink that does not obey the specification. | A test with a real Music Assistant server | [Hearth](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/index.md) |
| Hearth for Android | A Sendspin sink for Android TV that sends AC-3 and E-AC-3 to the receiver. It has the lyric screen, the controls and a pairing code as a QR code. There is one recorded run with a Shield and a receiver. | The decode on the device (phase 4), playback as an ordinary `player@v1` player (phase 5), a release package, and AC-4 | [README](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/hearth/android/README.md) |
| ESP32 sinks | `hearth_sink` on the ESP32-S3, the ESP32-C6 (stereo) and the ESP32-P4. Each release since `v0.11.0-beta.1` has their firmware images. The images for the S3 and the P4 have the AC-4 decoder. | TDM with the ES9080 pair, and TDM on a P4 of revision 1.x, which the chip cannot open above two channels. On the P4X kit, a measurement of the TDM clocks. | [ESP32-S3 sink guide](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/sink-esp32-s3.md), [Sink firmware](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/sink-firmware.md) |

These parts of the desktop player are not complete:

- A recorded run of the passthrough from the window to a real receiver. CI uses a test link, and `forge play` uses the same code with real receivers.
- Playback to the last network group before the network finds it. Hearth refuses the item until the group is ready.
- The pictures of a paired sink and of a group on the Network page.
- The other tracks of a container.
- A function to remove an item from the queue.
- The AC-4 objects on the Play page, and a Pro Logic II control on the Decoder page.
- The removal of the decoder delay at the start of an AC-4 item. There is a gap of about 27 ms between two items.
- A review of the six machine translations by native speakers.

These parts of karaoke are not complete:

- Karaoke in AC-4. The specification has no karaoke mode.
- The decode of a karaoke stream on Android (phase 4). Hearth for Android sends the stream to the receiver.
- A recorded run on a Mac of the function that follows the media of a different application. Developers report that Apple blocks this function from macOS 15.4.
- Lyrics in an MP4 or Matroska file.
- A microphone on a board (M8 to M10 of the microphone plan), which waits for decision D3.
- A function that saves a performance as a karaoke stream in one step.

**These are the levels of the sink hardware**, for one PCB with a pair of ES9080 DACs:

| Level | Chip | Layout | State |
|---|---|---|---|
| Basic | C6 | 2.0, with one DAC | In releases |
| Good | C61 | 5.1 | Proposed. There is no board, no probe and no sink. |
| Better | S3 | 7.1.4 without enhanced coupling, with the two DACs at 16 bits | In releases, but not with the ES9080 pair |
| Best | P4 | 9.1.6 with all the tools, with the two DACs at 32 bits on one I2S | The sink operates over Wi-Fi with the C6 on the board. The ES9080 pair and the PCB do not exist. |

[ESP32-P4](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/platforms/bare-metal/esp32-p4.md) has the measurements.

### Library — AC-4 decode and encode (Partial)

The decoder, the encoder, the IEC 61937 bursts, the programs and the ESP32 builds are complete. [CHANGELOG.md](https://github.com/iainchesworthlabs/iclforge/blob/main/CHANGELOG.md) and [AC-4 in the library](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/ac4.md) describe them. This table has the parts that are not complete.

| Part | Not complete, or experimental |
|---|---|
| Decoder (`libs/ac4`) | It refuses the core decode of 22.2, and its render to a different layout, because Part 2 defines neither. At 96 and 192 kHz it decodes only the SIMPLE codec mode. |
| Decoder modes without an external stream | The speech spectral frontend, the efficient high frame rate mode, the 9.X.4 modes, and 96 and 192 kHz. We wrote them from the standard only. |
| Encoder, experimental options | No external program read their output. The layouts are 3.0, 7.0, 7.1, 7.0.4 and 7.1.4 with the back pair, 9.X.4 and 22.2, and the other configurations of 5.X. The tools are ASPX_ACPL_1, A-CPL in stereo, some A-SPX tools, A-JCC and spectral noise fill. Objects and the efficient high frame rate mode are also experimental. |
| IEC 61937 bursts | All four burst types are complete, with passthrough on ALSA and Android. We found no receiver that accepts AC-4. |
| Forge GUI | AC-4 objects in a live session. Dialogue stems, EMDF payloads, and the gains of a presentation. |
| Hearth | Pro Logic II on the Decoder page, and the gap of about 27 ms between two AC-4 items |
| Bindings | The substreams, presentations, loudness, DRC, downmix and dialogue groups of the encoder. The WebAssembly module has no demonstration page. |
| ESP32-P4 | 5.1.4 with A-SPX in real time. It uses 0.94 to 1.15 of the time of a frame. |
| ESP32-S3 | 5.1 with A-SPX or A-CPL in real time |
| ESP32-C6 | The decoder needs 286,365 bytes, which the C6 does not have with Wi-Fi. Hearth sends it PCM. |
| Sinks in a group | The objects of a presentation on a board |

The licence of Dolby Encoding Engine ended on 2026-11-06, and there is no renewal. Thus we cannot make new reference streams with it.

### Library — API freeze → v1.0.0 (was AP1, L)

The rules for versions are in [`docs/library/api-stability.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/api-stability.md), with the conditions for the release. These steps wait for v1.0.0:

- Run `tools/release/freeze_abi.py --apply`. It adds `inline namespace v1` and makes the ABI gate mandatory. `SOVERSION` follows the major version automatically.
- Make the lists of exported symbols again, because six of them are not up to date.
- Change the package name `libiclforge0` to `libiclforge1`.
- Publish the npm package for the first time, after the release.

### Library — TrueHD module (was IM5, Partial)

`libs/truehd` decodes and encodes TrueHD and MLP. We compare it with FFmpeg and with Dolby's tools. We wrote it from the TrueHD (MLP) Reference Specification, which the owner has and the repository does not. [`libs/truehd/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md) has the places where the specification and the streams do not agree. [TrueHD and MLP in the library](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/truehd.md) describes the functions.

The substream for Atmos objects is **provisional**. No external program reads it, and a licensed Dolby decoder can refuse it.

| Part | Not complete |
|---|---|
| Decoder | Heavy DRC. The streams do not show the position of its bits. |
| Encoder | An IIR filter, LSB bypass, a negative output shift, heavy DRC, noise, and MLP output |
| Atmos objects (provisional) | A read by an external decoder. The Dolby Reference Player plays the bed, but it did not read the object metadata at 96 or 192 kHz. There are no measurements of the bed render for positions between the loudspeakers, for the height and for the size. `truehd-atmos` does not read IAB. |
| Containers | An M2TS writer, and the combination of TrueHD with an AC-3 core on a disc ([`libs/containers/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/containers/ERRATA.md)). There is no external oracle for the MAT reader. |
| Forge | `live` and `fmp4` refuse TrueHD. There is no recorded run of `play` that sends TrueHD to a receiver. |
| Hearth | A recorded run of MAT on WASAPI and Core Audio. On Android there is one run, in stereo, with a Shield Pro and one receiver. A network group does not start at the restart before a seek. |
| Crucible | A recorded run of the TrueHD mode with a receiver |
| ESP32 sinks | 5.1 on the ESP32-S3, which is too slow through the sink. The S3 lists only 2.0. The memory of the C6 is too small for the decoder. See [ESP32-S3](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/platforms/bare-metal/esp32-s3.md#truehd). |
| Bindings | The encoder, the Atmos layer and the edits of metadata |
| Comparison with Dolby Encoding Engine | The licence ended on 2026-11-06, so new comparisons need a new licence or other Dolby streams. The existing set is on the computer of the owner. |

### Crucible — cross-platform product (was UX12, Partial)

Crucible operates on real hardware with Windows and Linux. The macOS part compiles, and CI runs its tests without a window. These parts are not complete:

- A run of Crucible on a Mac with audio.
- A macOS package.
- A review of the translations by native speakers (CR1).
- A Windows driver with an attestation signature (see DR6).

See [the design](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/crucible/design/promotion.md) and [the current status](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/crucible/index.md).

### Shared audio — macOS process tap (was UX7, Partial)

The code is in `libs/audio/src/backend/macos/process_tap.mm`, and CI compiles it. It is **off by default**, because `AudioDeviceCreateIOProcID` did not return in the first real run of Crucible. `ICLFORGE_MACOS_PROCESS_TAP` turns it on. There is no recorded capture on a Mac.

### Shared — hardware verification (was DR9, Partial)

| Backend | State |
|---|---|
| Linux, ALSA passthrough | **Confirmed**, from a Raspberry Pi to an AV receiver |
| Linux, PipeWire | **Confirmed** on a Raspberry Pi, also with the live path of Crucible. The capture that follows the streams of an application operated only with PipeWire 1.0.5 and software devices |
| Linux, ALSA device events | **Not confirmed** with a real sound card. The tests use a copy of `/dev/snd` |
| Windows, WASAPI exclusive mode | **Confirmed** with an Onkyo TX-RZ740 |
| macOS, the Core Audio tap and the desktop programs | **Not confirmed** on a real Mac |
| Raspberry Pi 5, and a second Android TV | **Not tested** |

---

## Partial tails on shipped work

A release has these functions, but some work remains.

| Subject | What remains |
|---|---|
| **IAMF** (was IM3) | Nothing is planned. The module does not encode or decode Opus, AAC-LC and FLAC, and does not decrypt. It also does not render or mix, because the standard gives this work to the Open Audio Renderer. |
| **IAB** (was IM1) | A check of an MXF track file by an IMF validator |
| **Object signing of E-AC-3** | Nothing is planned. The project does not supply a key. See [Object signing](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/concepts/object-signing.md#decode-modes). |
| **AC-4 content signing** | The open questions at the top of `libs/ac4/ERRATA.md`. The code does not have a second entry, revocation and other digests, and it refuses an MP4 file. The project does not supply a key or a certificate. TrueHD does not have this function. See [Signing](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/signing.md#ac-4-content-signing). |
| **Dolby reference content** | See the list below. |
| **E-AC-3 with more than one programme** | The live mix of an associated service in Hearth. `forge monitor associated=` has it. See [capabilities](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/capabilities.md). |
| **The same output from each compiler** (was VX12) | The expected hashes of the float32 encoder, which do not agree with a new GCC build. A fixed-point version of the transient detector is optional. |
| **Listening test** (was VX9) | A first session. The tools are in `tools/listening/`. See [`tools/listening/responses/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/listening/responses/README.md). |
| **Translations of Crucible** (was CR1) | A review of the six machine translations by native speakers |

The checks with Dolby reference content are optional, and run only on a computer with the files. See [Validation](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/verification.md#dolbys-online-delivery-kit-tools). These problems remain:

- The decode of the file OTT00234 stops at frame 1, because of the size of its tools metadata.
- HLS packed audio with ID3v2 tags is not supported.
- `forge decode` returns 0 when a stream loses most of its frames.
- `streamdemuxer` always asks for a key, so there is no test of a decryption.
- The StreamValidator of Dolby refuses an automatic browser (HTTP 403).
- `check_ac4_kit_streams.py` does not read the files of Spott.

---

## Proposed

| Item | Notes | Was |
|---|---|---|
| API reference from the source code, and a documentation version for each release | Doxygen in MkDocs, with `latest` and `dev` | AP8 |
| A GStreamer element, or an external encoder for FFmpeg, for more than 5.1 and for JOC | It would use the C API, and be in a different repository. | AP10 |
| More checks with the Dolby Reference Player in CI | More than `none/cpl/spx/aht/all`, on a self-hosted Windows computer | VX5 |
| Calibration of the perceptual criterion of the encoder | `kPerceptual` | EQ14 |
| A plug-in for a DAW or an NLE | Only a study | — |
| Common Encryption (ISO/IEC 23001-7) for E-AC-3, AC-3, AC-4 and TrueHD in MP4 | The readers refuse a protected track, and give its scheme, its original format and its default KID. They also refuse a protected track in Matroska and MPEG-TS. There is no test for a protected TrueHD track. A decrypt with your own keys is a plan of about 2.5 weeks, and waits for a decision of the owner. A writer is not planned in detail. | — |
| One PCB with an ES9080 pair for the ESP32 sinks | See the table of the levels above. The TDM output of the P4 and the PCB remain. | — |
| A vcpkg git registry | For `vcpkg install iclforge` | DR3 |
| winget and ConanCenter | The manifests are ready. The CLA and the submission remain. | DR4 |
| AC-4 in the reports of performance and quality (**M**) | The speed, the memory and the [decode quality](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/quality-trend.md#ac-4-decode-quality) are complete. The trend of the encode quality and the comparison with other tools remain. | [Performance and quality](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/performance-quality.md) |
| New names (phase N1, **L**) | The names in the repository are complete ([Renamed](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/renamed.md)), and PyPI has `iclforge`. The SonarCloud project key and the Homebrew formula and cask still have the old names. | — |

---

## Blocked

| Item | Reason | Was |
|---|---|---|
| A check of TrueHD with a disc player, and with more receivers | It needs the hardware. One receiver (Onkyo TX-RZ740) played TrueHD from a Raspberry Pi. New Dolby streams need a licence. | IM6 |
| macOS notarisation and Windows Authenticode | They need certificates and accounts, and not code. | DR6 |

---

## Out of scope

- **A false Dolby authenticity tag.** The program can sign, but only with your own key. The project does not find or make decoder secrets. See [Object signing](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/concepts/object-signing.md).
- **AC-3 with a variable bit rate.** It is not possible, because the frame size is an index into a fixed table.
- **Room correction and equalisation.** [Cavern](https://github.com/VoidXH/Cavern) does this. Hearth has a trim and a delay for each output, and a crossover for the bass, but no measurement and no equaliser. A headphone preview for the browser demo is also out of scope.
- **A DAMF reader.** There is no public specification. Use ADM BWF.
- **TrueHD support from an analysis of Dolby streams.** The clean-room rule does not permit it.
- **An external oracle for `fscod2` audio.** FFmpeg and the Dolby Reference Player refuse it.
- **A perfect separation of objects in the same direction.** Parametric object coding cannot do this.
- **A change of `iec958Codecs` in PipeWire by the program.** This is a setting of the user, and the documentation describes it.
- **HOA, Matrix and Binaural ADM packs in the Atmos bridge.** The bridge refuses them with `kUnsupportedType`, because `AtmosEncoder` accepts mono objects with a position. The parser and the writer support all three.
- **AC-4 in Matroska.** Matroska has no codec ID for AC-4. Use MP4, CMAF or MPEG-TS.
- **Some parts of AC-4.** See the list below.
- **APT and DNF repositories, and Docker images.** See [`docs/releasing.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/releasing.md).
- **An ESP32-P4 as a replacement for the S3 Wi-Fi sink.** The P4 has no radio, and the S3 already decodes in real time. The P4 as the best level is different, and is partly complete. See [ESP32-C3](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/platforms/bare-metal/esp32-c3.md#why-not-the-esp32-p4).
- **SNR offsets for each channel and block.** We tried this (EQ2) and did not keep it. The reference encoders do the same as our encoder.
- **MPEG-TS with more than one service.** `iclforge::containers::mpegts::mux` writes one elementary stream. `mainid` and `asvc` describe links between separate files.

These parts of AC-4 are out of scope:

- A transcode between AC-4 and AC-3 or E-AC-3 without a decode. `forge transcode` uses PCM.
- The render of objects in the decoder, headphone virtualisation and head tracking.
- Presentations in more than one elementary stream.
- The decode of protected tracks.
- MPEG-TS with the profile of ATSC A/342-2. The profile of DVB is supported.
- In the encoder: the speech spectral frontend, 96 and 192 kHz, the interleaved waveform coding of A-SPX, and bitstream versions 0 and 1. [Development status](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/development-status.md) gives the reasons.
- Immersive stereo (`presentation_version` 2) in the encoder.
- The encoder on an ESP32.
- AC-4 in Crucible, because no known receiver accepts it.

---

## Legacy ID index

We do not use the old IDs (`EQ1`, `UX12`, `A1`–`G4`) for new work. They are here because old pull requests and comments refer to them.

<details markdown="1">
<summary>2026-08-15 roadmap → v0.9.0 (single-letter IDs)</summary>

| ID | Item | |
|---|---|---|
| A1–A5 | Container mux / CLI streaming | merged → IO* |
| B1 | ADM BWF → JOC | merged |
| B2 | DAMF reader | out of scope → IM1 |
| B3 | IAMF | merged phase 1 → IM3 |
| C1–C4 | Metering / QC / dialnorm | merged → IO*, DC* |
| D1 | TrueHD branch | in progress → IM5 |
| D2–D4 | Decoder / AC-4 inspect | merged → EQ4, IM4 |
| E1–E4 | Audio backends / CI | merged → DR*, audio |
| F1–F6 | C API / bindings / packages / API freeze | merged or in progress → AP*, DR*, UX* |
| G1–G4 | Verification / fuzz | merged → VX* |

The git history of this file before 2026-09-17 has the full text.

</details>

<details markdown="1">
<summary>Theme IDs (EQ, DC, IO, IM, VX, PF, AP, UX, CR, DR)</summary>

| Theme | In a release (not in this file) | Still active (see the sections above) |
|---|---|---|
| EQ | EQ1–EQ13 encoder quality work | EQ14 proposed; EQ2 out of scope |
| DC | DC1–DC10 decoder and stream tools | The mix of more than one programme |
| IO | IO1–IO12 containers, QC, loudness | QC report file available (`forge qc report=`) |
| IM | IM1–IM4, IM7 | IM5 in progress; IM6 blocked; IM3 and IAB partial |
| VX | VX1–VX23 without VX9 and VX12 | VX9 and VX12 partial; VX5 proposed |
| PF | PF1–PF8 performance | — |
| AP | AP2–AP7, AP9, AP11–AP12 | AP1 in progress; AP8 and AP10 proposed |
| UX | UX1–UX6, UX8–UX9, UX11 | UX12 and UX7 partial; UX10 proposed |
| CR | — | CR1 partial |
| DR | DR1–DR2, DR5, DR7–DR8 | DR9 partial; DR3 and DR4 proposed; DR6 blocked |

[CHANGELOG.md](https://github.com/iainchesworthlabs/iclforge/blob/main/CHANGELOG.md) describes each completed item.

</details>

---

We wrote this page again on 2026-09-17. The git history has the previous version at `a7d3bd56` and before.
