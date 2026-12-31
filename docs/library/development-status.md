# Development status

This page gives the status of each codec, tool, metadata field and container in this repository.

| Page | Contents |
|---|---|
| **This page** | The status of each function |
| [Capabilities](capabilities.md) | What each function does, with the section of the standard and the limits |
| [Validation](../verification.md) | How we test each statement, and where there is no external reference |
| [Roadmap](../roadmap.md) | Possible work and its history, with IDs (`IM5`, `AP10`) |
| [Application coverage](application-coverage.md) | Which applications have each function |

[Capabilities](capabilities.md) and [Validation](../verification.md) are the reference ([Contributing](../contributing.md)). Change them first, and then the row here.

**Symbols:**

| Symbol | Meaning |
|---|---|
| 🟢 | Complete |
| 🟡 | Partial, or in progress |
| 🔴 | Not started, refused or out of scope |
| 🔵 | After 🟡 or 🔴: a known difference that we accept. The remainder of the row will not be done, and the note gives the reason. |

A 🟡 or 🔴 without 🔵 is open work. The status is for the library, and not for the applications. A green row can have a note about a missing reference or a limit.

We compared these tables with the standards of the headings below, with Annexes C to H of TS 102 366, and with the container specifications. [Standards cross-check](#standards-cross-check) lists the open differences.

---

## AC-3 (A/52 / TS 102 366)

| Category | Feature | Status | Priority | Criticality | Notes |
|---|---|---|---|---|---|
| **Encoder** | Syncframe / BSI / audio blocks (bsid ≤ 8) | 🟢 | High | Essential | The decoder uses the same tables and bit allocation |
| | Coding modes 1+1, 1/0, 2/0, 3/2 ± LFE | 🟢 | High | Essential | Layout names in the CLI |
| | Coding modes 3/0, 2/1, 3/1, 2/2 | 🟡🔵 | Low | Optional | All four modes encode and decode, with or without LFE, and agree with FFmpeg to 87 to 101 dB. Give `layout=` a list of Table E2.5 (`L,C,R`, `L,R,Cs`, `L,C,R,Cs`, `L,R,Ls,Rs`). A WAV with a channel mask uses its own mode. Accepted: there is no short name for these modes, and a file without a mask uses only its number of channels ([File I/O](file-io.md#round-tripping-channel-order)) |
| | Sample rates 48 / 44.1 / 32 kHz | 🟢 | High | Essential | 44.1 kHz uses two frame sizes in turn |
| | CBR bit rates (Table 5.18, 32–640 kbps) | 🟢 | High | Essential | AC-3 has no VBR |
| | Block switching (§8.2.2) | 🟢 | High | Essential | A detector for each channel |
| | Exponents D15 / D25 / D45 | 🟢 | High | Essential | From how long the exponents stay the same |
| | Coupling (§7.4) | 🟢 | High | Essential | Automatic start and end; `chincpl` for each channel |
| | Rematrixing 2/0 (§7.5.3) | 🟢 | Medium | Important | Minimum-power rule |
| | Delta bit allocation (§7.2.2.6) | 🟢 | Medium | Important | Automatic; not for the LFE |
| | Dither (`dithflag`, §7.3.4) | 🟢 | Medium | Important | From the content of each channel and block |
| | Bit allocation parameters (§8.2.12) | 🟢 | High | Essential | Basic-encoder set; `dbpbcod` 3 |
| | Objects as 5.1 bed pan | 🟢 | Low | Optional | The object metadata does not stay. For JOC, refer to the Atmos section |
| **Metadata** | `dynrng` (§7.7.1) | 🟢 | High | Essential | Five profiles of this project |
| | `compr` (§7.7.2) | 🟢 | High | Essential | A limit for the peak of the mono downmix |
| | `dialnorm` (§5.4.2.8) | 🟢 | High | Essential | From BS.1770-4, or your own value |
| | Downmix levels (`cmixlev` / `surmixlev`) | 🟢 | High | Essential | Tables 5.9 / 5.10 |
| | Service / production BSI (`bsmod`, `langcod`, timecode, `copyrightb`, `origbs`, `dsurmod`, …) | 🟢 | Medium | Important | Encode, decode, probe |
| | Annex D Surround EX / Headphone / A/D (`dsurexmod`, `dheadphonmod`, `adconvtyp`) | 🟢 | Medium | Optional | In `xbsi2` with bsid 6, and in `infomdat` for E-AC-3 |
| | Annex D alternate syntax (bsid 6, `xbsi1` / `xbsi2`) | 🟢 | Medium | Optional | Encode and decode; an older decoder ignores the fields (§D3.2) |
| | Additional BSI and aux data (`addbsi` §5.4.2.31, `auxdata` §5.4.4) | 🔴🔵 | Low | Optional | The decoder reads past them, and the encoder does not write them. A `metadata` edit does not change them. Accepted: no standard or receiver that we know uses these bytes |
| **Decoder** | Full AC-3 reconstruction | 🟢 | High | Essential | The same core as the encoder; compared with FFmpeg |
| | CRC1 / CRC2 validation | 🟢 | High | Essential | The encoder calculates CRC1 |
| | §7.8 / dialnorm output stage | 🟢 | High | Essential | Optional; Lo/Ro, Lt/Rt, mono, RF |
| | §7.10 error concealment | 🟢 | Medium | Important | Optional; repeat or silence |
| | Consumer diagnostics sink | 🟢 | Low | Optional | Incorrect CRC, and unknown EMDF id |
| | Karaoke mode (Annex C, informative) | 🟢 | Low | Optional | `probe` shows a karaoke service (`bsmod` 7). `forge decode` has the two decoders of Annex C: karaoke-aware (`karaoke`) and karaoke-capable (`karaoke=none\|v1\|v2\|v1+v2`). We compared them with the coefficients of the annex and with the reference decoder of Dolby. E-AC-3 uses the same method, for one independent substream without objects. The annex also has optional controls to move or change the level of a part, and these are not available. Refer to the [Karaoke guide](../karaoke/index.md) |

---

## E-AC-3 (Annex E)

| Category | Feature | Status | Priority | Criticality | Notes |
|---|---|---|---|---|---|
| **Encoder** | Independent + dependent substreams | 🟢 | High | Essential | `AccessUnitEncoder` for the wide layouts |
| | Layouts through 7.1.4 (`chanmap`) | 🟢 | High | Essential | 7.1.4 has two dependent substreams |
| | Multi-programme authoring (I0–I7) | 🟢 | Medium | Important | All eight programmes, each with its own layout, dialnorm and metadata. The sample rate and the number of blocks are the same for all (§E2.3.1.2) |
| | Associated-service `bsmod` / `mainid` labelling | 🟢 | Medium | Important | Written, read, and compared with the `bsmod` of the stream. `forge probe json=1` shows the service data of the PMT and the `asvc` bit of a `dec3` box. Hearth shows them also |
| | Sample rates + `fscod2` half rates | 🟢 | Medium | Important | No external decoder reads the audio at the half rates |
| | CBR and VBR (per substream) | 🟢 | High | Essential | VBR is only for E-AC-3; there is also a mean bit rate (ABR) |
| | Short syncframes (`numblkscod` 0–2) + `convsync` | 🟢 | Medium | Important | Also with objects; `eac3_latency()` follows the frame length |
| | Exponent strategies (`expstre` 0/1) | 🟢 | High | Essential | Table E2.10, or for each block |
| | Standard coupling (§E3.3) | 🟢 | High | Essential | In `auto` |
| | Spectral extension (§E3.6) | 🟢 | High | Essential | In `auto` |
| | AHT + GAQ (§E3.4) | 🟢 | High | Essential | In `auto`; no delta bit allocation in these streams, because it was worse |
| | Delta bit allocation (§7.2.2.6 under Annex E) | 🟢 | Medium | Important | Also in the coupling channel; the encoder compares the result with and without it |
| | Enhanced coupling (§E3.5) | 🟢 | Medium | Important | Not in `auto`, because FFmpeg cannot read it. No external reference |
| | Transient pre-noise (§3.7) | 🟢 | Low | Optional | Not in `auto`, because it was worse. A DEE stream is in the gold-reference check. The decoder has a delay of 1536 samples: call `flush()` at the end, or you lose the last unit |
| | Bit allocation transmitted (`bamode` 1) | 🟢 | High | Essential | The encoder sends its own values |
| | Closed-loop `auto` tool selection | 🟢 | High | Essential | From the spectrum; only coupling, spectral extension and AHT |
| **Metadata** | `mixmdate` downmix levels | 🟢 | High | Essential | Tables D2.2 to D2.6 |
| | Programme-mix wire format (`pgmscl`, `mixdef`, pan, `blkmixcfg`, …) | 🟢 | Medium | Important | Written and decoded (§E2.3.1.12 to §E2.3.1.61) |
| | Receiver-side programme mixer | 🟢 | Medium | Important | `AssociatedServiceMixer`, `forge decode associated=` and `forge monitor associated=` (§E3.10), with the gains, the scales and the pan of Tables E3.15 to E3.17. Not used, because Annex E gives no method: `premixcmp*`, speech enhancement and `blkmixcfginfo`. There is no external reference. `play` sends a coded programme and mixes nothing. Hearth mixes the service that you select on its Decoder page |
| | `infomdat` service / production | 🟢 | Medium | Important | Table E1.2 |
| **Decoder** | Full E-AC-3 reconstruction | 🟢 | High | Essential | Each Annex E tool, alone or together |
| | Dependent render (§E3.8.2) | 🟢 | High | Essential | Including 7.1.4 |
| | Legacy AC-3 core + E-AC-3 extension (§E2.3.1.2) | 🟢 | Medium | Important | `StreamKind::kAc3CoreEac3Extension` |
| | Convertible substreams (`strmtyp` 2) | 🟡🔵 | Low | Optional | The library writes, decodes, examines, cuts and joins streams of this type (`FrameConfig::ac3_frmsizecod`, `converted_frmsizecod`). It does not convert them to or from AC-3. Accepted: A/52 gives no procedure, and no other tool does this conversion |
| | Multi-programme select | 🟢 | Medium | Important | One programme for each decode (`DecoderConfig::programme`) |
| | Dependent failure → bed-only | 🟢 | Medium | Important | Concealment |

---

## Atmos / JOC / OAMD / EMDF (TS 103 420)

| Category | Feature | Status | Priority | Criticality | Notes |
|---|---|---|---|---|---|
| **EMDF** | Container parse / write (Annex H) | 🟢 | High | Essential | The position of the data was compared with DEE |
| | Reserved / unsupported EMDF variants (§H.2.2) | 🔴🔵 | Low | Optional | Refused. Accepted: the standard gives no size for the fields of `protection_length_primary` 00 and `emdf_version` other than 0 ([Decoding](decoding.md)) |
| **OAMD** | Payload encode (project subset) | 🟢 | High | Essential | `AtmosEncoder` |
| | Payload parse (broader than encode) | 🟡🔵 | Medium | Important | The decoder reads all of §5.5. The encoder writes one bed or dynamic objects, with more than one update in a frame. Accepted: the encoder writes no ISF programme, second bed or `trim_element`, because no input here has them |
| | Channel-based immersive (OAMD bed, no dynamic objects) | 🟢 | Medium | Optional | `forge atmos-cbi` and the `BedProgram` constructor of `AtmosEncoder` encode beds of 5.1.4, 7.1.4 and 9.1.6. We compared the order of the channels with DEE streams of the three layouts |
| **JOC** | Matrix encode (5.X downmix) | 🟢 | High | Essential | 7.X is only for decode |
| | Reserved configurations (`oa_md_version` ≠ 0, ISF index 6/7, `joc_dmx_config_idx` 5–7, `joc_ext_config_idx` ≠ 0) | 🔴🔵 | Low | Optional | Refused. Accepted: the tables reserve these values and give no fields for them ([Decoding](decoding.md)) |
| | Object reconstruction (QMF + MDCT, §6.6.6) | 🟢 | High | Essential | In the QMF domain by default; self-check better than −20 dB |
| | `joc_clipgain` application (§6.3.3.2) | 🟢 | Medium | Important | Applied one time to the PCM of the objects, and never to the bed. The Dolby Reference Player does the same (2026-09-22) |
| | Phase-shift downmix (Table 47 configs 3/4, "90 degree phase shift") | 🟢 | Low | Optional | Decoded in the same way as without the shift (§6.6.6). A DEE stream of config 3 decodes correctly |
| | 7.X downmix needing a dependent substream (Lb/Rb, or Tfl/Tfr) | 🟡🔵 | Medium | Important | Decoded for the full access unit (42 to 48 dB for each object, on streams that we made). With only one substream, there is no object audio, only the metadata. Accepted: no other stream has configs 1, 2 or 4, and thus the position of Tfl and Tfr comes from Tables 47 and 53 |
| **Atmos encode** | Bed + objects in E-AC-3 | 🟢 | High | Essential | `oba::AtmosEncoder` |
| | Object size / spread / zone constraints (wire) | 🟢 | Medium | Important | Transmitted in OAMD |
| | Extent / zone / snap in renderer | 🟢 | Low | Optional | `LayoutRenderer`: channel lock, zones (Tables 20 and 21), elevation and size ([Spatial & Atmos](spatial-and-atmos.md)). The 5.1 downmix of the encoder uses only points (§4.3) |
| | Divergence, screen factor and depth factor in renderer | 🟡🔵 | Low | Optional | Decoded and shown. Accepted: §5.2.7 gives no positions for the divergence, and the output layouts have no screen |
| | Complexity index / addbsi marker (§8.3) | 🟢 | High | Essential | Probe, `dec3`, HLS `CHANNELS="…/JOC"` |
| | Scene timeline (`ObjectScene`) | 🟢 | Medium | Important | For the CLI, the GUI and the live mode |
| | Live object positions (OSC, MIDI, game controller) | 🟡🔵 | Low | Optional | `positions=osc:`, `midi:` and `gamepad:`, and **Move objects with** in the GUI. MIDI and the controller use the kernel nodes on Linux, WinMM and XInput on Windows, and CoreMIDI and IOKit HID on macOS. On Android, the application passes them on, as the Shield demo does. The tests use a stand-in for the Linux nodes and a virtual MIDI device on Android, and not a real device |
| **Signing** | EMDF protection HMAC | 🟡🔵 | High | Essential | You can sign with your own key. Accepted: this project supplies no key, and Dolby decoders play an unsigned stream as 5.1 ([Object signing](../concepts/object-signing.md)) |
| | Authenticity-tag detect / verify | 🟢 | High | Essential | `probe` and `signing::verify_*`, with one key or more. A frame is valid only if its container is all of the object data |
| | Unchecked object decode (default) | 🟢 | High | Essential | The decoder makes the objects without a check of the tag |
| | Multi-key verify (keyring) | 🟢 | Medium | Important | `signing::verify_atmos_stream_any`, and `verify-objects` with more than one `signing-key=`. The result has a count for each key ([Object signing](../concepts/object-signing.md#several-keys-the-keyring)) |
| | Licensed soft-gate (bed on fail) | 🟢 | Medium | Important | `signing::gate_atmos_stream` and `gate-objects`: an incorrect or missing tag gives only the bed. They refuse object data that they cannot verify or remove |
| **Tools** | Strip object layer (bitstream) | 🟢 | Medium | Important | The bed stays the same, bit for bit |
| | Object unlock in Dolby decoder | 🟡🔵 | High | Essential | The streams are correct. Accepted: this project supplies no key ([Object signing](signing.md)) |
| | AC-4 content signature: sign, verify, strict and report modes | 🟢 | High | Essential | `forge ac4-sign`, `ac4-verify`, `sign-content`, `verify-content` and `check-content`, on a raw `.ac4` stream (CS spec v2.6). The Forge window signs an encode, and its QC dialog examines a signature. You supply the key and the certificates. Without a certificate that you trust, the result is `chain unanchored`, and never valid. We compared it with OpenSSL and with one sample ([Signing](signing.md#ac-4-content-signing)) |
| | `forge cut`, `cat`, `metadata` and `normalize` of AC-4 | 🟢 | Medium | Important | On a raw `.ac4` stream, with no new encode. The tests use our streams and 16 streams of the Dolby encoder: after a metadata edit, the decode gives the same samples. The commands add no field to a stream |
| | AC-4 content signature in an MP4 | 🔴🔵 | Medium | Important | Refused with a message. Accepted: CS spec v2.6 §8.3.2 names no box (question 2 in `libs/ac4/ERRATA.md`) |
| | AC-4 content signature: revocation, a second entry, other digests | 🔴🔵 | Low | Optional | Refused or not examined. Accepted: the specification names none of them (questions 4, 6 and 7 in `libs/ac4/ERRATA.md`) |

---

## AC-4 (ETSI TS 103 190-1 / -2)

| Category | Feature | Status | Priority | Criticality | Notes |
|---|---|---|---|---|---|
| **Inspector (`iclforge::ac4`)** | Sync frame + Annex G CRC | 🟢 | High | Essential | Compared with DEE streams |
| | Sync frames from a stream in pieces | 🟢 | High | Essential | `SyncFrameSplitter`, without allocation. It continues after bytes that are not a frame. It finds the same frames as `scan`, with parts from 1 byte to 64 KiB |
| | TOC / presentations v0–v2 | 🟢 | High | Essential | Channel-based immersive audio up to 7.1.4 |
| | `bitstream_version` 0/1 legacy TOC | 🟡🔵 | Low | Optional | Read, and version 0 presentations decode on streams that we made. Accepted: no stream of version 0 or 1 exists outside this project |
| | Channel-coded substream groups | 🟢 | High | Essential | In `probe` and its JSON |
| | A-JOC / object / OAMD substream info | 🟡🔵 | Medium | Important | Read on streams that we made and on the A-JOC file of Chromium, which is not in the repository. Accepted: no other stream and no other decoder exists |
| | `oamd_common_data()` (TOC level, §6.2.8.1) | 🟡🔵 | Medium | Optional | Read by two versions of the code, C++ and Python, and on the A-JOC file of Chromium. Accepted: that file is the only other stream |
| | OAMD substream DATA body (`oamd_substream()`) | 🔴🔵 | Medium | Important | The inspector gives only its position, and `iclforge::ac4` decodes it. Accepted: a second parser is not necessary |
| | EMDF-only presentations (config 6) | 🟢 | Low | Optional | On streams that we made |
| | `dac4` / RFC 6381 codec string | 🟢 | Medium | Important | For MP4, TS, HLS and DASH |
| | Audio PCM decode (inspector) | 🔴🔵 | High | Essential | The inspector gives only positions; the decoder below makes the audio. Accepted: this is the design |
| **Decoder (`iclforge::ac4`)** | Presentation + channel-coded syntax | 🟢 | High | Essential | Two versions of the code (C++ and `tools/references/ac4_syntax.py`) read each committed stream in the same way, in CI |
| | ASF / ASPX / A-CPL / metadata() | 🟢 | High | Essential | The digests of DEE, and the Python version, in CI |
| | Channel-coded paths without fixtures | 🟡🔵 | Medium | Optional | Noise fill, VARVAR and time-interleaved A-SPX, the mono element, alternative presentations and sent DRC gains. We read them only on streams that we made. Accepted: no stream from a different encoder uses them. DRC gains for a 3.0 element are refused, because Tables 168 and 69 give no number of channels |
| | EMDF payload substreams | 🟢 | Medium | Important | You get the id and the bytes of each payload (`SubstreamReport::emdf_payloads`). The decoder does not interpret them |
| | Dialogue enhancement PCM apply | 🟢 | Medium | Important | The four methods of Part 1 5.7.8, from 0 dB to the maximum of the stream. The gains are correct to 0.01 dB. DEE streams use one method, and streams that we made use the others (`forge decode dialogue-enhancement=`) |
| | Elementary stream multiplexing (`b_multi_pid`) | 🔴🔵 | Low | Optional | A presentation in more than one elementary stream does not decode (Part 2 5.1.2). Accepted: the standard does not tell a decoder how to find the matching streams (`ROADMAP.md`, "AC-4 beyond the plan's scope") |
| | Advanced dialogue enhancement compressor, `max_ducking_depth` | 🔴🔵 | Low | Optional | Read, and not applied (Part 2 6.2.2.5, Table 68). Accepted: the standard gives the values, but no method |
| | Speech spectral frontend (SSF) | 🟡🔵 | Low | Nice-to-have | Decoded in the mono and stereo elements, from only the text (Part 1 4.2.9 and 5.2). Two versions of the code agree on random streams. Accepted: no stream uses this tool, and the encoder does not write it (`libs/ac4/ERRATA.md`) |
| | Immersive channel element (7.0.4, 7.1.4) | 🟢 | High | Essential | All the immersive codec modes, in full and core decoding (`forge decode decoding=`). DEE streams of 5.1.4 test three modes, and streams that we made test the others |
| | 22.2 channel element | 🟡🔵 | Low | Nice-to-have | Full decoding to 24 channels, in SIMPLE and A-SPX. Core decoding and other layouts are refused, because Part 2 gives no tables for them. The encoder writes it with an experimental option. Hearth refuses it. Accepted: there is no other stream or decoder |
| | 9.X.4 channel elements | 🟡🔵 | Low | Nice-to-have | All the immersive codec modes, in full and core decoding, with a render to 7.X.4 and 5.X (Tables 38 to 43). The encoder writes four of the modes with an experimental option. Hearth plays it as 7.X.4, and the ESP32 player refuses it. Accepted: there is no other stream or decoder |
| | Efficient high frame rate mode | 🟡🔵 | Low | Nice-to-have | The decoder joins the fragments of a unit (Part 2 5.1.3). DEE streams that we cut into fragments give the same PCM as the full stream. The encoder writes this mode with an experimental option ([Validation](../verification.md#ac-4)). Accepted: no other stream or decoder uses it |
| | Object audio: A-JOC and direct-coded objects | 🟢 | Medium | Important | A-JOC in full and core decoding, direct-coded objects, dialogue enhancement, the Annex F properties, and the ISF renderer. We tested them with the A-JOC file of Chromium and eight streams that we made. There is no other decoder for a comparison |
| | HSF / 96–192 kHz | 🟡🔵 | Low | Nice-to-have | The SIMPLE mode of mono to 7.X decodes at 96 and 192 kHz, with the output level and the downmix. The other tools are refused at these rates. Accepted: the standard permits no QMF tool there (clause 5.4), and we have no real stream |
| | PCM: SIMPLE mono and stereo | 🟢 | High | Essential | DEE streams of 2.0 have limits in CI. librempeg agrees to 83 dB or better |
| | PCM: ASPX mono and stereo | 🟢 | High | Essential | DEE streams of 2.0 from 48 to 144 kbit/s have limits in CI for SNR, energy, LSD and ViSQOL. Streams that we made test the other framing types |
| | PCM: 3.0, 5.X and 7.X | 🟢 | High | Essential | DEE streams of 5.1 from 192 to 768 kbit/s have limits in CI for each channel, and librempeg agrees to 83 dB. Streams that we made test 3.0, 7.X and the other configurations |
| | PCM: A-CPL | 🟢 | High | Essential | ASPX_ACPL_1 to 3 in the pair, 5.X and 7.X elements. DEE streams of 5.1 from 96 to 144 kbit/s have limits in CI. Streams that we made test the other modes. librempeg does not make the surround channels |
| | PCM: other frame rates | 🟢 | High | Essential | Each `frame_rate_index` through the sample rate converter, in phase with `sequence_counter` (Part 2 5.11). DEE streams at 23.976, 24, 25 and 29.97 fps are in CI |
| | Output level and DRC | 🟢 | High | Essential | The output level is correct to 0.01 dB, and each DRC curve to 0.5 dB (`forge decode output-level= drcmode=`). Two loudness corrections (Part 2 4.8.5.4 and 4.8.5.5) are tested only with values that we made |
| | Downmix | 🟢 | High | Essential | From 7.X to 5.X, stereo and mono, with the values of the stream (Part 1 6.2.17). Lo/Ro, Lt/Rt and Pro Logic II are correct to 0.01 dB (`forge decode channels= downmix=`) |
| | Channel renderer (immersive) | 🟢 | High | Essential | All the tables of Part 2 5.10.2, to 7.X.4, 7.X.2, 7.X, 5.X.4, 5.X.2, 5.X, stereo and mono (`forge decode speakers=`). DEE streams of 5.1.4 agree with the tables to 0.01 dB |
| | Presentations and mixing | 🟢 | High | Essential | The selection of Part 2 4.8.2: id, position, language, associated audio and level. The mixes of music and effects, dialogue and associated audio are correct to 0.01 dB, in CI (`forge decode presentation= language= associated= dialogue-gain= associated-gain=`) |
| | Start-up, splices and concealment | 🟢 | High | Essential | A decode can start at each I-frame, and a join at an I-frame has no gap. A damaged frame gives a repeat that fades, or silence (`forge decode conceal=`) |
| | Dolby's kit streams (Online Delivery Kit 1.5) | 🟡🔵 | High | Important | The 12 elementary streams decode with correct CRCs, lengths and channels. The 2.0 and 5.1 streams are within 0.2 LU of their declared loudness. The DASH, HLS and MP4 versions give the same samples. Accepted: Dolby supplies no PCM with them, and no other decoder reads them (`tools/checks/check_ac4_kit_streams.py`, [Validation](../verification.md#dolbys-online-delivery-kit-streams)) |
| | Dolby Spott reference streams and the level 4 reading | 🟡🔵 | Medium | Important | The nine AC-4 files from the test application of Dolby decode in full (`tools/checks/check_dolby_spott_streams.py`). `md_compat` 4 is read as level 4 because of one of these streams. If a stream loses frames, `forge decode` gives a warning, and an error status only with `strict` ([Validation](../verification.md#dolbys-online-delivery-kit-streams)) |
| | HLS packed audio (sync frames with ID3v2 tags) | 🟢 | Medium | Important | For AC-3, E-AC-3 and AC-4, `forge decode` and `probe` remove the ID3v2 tag at the start of each segment (RFC 8216 section 3.4). They show the number of tags and the time of the first. The tests use files that we made. There is no recorded run with the 12 `HLS/Audio_ID3` files of the kit |
| | WAV channel mask of the decode | 🟢 | Low | Nice-to-have | For three channels or more, as for AC-3 and E-AC-3. A channel without a WAVEFORMATEXTENSIBLE speaker gives a file without a mask |
| | API, reports and packaging | 🟢 | High | Essential | `DecoderConfig`, `OutputConfig` and `Decoder`. You can change the controls while a stream plays (`set_output()`, `set_presentation()`). The output is a frame or 256 samples at a time. Tests use the installed package with CMake and pkg-config. Hearth gets the same samples |
| | `forge decode` and `probe` | 🟢 | High | Essential | `decode` has all the controls above, and renders objects to speakers. `probe json=1` shows the frame rate, the bit rate, the I-frames, the presentations and the metadata |
| | Forge GUI: QC, player and object page | 🟢 | Medium | Important | QC measures a presentation, and the player plays one. The object page shows the objects of a file, and the player can export them |
| | Transforms (the core's: FFT, MDCT pair, KBD, QMF banks) | 🟢 | High | Essential | Each agrees with its formula to 1e-12 |
| | ESP32-P4 and ESP32-S3 (`ICLFORGE_MINIMAL_AC4`, `float`) | 🟡 | High | Important | With `CONFIG_ICLFORGE_AC4`, `hearth_sink` plays AC-4 from HTTP or from a Sendspin group. A P4 at 360 MHz plays 2.0, 5.1 and objects in real time. It also plays 5.1.4 from HTTP (0.71 to 0.87 of a frame); a server sends stereo PCM for it, and a maximum of 5 objects. An S3 plays 2.0, and 5.1 in SIMPLE mode has almost no margin (0.99). The PCM is the same as on a computer. The release images for the S3 and the P4 have the decoder ([ESP32-P4](../platforms/bare-metal/esp32-p4.md#ac-4), [ESP32-S3](../platforms/bare-metal/esp32-s3.md#ac-4)) |
| **Encoder (`iclforge::ac4`)** | SIMPLE mono and stereo | 🟢 | High | Essential | 48 and 44.1 kHz, from 8 kbit/s, with limits in CI. At 192 kbit/s, SNR and LSD are better than those of DEE. Noise fill is experimental |
| | Frame writer, sync frame, MP4 and `dac4` | 🟢 | High | Essential | The encoder, the decoder and the Python version agree. FFmpeg, MediaInfo and the MP4 muxer of DEE read the output. The `dac4` box has each presentation, or `dac4_refusal()` gives the reason. `cmaf_refusal()` names the rule of Annex H.1.2.1 that a stream does not obey |
| | ASPX mono and stereo | 🟢 | High | Essential | Below 96 kbit/s for each channel, with limits in CI. From 64 to 144 kbit/s, ViSQOL is better than DEE or within 0.03 of it. Three tools are experimental |
| | SIMPLE and ASPX 5.0 and 5.1 | 🟢 | High | Essential | A-SPX below 384 kbit/s for 5.1. librempeg decodes the output in the same way, to 82.5 dB. Limits in CI, and a comparison with DEE from 192 to 768 kbit/s. 7.0, 7.1 and some configurations are experimental |
| | A-CPL 5.0 and 5.1 | 🟢 | High | Essential | ASPX_ACPL_3 and ASPX_ACPL_2 at the bit rates of DEE. Limits in CI, and a comparison with DEE from 96 to 144 kbit/s. ASPX_ACPL_1 and stereo A-CPL are experimental |
| | Frame rates, rate modes and I-frames | 🟢 | High | Essential | Each frame rate of Part 1 Table 83 at 48 kHz, exact for 100 000 frames. The bit rate is constant, average or variable. I-frames are at an interval, at the frames that you give, and at the start of a fragment. The high frame rate mode is experimental |
| | Metadata | 🟢 | High | Essential | Loudness, DRC modes and curves, the stereo downmix, and dialogue enhancement from channels or from a stem. MediaInfo reads each value correctly in 42 configurations. Sent DRC gains are experimental |
| | Presentations and several substreams | 🟢 | High | Essential | The configurations of Part 2 Table 53, with names, languages, gains, mix values and EMDF payloads (`forge ac4-encode substreamN= presentationN=`). The decoder mixes each one correctly to 0.01 dB, in CI, and MediaInfo shows them. A 3.0 dialogue is experimental |
| | API, CLI and packaging | 🟢 | High | Essential | `EncoderConfig` and `Encoder`, and `refusal_reason()` for a configuration that is not permitted. `sync_frame()` is for raw files and MPEG-2 TS. `forge ac4-encode` has an option for each setting. Tests use the installed package |
| | Forge GUI encode | 🟢 | Medium | Important | The AC-4 tab encodes each source in its own layout: mono to 5.1, 5.0.4 and 5.1.4, and the experimental layouts with a switch. More than one source becomes substreams with presentations, and the tab can sign the stream with your key. The Objects tab writes A-JOC or direct-coded objects, and the two pages show the `forge` command that writes the same bytes. A live session, Monitor and Record encode AC-4 to 5.1, and a live session writes AC-4 objects too. For dialogue stems, EMDF payloads and the gains of a presentation, use the command line |
| | Immersive layouts | 🟢 | High | Essential | 5.0.4 and 5.1.4, in three codec modes. 7.0.4, 7.1.4, ASPX_ACPL_1 and A-JCC are experimental. We compared 5.1.4 with DEE from 192 to 768 kbit/s |
| | 9.0.4 and 9.1.4 | 🟡🔵 | Low | Nice-to-have | Experimental (`experimental=nine-x-4`), in four codec modes. ASPX_AJCC, dialogue enhancement and the height downmix are refused. Only a decoder of level 7 selects it. The default level of our decoder is 7. Accepted: there is no other stream or decoder |
| | 22.2 | 🟡🔵 | Low | Nice-to-have | Experimental (`experimental=twenty-two-two`), in SIMPLE and A-SPX. A-CPL, dialogue enhancement, downmix values and DRC gains are refused. Only a decoder of level 7 selects it. Accepted: there is no other stream or decoder |
| | Objects | 🟡🔵 | Medium | Essential | Experimental (`experimental=objects`): A-JOC with a computed downmix or a 5.0 or 5.1 bed, and direct-coded objects. The SNR of each object is 40 to 75 dB. MediaInfo reads the number of objects correctly. Accepted: no other decoder that we can use reads the audio |

---

## TrueHD / MLP

We wrote this library from the TrueHD (MLP) Reference Specification, which is not public. [`libs/truehd/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md) tells you where the specification and the streams do not agree, and has the open questions. The priority of a row that is not complete is provisional ([Roadmap](https://github.com/iainchesworthlabs/iclforge/blob/main/ROADMAP.md#library--truehd-module-was-im5-partial)).

| Category | Feature | Status | Priority | Criticality | Notes |
|---|---|---|---|---|---|
| **Codec** | TrueHD and MLP decoder (`iclforge::truehd`) | 🟢 | Medium | Important | Substreams 0 to 3, all the tools and all the checks. The same samples as FFmpeg on 25 streams ([TrueHD and MLP](truehd.md)) |
| | TrueHD encoder (`iclforge::truehd::Encoder`, `forge truehd-encode`, `iclforge_truehd_encoder_*`) | 🟢 | Medium | Important | 1 to 8 channels, 44.1 to 192 kHz, 16, 20 and 24 bits. FFmpeg returns each sample (43 cases and a fuzz test). It does not write IIR, LSB bypass, heavy DRC or noise ([TrueHD and MLP](truehd.md)) |
| | MLP encoder (`EncoderConfig::kind`, `forge truehd-encode` with a `.mlp` output) | 🟢 | Low | Nice-to-have | 1 to 6 channels in one substream. FFmpeg returns each sample (11 cases). The C API and the bindings do not write it ([TrueHD and MLP](truehd.md)) |
| | IIR, LSB bypass, block data length, permuted `ch_assign`, extra data, 16-channel substream | 🟡 | Medium | Important | Decoded. FFmpeg agrees for the first four and for extra data. There is no external reference for the layout of the extra data, the terminators and the substream with 16 channels. [Validation](../verification.md#truehd-and-mlp) has the result for each function |
| | Noise generators 0 and 1 | 🟡 | Low | Nice-to-have | FFmpeg agrees with both on streams that we made, and three DEE streams are correct. Some values come from FFmpeg, and not from the specification (ERRATA question 5, entry 44 and question 43) |
| | Heavy DRC | 🔴 | Low | Nice-to-have | Not read: the specification does not tell you where the bits are (ERRATA open question 10) |
| | Atmos substream (16 channels), object audio metadata, the evolution frame | 🟡 | Medium | Important | Provisional. The decoder reads substream 3, the evolution frame and the object metadata. `forge decode` writes the objects, or renders them to speakers (`truehd-render=`). `forge truehd-atmos` writes a 7.1 bed and a maximum of 16 object channels, from a WAV file, an ADM master or an IAB master. At 48 kHz, substream 3 of the commercial discs that we have decodes, and each lossless check passes. We did not test 96 and 192 kHz (ERRATA entries 60 to 69) |
| | Content signing (evolution frame) | 🟡 | Medium | Important | The tag for each frame is available, with your own key: sign, verify, more than one key, and the gate (`iclforge::truehd::signing`, `sign-objects`, `verify-objects`, `gate-objects`). A licensed decoder does not accept it as one from Dolby. The `ContentSignature` of the specification is not available ([Signing](signing.md#the-seam-for-other-codecs), [Object signing](../concepts/object-signing.md#sibling-truehd-evolution)) |
| **Applications** | `forge decode` and `forge probe` | 🟢 | Medium | Important | `.thd` and `.mlp`, to a 24-bit WAV; `probe` examines each unit |
| | `forge levels`, `loudness`, `mkv`, `mp4`, `ts`, `spdif`, `unspdif`, `demux`, `remux`, `truehd-encode` | 🟢 | Medium | Important | Raw streams, or a container with one. `ts` writes only the Blu-ray profile. `truehd-encode` writes MLP to an `.mlp` name. Three CI checks compare the output with FFmpeg |
| | `forge metadata`, `normalize`, `qc`, and the channel meaning in `probe` and `truehd-encode` (TH spec §14) | 🟡 | Medium | Important | The dialogue level, the mix level, the source format, the control bit and the two DRC gains. The encoder writes them, and `metadata` and `normalize` change them in a finished stream. The audio stays the same. There is **no reference for the meaning of the values** (ERRATA questions 51 to 56) |
| | `forge monitor`, and `transcode` to AC-3, E-AC-3 or AC-4 | 🟢 | Medium | Important | `transcode` cannot write AC-4 with eight channels, and uses the 6 channel presentation |
| | `forge play` | 🟡 | Medium | Important | Sends TrueHD to a receiver as MAT, or plays the decode. There is no recorded run with a receiver |
| | `forge fmp4` | 🔴 | Medium | Important | Refused with a reason and exit status 1. CMAF, HLS and DASH have no definition for TrueHD here |
| | Forge project file (`.forgeproj`) | 🟢 | Low | Optional | The GUI saves projects with the codec `truehd`, and `forge project` runs them |
| | Forge GUI | 🟢 | Medium | Important | Plays, examines and encodes TrueHD. Plays and examines MLP. A live session and Record write TrueHD, with no recorded run to a receiver ([Encode TrueHD](../forge/gui/truehd-encode.md), [Live capture](../forge/gui/live-session.md#truehd)) |
| | Hearth | 🟡 | Medium | Important | Plays TrueHD and MLP, and sends access units to sinks. MAT ran on ALSA, PipeWire and Android. There is no recorded run on WASAPI or CoreAudio |
| | Crucible | 🟡 | Medium | Important | A TrueHD 5.1 output mode, which you select. There is no recorded run with a receiver, and no Atmos in TrueHD |
| | ESP32 sinks | 🟡 | Medium | Important | The ESP32-P4 and ESP32-S3 decode TrueHD with `CONFIG_ICLFORGE_TRUEHD`, the S3 only 2.0. The published images have the decoder since v0.13.0-beta.1. The ESP32-C6 does not have sufficient memory |
| **Bindings** | C API: decode and encode | 🟢 | Medium | Important | `iclforge_truehd_*`. The output has the SHA-256 of FFmpeg. The examples are `examples/capi_decode_truehd.c` and `capi_encode_truehd.c` ([C API](c-api.md#truehd-and-mlp)) |
| | Python, JavaScript (WebAssembly) and Rust bindings | 🟡 | Medium | Important | Probe, scan, decode and encode. The Atmos data and the metadata edits are not available |
| **Carriage** | MP4 `mlpa` / `dmlp` | 🟢 | Medium | Important | Write, fragment and read, in the layout of FFmpeg. We found no Dolby document for it ([TrueHD in the containers](muxing-and-sinks.md#truehd-in-the-containers)) |
| | Matroska `A_TRUEHD` | 🟢 | Medium | Important | Write and read; compared with FFmpeg in the two directions |
| | MPEG-TS `stream_type` 0x83 (Blu-ray profile) | 🟢 | Medium | Important | Written with the `HDMV` registration, as a transport stream or an `.m2ts` file. An `.m2ts` file can have an AC-3 core, and FFmpeg reads the two streams bit for bit. No disc player read a file. Read with or without it, in packets of 188 and 192 bytes. DVB and ATSC are refused |
| | IEC 61937 MAT (data type 22) pack and unpack | 🟢 | Medium | Important | 24 access units in a burst of 61,440 bytes, the same as FFmpeg, byte for byte. There is no reference to read MAT. One receiver, an Onkyo TX-RZ740, played MAT from Hearth |
| | Fragmented MP4 / CMAF, HLS, DASH | 🔴🔵 | Low | Optional | The library can make fragments, but no published document gives a codec string or manifest data (we looked again on 2026-12-24), and `forge fmp4` refuses. Accepted until a document does |
| | `PassthroughSink` and device capability lists | 🟡 | Medium | Important | ALSA, PipeWire, WASAPI and Android can send MAT. Receivers played it from ALSA, PipeWire and Android |
| | MP4 protected tracks (Common Encryption, `enca`) | 🟢 | Low | Optional | Read with your key ([Protected files](../concepts/protected-files.md)). The test files are from this project, because no other program that we have encrypts `mlpa` |
| **Verification** | Shipping TrueHD interop | 🟡 | Low | Important | FFmpeg is the only reference in CI. The full set of DEE streams, on 2026-10-31, gave 87 PASS, 9 ALTER, 46 UNEXPLAINED and 0 FAIL from 142. The UNEXPLAINED results are open. The Dolby Reference Player accepted the streams that we tried, and one receiver played MAT |
| | Fuzzing and the encoder-space search | 🟡 | Medium | Important | Four fuzz tests of the library, a comparison with the decode of FFmpeg, and a search of the encoder configurations. The comparison cannot fail the CI job yet. There was no run of more than ten minutes |
| | Performance, memory and kernel benchmarks | 🟡 | Medium | Important | Stereo and 5.1, encode and decode, are in the performance, memory and kernel benchmarks. There are no instruction counts or image sizes for the Cortex-M3 and the ESP32, and no minimum-footprint profile |

---

## IAB (SMPTE ST 2098-2)

| Category | Feature | Status | Priority | Criticality | Notes |
|---|---|---|---|---|---|
| **Reader** | Elementary `.iab` parse | 🟢 | High | Essential | Compared with `iab-validator` of DTS |
| | Bed / object definition tree | 🟢 | High | Essential | The reader calculates the positions, gains and spreads |
| | `AudioDataPCM` | 🟢 | High | Essential | Full PCM |
| | `AudioDataDLC` (Annex B) | 🟢 | Medium | Important | 48 and 96 kHz, bit for bit; `decode_dlc`, which `build_iab` uses |
| | MXF Track File extract (ST 2067-201) | 🟢 | High | Essential | Only the necessary KLV data |
| **Bridge** | IAB → Atmos encode (positions / gains) | 🟢 | High | Essential | `adm::build_iab` and `forge atmos-iab`. Each channel of Table 19 has a position, and the reserved codes are refused |
| | Spread + `ObjectZoneControl` → JOC | 🟡🔵 | Medium | Important | A spread becomes an object size. A zone becomes one of six presets, or the smallest preset that includes all its zones. `forge atmos-iab` tells you what changed. Accepted: OAMD has only these presets |
| | Decorrelation, snap tolerance | 🔴🔵 | Low | Nice-to-have | Read, and not kept. `forge atmos-iab` tells you. Accepted: OAMD has no field for them |
| | More than 15 bed channels and objects besides the LFE | 🟢 | High | Important | `reduce_objects` (`iclforge/objects/reduce.hpp`) mixes a maximum of 128 into the 15 that TS 103 420 §8.3.2.2 permits with the LFE. `forge atmos-iab`, `atmos-adm` and `truehd-atmos` use it, also for ADM. We did not compare it with the reduction of a different tool |
| **Writer** | IAB encode | 🟢 | Low | Nice-to-have | `write_iaframe` and `write_iabitstream`, with `encode_dlc` for lossless audio |
| | MXF Track File write (ST 2067-201) | 🟢 | Low | Nice-to-have | `write_mxf_iab`. It refuses what ST 2067-201 does not permit. FFmpeg and Netflix Photon 5.1.0-rc.3 found no error ([Validation](../verification.md#imf-iab-track-files)) |
| | IMF package: CPL, PKL and Asset Map (ST 2067-3, ST 2067-2, ST 429-9) | 🟢 | Low | Nice-to-have | `write_imf_package` and `forge imf-package`. It can add the IAB track to a composition that has pictures. The schemas of SMPTE and Photon 5.0.1 found no error ([Validation](../verification.md#imf-packages)) |

---

## ADM / BW64 (ITU-R BS.2076 / BS.2088)

| Category | Feature | Status | Priority | Criticality | Notes |
|---|---|---|---|---|---|
| **Reader** | BW64/RF64 container | 🟢 | High | Essential | Optional (`ICLFORGE_BUILD_ADM`); needs Boost |
| | ADM XML — DirectSpeakers + Objects | 🟢 | High | Essential | Also `zoneExclusion`, `objectDivergence`, `screenRef` and `headLocked` |
| | ADM XML — HOA / Binaural / Matrix blocks | 🟢 | Low | Nice-to-have | HOA, Matrix and Binaural blocks with their data. The library reads the Matrix blocks itself, because libadm does not. The bridge refuses the three types |
| | ADM descriptive and interaction metadata | 🔴🔵 | Low | Optional | Not in the model, and thus not read or written: programme times, loudness, dialogue, interaction, labels, `headphoneVirtualise`, `frequency` and position limits. Accepted: an Atmos or AC-4 encode uses none of them ([ADM / BW64 reading](adm.md#what-gets-parsed)) |
| | Common definitions (Annex A) | 🟢 | Medium | Important | Predefined formats merged |
| **Writer** | BW64 write | 🟢 | Medium | Important | 16, 24 or 32 bits, or floating point, with each type that the reader gives. `kUnknown` and custom types are refused |
| | Decode → ADM BWF (Atmos master profile) | 🟡🔵 | Medium | Important | E-AC-3 and AC-4: dynamic objects and beds, with zones, divergence and `screenRef`. Refused with a warning: ISF objects, a second bed, a Table 13 bed and LFE2. Accepted: no stream shows how to place them ([ADM ↔ Atmos bridging](adm-bridge.md#write-direction)) |
| **Bridge** | ADM → Atmos encode | 🟡🔵 | High | Essential | Position, gain, size, channel lock, zones, divergence and `screenRef`. `BridgeResult::unmapped` lists what OAMD cannot contain. Matrix, HOA and Binaural are refused. Accepted: they are not mono objects with a position ([ADM ↔ Atmos bridging](adm-bridge.md#what-does-not-get-mapped)) |

---

## IAMF (AOM Immersive Audio Model and Formats)

| Category | Feature | Status | Priority | Criticality | Notes |
|---|---|---|---|---|---|
| **Writer** | Channel-based 7.1.4 LPCM | 🟢 | Medium | Important | In an ISO-BMFF file |
| | IA Sequence / Codec Config / Audio Element / Mix Presentation | 🟢 | Medium | Important | All three element types. Opus, AAC-LC and FLAC as bytes. FFmpeg 7.0.2 reads the channel output |
| | E-AC-3 decode → IAMF round trip | 🟢 | Medium | Important | `examples/mux_iamf.cpp` |
| | Parameter Block / Temporal Delimiter / trimming OBUs | 🟢 | Low | Nice-to-have | Each parameter type and animation; also trimming in the edit list |
| | Object-based audio elements (v2.0) | 🟢 | Low | Nice-to-have | One or two objects in an element, with polar or Cartesian positions. No external reference |
| | Raw OBU stream (§5) | 🟢 | Low | Nice-to-have | `write_sequence()` |
| | Fragmented / live writer | 🟢 | Low | Nice-to-have | `FragmentedWriter` |
| | Opus / AAC-LC / FLAC carriage | 🟢 | Low | Nice-to-have | `mux_coded()`, with a `decoder_config` for each codec. FFmpeg 8.0.1 decodes the three to the correct samples, for a 5.1 programme |
| | Opus / AAC-LC / FLAC encode and decode | 🔴🔵 | Low | Nice-to-have | Your encoder supplies the packets (`examples/iamf_coded.cpp`), and your decoder reads them (`reconstruct_channels()`). Accepted: the module links no codec ([Roadmap](../roadmap.md), IAMF) |
| | More than one IA track in a file | 🟡🔵 | Low | Optional | `read_isobmff_tracks()` reads all of them. Accepted: the writers write one track (6.2.1) |
| | Common Encryption (§6.3) | 🟡🔵 | Low | Optional | A protected track is read with your key ([Protected files](../concepts/protected-files.md)). Accepted: the writer does not encrypt, because a packager can encrypt the output |
| **Reader** | OBU / file reader | 🟢 | Low | Nice-to-have | `read_sequence()`, `read_isobmff()`, `read_isobmff_tracks()`, `decode_pcm()` and `codecs_string()`, for files and fragments |
| | Scalable channel layer reconstruction | 🟢 | Low | Nice-to-have | A maximum of six layers (§7.2), in `decode_pcm()` and `reconstruct_channels()`. The result agrees with libiamf of AOM at 24 bits, but we do not apply its overlap window on lossless streams without recon gain |
| | Expanded loudspeaker layouts (`loudspeaker_layout` 15) | 🟢 | Low | Nice-to-have | `expanded_layout_info()` and `decode_pcm()`, for layouts 0 to 19 |
| | Rendering an Audio Element to a playback layout, and mixing (§7.4) | 🔴🔵 | Low | Optional | You get the channels, the parameters and the mix data. Accepted: the specification gives this work to the Open Audio Renderer ([Roadmap](../roadmap.md), IAMF) |

---

## Stream carriage and containers

| Category | Feature | Status | Priority | Criticality | Notes |
|---|---|---|---|---|---|
| **Boxes** | `dac3` / `dec3` (incl. Atmos extension, Annex F) | 🟢 | High | Essential | From the bitstream. `dec3` has one block for each independent substream, with `chan_loc` from the `chanmap` (Table F.6.1) |
| | Legacy core+E-AC-3 extension sample entry | 🟢 | Medium | Important | An `ec-3` entry with the `bsid` of the core in its `dec3` (TS 102 366 F.6.2.5). For MP4, fMP4 and MPEG-TS, and not for Matroska |
| | `dac4` + MPEG-TS DVB registration | 🟢 | Medium | Important | AC-4 carriage |
| | MPEG-TS AC-4 ATSC profile (A/342-2) | 🔴🔵 | Low | Optional | Refused. Accepted: ATSC 3.0 uses ISO BMFF, and A/342-2 has no MPEG-2 TS layout. For ATSC 3.0, use fMP4 or DASH |
| **Mux** | MP4 / ISOBMFF | 🟢 | High | Essential | Write and read: AC-3, E-AC-3, AC-4 and TrueHD (`mlpa`, refer to [TrueHD / MLP](#truehd-mlp)) |
| | MP4 `moov`-after-`mdat` demux from a file | 🟢 | Low | Optional | `demux_seekable()` reads it with little memory. `forge demux` uses it for a file |
| | MP4 `moov`-after-`mdat` demux from a pipe | 🔴🔵 | Low | Optional | Refused with the reason. Accepted: a pipe cannot go back. Use a file, or `demux()` with all the data |
| | MP4 protected tracks (Common Encryption, `enca`) | 🟡🔵 | Low | Optional | Read with your key: `cenc`, `cbc1`, `cens` and `cbcs` ([Protected files](../concepts/protected-files.md)). Refused without it, with the method, the original format and the key ID. Accepted: the writer does not encrypt, because a packager can do this |
| | Fragmented MP4 / CMAF | 🟢 | High | Essential | With AC-4 of TS 103 190-2 Annex H |
| | Matroska | 🟢 | Medium | Important | Write and read: AC-3, E-AC-3 and TrueHD (`A_TRUEHD`). Read only: MLP (`A_MLP`), the older names of AC-3 (`A_AC3/BSID9` and `A_AC3/BSID10`), and tracks compressed with zlib or header stripping |
| | Matroska AC-4 | 🔴🔵 | Low | Out-of-scope | Refused. Accepted: Matroska has no codec ID for AC-4 (examined 2026-10-10) |
| | Matroska AC-3 core + E-AC-3 extension | 🔴🔵 | Low | Optional | Refused. Accepted: no codec ID names a stream that is both. `forge decode` reads it, and MP4 and MPEG-TS can contain it |
| | MPEG-TS (DVB and ATSC for AC-3/E-AC-3; Blu-ray and M2TS for these and TrueHD) | 🟢 | High | Essential | Write and read. The descriptors come from `scan`. TrueHD is `stream_type` 0x83 |
| | Multi-programme container mux (MP4, fMP4, MPEG-TS) | 🟢 | Medium | Optional | All the programmes are in each sample, with a `dec3` block for each (TS 102 366 F.2). `programme=N` writes only one, as substream 0 |
| | Multi-programme container mux (Matroska) | 🟡🔵 | Medium | Optional | The first programme with a warning, or the one of `programme=N`. Accepted: the module writes only one track |
| **Streaming** | HLS playlists | 🟡🔵 | Medium | Important | Atmos `CHANNELS="N/JOC"` with a 5.1 version. FFmpeg reads them with the correct number of units. Accepted: the validator of Apple is only for macOS, and no player here uses the Atmos data |
| | DASH MPD + Dolby supplemental descriptors | 🟡🔵 | Medium | Important | Valid with the schema of ISO/IEC 23009-1 (`verify_dash_schema.py`), and FFmpeg reads it. Accepted: no player here uses the Atmos descriptors |
| **Transport** | IEC 61937 burst pack (AC-3 + E-AC-3) | 🟢 | High | Essential | Compared with FFmpeg and the documentation of Microsoft |
| | IEC 61937 burst unpack (`unspdif`) | 🟢 | Medium | Optional | Inverse of pack |
| | IEC 61937 MAT burst pack + unpack (TrueHD, data type 22) | 🟢 | Medium | Important | The same as FFmpeg, byte for byte. There is no reference to read it. One receiver, an Onkyo TX-RZ740, played it ([TrueHD / MLP](#truehd-mlp)) |
| | IEC 61937-14 AC-4 burst pack + unpack | 🟢 | Medium | Important | The four burst types at each frame rate, from the tables of the standard. No device that we have accepts AC-4 |
| **Edit** | In-place metadata rewrite | 🟢 | Medium | Optional | `dialnorm`, `dialnorm2`, `compr`, `compr2`, `bsmod` and `dsurmod`, if the stream has the field. The audio does not change |
| | Metadata insert (E-AC-3) | 🟢 | Medium | Optional | Adds `compr`, `compr2`, `bsmod` and `dsurmod` to each independent substream. The frame becomes a little larger. FFmpeg 8.0.1 gives the same samples. Refused for a stream with block start information or auxiliary data |
| | Metadata insert (AC-3) | 🟢 | Medium | Optional | Adds `compr` and `compr2` (AC-3 always has the other fields). The bit rate sets the size of a frame, and thus each byte comes from its padding. If a frame has none, the stream is refused, unless `insert=next-rate` moves each frame up one bit rate. FFmpeg 6.1.1 gives the same samples for the two forms |
| | Loudness QC vs delivery specs | 🟢 | Medium | Important | BS.1770-4 with dialnorm, EBU R 128, A/85, Netflix and Apple Music Atmos |
| | Elementary scan / probe / split | 🟢 | High | Essential | For each programme |

---

## Cross-cutting library surface

| Category | Feature | Status | Priority | Criticality | Notes |
|---|---|---|---|---|---|
| **API** | C++23 `iclforge::ac3` | 🟢 | High | Essential | Encode, decode, examine and measure |
| | Minimum-footprint decoder (`iclforge::ac3_minimal`) | 🟢 | Medium | Important | For microcontrollers and the ESP32 |
| | Minimum-footprint AC-4 decoder (`iclforge::ac4` in `float`) | 🟡🔵 | Medium | Important | Static, without exceptions (`ICLFORGE_MINIMAL_AC4` with `ICLFORGE_MINIMAL_DECODER`). On the Cortex-M3, six streams give the same PCM as a computer, with 432 KB to 1.93 MB of heap. For the ESP32-P4 and the ESP32-S3, refer to the [AC-4 section](#ac-4-etsi-ts-103-190-1-2). The ESP32-C6 does not have sufficient memory with the Hearth sink ([ESP32-C6](../platforms/bare-metal/esp32-c6.md#on-the-board)). Accepted: Hearth sends PCM for the streams that a board cannot decode |
| | C API (`iclforge::c`) | 🟢 | Medium | Important | Small and stable; also TrueHD, and AC-4 with objects, substreams and presentations |
| | Python / Rust / WASM bindings | 🟢 | Medium | Important | Also TrueHD, and AC-4 with objects, substreams and presentations. The wheels on PyPI have the AC-4 and TrueHD modules since 0.11.0b1. The npm package contains the compiled modules, but is not published |
| **Verify** | Encoder/decoder mirror traces | 🟢 | High | Essential | AC-3 and E-AC-3 (`iclforge::ac3::verify`). AC-4 has a trace of the syntax (`iclforge/ac4/core/syntax.hpp`) |
| | Research trace export (CSV / JSONL) | 🟢 | Low | Optional | `iclforge::ac3::verify` |
| | Conformance / fuzz / quality gates | 🟢 | High | Essential | Refer to [Validation](../verification.md) |
| | Cross-toolchain encoder bit-identical output | 🟡 | Medium | Important | CI has the hashes of 19 streams. They are the same with MSVC, clang-cl, GCC 16, Clang 22, Linux arm64 and macOS. Open: the values of the float32 encoder do not agree with a new GCC build, and the nightly run does not examine them. The fixed-point transient code is optional (VX12) |
| | Listening-test apparatus (MUSHRA/ABX) | 🟡 | Low | Optional | `tools/listening/` makes the stimuli and calculates the results ([`responses/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/listening/responses/README.md)). Open: a session with people (VX9) |
| | Perceptual encoder criterion calibration | 🔴 | Medium | Optional | Available (`search=perceptual`, `quality::Criterion::kPerceptual`), but worse at each bit rate, and thus off. The calibration with external measurements (EQ14) did not start |
| **Audio I/O** | Capture / monitor / passthrough | 🟡 | Medium | Important | `iclforge::audio` is not installed. Tested on hardware: ALSA and PipeWire on a Raspberry Pi, WASAPI on an Onkyo TX-RZ740, and Android. Not tested: CoreAudio, the macOS process tap and the capture of an application on a Mac. A Pi 5 and a second Android TV are open (DR9, UX7) |
| | Sink capability discovery (EDID / ELD) | 🟡 | Medium | Important | ALSA reads the codecs, the channels and the rates from the ELD. PipeWire gives only the codecs (`iec958.codecs`). Windows, macOS and Android give no such data (`kNoBackend`), and the program tries the formats (`enumerate_render_devices()`). The ALSA code has no recorded run on real HDMI hardware |
| | AC-4 passthrough | 🟡🔵 | Low | Optional | ALSA and Android. WASAPI, PipeWire and CoreAudio have no name for AC-4 and refuse it. Accepted: no receiver accepts it, and thus we cannot test it ([IEC 61937-14](#stream-carriage-and-containers)) |
| **Out of scope** | Headphone / binaural renderer | 🔴🔵 | Low | Out-of-scope | Use an external renderer. This is a decision about the product ([Out of scope](https://github.com/iainchesworthlabs/iclforge/blob/main/ROADMAP.md#out-of-scope)) |

---

## Standards cross-check

This is a list of only the **open** items (🟡 or 🔴) for each standard. The tables above contain the other functions. [Capabilities](capabilities.md) and [Validation](../verification.md) have the full data.

### ATSC A/52 / ETSI TS 102 366

| Section | Open item | Status |
|---|---|---|
| Table 5.8, modes 3/0, 2/1, 3/1, 2/2 | No short name. Use a list of Table E2.5 or a WAV with a channel mask | 🟡🔵 |
| §5.4.2.31 `addbsi`, §5.4.4 `auxdata` | Read past, and not written | 🔴🔵 |
| Annex E §E2.3.1.1 `strmtyp` 2 | The conversion to and from AC-3 is not available | 🟡🔵 |
| Annex E §E3.5, §3.7 | The two tools are not in `auto`: FFmpeg cannot read enhanced coupling, and transient pre-noise processing was worse | 🟡🔵 |
| Annex E `fscod2` | No external decoder reads the audio at 24, 22.05 and 16 kHz | 🟡🔵 |
| Annex H §H.2.2 | Reserved types of EMDF | 🔴 |

### ETSI TS 103 420 (Atmos / JOC / OAMD)

| Section | Open item | Status |
|---|---|---|
| §5.5, §5.6 | The encoder writes no ISF programme, second bed, non-standard bed or `trim_element`. The decoder reads them | 🟡🔵 |
| §5.6.0.1, Table 11b, Tables 48 and 49, §H.2.2 | Reserved values without fields: `oa_md_version`, `joc_ext_config_idx` and `emdf_version` other than 0, ISF index 6 and 7, `joc_dmx_config_idx` 5 to 7, `protection_length_primary` 00 | 🔴🔵 |
| §5.2.7, §5.6.1.1.18 to .20 | The renderer has no divergence, screen factor or depth factor | 🟡🔵 |
| Tables 47 and 53 | The matrix positions of Tfl and Tfr (configs 2 and 4) and of Lb and Rb (config 1) are our interpretation | 🟡🔵 |
| Protection | This project supplies no key | 🟡🔵 |

### ETSI TS 103 190-1 / -2 (AC-4)

| Section | Open item | Status |
|---|---|---|
| Parts 1 and 2, TOC | `bitstream_version` 0 and 1: read, but no stream exists. The encoder does not write them | 🟡🔵 |
| Channel-coded syntax | Tools without a stream, for example VARVAR | 🟡🔵 |
| Speech spectral frontend | Decoded from only the text. The encoder does not write it, because the text has five errors (`libs/ac4/ERRATA.md`) and there is no second decoder | 🟡🔵 |
| Part 2 5.1.3 | High frame rate mode: no other stream or decoder uses it | 🟡🔵 |
| §4.2.4.3 | 96 and 192 kHz: decoded only in the SIMPLE mode, and not encoded | 🟡🔵 |
| Part 2 6.2.4.1, 6.2.4.3 | 9.X.4 and 22.2: no other stream or decoder. The encoder has them as experimental options. 22.2 has no core decoding and no renderer | 🟡🔵 |
| Part 1 5.7.6.5 | The encoder does not write time-interleaved waveform coding, because it uses too many bits | 🔴🔵 |
| Experimental options of the encoder | MediaInfo reads the metadata, but no other decoder reads the audio of these tools ([Validation](../verification.md)) | 🟡🔵 |
| §5.1.4 | Spectral noise fill: no other stream or decoder | 🟡🔵 |
| Part 1 Table 168, Part 2 Table 69 | DRC gains for a 3.0 element are refused, because the tables give no number of channels | 🟡🔵 |
| Part 2 6.2.2.5, Table 68 | Dialogue enhancement compressor and `max_ducking_depth`: read, and not applied | 🔴🔵 |
| Part 2 5.1.2 | A presentation in more than one elementary stream (`b_multi_pid`) | 🔴🔵 |

### SMPTE ST 2098-2 / ST 2067-201 (IAB)

| Section | Open item | Status |
|---|---|---|
| §5.5, §10, zone control | OAMD has only the six presets of TS 103 420 Table 20 | 🟡🔵 |
| §10.3.5 Table 19 | The positions of channels without a bed label come from the text of ST 2098-5 Annex B, because no document gives coordinates | 🟡🔵 |
| §10.3.10, §10.5.9, §10.5.18 | Decorrelation and snap tolerance have no OAMD field | 🔴🔵 |
| IMF package | No commercial IMF tool read a package, and no package with real pictures was available for `base_cpl` | 🟡🔵 |

### ITU-R BS.2076 / BS.2088 (ADM / BW64)

| Section | Open item | Status |
|---|---|---|
| Matrix, HOA and Binaural | Read and written, and refused by the Atmos bridge (`ROADMAP.md`, Out of scope) | 🟡🔵 |
| Matrix elements | From the examples of the standard (§5.4.3.2.1, §5.5.4.2). We have no such file from a different tool (`libs/adm/ERRATA.md`) | 🟡🔵 |
| Descriptive and interaction metadata | Not in the model ([ADM / BW64 reading](adm.md#what-gets-parsed)) | 🔴🔵 |
| Writer and bridge | Only the part for Atmos masters. TS 103 420 Annex B has no row for divergence and `screenRef`, and no other decoder rendered them | 🟡🔵 |

### AOM IAMF v2.0.0

| Section | Open item | Status |
|---|---|---|
| Codecs | Encode and decode of Opus, AAC-LC and FLAC | 🔴🔵 |
| §7.4 | The render to a layout, and the mix | 🔴🔵 |
| §6.3 | Common Encryption of the output | 🔴🔵 |

### Carriage (Annex F, IEC 61937, MPEG-TS, HLS, DASH)

| Specification | Open item | Status |
|---|---|---|
| Matroska codec list | An AC-3 core with E-AC-3 dependents has no codec ID | 🔴🔵 |
| ATSC A/342-2 | AC-4 has no MPEG-2 TS layout there | 🔴🔵 |
| IEC 61937-14 | No receiver accepts AC-4, and we do not open the link with eight channels | 🟡🔵 |
| ISO BMFF | An MP4 with `moov` after `mdat`, from a pipe | 🔴🔵 |
| Apple HLS, Dolby DASH | No player examined the Atmos data | 🟡🔵 |
| More than one programme | Matroska: only one | 🟡🔵 |

### TrueHD / MLP

| Source | Open item | Status |
|---|---|---|
| `libs/truehd` ([ERRATA](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md)) | Open questions about the specification. The most important is the evolution frame | 🟡 |
| Evolution frame | The content signature: the specification does not confirm the fields | 🔴 |
| Interoperation (IM6) | The Dolby Reference Player accepted the streams that we tried, and one receiver played MAT. No disc player read our streams | 🟡 |

---

## How to read a yellow or red row

- **🟡 Partial:** the function is available with a limit. The note gives the limit, and [Capabilities](capabilities.md) has more data.
- **🔴 Not started, refused or out of scope:** `main` has no code for it, or the code refuses it. An ID in the note is in the [Roadmap](../roadmap.md).
- **🔵 Accepted:** we will not do the remainder. The reason is a decision, a function that no other stream or reader uses, or a limit of the standard. To start the work again, remove the 🔵 and the decision.

A missing reference or hardware test does **not** make a function red. An encoder that only our decoder can read is also 🟢, and [Validation](../verification.md) tells you this.
