# Format & channels

The Format tab is in Advanced and Expert. In Guided, the Speakers and Quality steps change the same settings. This page explains the tab from the top to the
bottom.

## Presets, codec, bit rate, container

The **presets** (5.1, 7.1, 5.1.4, 7.1.4, 7.2.4) set the bed, the number of LFE channels and the extras together. You can then change them in the channel picker
below. After the presets come **Codec**, **Bit rate** and **Container**:

![E-AC-3, 7.1.4 preset, rear + ceiling extras on](screenshots/format-eac3-714.png)

The strip above the tabs shows the result, for example `E-AC-3 · 7.1.4 · 192 kbps · .ec3`, or `quality 75 · ≥192 · ≤640` in VBR mode. The next line gives more data, for
example `12 speakers from 12 coded channels · 2 dependent substreams`. In object mode, it gives the number of bed positions with a source. See
[Options and grammars](../cli/metadata-options.md#the-layout-grammar).

### Codec

The codec is AC-3, E-AC-3 (Dolby Digital Plus) or AC-4. For TrueHD, use [Encode TrueHD](truehd-encode.md), or [a live session](live-session.md#truehd).

**The codec follows the channels.** Each extra (a rear pair, a ceiling pair, a second LFE) needs E-AC-3. If you add one with AC-3, Forge changes the codec. Forge can ask you
first, if you select this in [Explanations](index.md#settings).

While an extra or object mode controls the codec, the field is disabled. If there is only a bed, you can
select the codec. VBR also needs E-AC-3.

### Bit rate

- **AC-3:** thirteen rates from 96 to 640 kbps.
- **E-AC-3:** the same rates, and 768 kbps. If you change back to AC-3, Forge decreases 768 to 640.
- **AC-4:** 32, 48, 64, 96, 128, 144, 192, 256, 320, 384, 448, 512, 640 and 768 kbps. The encoder refuses a rate that is too low for the layout.

A note appears if the rate is less than 77 kbps for each full-range channel: *"N coded channels at M kbps will audibly starve — encoders refuse outright below the frame
minimum."* You can continue with that rate. The encoder refuses only a rate that is below the minimum of the frame. In object mode, a different note recommends 384 kbps.

### Container

The default is the elementary stream. Except for the AC-4 codec, each of the other containers uses a second `forge` command after the encode:

| Container | Result | Command | Atmos data in the container |
|---|---|---|---|
| **Matroska (.mkv)** | A Matroska file | `forge encode … out.ac3 && forge mkv …` | none |
| **S/PDIF (.wav)** | The IEC 61937 bursts of the stream as a 16-bit, 2-channel WAV file. Play it at 100% volume to an S/PDIF or HDMI output, without mixing, and a receiver decodes it | `forge encode … out.ac3 && forge spdif out.ac3 out.wav` | none |
| **MP4 (.mp4)** | An ISOBMFF file with a `dac3` or `dec3` box from the bitstream (ETSI TS 102 366 Annex F) | `forge encode … out.ac3 && forge mp4 out.ac3 out.mp4` | `flag_ec3_extension_type_a` (TS 103 420 §8.3.2.2) |
| **fragmented MP4/CMAF** | A *folder* for a packager or a CDN: `init.mp4`, one CMAF segment for each 1.536 s (at 48 kHz), HLS playlists (RFC 8216) and a DASH MPD (ISO/IEC 23009-1) | `forge encode … out.ac3 && forge fmp4 out.ac3 out_dir` | `CHANNELS="<N>/JOC"` in HLS, the `EC3_ExtensionType`/`EC3_ExtensionComplexityIndex` descriptors in the MPD (clause D.2), and the `ceao` brand |
| **MPEG-TS (.ts)** | A DVB transport stream: stream_type 0x06 with the AC3_descriptor or Enhanced_AC3_descriptor (ETSI EN 300 468 Annex D.3/D.5) | `forge encode … out.ac3 && forge ts out.ac3 out.ts` | none. The DVB descriptors have no JOC data |

An E-AC-3 stream in S/PDIF has a carrier at four times the sample rate of the audio. This is correct, but unusual for a PCM file.

**In a live session** with AC-3 or E-AC-3, only the elementary stream, Matroska and fragmented MP4/CMAF are possible. If you select MP4, S/PDIF or MPEG-TS, Forge writes the elementary stream. A
**recording** can also use S/PDIF and MPEG-TS. See [Take durability](live-session.md#take-durability).

## Rate mode: Constant or Variable

This control is for E-AC-3 files only. It does not appear for AC-3, in object mode, or with a live source. AC-3 has a fixed table of frame sizes, and passthrough bursts have a fixed size
([Live capture & session](live-session.md#the-vbr-warning)).

![The rate-mode panel absent while a live source is selected](screenshots/format-vbr.png)

**Constant** is the default. It uses the **Bit rate** above.

**Variable** has a **Quality** slider from 0 (smallest) to 100 (best). The size increases quickly above the middle of the range. With a high quality and no maximum, the encoder frequently
refuses the material (`FrameError::kInvalidBitrate`).

**Set a minimum bit rate** and **Set a maximum bit rate** are optional. If a checkbox is off, there is no limit.

With Variable, **Bit rate** is not a target. The encoder uses it only to select the band edges for coupling and spectral extension.

After the run, the run strip shows the average and the range: `VBR q75 · avg 512 kbps (384–704)`. The `forge vbr token` line shows the same setting for the command line:
`q:<quality>[,min:<kbps>][,max:<kbps>]`. See [CLI options and grammars](../cli/metadata-options.md#the-vbr-token-eac3-encode-only).

## Channels — the two-tier picker

A counter shows how much you use, for example `12 of 16 positions used · 14 coded channels`. The first number is the positions of Table E2.5. The second number is the channels in the stream.

1. **Bed.** Select one of eight: `1+1` (dual mono), and `1/0` to `3/2`. Each stream must have a bed.
2. **Low frequency.** Select **None**, **One · LFE** or **Two · LFE + LFE2**. Two means two *independent* channels, and not one signal for two subwoofers. LFE2 needs a full-range extra in its
   dependent substream. Thus the button is grey until you add an extra.
3. **Extras.** Add front wide, rear surround, ceiling front or ceiling rear. Each one is a pair, with the channel names of Table E2.5 (`Lw Rw`).

If you cannot select an extra, its row tells you why:

| Text | Cause |
|---|---|
| `fixed by object mode` | Object mode is on |
| `not part of dual mono` | The bed is `1+1` |
| `a single programme can render at most 16 channels (A/52 Annex E, §E3.8.2)` | You use all 16 positions |
| `another extra needs this one` | You cannot remove this pair, because a different channel needs it |
| `moves to Dolby Digital Plus` | You can select it, but the codec changes from AC-3 |

!!! note "No ceiling middle"
    A/52 Table E2.5 has only two ceiling pairs, Vhl/Vhr and Lts/Rts. Thus there is no middle pair.

Forge calculates the name of the layout: `<ear-level count>.<LFE count>[.<ceiling count>]`, for example `5.1`, `7.1.4` or `7.2`. The encoder selects the substream for each channel.

### Dual mono

`1+1` is not a speaker layout. It is two independent mono programmes in one syncframe (§5.4.2), for example two languages. The listener selects one, and a decoder does not mix them.

When you select it, Forge removes the LFE and the extras. The rail shows two programme cards, and the meters show **Program 1** and **Program 2**:

![1+1 selected: LFE count and extras locked, programme cards in the rail](screenshots/format-dual-mono.png)

The channels come from a two-channel WAV file (channel 1 is programme 1, and channel 2 is programme 2). As an alternative, assign channels to `Programme 1` and `Programme 2` in the
[assignment table](source-assignment.md).

Each programme has its own **dialnorm**, **DRC profile** and **heavy compression** on the [Metadata tab](metadata.md#loudness) (`dialnorm2`, `drc2` and `heavy2` for programme 2). A setting for programme 1 does
not apply to programme 2. The measured dialnorm also comes from each programme separately (§E1.3).

## Routing — what happens to this source

This strip shows how the source channels go to the output:

- a line such as `2 sources · 8 ch → 8 coded · 6 spk`
- a sentence about the routing, with the names of the silent channels
- a **channel map** with one item for each coded channel. The item is solid if it has a source. If it is silent, it has only an outline.

## Assignments

The table has one row for each source channel, with its destination. With one source, the rows show **Automatic**. The meters, the soundfield and the command line all use this table. See
[Multi-source & assignment](source-assignment.md).

## Loudness and passthrough

In **Advanced**, this tab has a **Loudness** section with the DRC profile and dialnorm. In **Expert**, these are on the [Metadata tab](metadata.md).

**Passthrough to a receiver** sends the last encode to a receiver as IEC 61937 bursts. It has a list of devices, **Refresh** and **Play**:

![Advanced tier, post-run: fed meters, Loudness section, completed run in the strip](screenshots/format-advanced-postrun.png)

![Expert tier: the full Format tab down to Passthrough](screenshots/format-expert-passthrough.png)

The list shows what each device accepts, for example `AC-3 + E-AC-3 ready` or `cannot bitstream`. **Play** is grey if the device cannot accept the stream. AC-3 uses bursts with data type 1. E-AC-3 uses data
type 21, at four times the rate. The [platform notes](../../platforms/index.md) show which platforms have a test with a receiver.

Each completed run in the [run strip](index.md#the-run-strip) also has **Play**, which sends the file of that run. For live audio, see [Live capture & session](live-session.md).

## AC-4

With AC-4 (ETSI TS 103 190), Forge encodes each source in its own layout, as `forge ac4-encode` does. A source must be a mono, stereo, 5.0, 5.1, 5.0.4 or 5.1.4 WAV file, without an assignment or a start offset. A second source becomes a second [substream](#substreams-and-presentations).

When you select AC-4, Forge sets the bed to the layout of the source and removes the extras. The container is the elementary stream (`.ac4`) or MP4. If you select a different container or bed, **Encode**
refuses it. If you add an extra, the codec changes to E-AC-3. In object mode, the codec can be AC-4 or E-AC-3. A [live session](live-session.md#ac-4) can use AC-4 up to 5.1.

The **AC-4** tab replaces the Coding tools and Metadata tabs in Advanced and Expert:

| Control | `forge ac4-encode` option | Default |
|---|---|---|
| Frame rate | `frame-rate=` (Part 1 Table 83. At 44.1 kHz, only native) | native, 2 048-sample frames |
| Rate mode | `rate-mode=constant\|average\|variable` | constant |
| Codec mode | `codec-mode=simple\|aspx\|aspx-acpl-1\|aspx-acpl-2\|aspx-acpl-3` | from the bit rate |
| I-frame interval, 1 to 1 000 | `iframe-interval=` | 24 frames |
| CRC on each raw sync frame | `crc=off` (raw stream only. An MP4 sample has no CRC) | on |
| dialnorm, in steps of a quarter of a dB | `dialnorm=0..31.75` | 31 |
| Measure dialnorm from the programme | `dialnorm=auto` | off |
| Loudness values | `loudness=<practice>`, which also sets dialnorm | off |
| DRC profile | `drc=<profile>` | off |
| Stereo downmix: centre, surround, preferred (for 5.0 or 5.1) | `cmixlev=`, `surmixlev=`, `dmixmod=` | the defaults of the stream |
| Height downmix to, Height gain (a layout with top channels) | `height-downmix=`, `height-gain=` | the defaults of the stream |
| Use experimental layouts. Channels 7 and 8 are | `experimental=layouts`, `seven-x=` | off, back |
| Dialogue in L, R, C | `dialogue-channels=` | off |
| Dialogue stem | `dialogue-stem=<wav>` | none |
| What a decoder raises | `dialogue-method=independent\|mid\|cross` | each channel |
| Largest dialogue boost | `dialogue-max-gain=` | 9 dB |

The `aspx-acpl-1` mode is in the list, but the encoder refuses it. `ac4-encode` accepts it only with `experimental=acpl`, which the window does not set.

The command bar shows one command: `forge ac4-encode <source> out.ac4 <kbps> <options>`, or `out.mp4` for MP4. It writes the same bytes as the window, because the two use the same code
(`apps/shared/media/src/ac4_encode_core.hpp`). The Qt Quick tests examine this for a raw stream, an MP4 file and a 5.1 downmix.

A **dialogue stem** is a WAV file with the dialogue only. It must have the channels, the sample rate and the length of the first source. The method "A mix that follows the stem" needs one.

The 3.0, 7.0, 7.1, 7.0.4, 7.1.4, 9.0.4, 9.1.4 and 22.2 layouts need **Use experimental layouts**, because no other decoder read these streams.

### Substreams and presentations

If there is more than one source, the tab has two more cards:

- **Substreams** has a row for each source, with its language, its content and its bit rate. The content is, for example, complete main, music and effects, dialogue or commentary.
- **Presentations** sets what a player can select. Click **Add a presentation**. Then set the substreams that it plays (`1,2`), how they go together, and a name.

Each row can also have EMDF payloads. Write each one as its id, a colon and its bytes in hexadecimal, with a space between payloads: `1:0a0b 2:ff`. Each frame then carries them.

A presentation has these gains, in dB. Use 0 or a negative number, or `off`:

| Field | Option | Function |
|---|---|---|
| Substream gains | `presentationN-gains=` | One gain for each substream of the presentation: `0,-3` |
| Main gain | `presentationN-main-gain=` | The full main audio, while the associated audio plays |
| Main C gain | `presentationN-main-centre-gain=` | Only its centre channel |
| Main L and R gain | `presentationN-main-front-gain=` | Only its left and right channels |

More than one substream needs at least one presentation. The sources must have the same length and the same sample rate. The command bar shows the settings as `substream2=`, `substream2-language=`, `presentation1=` and similar options.

### Content signature

**Sign the stream with your own key** adds a content signature to a raw `.ac4` stream, as `sign-content` does:

1. Select the private key.
2. Select the certificates for that key.
3. If you have a publisher UUID, enter it.

Forge reads the two files when it encodes. It does not keep them in a project or in its settings, and its diagnostics do not show their paths. You cannot sign an MP4 file. For what the signature proves, see [Object signing](../../concepts/object-signing.md#sibling-ac-4).

### What the tab leaves to the command line

These functions are only in [`forge ac4-encode`](../cli/commands.md#ac4-encode):

- hybrid dialogue enhancement, and dialogue enhancement in the second and later substreams
- the mix values and the pan of a dialogue substream or of associated audio
- the identifiers of a presentation
- a DRC profile for each decoder mode
- the mix levels of Lt/Rt, the LFE mix and the downmix corrections
- I-frames at specified frames or at the start of fragments
- the syntax trace, and the other `experimental=` tools
- the codec modes of the immersive layouts (`scpl`, `aspx-scpl`, `aspx-ajcc`).

To write AC-4 objects, use the [Objects tab](objects-and-motion.md#ac-4-objects).

## Next

- [Multi-source & assignment](source-assignment.md): the assignment table
- [Coding tools](coding-tools.md): the Annex E tools (Expert)
- [Metadata](metadata.md): the other loudness and downmix settings (Expert)
- [Objects & motion](objects-and-motion.md): Atmos objects
