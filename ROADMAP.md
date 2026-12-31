# Roadmap

This page lists the work that is in progress, proposed or blocked. It is not a promise.

For the functions of a release, see [CHANGELOG.md](https://github.com/iainchesworthlabs/iclforge/blob/main/CHANGELOG.md) and the index page of each product. For the library, see [`docs/library/capabilities.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/capabilities.md). The `design/` pages of each product have the detailed designs.

The last full review was on 2026-12-31, at v0.15.0-beta.1.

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
| Desktop player | The queue, gapless playback, passthrough, the seven pages, and the packages for Windows, macOS and Linux. On macOS, Hearth has its own zip since v0.12.0-beta.1. | See the list below. | [Hearth](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/index.md), [user guide](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/desktop-player.md) |
| Karaoke (Annex C) | The Karaoke page of Hearth, with the lyrics and a microphone score. The Karaoke flow of the Forge GUI, and the commands of `forge`. The browser demo, the lyric strip of Crucible, and the ESP32 sinks. | See the list below. | [User guide](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/karaoke/index.md) |
| Network output | Sendspin discovery, pairing and groups. In a group, each sink gets the coded stream, PCM or Opus. You can update the firmware of a sink from Hearth. CI tests this with aiosendspin 14.0.0, the version that Music Assistant uses. Its server refuses a sink that does not obey the specification. | A test with a real Music Assistant server | [Hearth](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/index.md) |
| hearth-player | A Sendspin sink with no window for Windows, Linux and macOS. It decodes AC-3, E-AC-3, AC-4 and TrueHD, and renders them to a selected speaker layout. It also plays PCM, FLAC and Opus, and shows the words of a song in the terminal. Each platform has a package since v0.13.0-beta.1. | A run on a Mac, a recorded run of a wide layout through a multichannel receiver, and a service that starts with the computer | [hearth-player](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/player.md) |
| Hearth in a web browser | A page that Hearth serves. A phone, a tablet or a computer plays in a group with it. The page is in releases since v0.15.0-beta.1. | A run on a phone, and in Safari and Firefox. The page plays only stereo PCM, and is in English only. | [Play in a web browser](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/web-player.md) |
| Hearth for Android | A Sendspin sink for Android TV that sends AC-3, E-AC-3 and TrueHD to the receiver. It decodes on the device for karaoke, for AC-4, and if the receiver refuses a format. It also plays PCM, FLAC and Opus. It has the lyric screen, the controls and a pairing code as a QR code. There is one recorded run with a Shield and a receiver. Each release since v0.13.0-beta.1 has the APK. | A run on a TV box of the decode on the device, and AC-4 to a receiver | [README](https://github.com/iainchesworthlabs/iclforge/blob/main/apps/hearth/android/README.md) |
| ESP32 sinks | `hearth_sink` on the ESP32-S3, the ESP32-C6 (stereo) and the ESP32-P4. Each release since `v0.11.0-beta.1` has their firmware images. The images for the S3 and the P4 have the AC-4 and TrueHD decoders. The P4 also places the objects of AC-4. | TDM with the ES9080 pair, and a test of the 256-bit TDM frame on a P4 of revision 1.x. On the P4X kit, a measurement of the TDM clocks. | [ESP32-S3 sink guide](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/sink-esp32-s3.md), [Sink firmware](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/hearth/sink-firmware.md) |

These parts of the desktop player are not complete:

- A recorded run of the passthrough from the window to a real receiver. CI uses a test link, and `forge play` uses the same code with real receivers.
- The pictures of a paired sink and of a group on the Network page.
- A review of the six machine translations by native speakers.

These parts of karaoke are not complete:

- Karaoke in AC-4. The specification has no karaoke mode.
- A recorded run on a TV box of the decode of a karaoke stream. Hearth for Android has this function.
- A recorded run on a Mac of the function that follows the media of a different application. Developers report that Apple blocks this function from macOS 15.4.
- A microphone on a board (M8 to M10 of the microphone plan). This work starts after v1.0.0.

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
| ESP32-P4 | 5.1.4 from a server. The board decodes it in real time from a file or a URL (0.71 to 0.87 of the time of a frame). A server sends stereo PCM. More than 7 objects are too slow. |
| ESP32-S3 | 5.1 with A-SPX or A-CPL in real time |
| ESP32-C6 | The decoder needs 286,365 bytes, which the C6 does not have with Wi-Fi. Hearth sends it PCM. |
| Sinks in a group | On an ESP32-P4, more than 5 objects, or objects with a 5.1 bed. On an ESP32-S3, all objects. |

The licence of Dolby Encoding Engine ended on 2026-11-06, and there is no renewal. Thus we cannot make new reference streams with it.

### Library — API freeze → v1.0.0 (was AP1, L)

The rules for versions are in [`docs/library/api-stability.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/api-stability.md), with the conditions for the release. These steps wait for v1.0.0:

- Run `tools/release/freeze_abi.py --apply`. It adds `inline namespace v1` and makes the ABI gate mandatory. `SOVERSION` follows the major version automatically.
- Make the lists of exported symbols again, because six of them are not up to date.
- Change the package name `libiclforge0` to `libiclforge1`.
- Publish the npm package for the first time, after the release.

### Library — TrueHD module (was IM5, Partial)

`libs/truehd` decodes and encodes TrueHD and MLP. We compare it with FFmpeg and with Dolby's tools. We wrote it from the TrueHD (MLP) Reference Specification, which the owner has and the repository does not. [`libs/truehd/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md) has the places where the specification and the streams do not agree. [TrueHD and MLP in the library](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/truehd.md) describes the functions.

The substream for Atmos objects is **provisional**. The decoder reads it from commercial discs at 48 kHz. We did not test 96 and 192 kHz. No external program has a recorded decode of the objects that our encoder writes, and a licensed Dolby decoder can refuse them.

| Part | Not complete |
|---|---|
| Decoder | Heavy DRC. The streams do not show the position of its bits. |
| Encoder | An IIR filter, a negative output shift and heavy DRC. LSB bypass and noise are only for `kBedMatrices`. The C API, the bindings and the GUI do not write MLP. |
| Atmos objects (provisional) | A read by an external decoder. The Dolby Reference Player plays the bed, but it did not read the object metadata at 96 or 192 kHz. There are no measurements of the bed render for positions between the loudspeakers, for the height and for the size. `truehd-atmos` does not read IAB. |
| Containers | A test of an `.m2ts` file with a disc player, and the PES headers of a disc's AC-3 core ([`libs/containers/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/containers/ERRATA.md)). There is no external oracle for the MAT reader. |
| Forge | `live` and `fmp4` refuse TrueHD. There is no recorded run of `play` that sends TrueHD to a receiver. |
| Hearth | A recorded run of MAT on WASAPI and Core Audio. On Android there is one run, in stereo, with a Shield Pro and one receiver. A network group does not start at the restart before a seek. |
| Crucible | A recorded run of the TrueHD mode with a receiver |
| ESP32 sinks | 5.1 on the ESP32-S3, which is too slow through the sink. The S3 lists only 2.0. The memory of the C6 is too small for the decoder. See [ESP32-S3](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/platforms/bare-metal/esp32-s3.md#truehd). |
| Bindings | The Atmos layer and the edits of metadata |
| Comparison with Dolby Encoding Engine | The licence ended on 2026-11-06, so new comparisons need a new licence or other Dolby streams. The existing set is on the computer of the owner. |

### Crucible — cross-platform product (was UX12, Partial)

Crucible operates on real hardware with Windows and Linux. The macOS part compiles, and CI runs its tests without a window. These parts are not complete:

- A run of Crucible on a Mac with audio.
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
| **IAMF** (was IM3) | Nothing is planned. The module does not encode or decode Opus, AAC-LC and FLAC, and does not encrypt its output. It also does not render or mix, because the standard gives this work to the Open Audio Renderer. |
| **IAB** (was IM1) | A check of an IMF package by a commercial IMF tool, and of `imf-base=` with a real package that has pictures. Netflix Photon found no error in the packages ([Validation](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/verification.md#imf-packages)). |
| **Object signing of E-AC-3** | Nothing is planned. The project does not supply a key. See [Object signing](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/concepts/object-signing.md#decode-modes). |
| **AC-4 content signing** | The open questions at the top of `libs/ac4/ERRATA.md`. The code does not have a second entry, revocation and other digests, and it refuses an MP4 file. The project does not supply a key or a certificate. TrueHD does not have this function. See [Signing](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/library/signing.md#ac-4-content-signing). |
| **Dolby reference content** | See the list below. |
| **The same output from each compiler** (was VX12) | The expected hashes of the float32 encoder, which do not agree with a new GCC build. A fixed-point version of the transient detector is optional. |
| **Listening test** (was VX9) | A first session. The tools are in `tools/listening/`. See [`tools/listening/responses/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/listening/responses/README.md). |
| **Translations of Crucible** (was CR1) | A review of the six machine translations by native speakers |

The checks with Dolby reference content are optional, and run only on a computer with the files. See [Validation](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/verification.md#dolbys-online-delivery-kit-tools). These problems remain:

- By default, `forge decode` returns 0 when a stream loses most of its frames, with a warning. With `strict`, it returns 2.
- `streamdemuxer` always asks for a key, so there is no test of a decryption.
- The StreamValidator of Dolby refuses an automatic browser (HTTP 403).

---

## Proposed

| Item | Notes | Was |
|---|---|---|
| A GStreamer element, or an external encoder for FFmpeg, for more than 5.1 and for JOC | It would use the C API, and be in a different repository. | AP10 |
| More checks with the Dolby Reference Player in CI | More than `none/cpl/spx/aht/all`, on a self-hosted Windows computer | VX5 |
| Forge GUI, Hearth and Crucible for Windows on Arm | The CLI and `hearth-player` have ARM64 packages. Qt now supplies a native ARM64 kit for Windows. | — |
| Calibration of the perceptual criterion of the encoder | `kPerceptual` | EQ14 |
| A plug-in for a DAW or an NLE | Only a study | — |
| Common Encryption in the writers | The readers decrypt Common Encryption, WebM encryption, HLS SAMPLE-AES and DVB-CISSA with your keys ([Protected files](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/concepts/protected-files.md)). No writer encrypts. A packager can do this after `forge`. | — |
| One PCB with an ES9080 pair for the ESP32 sinks | See the table of the levels above. The TDM output of the P4 and the PCB remain. | — |
| winget and ConanCenter | The manifests are ready. The CLA and the submission remain. | DR4 |
| AC-4 in the reports of performance and quality (**M**) | The speed, the memory, the [decode quality](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/quality-trend.md#ac-4-decode-quality) and the [encode quality](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/quality-trend.md#ac-4-encode-quality) are complete. The comparison with other tools remains. | [Performance and quality](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/performance-quality.md) |
| New names (phase N1, **L**) | The names in the repository are complete ([Renamed](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/renamed.md)), and PyPI has `iclforge`. The SonarCloud project key still has the old name. | — |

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
| DR | DR1–DR3, DR5, DR7–DR8 | DR9 partial; DR4 proposed; DR6 blocked |

[CHANGELOG.md](https://github.com/iainchesworthlabs/iclforge/blob/main/CHANGELOG.md) describes each completed item.

</details>

---

We wrote this page again on 2026-09-17. The git history has the previous version at `a7d3bd56` and before.
