# Commands

This list is a copy of the usage text of the program. It comes from a Windows build without `-DICLFORGE_BUILD_ADM=ON`, and thus the two ADM commands show `UNAVAILABLE HERE`. Windows is the only platform with a spatial backend, and thus `spatial` is available in this list. No build step compares this list with the program. If the two are different, use the output of `forge help` from your build.

```text
Forge — the ICL Forge encoder tools: clean-room AC-3 / E-AC-3 (ATSC A/52) and AC-4 (ETSI TS 103 190) encoder/decoder, and a TrueHD / MLP lossless encoder/decoder

Usage:
  forge --version    print the version and the git commit
  forge help [<command>|exit-codes]   this list, or the help of one command
  forge silence       <out.ac3|out.thd> [seconds] [bitrate_kbps]
  forge sine          <out.ac3|out.thd> [seconds] [bitrate_kbps] [freq_hz] [amp_pct] [layout]
  forge orbit         <out.ac3> [seconds] [bitrate_kbps] [orbit_seconds]
  forge atmos         <out.ec3> [seconds] [bitrate_kbps] [objects] [orbit_seconds] [mode]
  forge atmos-path    <out.ec3> <paths.txt> [seconds] [bitrate_kbps] [objects] (makes objects that follow a scene file that you write, and not the built-in orbit)
  forge atmos-encode  <in.wav> <out.ec3|out.ac4|out.mp4> [bitrate_kbps] [objects] [paths.txt] (Makes each source channel an object. A scene file is optional, in the same formats as for atmos-path. It moves the objects that it names, and the others keep their default positions. With codec=ac4, the output is AC-4 objects (A-JOC, or coding=direct) in a raw stream or an MP4 file.)
  forge atmos-adm     <in.adm.wav> <out.ec3|out.ac4> [bitrate_kbps] [programme_id] (UNAVAILABLE HERE)
  forge atmos-iab     <in.iab|in.mxf> <out.ec3|out.ac4> [bitrate_kbps] (UNAVAILABLE HERE)
  forge imf-package   <in.iab|in.mxf> <out_dir>               (Makes an IMF package around an Immersive Audio Bitstream. It writes an IMF IAB track file (SMPTE ST 2067-201) from a .iab file, or copies an MXF track file as it is. Beside it, it writes the composition playlist (CPL), the packing list (PKL) and ASSETMAP.xml. With imf-base=, the CPL is a new version of a composition that has pictures.)
  forge atmos-cbi     <in.wav> <out.ec3> [bitrate_kbps] [layout] (Encodes a channel-based immersive bed to E-AC-3 with JOC, with no dynamic objects (program.bed != 0). This is the shape of --input-format cbi_wav of Dolby's dee_ddpjoc_encoder. The layout is 5.1.4, 7.1.4 or 9.1.6 (default: from the number of channels in the file).)
  forge lyrics-to-lrc <in.lrc|in.srt|in.ass|in.kar> <out.lrc> (Writes a lyrics file as UTF-8 LRC, which each player can read. It keeps the singers of a duet, the word times and the gaps between cues. lyrics-encoding=<page> reads a file in a code page (windows-1252, shift-jis, gbk, ...). It never replaces the file that it reads, and it replaces a different file only with overwrite=1.)
  forge strip-objects <in.ec3> <out.ec3>                      (removes the JOC and OAMD object data from an E-AC-3 stream, and keeps a bit-identical bed)
  forge record        <out.ac3|out.ec3|out.ac4> [seconds] [bitrate_kbps] [device_index] (Captures audio directly to a file. layout=, codec= and container= set its shape, and codec=ac4 encodes AC-4.)
  forge live          <out.ac3|out.ec3|out.ac4|out.thd> <capture_device> [seconds] [bitrate_kbps] [monitor_device] [passthrough_device] [mode] (Captures, encodes, and plays the result on a monitor device, a passthrough device or the two. codec=ac4 encodes AC-4, and AC-4 objects with the mode atmos. codec=truehd encodes TrueHD. The monitor decodes the stream of the file.)
  forge encode        <in.wav> <out.ac3> [bitrate_kbps] [layout] [in2.wav] (in2.wav: the Ch2 of layout 1+1, if Ch1 is a different mono file. For more than one source, you can also use src= and map=.)
  forge eac3-silence  <out.ec3> [seconds] [bitrate_kbps] [layout]
  forge eac3-sine     <out.ec3> [seconds] [bitrate_kbps] [freq_hz] [amp_pct] [layout]
  forge eac3-encode   <in.wav> <out.ec3> [bitrate_kbps] [tools] [layout] [vbr] [in2.wav] (in2.wav: the Ch2 of layout 1+1, if Ch1 is a different mono file. For more than one source, you can also use src= and map=. programme2= (up to programme8=) is different. It adds one more independent E-AC-3 substream, not a channel of this one. That substream has its own layout, bit rate, dialnorm and metadata (programmeN-layout=, -bitrate= and -<field>=).)
  forge ac4-encode    <in.wav> <out.ac4|out.mp4> [bitrate_kbps] (Encodes mono, stereo, 5.0, 5.1, 5.0.4 or 5.1.4 at 48 or 44.1 kHz to AC-4. The WAV order is that of decode. The output is raw sync frames with CRC, or an MP4 with the 'ac-4' sample entry for a .mp4, .m4a or .mov name. The codec mode comes from the bit rate for each channel. In mono and stereo, it is ASPX (A-SPX above a crossover, with companding at the lower rates) below 96 kbps, and SIMPLE from there. In 5.X, it is ASPX_ACPL_3 (a Lo/Ro downmix and A-CPL) below 22.4 kbps. It is ASPX_ACPL_2 (downmixes of each side and C, and A-CPL) below 33.6, ASPX below 76.8, and SIMPLE from there. 5.1.4 uses the immersive element, as the 5.1.4 streams of DEE do. It is in ASPX_ACPL_2 below 480 kbps in total, ASPX_SCPL below 640, and SCPL from there. The options below set the codec mode, the frame rate, the rate mode, the I-frames, the CRC and the metadata. substreamN= adds a substream with its own input, and presentationN= adds a presentation that plays substreams. syntax-trace=<file> writes what the encoder writes.)
  forge truehd-encode <in.wav> <out.thd|out.mlp|out.mkv|out.mp4|out.ts|out.m2ts> (Encodes 1 to 8 channels of 16 or 24 bit PCM to a lossless TrueHD stream. The rate is 44.1, 48, 88.2, 96, 176.4 or 192 kHz. The speakers come from the channel mask of the WAV. Without a mask, the order is that of TrueHD (L R C LFE Ls Rs Lrs Rrs). src=, map= and offset= put the channels of more than one WAV at TrueHD channels. The output is a bare stream, or Matroska, MP4 or a Blu-ray transport stream for a .mkv, .mp4, .ts or .m2ts name. A .mlp name gives an MLP stream of 1 to 6 channels, with a peak rate of 9600 kbit/s and no downmix or channel meaning. A decode gives the same samples, bit for bit, and the strict decode of FFmpeg does too. Each restart interval (truehd-restart=, default 128 access units) has FIR prediction (truehd-fir-order=) and a pair matrix where it helps (truehd-matrix=). The encoder uses the shortest of three codebooks or raw residuals. With truehd-downmix=standard, the 2 and 6 channel presentations are a stereo and a 5.1 downmix of the source (truehd-downmix-gains=). With none, they are the first channels of the source. The stream stays in truehd-peak-rate= (18000 kbit/s, the maximum of Blu-ray) and in the 75 ms of TH spec section 18. truehd-rate-check=lenient writes a stream that does not, and counts the errors. verify decodes each access unit after its encode, and compares it with the input. 24 bit input stays 24 bit. 16 bit input gives the same samples, and the stream has its empty low bits as an output shift. truehd-dialnorm-6ch= and the options with similar names set the channel meaning (TH spec section 14) in each major sync. Without them, it is zero. This is provisional, with no reference until the DEE set.)
  forge truehd-atmos  <objects.wav|master.adm.wav|master.iab|master.mxf> <out.thd|out.mkv|out.mp4|out.ts|out.m2ts> [paths.txt] (Encodes the object channels of a TrueHD Atmos stream. The input is 2 to 16 channels of 24 bit PCM at 48, 96 or 192 kHz, or an ADM master (BW64) or IAB master (a bare .iab file or an MXF Track File). The masters need -DICLFORGE_BUILD_ADM=ON. A master gives its LFE first, then its beds and objects, on their own paths. If there are more than fit, the command mixes the nearest ones together. The two higher rates are provisional: there is no record that a Dolby tool read the object metadata there. At all three rates, the bed is 7.1 and the metadata frame is 1536 samples. The objects go in substream 3 (restart sync 0x31EC). The first channel is the LFE (truehd-objects-lfe=off: all are objects). A 7.1 bed goes in substreams 0 to 2. It is truehd-bed=<7.1 WAV>, or the renderer puts the objects on 7.1 from the same metadata. The positions of the objects go in the evolution frames of the access units, one frame each 1536 samples. paths.txt is the scene file of atmos-path, for the objects after the LFE. The others stay in an even fan around the room. A decode with truehd-presentation=all gives the object channels back, bit for bit, and the best presentation gives the bed. The open-source truehdd decoder reads substream 3. The stream has no signature, and a licensed decoder can refuse it (libs/truehd/ERRATA.md entries 61 to 64, and 104). The other truehd-* options are the same as for truehd-encode.)
  forge ac4-sign      <in.ac4> <out.ac4> content-key=<path> content-chain=<path> [publisher-uuid=<uuid>] (Makes a signed copy of a raw AC-4 stream. It adds a content signature after the last sync frame (ECDSA P-256, in Thrift, with the certificate chain). The key and the chain are your own, and the program has none. The sync frames do not change, so a signed file plays the same as the original. It refuses an MP4, because CS spec v2.6 does not include one. publisher-uuid= (the UUID of your publisher account), publisher-name=, product-id=, product-name=, wrapper-name=, os-name=, os-version= and os-description= tell who signed, and where. leaf-title= and signed-date= change what it writes and checks.)
  forge ac4-verify    <in.ac4> [trust-anchor=<path>] [pin=<fingerprint>] (Checks the content signature of a raw AC-4 stream. It checks the digests, the ECDSA signature, the chain and its dates, and the title of the signing certificate. It exits 0 only if the signature is correct and a trust-anchor= or pin= agrees with its certificates. unanchored-ok also accepts a correct signature without an anchor. check-content prints the checks and always exits 0. It checks the certificates at the signed date, unless verify-time= gives a different time. verify-content also refuses a signer nonce or a publisher UUID that is not as CS spec v2.6 section 5.3 asks. expect-publisher-uuid= gives the publisher accounts to accept, because the UUID is not in the certificate.)
  forge decode        <in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts> <out.wav> [objects_dir] [adm_out] (Decodes AC-3, E-AC-3, AC-4, TrueHD or MLP, bare or in a container. The stream sets the codec. AC-4: all layouts up to 7.1.4, and the immersive element in all codec modes. A presentation with objects (A-JOC or direct-coded) renders them to the speakers of the output (default 7.1.4). syntax-trace=<file> writes what the decoder reads. objects_dir: writes the PCM of each object there, as object_NN.wav. For E-AC-3 Atmos, these are the objects from JOC. adm_out (needs -DICLFORGE_BUILD_ADM=ON): writes a Dolby Atmos Master ADM Profile BW64 there. Bed and LFE channels stay at their speakers, and dynamic objects move on their own timeline. TrueHD: truehd-presentation=all gives objects_dir each channel of substream 3, and gives adm_out its beds and objects (provisional, libs/truehd/ERRATA.md entry 61). A different presentation gives adm_out only its bed. strict: exits 2 if a frame or unit was lost after the first one that decoded, and the output still has all that decoded. A lost unit is an AC-4 frame that waits for an I-frame, a concealed frame, or a TrueHD unit that a lenient decode dropped. Without strict, such a decode exits 0 with a warning.)
  forge probe         <in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts> [json=1] [detail=frames|blocks] (Shows what is in a stream, bare or in a container, as a table or as JSON. AC-3 and E-AC-3: layout, substreams, metadata, objects, tools and CRC. AC-4: the TOC, presentations and substream groups. TrueHD and MLP: substreams, rate, and the parity and CRC checks. For TrueHD, it also shows the channel meaning of TH spec section 14 (provisional, with no reference until the DEE set). In a container, it also shows what the container tells about its track.)
  forge transcode     <in.ac3|in.ec3|in.ac4|in.thd|in.mlp> <out.ac3|out.ec3|out.ac4> [bitrate_kbps] [layout] (Decodes a stream and encodes it again, and keeps dialnorm, compr and the mix metadata. Use it to send E-AC-3 as AC-3 to an optical output, or to an HDMI device that accepts only AC-3. It also goes between AC-4 and AC-3 or E-AC-3, in the two directions. From AC-4, the programme is one presentation, which it selects as decode does. It decodes that without DRC, and keeps its drc_eac3_profile, dialnorm and downmix values. To AC-4, it keeps the dialnorm and downmix values of the source, and drc= gives the DRC profile. It can encode TrueHD and MLP to each of the three codecs, and keeps their dialogue norm. The output codec comes from the end of the output name, or from codec=. The default bit rate is 448 kbps, or 192 for AC-4.)
  forge metadata      <in.ac3|in.ec3|in.ac4|in.thd> <out.ac3|out.ec3|out.ac4|out.thd> (Changes dialnorm, compr, bsmod and dsurmod in a stream, and writes its CRCs again. It copies the audio with no change and no new encode. For AC-4, it changes dialnorm, the DRC profile and the stereo downmix values that the stream has, in each presentation. For TrueHD, it sets the channel meaning of TH spec section 14 in each major sync, with its CRC. truehd-dialnorm-6ch= and the options with similar names give the values. This is provisional, with no reference until the DEE set.)
  forge normalize     <in.ac3|in.ec3|in.ac4|in.thd> <out.ac3|out.ec3|out.ac4|out.thd> (Measures the BS.1770-4 loudness, and writes the dialnorm for it (ATSC A/85 §8). The audio does not change. For AC-4, it measures each presentation. For TrueHD, the integrated loudness of each presentation (BS.1770-5 Annex 3) sets its dialogue norm in each major sync. The stream is lossless, so only the field changes, and there is no gain. This is provisional, with no reference until the DEE set.)
  forge cut           <in.ac3|in.ec3|in.ac4|in.thd|in.mlp> <out> [start_seconds] [duration_seconds] (Copies a part of a stream, from one access unit to another, with no new encode. For AC-4, the part starts at the first I-frame at or after the start time. For TrueHD and MLP, the part starts at the first access unit with a major sync at or after the start time. The command prints the time that it used.)
  forge cat           <out> <in1> <in2> [in3...]              (Joins streams, one after the other. The output comes first, because the list of inputs can have any length. It refuses inputs with a different codec, rate, layout or substream shape. For AC-4, it also refuses an input that does not start with an I-frame. For TrueHD and MLP, it also refuses an input that does not start with a major sync.)
  forge levels        <in.wav|in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts> (Shows the peak and RMS of each channel. AC-4: a presentation as coded. TrueHD and MLP: as decoded (truehd-presentation=, truehd-check=).)
  forge loudness      <in.wav|in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts> (Measures the BS.1770-4 loudness, and shows the dialnorm for it adjacent to the value in the stream. AC-3 and E-AC-3: the first programme. AC-4: a presentation as coded, in the AC-4 steps of 0.25 dB. TrueHD and MLP: the integrated loudness and true peak (BS.1770-5 Annex 3 weights; truehd-presentation=, truehd-check=).)
  forge qc            <in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts> [preset=<name>|all] [layout=bed|rendered] [objects=<71|512|514|714>] [report=<out.json|out.html>] (Compares the measured loudness with the dialnorm and compr in the stream. It can also apply a preset gate, and render the objects again (BS.1770-5 Annex 4). AC-4: a presentation as coded, against its dialnorm and the loudness that it states. TrueHD and MLP: an integrity gate (lossless check, CRCs, parity and the data rate of TH spec section 18). It also shows the loudness of each presentation and its dialogue norm. The preset applies to truehd-presentation= (default: the largest). It exits 6 if a gate fails.)
  forge spdif         <in.ac3|in.ec3|in.ac4|in.thd> <out.wav> (Writes IEC 61937 bursts as a PCM16 WAV that you can play. From an E-AC-3 stream with more than one programme, it uses one (programme=). AC-4 uses the bursts of IEC 61937-14. TrueHD uses MAT bursts, in a WAV with eight channels, or as raw bursts for an output name without .wav.)
  forge unspdif       <in.wav|in.raw|-> <out.ac3|out.ec3|out.ac4|out.thd|-> (Gets the elementary stream back from IEC 61937 bursts, the opposite of 'spdif'. The bursts can come from an S/PDIF or HDMI capture, or from 'spdif'. '-' is a pipe, for the input or the output.)
  forge project       <project.forgeproj> [out] [print]       (Encodes what a Forge project file tells it to, with the same commands that the command bar of the Forge window shows. out is the location of the result (default: adjacent to the project, with the same name). print shows the commands, and does not run them.)
  forge mkv           <in.ac3|in.ec3|in.thd|in.mlp> <out.mkv> (Puts a stream in a Matroska file (A_AC3, A_EAC3 or A_TRUEHD). It refuses AC-4, because Matroska has no codec ID for it.)
  forge mp4           <in.ac3|in.ec3|in.ac4|in.thd|in.mlp> <out.mp4> (Puts a stream in an MP4 file: dac3 or dec3 for AC-3 and E-AC-3, dac4 for AC-4, and 'mlpa' and 'dmlp' for TrueHD and MLP.)
  forge fmp4          <in.ac3|in.ec3|in.ac4|in.mkv|in.mp4|in.ts> <out_dir> [frames_per_fragment] (Writes fragmented MP4 (CMAF) with HLS and DASH manifests, ready for a packager. fallback-51 also writes a 5.1 version without objects. AC-4 follows TS 103 190-2 Annex H. Each fragment starts at an I-frame, and the timescale is that of Table E.1. The brands are ca4m and ca4s, and the DASH descriptors are those of Annex G.)
  forge ts            <in.ac3|in.ec3|in.ac4|in.thd|in.mlp> <out.ts|out.m2ts> [dvb|atsc|bluray] (Puts a stream in an MPEG-2 transport stream. AC-4 is for DVB only. TrueHD and MLP use stream_type 0x83 of Blu-ray (profile bluray, their default). bluray is also the default for an output with the name .m2ts, which has the 192-byte packets of Blu-ray.)
  forge demux         <in.mkv|in.mp4|in.ts> <out.ac3|out.ec3|out.ac4|out.thd> (Gets the elementary stream out of a container, the opposite of 'mkv'. The first bytes of the file identify the container, not the file name. From a transport stream, an output name with .thd or .mlp takes the TrueHD track. A different name takes the first track that the command can read.)
  forge remux         <in.mkv|in.mp4|in.ts> <out.mkv|out.mp4|out.ts|out.m2ts> [dvb|atsc|bluray] (Copies a stream from one container to another. The first bytes of the input identify it, and the extension of the output sets its type. All that the two containers declare comes from the bitstream again, so this can repair a bad dec3. A .ts output without a profile is DVB for AC-3, E-AC-3 and AC-4. It is Blu-ray for TrueHD and MLP, which only bluray can carry. An .m2ts output is Blu-ray.)
  forge devices                                               (shows the input devices and the loopback capture devices)
  forge outputs                                               (shows the output devices, and if they accept AC-3 and E-AC-3 passthrough)
  forge identify      [device_index] [layout] [seconds] [routing] [level_db] (Plays pink noise on one speaker of an output at a time, through the routing patch, so that you can hear how the room is connected. layout "-" is the layout of the device. routing 1,0,2,3,4,5 exchanges the front pair.)
  forge play          <in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts> [device_index] (Sends the stream to a receiver as IEC 61937, in exclusive mode. bsid gives the source format. If a named device refuses it, the command sends AC-3 or PCM (follow=off: it stops). TrueHD goes as MAT to an output that opens that link. On all other outputs, it plays the decode, or AC-3 if the PCM of the output is stereo. No receiver accepts AC-4 on IEC 61937 at this time, so AC-4 plays as decoded PCM, as 'monitor' plays it.)
  forge monitor       <in.ac3|in.ec3|in.ac4|in.thd|in.mlp|in.mkv|in.mp4|in.ts> [device_index] (Decodes a stream, and plays it as PCM on a usual output. For TrueHD and MLP, truehd-presentation= selects the presentation.)
  forge spatial       <in.ec3> [device_index]                 (Plays the objects of a stream on Windows Spatial Sound. The dynamic objects go to their OAMD positions, and the LFE of the bed stays static.)
  forge help          [<command>|exit-codes]                  (shows the arguments of one command, not the full manual)
  forge man                                                   (writes the generated groff man page to standard output)
  forge completions   <bash|zsh|fish|powershell>              (writes the generated completion script for that shell to standard output)
```

## By category

### Synthesis — generate a stream from nothing

These commands do not need a source file. Use them for a quick test of a build or a receiver.

| Command | What it writes |
|---|---|
| `silence` | Silent AC-3. With a `.thd` output, silent TrueHD (stereo). |
| `sine` | AC-3 with a tone for each speaker. Add `c` to `[layout]` (for example, `stereoc`) for channel coupling. With a `.thd` output, the tones are lossless TrueHD. |
| `orbit` | AC-3 with one source that moves around the room. It uses the [spatial layer](../../library/spatial-and-atmos.md) with bed panning only, and has no object metadata. |
| `atmos` | E-AC-3 with Atmos objects that move around the room: a 5.1 bed with JOC and OAMD data (TS 103 420) |
| `atmos-path` | The same as `atmos`, but the movement of the objects comes from a scene file (keyframe columns or JSON) |

These rules apply to `sine` with a `.thd` output:

- The layout is mono, stereo, 51 or 71.
- The first channel has the frequency `freq_hz`. Each subsequent channel has a frequency that is one quarter higher.
- The program refuses the bit rate and the metadata options, and gives their names, because they have no meaning for TrueHD.

`atmos-path` reads a scene file, and `atmos-encode` can also read one (`[paths.txt]`). There are two formats. If the first character that is not a space is `{`, the file is JSON. The file name extension has no effect.

- **Keyframe columns.** This is a text file with one keyframe on each line. The columns are `object_index time_s x y z gain lfe_send`, with spaces between them. A `#` starts a comment, and empty lines have no effect. The timeline of the GUI exports this format by default. See [GUI → Objects & motion](../gui/objects-and-motion.md).
- **An object scene in JSON.** This is the format of `iclforge::objects::oba::ObjectScene`. It can also contain the names of the objects, a bed assignment and an orientation of the scene. Each segment can have its own interpolation (`hold`, `linear`, `smooth`). The GUI writes this format if you export to a `.json` file. See [Library → Spatial & Atmos](../../library/spatial-and-atmos.md#the-serialised-form).

The positions are relative to the room (TS 103 420 §4.2.1):

| Axis | From | To |
|---|---|---|
| `x` | 0 at the left wall | 1 at the right wall |
| `y` | 0 at the front wall | 1 at the back wall |
| `z` | −1 at the floor | +1 at the ceiling |

Between two keyframes, the program interpolates the values. The interpolation is linear, unless the JSON file gives a different one. Before the first keyframe and after the last one, the object does not move. An object that is not in the file has the default position of the command. For `atmos-path`, that is the centre of the room. For `atmos-encode`, it is the fixed position of that channel.

```bash
forge eac3-sine out.ec3 5 384 1000 50 714
```

This example writes five seconds at 50% amplitude and 384 kbps, with one tone for each coded channel. A 7.1.4 layout has 14 coded channels, but only 12 go to speakers. The dependent substreams replace two channels of the bed, and a full decoder does not render the tones of those two. The 1000 Hz argument applies only to a layout with one or two channels. A larger layout has a different frequency for each channel. Thus you can hear if a channel goes to an incorrect speaker.

### File encoding — real audio in, a stream out

| Command | What it does |
|---|---|
| `encode` | WAV to AC-3 |
| `eac3-encode` | WAV to E-AC-3. It also has the `tools` and `vbr` arguments (see [Options & grammars](metadata-options.md)). |
| `atmos-encode` | WAV to E-AC-3 with Atmos objects. Each channel of the source becomes an object. The optional `[paths.txt]` moves the objects, with the channel numbers of the WAV file. With `codec=ac4`, it writes AC-4 objects (see [AC-4 objects from a WAV](#ac-4-objects-from-a-wav)). |
| `atmos-cbi` | WAV with a fixed channel-based-immersive (CBI) bed layout to E-AC-3 Atmos. The stream has `program.bed != 0` and no dynamic objects, the same as `dee_ddpjoc_encoder --input-format cbi_wav` from Dolby. |
| `truehd-encode` | WAV to lossless TrueHD: 1 to 8 channels of 16 or 24 bit PCM, at 44.1 to 192 kHz. A `.mlp` output is an MLP stream. See [TrueHD and MLP](#truehd-and-mlp). |
| `truehd-atmos` | WAV, ADM master or IAB master to TrueHD Atmos. **Provisional.** See [TrueHD and MLP](#truehd-and-mlp). |
| `ac4-encode` | WAV to AC-4. See [`ac4-encode`](#ac4-encode). |

If you do not give `[layout]`, `encode` and `eac3-encode` use the layout of the source. They first look for the speakers in the `WAVE_FORMAT_EXTENSIBLE` header of the file. For example, FL FR BC is 2/1, and FL FR FC BC is 3/1. `decode` writes this header for three channels or more, and thus you can encode its output again in the same mode. If the header gives no speakers, the number of channels selects the layout:

| Channels | `encode` | `eac3-encode` |
|---|---|---|
| 1 | Mono | Mono |
| 2 | Stereo | Stereo |
| 3 to 6 | 5.1 | 5.1 |
| 8 | Refused | 7.1 |
| 10 | Refused | 5.1.4 |
| 12 | Refused | 7.1.4 |

`encode` refuses a wider source, because no AC-3 coding mode is wider than 3/2 with an LFE.

`truehd-encode` writes a `.thd` stream. For a `.mkv`, `.mp4` or `.ts` output, it writes Matroska, MP4 (`mlpa`) or a Blu-ray transport stream. It uses the channel mask of the WAV file for the speakers. Thus a 5.1 or 7.1 file in WAV order gets the correct channels.

`truehd-atmos` has two types of input:

- The channels of a WAV file: 2 to 16 channels, with the LFE first, at 48, 96 or 192 kHz. The rates 96 and 192 kHz are provisional: see [the TrueHD errata](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md).
- An ADM master or an IAB master (a bare `.iab` file or an MXF Track File): its LFE first, and then its beds and objects with their movements. This needs `-DICLFORGE_BUILD_ADM=ON`.

The 7.1 bed is in substreams 0 to 2. It comes from `truehd-bed=`, or the renderer puts the objects on 7.1. The channels are in substream 3. The positions of the objects are in the evolution frames, from an optional scene file or from default positions. The open-source `truehdd` decoder reads substream 3, but a licensed decoder can refuse it.

```bash
forge encode in.wav out.ac3 448 couple
```

This example encodes at 448 kbps with channel coupling. The layout comes from the WAV file.

`1+1` is dual mono: two independent programmes. The program never selects it from the number of channels, and thus you must give its name. Give the two channels in one file, or in two mono files:

```bash
forge encode both.wav out.ac3 192 1+1                    # Ch1/Ch2 = channels 0/1 of both.wav
forge encode narration_en.wav out.ac3 192 1+1 narration_fr.wav  # Ch1, Ch2 as separate files
```

`dialnorm2=` sets the dialnorm of Ch2 (see [Options & grammars](metadata-options.md)).

`encode`, `eac3-encode`, `ac4-encode`, `truehd-encode`, `atmos-encode` and `atmos-cbi` accept `-` for the input or the output. It means stdin or stdout. Thus a pipeline does not need a temporary file. For the other commands that accept it, see [Conventions](index.md#conventions-shared-across-commands).

```bash
forge encode - - 448 couple < in.wav > out.ac3
```

When the output is `-`, the status text of these commands goes to stderr. The status text is the number of frames, the routing, the levels of the channels and the `dialnorm=auto` line. Thus it does not go into the stream. This is also correct when you give `src=` or `map=`.

```bash
forge atmos-cbi bed_714.wav out.ec3 448 7.1.4
```

`atmos-cbi` reads the channels in the order of Table 12 (`iclforge::objects::oba::bed_labels()`). For 7.1.4, the order is L, R, C, LFE, Ls, Rs, Lb, Rb, Tfl, Tfr, Tbl, Tbr. The `cbi_wav` files of Dolby have the same order. We compared it with a 5.1.4 stream from DEE, but we did not compare 7.1.4 and 9.1.6.

`[layout]` is `5.1.4`, `7.1.4` or `9.1.6`. The default is the layout with the same number of channels as the file (10, 12 or 16). Each channel stays at its speaker, and thus there is no `[paths.txt]` argument. The command refuses `dialnorm=auto`, for the same reason as `atmos-adm` and `atmos-iab`. See [Atmos & JOC](../../concepts/atmos-joc.md#oamd) and
[Spatial & Atmos objects](../../library/spatial-and-atmos.md#channel-based-immersive-cbi-beds).

#### `ac4-encode`

`ac4-encode` writes mono, stereo, 5.0, 5.1, 5.0.4 or 5.1.4. The layouts 3.0, 7.0, 7.1, 7.0.4, 7.1.4, 9.0.4, 9.1.4 and 22.2 are experimental. At 48 kHz, it can use all the frame rates of Part 1 Table 83. At 44.1 kHz, it uses only the native frame rate.

The output is raw sync frames with their CRC (or without it, `crc=off`). For `.mp4`, `.m4a` or `.mov`, it is an MP4 file with the `ac-4` sample entry and its `dac4` box.

The number of channels selects the layout. The channels are in the same order as `decode` writes them:

| Channels | Layout | Order |
|---|---|---|
| 1 | Mono | |
| 2 | Stereo | |
| 5 | 5.0 | FL FR FC BL BR |
| 6 | 5.1 | FL FR FC LFE BL BR, with the surrounds in BL and BR |
| 9 | 5.0.4 | The same as 5.1.4, without the LFE |
| 10 | 5.1.4 | The 5.1 channels, then the top front pair (TFL TFR), then the top back pair (TBL TBR) |

The 5.0.4 and 5.1.4 layouts use the immersive element of ETSI TS 103 190-2 without its back pair. DEE writes 5.1.4 in the same way.

**Codec mode.** By default, the bit rate selects the codec mode. These are the modes for mono, stereo and 5.X:

| Layout | Rate for each channel | Mode |
|---|---|---|
| Mono and stereo | 96 kbps or more | SIMPLE |
| Mono and stereo | Below 96 kbps | ASPX, with a crossover of 7.5, 10.5 or 13.5 kHz. Below 64 kbps, also with companding. |
| 5.X | 76.8 kbps or more (384 kbps for 5.1) | SIMPLE |
| 5.X | Below 76.8 kbps | ASPX, with the 5.1 crossovers of DEE (12 and 12.75 kHz) and no companding |
| 5.X | Below 33.6 kbps (168 kbps for 5.1) | ASPX_ACPL_2: a downmix of each side pair, and C |
| 5.X | Below 22.4 kbps (112 kbps for 5.1) | ASPX_ACPL_3: a Lo/Ro downmix, the same as the 5.1 streams of DEE at 128 and 96 kbps |

In the ASPX mode, the spectral frontend codes the audio up to the crossover, and A-SPX codes the audio above it. The A-CPL modes code a downmix and make the channels from it. If the rate cannot contain the smallest frame of an A-CPL mode, the encoder uses the next mode that it can contain: ASPX_ACPL_2, and then ASPX.

The rate must be sufficient for a silent I-frame with all the metadata of the options. At the native frame rate, these are the minimum rates:

| Layout | Minimum |
|---|---|
| Mono and stereo | 8 kbps, or 9 kbps for stereo at 48 kHz in the ASPX mode |
| 5.X | 13 kbps by default, 14 kbps in ASPX_ACPL_3, or 15 kbps in ASPX |

A higher frame rate or more metadata increases the minimum.

For the immersive layouts, the rate is divided by the nine full-band channels of 5.1.4, as in the 5.1.4 streams of DEE:

| Rate for 5.1.4 | Mode | What it codes |
|---|---|---|
| Below 480 kbps (53.3 for each channel) | ASPX_ACPL_2 | L, R, C and the sum of each coupled pair. A-CPL makes each pair again. |
| Below 640 kbps (71.1 for each channel) | ASPX_SCPL | The sum and the difference of each pair, with simple coupling. A-SPX codes the audio above 12.75 kHz. |
| 640 kbps or more | SCPL | The same with simple coupling for the full band |

`codec-mode=` selects a mode for all rates:

| Value | Use |
|---|---|
| `auto` | The default |
| `simple`, `aspx`, `aspx-acpl-2` | See the tables above |
| `aspx-acpl-1` | Only with `experimental=acpl` |
| `aspx-acpl-3` | Only for 5.0 and 5.1 |
| `scpl`, `aspx-scpl` | Only for the immersive layouts |
| `aspx-ajcc` | Only for the immersive layouts, and with `experimental=ajcc` |

The second line of the summary shows the mode that the encode used.

**Experimental.** No decoder outside this project has a test with these tools of the encoder. `experimental=` has a list of them, with commas between the values:

| Value | Function |
|---|---|
| `aspx-balance`, `aspx-varvar`, `aspx-interleave` | More functions of A-SPX |
| `coding-configs` | The coding configurations 1 to 3 of the 5.X element, and `2ch_mode` 1 |
| `acpl` | With `codec-mode=aspx-acpl-1`: ASPX_ACPL_1 in 5.X and the immersive layouts. This mode also codes the difference of each side from its downmix, up to 3 kHz. With `aspx-acpl-1` or `aspx-acpl-2`: A-CPL in stereo. |
| `ajcc` | With `codec-mode=aspx-ajcc`: the immersive layouts through the 5.X core of A-JCC |
| `drc-gains-0` to `drc-gains-3` | The DRC modes send gains in that `drc_gains_config` of Part 1 Table 163 |
| `7x-back` | Seven or eight channels as 7.0 or 7.1 in 3/4/0. The back pair is in BL and BR, and the surrounds are in SL and SR. |
| `7x-wide` | Seven or eight channels in 5/2/0, with the wide pair last |
| `7x-top-front` | Seven or eight channels in 3/2/2, with the top front pair in TFL and TFR |
| `back-pair` | 11 and 12 channels as 7.0.4 and 7.1.4, with Lb and Rb |
| `nine-x-4` | 13 and 14 channels as 9.0.4 and 9.1.4 (see below) |
| `three-zero` | Three channels, L R C, as 3.0: the dialogue of a music and effects presentation |
| `noise-fill` | Sends a noise level for each scale factor band that quantises to zero (Part 1 5.1.4). The level is the energy of the band in steps of 3 dB. The decoder fills the band with noise. The SNR is lower, but the spectrum has no holes at a low rate. |
| `hfr-2`, `hfr-4` | The efficient high frame rate mode (Part 2 5.1.3, see below) |
| `twenty-two-two` | 24 channels as 22.2 (see below) |
| `objects` | Necessary for `objects=<scene file>` (see below) |

`nine-x-4` is the immersive element with the screen pair Lscr and Rscr. The rate selects SCPL, ASPX_SCPL or ASPX_ACPL_2, and `acpl` adds ASPX_ACPL_1. It refuses `ajcc`, dialogue enhancement and `height-downmix=`. The stream has thirteen tracks and thus `md_compat` 7. To decode it, give `md-compat=7` to `decode`.

`hfr-2` operates with `frame-rate=` from 47.95 to 120, and `hfr-4` from 100. The encoder codes at one half or one quarter of that rate (Table 18). It sends each frame as two or four transmission frames, and a decoder joins them again. The bit rate must be constant.

**22.2.** With `experimental=twenty-two-two`, a WAV file with 24 channels becomes the 22.2 channel element of ETSI TS 103 190-2 clause 6.2.4.3. The element has two LFE tracks and eleven channel pairs. The channels are in the order that `decode` writes for 22.2:

| Channels | WAV speakers |
|---|---|
| L R C LFE | FL FR FC LFE |
| Lb Rb Cb | BL BR BC |
| Ls Rs | SL SR |
| Tc Tfl Tsl Tfc Tfr Tsr Tbl Tbc Tbr | TC TFL TSL TFC TFR TSR TBL TBC TBR |
| LFE2 Bfl Bfr Bfc Lw Rw | None |

- The codec mode is SIMPLE or ASPX (`codec-mode=simple` or `aspx`). The default is ASPX below 76.8 kbps for each full-band channel (1 690 kbps for the 22 channels), and SIMPLE from there.
- The encoder refuses the A-CPL, S-CPL and A-JCC modes, the stereo and height downmix values, dialogue enhancement and DRC gains.
- At the native frame rate, the minimum is 17 kbps in SIMPLE and 49 kbps in ASPX. At 44.1 kHz, it is 15 and 45 kbps. A higher frame rate needs more. The encoder tells you if the rate is too low.
- A decoder accepts the presentation at `md-compat=7` (22 tracks, Part 2 Table 55).
- An MP4 file can carry the stream with a `dac4` box.

**Objects.** With `experimental=objects`, `objects=<scene file>` makes the channels of the WAV file the objects of one object substream. The output is a raw stream.

The scene file is a text file with one directive on each line. A `#` starts a comment. The first channel is 0. A channel that is not in the file is a dynamic object at the centre of the room.

The directives use the terms of the library (`iclforge::ac4::ObjectsConfig`, `iclforge::ac4::ObjectProperties`). To make AC-4 objects from ADM BWF, IAB or an object scene, use `atmos-adm`, `atmos-iab` or `atmos-encode`.

An object stream uses these options and no others: `frame-rate=`, `rate-mode=`, `iframe-interval=`, `crc=`, `dialnorm=` (a number, not `auto`), `codec-mode=simple` or `aspx`, and `syntax-trace=`.

| Directive | What it sets |
|---|---|
| `coding ajoc` or `coding direct` | An A-JOC substream (the default) or direct-coded object substreams |
| `downmix computed`, `5.0` or `5.1` | The downmix of A-JOC: calculated signals, or a static bed |
| `downmix-signals <n>` | The number of signals in the calculated downmix |
| `decorrelation on` or `decorrelation off` | The decorrelators of A-JOC |
| `object <channel> dynamic <x> <y> <z> [<gain dB>]` | A dynamic object and its start position: X and Y from 0 to 1, Z from −1 to 1 |
| `object <channel> bed <L\|R\|C\|Ls\|Rs\|Lb\|Rb\|Tfl\|Tfr\|Tsl\|Tsr\|Tbl\|Tbr\|Lw\|Rw> [<gain dB>]` | A bed object on that loudspeaker |
| `object <channel> lfe` | The LFE |
| `update <channel> <sample> <ramp> <x> <y> <z> [<gain dB>]` | The object moves to that position, from that input sample, during `<ramp>` samples (0 to 2 048) |

**Frame rate and rate mode.** `frame-rate=` is one of the rates of Table 83: `23.976`, `24`, `25`, `29.97`, `30`, `47.95`, `48`, `50`, `59.94`, `60`, `100`, `119.88` or `120`. The default is `native`, with frames of 2 048 samples. At 44.1 kHz, only `native` is permitted.

For the other frame rates, the encoder converts the input to the internal rate of the frame. Each frame decodes to the number of samples that Part 2 clause 5.11 gives. For example, at 29.97 fps, the frames have 1 601 and 1 602 samples alternately.

| `rate-mode=` | Function |
|---|---|
| `constant` (default) | Each frame has the same part of the bit rate |
| `average` | Frames can use bytes from other frames, in the limits of the input buffer of the decoder (Part 1 clause 6.2.4). `wait_frames` tells a decoder how long to wait. |
| `variable` | Frames can use bytes from a maximum of two seconds |

**I-frames.** Three options set the I-frames:

- `iframe-interval=<frames>` makes one I-frame in each group of that number of frames. The default is 24.
- `iframes=<n,...>` makes more I-frames at these frame numbers. The first frame is 0.
- `fragment=<seconds>` makes the first frame of each fragment an I-frame, for a packager that cuts there.

An MP4 file lists the I-frames as its sync samples. For 29.97, 59.94 and 119.88 fps, its time scale is 240 000 (Part 2 Table E.1). The `mp4` command does the same for an AC-4 stream.

**Loudness and DRC.** `dialnorm=` is the dialogue level in dB below full scale, from 0 to 31.75 in steps of 0.25. `auto` measures it.

`loudness=<practice>` measures the programme with the BS.1770 meter. It sends the integrated loudness, the loudness range, the true peak, and the highest momentary and short-term loudness, with the name of the practice. If you do not give `dialnorm=`, it also sets the dialnorm. The practices are `atsc-a85`, `ebu-r128`, `arib-tr-b32`, `freetv-op59`, `manual`, `consumer-leveller` and `not-indicated`.

`drc=<profile>` sends the four DRC decoder modes of Table 161 with that profile: `film-standard`, `film-light`, `music-standard`, `music-light`, `speech` or `none`. To set the profile of one mode, use `drc-home-theatre=`, `drc-flat-panel-tv=`, `drc-portable-speakers=` or `drc-portable-headphones=`. The stream carries the curve of the profile. If an earlier mode has the same profile, the stream refers to that mode.

**Downmix, 5.X, 7.X and the immersive layouts.** These options set the stereo downmix:

| Option | Function | Values |
|---|---|---|
| `cmixlev=` or `lorocmixlev=` | Centre gain of Lo/Ro | +3, +1.5, 0, −1.5, −3, −4.5 or −6 dB, or `off` |
| `surmixlev=` or `lorosurmixlev=` | Surround gain of Lo/Ro | 0, −1.5, −3, −4.5 or −6 dB, or `off` |
| `ltrtcmixlev=`, `ltrtsurmixlev=` | The gains of Lt/Rt, if they are different | The same |
| `lfemix=` | Gain of the LFE in the downmix | +5.5 to −25.5 dB in steps of 1 dB |
| `dmixmod=` | Preferred downmix | `loro`, `ltrt`, `pl2` (Lt/Rt for Pro Logic II) or `none` |
| `loro-correction=`, `ltrt-correction=` | Loudness correction of each downmix | −7.5 to +7.5 dB in steps of 0.5 |

The encoder refuses these options for a layout with fewer than five channels.

The immersive layouts (5.0.4, 5.1.4, 7.0.4 and 7.1.4) also have a downmix to 5.X. The encoder sends it as the custom downmix data of TS 103 190-2 in the I-frames, the same as DEE. `height-downmix=` selects where the top channels go:

| Value | Top front pair | Top back pair |
|---|---|---|
| `front` | L and R | L and R |
| `surround` | Ls and Rs | Ls and Rs |
| `front-and-surround` | L and R | Ls and Rs |

`height-gain=` is the gain of the top channels: `0`, `-1.5`, `-3` (the default), `-4.5`, `-6`, `-9` or `-12` dB, or `off`. It needs `height-downmix=`.

**Dialogue enhancement.** These options tell the encoder where the dialogue is and how a decoder can raise it:

| Option | Function |
|---|---|
| `dialogue-channels=` | The channels (`l`, `r`, `c`) that contain dialogue only. Their parameters are 1 in each band. |
| `dialogue-stem=<wav>` | A file with the dialogue only, with the same channels and the same samples as the programme. The parameter of each band is the part of the channel that is dialogue. |
| `dialogue-method=independent` | The default. It raises each channel. |
| `dialogue-method=mid` | It raises the Mid of L and R. |
| `dialogue-method=cross` | It needs a stem for two or three channels. It raises a mix of the channels that contains the dialogue, and pans it to the position of the dialogue. |
| `dialogue-max-gain=` | The maximum that a decoder can add: 3, 6, 9 (the default) or 12 dB |
| `dialogue-hybrid=<0..1>` | A hybrid method. A dialogue enhancement substream carries this part of the enhancement as a waveform, and the parameters do the remaining part (Part 1 clause 5.7.8.9). `substreamN-enhances=` gives that substream. |

**Substreams.** By default, the output has one substream in one presentation. The presentation has `presentation_id` 0 and the `md_compat` level that its layout needs. The input is substream 1. `substream2=<wav>` to `substream32=` add more substreams. Each one has its own layout, but must have the sample rate and the length of the input.

`substreamN-<option>=` sets a value for substream N:

| Option | What it sets |
|---|---|
| `substreamN-bitrate=<kbps>` | Its part of the bit rate. The substreams without this option divide the remaining rate by their full-band channels. |
| `substreamN-codec-mode=` | Its codec mode. `codec-mode=` is for substream 1. |
| `substreamN-content=` | The content classifier of Part 1 Table 91: `main`, `music-and-effects`, `visually-impaired`, `hearing-impaired`, `dialogue`, `commentary`, `emergency` or `voice-over` |
| `substreamN-language=<tag>` | Its BCP 47 language tag. It needs a content classifier. |
| `substreamN-dialogue-...=` | Its dialogue enhancement. The `dialogue-` options above are for substream 1. |
| `substreamN-max-dialogue-gain=` | The maximum that a listener can raise a dialogue substream: 3, 6, 9 or 12 dB |
| `substreamN-pan=<degrees>[,<degrees>]` | The position of a mono dialogue channel, or of the two channels of a stereo one. The angle is clockwise from the front: 330 is L, and 30 is R. |
| `substreamN-emdf=<id>:<hex>` | An EMDF payload in its metadata, in each frame. The minimum id is 1. Give the option again for more payloads. |
| `substreamN-enhances=<M>` | Replaces an input. This substream carries the waveform for the hybrid dialogue enhancement of substream M. |

**Presentations.** If there is more than one substream, you must give the presentations that play them. `presentationN=<substreams>` lists the substreams of presentation N (1 to 64). The first substream is 1. Use the sequence of the positions in Part 2 Table 53. `presentationN-<option>=` sets a value for presentation N:

| Option | What it sets |
|---|---|
| `presentationN-config=` | The configuration of Table 53 (see the next table). Do not set it for one substream. |
| `presentationN-id=` | Its `presentation_id`. The default is the smallest number that is free. |
| `presentationN-md-compat=` | Its level, 0 to 3 or 7 (Table 55). It cannot be less than its tracks need. |
| `presentationN-enabled=`, `-pre-virtualized=` | `on` or `off` |
| `presentationN-name=` | An alternative presentation with this name, 31 bytes maximum |
| `presentationN-dialnorm=` | Its own dialogue level, the same as `dialnorm=` |
| `presentationN-gains=<dB>,...` | The group gain of each substream, 0 to −15.5 dB in steps of 0.25, or `off` |
| `presentationN-main-gain=`, `-main-centre-gain=`, `-main-front-gain=` | The gain of the main audio when there is associated audio, 0 to −76.2 dB in steps of 0.3, or `off` |
| `presentationN-associated-pan=` | The position of mono associated audio, in degrees |
| `presentationN-emdf=<id>:<hex>` | An EMDF payload in an EMDF payloads substream of the presentation |

| Configuration | Content |
|---|---|
| 0 | Music and effects, with dialogue |
| 1 | Main, with dialogue enhancement |
| 2 | Main, with associated audio |
| 3 | Music and effects, with dialogue and associated audio |
| 4 | Main, with dialogue enhancement and associated audio |
| 5 | The classifier of each substream gives its function |
| 6 | EMDF payloads only. This presentation plays no substream. |

The options without a number set the loudness, DRC and downmix values of all the presentations. The downmix values apply only to presentations of 5.X and 7.X. `dialnorm=auto` and `loudness=` measure one programme, and thus permit one substream only. If the options do not agree, the encoder refuses them and names the rule.

The `dac4` box of an MP4 file describes all the presentations (Part 2 Annex E.10). `fmp4` refuses a stream that has a presentation of configuration 6. A CMAF track needs a `presentation_id` for each presentation, and configuration 6 has no field for it.

**Output.** The sync frames of a raw stream have the CRC of Part 2 Annex G, unless you give `crc=off`. An MP4 sample contains only the raw frame. `syntax-trace=<file>` writes each syntax element, one on each line. The summary shows the codec mode, the frame rate, the rate mode and the delay of the decoder output. If the frame rate is not native, the delay is to the nearest sample.

```bash
forge ac4-encode in.wav out.mp4 128 frame-rate=29.97 rate-mode=average iframe-interval=15
forge ac4-encode in_51.wav out.ac4 384 loudness=ebu-r128 drc=film-light dmixmod=loro dialogue-channels=c
forge ac4-encode me_51.wav out.mp4 448 substream1-content=music-and-effects \
    substream2=english.wav substream2-content=dialogue substream2-language=en \
    substream3=german.wav substream3-content=dialogue substream3-language=de \
    presentation1=1,2 presentation1-config=0 presentation2=1,3 presentation2-config=0
```

### Lyrics beside the stream: `lyrics=`

`lyrics=<file>` puts a lyrics file adjacent to the stream. `encode`, `eac3-encode` and `ac4-encode` have this option. The input can be one of these, in UTF-8 or UTF-16:

- LRC (`.lrc`)
- SubRip (`.srt`)
- Advanced SubStation Alpha (`.ass`)
- MIDI karaoke (`.kar`).

The output is `<stream>.lrc`: the name of the stream with a different extension. [Hearth](../../hearth/index.md) finds this file by its name and sends it to each sink. The file contains:

- UTF-8 text
- the `V1:` and `V2:` markers and the names of the singers, for a duet
- the time of each word, if the input has them (the karaoke syllables of an ASS file, or a MIDI file)
- a time without text where a line ends before the next line starts, so that a player can clear the line.

The output does not contain styles or positions.

The program reads the lyrics before the encode. If the file is not a lyrics file, the program refuses it (exit code 2). If there is already a `.lrc` file with the output name, the program does not change it, and tells you. If the output is `-`, there is no name for the lyrics file, and the program refuses the option (exit code 1).

If the file is not UTF-8 or UTF-16, the program does not guess its code page. It refuses the file until you give the page with `lyrics-encoding=<page>`:

| Language | Code pages |
|---|---|
| Western European | `windows-1252`, `iso-8859-1`, `iso-8859-15`, `cp850`, `cp437` |
| Central European | `windows-1250`, `iso-8859-2` |
| Cyrillic | `windows-1251`, `koi8-r`, `koi8-u` |
| Greek | `windows-1253` |
| Turkish | `windows-1254` |
| Hebrew | `windows-1255` |
| Arabic | `windows-1256` |
| Baltic | `windows-1257` |
| Vietnamese | `windows-1258` |
| Thai | `windows-874` |
| Japanese | `shift-jis`, `euc-jp` |
| Simplified Chinese | `gbk`, `gb18030` |
| Traditional Chinese | `big5` |
| Korean | `euc-kr` |

You can also use the common names (`cp1252`, `latin1`, `Shift_JIS`, `sjis`, `gb2312`), in capital or small letters. The operating system does the conversion: Windows with its code pages, and other systems with `iconv`. A UTF-8 or UTF-16 file is read correctly with each value of this option. If the file has bytes that are not in the page, the program refuses it (exit code 2). `lyrics-encoding=` without `lyrics=` is a usage error (exit code 1).

```bash
forge encode backing.wav sing-along.ac3 384 L,C,R,Cs lyrics=words-jp.lrc lyrics-encoding=shift-jis
```

```bash
forge encode backing.wav sing-along.ac3 384 L,C,R,Cs src=melody.wav src=lead.wav \
    map=0.0:L,0.1:R,1.0:C,2.0:Cs bsmod=voiceover lyrics=words.srt
# writes sing-along.ac3 and sing-along.lrc
```

### A lyrics file as UTF-8 LRC: `lyrics-to-lrc`

`forge lyrics-to-lrc <in> <out.lrc>` does the same conversion as `lyrics=`, but without a stream. Use it when you already have the stream:

- if Hearth or Crucible refuses a `.kar` or `.lrc` file because of its code page
- if you want an `.srt` or `.ass` file in the format that all players read.

The output has the same content as the output of `lyrics=`. `lyrics-encoding=<page>` uses the list above. Without it, the command refuses a file that is not UTF-8 or UTF-16 (exit code 2) and tells you to give the page.

The output cannot be the same file as the input, also with `overwrite=1`. To replace `song.lrc`, convert it to a different name, examine the result, and then move the file. If the output file is already there, the command does not change it (exit code 3), unless you give `overwrite=1`. The command refuses stdin and stdout (exit code 1).

```bash
forge lyrics-to-lrc song.lrc song.utf8.lrc lyrics-encoding=windows-1251
forge lyrics-to-lrc duet.kar duet.lrc lyrics-encoding=shift-jis
```

### ADM ingest — professional master files (opt-in)

**This command operates only in a build with `-DICLFORGE_BUILD_ADM=ON`.** That option is off by default. It adds `iclforge::adm`, the only module of this project that needs Boost (see [ADM / BW64 reading](../../library/adm.md#why-opt-in)). Three functions use the module: `atmos-adm`, `atmos-iab`, and the `adm_out` argument of `decode`. The option has no effect on the other commands.

A build without the option shows the command as `UNAVAILABLE HERE`. If you run it there, it prints the reason: `error: 'atmos-adm' is unavailable on this platform: this build was not configured with -DICLFORGE_BUILD_ADM=ON ...`. In a build with the option, the usage text is:

```text
  forge atmos-adm    <in.adm.wav> <out.ec3|out.ac4> [bitrate_kbps] [programme_id] (a real ADM BWF master (BS.2076-2 ADM XML + BW64/RF64, ADM BWF reader) straight to DD+ JOC E-AC-3 (default) or, with codec=ac4, to an AC-4 A-JOC or direct-coded object substream (coding=ajoc, the default, or coding=direct); every bed/object channel the resolved audioProgramme names becomes a dynamic object, driven by the file's own authored automation - no scene file needed. Only in builds with -DICLFORGE_BUILD_ADM=ON)
```

`atmos-adm` encodes an ADM BWF master to DD+ JOC E-AC-3. The Atmos ingest pipelines of Netflix and Apple need this type of master. You do not need a WAV file or a scene file. [`iclforge::adm::build`](../../library/adm-bridge.md) finds which channels are bed speaker feeds and which are dynamic objects. It makes an `iclforge::objects::oba::ObjectPath` for each object from the position and gain automation in the file (BS.2076-2 §10.3).

With `codec=ac4`, each bed or object channel becomes an AC-4 dynamic object. The coding is A-JOC by default, or direct with `coding=direct`. The encoder reads the position of each object one time in each frame. Object substreams have only one frame rate (frame_rate_index 13).

```bash
forge atmos-adm master.wav out.ec3 448
```

This example encodes at 448 kbps. It uses the `audioProgramme` with the lowest ID, which is the default of BS.2076-2 §5.8. To select a different one, give its ID as the fourth argument:

```bash
forge atmos-adm master.wav out.ec3 448 APR_1002
```

These examples write AC-4, with A-JOC and with direct coding:

```bash
forge atmos-adm master.wav out.ac4 256 codec=ac4
forge atmos-adm master.wav out.ac4 256 codec=ac4 coding=direct
forge decode out.ac4 out.wav objects_dir adm_out.wav
```

The last line decodes the stream again. `objects_dir` gets the PCM of each object. `adm_out.wav` is a new ADM BWF master, with the positions, gains and times from the Annex F metadata of the AC-4 stream. It also needs `-DICLFORGE_BUILD_ADM=ON`.

**The LFE.** `atmos-adm` and `atmos-iab` do not make an object from the LFE of the master. The stream has its own LFE, and the LFE of the master goes to it with no change of level. Thus the LFE does not use one of the fifteen object slots.

A 9.1.6 master has fifteen speaker feeds and an LFE, and thus it fits. The status line counts the LFE one time (`15 bed speaker feed(s) + 0 dynamic object(s) + the bed's LFE = 16 objects`).

A stream has only one LFE. If a master has two (LFE and LFE2), the command adds them together and gives a warning. The command refuses a master that contains only an LFE, because an Atmos stream needs a speaker feed or an object.

**More objects than the stream carries.** An E-AC-3 Atmos stream carries 15 bed channels and objects, and the LFE. The limit of `truehd-atmos` is the same. AC-4 carries 64 with the LFE. A master can have a maximum of 128. From a larger master than the stream carries, the commands mix the sources that are nearest to each other into shared objects. A warning gives the two numbers and the average distance that a source moved. `codec=ac4` keeps the most separation.

#### AC-4 objects from a WAV

`atmos-encode` with `codec=ac4` writes AC-4 objects from the channels of a WAV file, or from `src=`, `map=` and `offset=`. The coding is A-JOC by default, or direct with `coding=direct`. The output is a raw stream with the CRC of Part 2 Annex G (or without it, `crc=off`). For an `.mp4`, `.m4a` or `.mov` output, it is an MP4 file. [GUI → Objects & motion](../gui/objects-and-motion.md#ac-4-objects) shows this command, and the two write the same bytes.

```bash
forge atmos-encode stems.wav out.ac4 256 codec=ac4
forge atmos-encode stems.wav out.mp4 256 0 scene.json src=vo.wav \
    map=0.0:obj,0.1:obj@-3,1.0:L,1.1:LFE offset=1:0.02 codec=ac4 coding=direct dialnorm=27
```

**Which channels are objects.** This is the same as for E-AC-3:

- Each `obj` row is an object, and an `objm` range is one object, in the sequence of the map.
- A channel that you map to a speaker is a dynamic object that does not move. Its position is on a circle of radius 0.5 around the centre of the room, at the azimuth of the speaker. ADM gives a bed channel the same position. The gain is 1.
- A channel that you map to an LFE is the LFE object of the stream.
- The speaker objects come after the `obj` and `objm` objects, in the sequence of source and channel. The LFE is last.

The `[objects]` argument is the number of channels, as for E-AC-3. With `map=`, it must be 0.

**Movement.** The scene file (`[paths.txt]`) moves the dynamic objects. It uses the numbers of the sequence above. An object that is not in the file has the same default position as for E-AC-3. Each object gets one position update in each frame of 2 048 samples, for the end of the frame.

The gain of a keyframe must be 0, or from −49 to +15 dB. The position must be in the room.

**Limits.** A stream has a maximum of 64 objects, and one of them can be an LFE object. It must have one object or more that is not the LFE. The sample rate is 48 or 44.1 kHz. A source that is shorter than the longest one is silent after its end. For E-AC-3 with `src=`, a short source keeps the value of its last sample.

**Options.** `dialnorm=1..31` sets the dialnorm of the stream. The command refuses these:

- `dialnorm=auto`, because an object stream has no bed to measure
- `sign-objects`, because it has no EMDF container to sign
- `coding=` and `crc=` without `codec=ac4`.

`atmos-adm` uses `dialnorm=` in the same way as the other encode commands (see [Options & grammars](metadata-options.md)), but it refuses `dialnorm=auto`. The channels of an ADM document have no one fixed layout to measure, and the channels of a WAV file do.

If there is an error, the command prints the cause. The cause can be a container or XML error (`iclforge::adm::AdmError`). It can also be an error in the references of the document (`iclforge::adm::BridgeError`), such as no `audioProgramme`, or a pack type that is not supported.

For the parser and the conversion, see [ADM / BW64 reading](../../library/adm.md) and [ADM → Atmos bridging](../../library/adm-bridge.md). For a small example program that does the same, see [`examples/encode_adm.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/encode_adm.cpp).

### IAB ingest — Dolby Atmos cinema/IMF masters (opt-in)

**This command operates only in a build with `-DICLFORGE_BUILD_ADM=ON`,** the same as `atmos-adm`. The reader, `iclforge::iab`, is on by default. The [IAB conversion](../../library/adm-bridge.md#bridging-iab) (`build_iab()`) is in the `iclforge::adm` module, and thus needs the option. In a build with the option, the usage text is:

```text
  forge atmos-iab     <in.iab|in.mxf> <out.ec3|out.ac4> [bitrate_kbps] (a real Dolby Atmos cinema/IMF master (SMPTE ST 2098-2 Immersive Audio Bitstream, a bare elementary .iab file or a real MXF Track File alike - IAB reader) straight to DD+ JOC E-AC-3 (default) or, with codec=ac4, to an AC-4 A-JOC or direct-coded object substream (coding=ajoc, the default, or coding=direct); every Bed channel/Object the file names becomes a dynamic object, driven by the file's own authored panning - no scene file needed. Only in builds with -DICLFORGE_BUILD_ADM=ON)
```

`atmos-iab` encodes an Immersive Audio Bitstream master (SMPTE ST 2098-2) to DD+ JOC E-AC-3. The input is an elementary `.iab` file or an MXF Track File, and the command finds the type from the first byte. [`iclforge::adm::build_iab`](../../library/adm-bridge.md#bridging-iab) finds the bed channels and the objects. It makes an `iclforge::objects::oba::ObjectPath` for each one from the panning in each frame of the file. `codec=ac4` and `coding=` are the same as for `atmos-adm`.

```bash
forge atmos-iab master.iab out.ec3 448
```

The command is the same for an MXF Track File:

```bash
forge atmos-iab master.mxf out.ec3 448
```

```bash
forge atmos-iab master.iab out.ac4 256 codec=ac4 coding=direct
```

`dialnorm=` is the same as for the other encode commands (see [Options & grammars](metadata-options.md)). The command refuses `dialnorm=auto`, for the same reason as `atmos-adm`.

If there is an error, the command prints the cause. The cause can be a bit stream or MXF error (`iclforge::iab::IabError`). It can also be an error in the conversion (`iclforge::adm::BridgeError`), such as a reserved `ChannelID` of Table 19, or missing audio essence.

For the parser and the conversion, see [IAB reading](../../library/iab.md) and [ADM → Atmos bridging](../../library/adm-bridge.md#bridging-iab). For a small example program that does the same, see [`examples/encode_iab.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/encode_iab.cpp).

### IMF packages

`imf-package` makes an Interoperable Master Package (IMP) around an Immersive Audio Bitstream (SMPTE ST 2098-2). It writes these files in the directory that you name:

- the IMF IAB Track File (SMPTE ST 2067-201). From an `.iab` file, the command writes this MXF file. It copies an MXF file with no change.
- the Composition Playlist (CPL), the Packing List (PKL) and `ASSETMAP.xml`.

```bash
forge imf-package feature.iab feature_imp "imf-title=My Feature" imf-language=en imf-kind=feature
```

**An IMF composition must have pictures,** and Forge does not write pictures. If you have a composition with pictures, give its CPL. The command then writes a new version of that composition with the IAB track:

```bash
forge imf-package feature.iab feature_atmos imf-base=original/CPL_original.xml
```

The new package has only the CPL and the IAB track. Send it together with the original package, because the pictures stay there. The IAB must have the same length as the pictures. Without `imf-base=`, the CPL has the IAB track only, and the command tells you this.

| Option | What it sets |
|---|---|
| `imf-title=` | The title of the composition. The default is the title in the MXF file, or the name of the file |
| `imf-base=` | The CPL of a composition with pictures |
| `imf-language=` | The spoken language, as a BCP 47 tag. You can repeat it |
| `imf-kind=` | The kind of the content, for example `feature`, `episode` or `trailer` |
| `imf-app=` | The URI of an IMF application that the composition conforms to. You can repeat it |
| `imf-issuer=` | Who issues the package. The default is `iclforge` |

`imf-language=`, `imf-kind=` and `imf-app=` do not go with `imf-base=`, because the original composition has its own values.

The command refuses these inputs:

- a directory that has an `ASSETMAP.xml`
- audio that ST 2067-201 does not permit, for example 16-bit or lossless (DLC) audio
- a file name with a space or other special characters. ST 429-9 permits only a-z, A-Z, 0-9, `-`, `_` and `.`.

This command needs a build with `-DICLFORGE_BUILD_IAB=ON`, which is the default. See [IAB: writing an IMF package](../../library/iab.md#writing-an-imf-package).

### Object-layer strip

`strip-objects` removes the JOC and OAMD object layer from a Dolby Digital Plus stream, and does not decode it. The result is a plain DD+ stream, and the audio of its bed has the same bits.

The bed can have any layout, and a frame can have any number of blocks. In a Blu-ray 7.1 stream, each access unit starts with an AC-3 frame. The command copies that frame, and removes the objects from the E-AC-3 frames after it.

```bash
forge strip-objects atmos.ec3 bed51.ec3
```

```text
stripped 63 of 63 frame(s) in atmos.ec3 -> bed51.ec3 (7032 bytes removed, 105864 left)
  3/2 + LFE at 48000 Hz, no object metadata remains
```

The bed of a JOC stream is the full mix, because it already contains each object. Thus a decoder without Atmos can play the stream, and the 5.1 version does not need a new encode. The command makes these changes:

- It removes the EMDF container from the skip fields of each block.
- It removes the `addbsi` marker of TS 103 420 §8.3.1.
- It calculates `frmsiz` and `crc2` again.

It copies each exponent and mantissa, and thus the decoded PCM is the same. See [Object-layer strip](../../library/decoding.md#object-layer-strip).

The command does not keep an empty container. An empty container would tell other tools that there are objects, for example through the Atmos extension of `dec3` or the HLS attribute `CHANNELS="<N>/JOC"`. If a stream has only the `addbsi` marker and no objects, the command removes the marker. If a stream has no object layer, the output is the same as the input. The command refuses an AC-3 stream, because AC-3 has no such layer.

The output is smaller than the input, because each frame has only the size of its content. Thus a stream with a constant rate does not keep a constant rate. The status line shows how many bytes the command removed.

`fmp4 … fallback-51` uses this function to write the 5.1 version that the HLS authoring rules of Apple need with an Atmos version.

### Decoding & inspection

| Command | What it does |
|---|---|
| `decode` | AC-3, E-AC-3, AC-4, TrueHD or MLP to WAV |
| `probe` | Shows what a stream *declares*, and does not render its audio. See [`probe`](#probe-what-the-stream-says-about-itself). |
| `levels` | Shows the peak and the RMS of each channel of a WAV file or a stream |
| `loudness` | Shows the BS.1770-4 gated loudness of a WAV file or a stream, and the `dialnorm` for that loudness |
| `qc` | Measures the loudness of a stream and compares it with the metadata of the stream and with a delivery specification |

The input of these commands can be an elementary stream, or a Matroska, MP4 or MPEG-TS container. The program finds the type from the content and not from the name. `demux` uses the same readers.

An AC-3, E-AC-3 or AC-4 elementary stream can start or stop in the middle of a frame, for example when a recording was cut. The commands that read an encoded stream use the complete frames, and show on stderr the number of bytes that they left out at each end.

**`decode`.** The stream selects the decoder. If an AC-3 or E-AC-3 stream has three channels or more, the WAV file has its speaker mask. Thus `encode` can read the file and use the same coding mode again. For AC-4, `decode` can read these layouts:

| Layout | Codec modes |
|---|---|
| Mono, stereo, 3.0, 5.X and 7.X | SIMPLE, ASPX and A-CPL |
| 7.0.4 and 7.1.4 | All the immersive modes, in [full or core decoding, to the layout of `speakers=`](#ac-4-immersive-speakers-and-decoding) |
| Objects (A-JOC or direct-coded) | The objects are rendered to speakers. The default is 7.1.4. |

If an AC-4 stream has more than one presentation, [`presentation=`, `language=` and `associated=`](#ac-4-presentations-presentation-language-associated) select one, and `decode` mixes its substreams.

For a stream with objects, `decode` shows the number of objects. It can also write them:

- `objects_dir` gets each decoded object as `object_NN.wav`.
- `adm_out` is a BW64 file with the Dolby Atmos Master ADM Profile. It needs `-DICLFORGE_BUILD_ADM=ON`. For E-AC-3, the file contains the LFE of the bed and each channel that JOC makes. For AC-4, it contains each bed object and dynamic object with its Annex F properties.

**`levels` and `loudness`.** For an AC-4 stream, they measure the presentation that the same options select, at the coded level. `loudness` measures the first programme of an AC-3 or E-AC-3 stream, and also shows the `dialnorm` in the stream. For AC-4, the `dialnorm` is in steps of 0.25 dB.

**`qc`.** The meter is a BS.1770-4 and EBU Tech 3342 meter. By default, it measures the bed of Table 5.8. `layout=rendered` measures the full programme, and `objects=<layout>` measures the objects on a layout (BS.1770-5 Annex 4). `qc` compares the result with the `dialnorm` and `compr` of the stream. With `preset=`, it also compares it with a delivery specification.

These rules apply to `qc` of AC-4:

- It measures the presentation at the coded level, without an output level or DRC. It compares the result with the `dialnorm` and the loudness values of the stream.
- It accepts `layout=`, but not `objects=`.
- It refuses a presentation that decodes at 96 or 192 kHz, because the K-weighting of the meter is for 44.1 and 48 kHz.

`report=<file>` also writes the measurement and the results to a file. Use `.json` for a script and `.html` for a person. For the two files, give the option two times. If a gate fails, `qc` writes the file too.

For TrueHD and MLP, see [`qc` of a TrueHD or MLP stream](#qc-of-a-truehd-or-mlp-stream).

```bash
forge decode out.ec3 out.wav
```

`decode` also accepts `-` for the input and the output:

```bash
forge decode - - < out.ac3 > out.wav
```

By default, `decode` uses the fast inverse transform (FFT). `mode=reference` or `fast-imdct=off` uses the direct calculation of the specification. For when to use each mode, see [Performance and reference modes](../../verification.md#performance-and-reference-modes). For the options, see [Options & grammars](metadata-options.md).

A stream can have more than one programme, for example a second language or an audio description. `decode`, `levels`, `qc`, `monitor`, `spatial`, `play`, `transcode` and `spdif` use one programme. `programme=<0..7>` selects it. Without the option, they use the first programme and show which others there are.

To make such a stream, use `programme2=` with `eac3-encode`. `decode` and `monitor` can also mix an associated service into the programme with `associated=`. See
[Options & grammars](metadata-options.md#programme-options-decode-qc-levels-programme).

```bash
forge decode out.ec3 commentary.wav programme=1
forge monitor broadcast.ec3 associated=audio-description   # the main with its description mixed in
```

For an Atmos stream, `objects_dir` also writes the audio of each object:

```bash
forge decode atmos.ec3 bed.wav objects/
```

A fourth argument writes an ADM BWF master. `objects_dir` can be empty. The positions come from the OAMD of the stream, and thus `forge atmos-adm` can encode `master.wav` again. This needs `-DICLFORGE_BUILD_ADM=ON`. In a build without it, `decode` refuses the argument for an E-AC-3 input before it starts (exit `2`), and names the option.

```bash
forge decode atmos.ec3 bed.wav "" master.wav
```

You can also export the objects of a bed programme, which is what channel-based-immersive content has. A 7.1.4 bed in a 5.1 downmix gives eleven channels. The LFE is not one of them, because §6.3.2.2 does not make it a JOC output. The status report shows the names of the channels (`bed [L R C LFE Ls Rs Lb Rb Tfl Tfr Tbl Tbr] + 0 dynamic objects`).

The ADM master can also contain a bed programme. Each bed channel is a `DirectSpeakers` channel with its Table 12 label and the position of that label. The LFE comes from the decoded bed. Some programmes have a channel without a label:

- a programme with ISF objects
- a second bed instance
- a Table 13 bed assignment
- an LFE2.

For these, `decode` gives a warning and does not write the master file. It writes the WAV file and the `objects_dir` files as usual.

The report also shows:

- an OAMD trim element, if there is one
- an `oa_element` with an id that the decoder does not know, and thus ignores
- the number of metadata update blocks in a frame, if there is more than one.

### The output stage: `channels=`, `downmix=`, `drcmode=`

By default, `decode` writes the coded channels at the coded level. This is correct for a verification tool, but not for a listener. `channels=` starts the output stage of §7.8:

```bash
forge decode surround.ac3 stereo.wav channels=2
forge decode surround.ac3 stereo.wav downmix=ltrt      # implies channels=2
forge decode surround.ac3 mono.wav   channels=1
```

| Option | Output |
|---|---|
| `channels=2` | The Lo/Ro fold of §7.8.1 |
| `downmix=ltrt` | The Lt/Rt fold of §7.8.2, compatible with Dolby Surround. It moves the phase of the surround sum by 90°, which adds 63 samples of delay. `ltrt-phase=off` changes only the sign, without the delay. |
| `channels=1` | The mono fold of §7.8 |
| `mix-lfe` | Also folds the LFE. §7.8 makes this optional, and by default the decoder does not use the LFE. |

The gains come from the stream: `cmixlev` and `surmixlev`, or the levels of `mixmdate`. The normalisation of §7.8.1 makes sure that the fold is not louder than the loudest coded sample.

#### Karaoke streams

A **karaoke** stream is an AC-3 or E-AC-3 stream with `bsmod` 7 and an `acmod` above 1/0 (Annex C, informative). L and R contain the music. M is a guide melody in the position of the centre. V1 and V2 are vocal channels in the positions of the surrounds:

| Mode | Channels |
|---|---|
| 3/0 | L M R |
| 2/1 | L R V1 |
| 3/1 | L M R V1 |
| 2/2 | L R V1 V2 |
| 3/2 | L M R V1 V2 |

**`karaoke`** (or `karaoke=on`, `karaoke=aware`) decodes the stream as a karaoke-aware decoder with three outputs. The output is L, C, R, and the LFE if there is one:

- M is in the centre, with a gain of 1.
- If there is one vocal, V1 goes to the centre.
- If there are two vocals, V1 goes to the left and V2 to the right.
- The level of the vocals is the surround level of the stream (`surmixlev`, §5.4.2.5), which the programme provider controls.
- The gains are divided by the sum of the loudest output, as in §7.8.1 (the 3/0 columns of Table C.2.2).

A 3/0 or 2/0 stream decodes as coded, because it already has this form. With `channels=2` or `channels=1`, `karaoke` changes nothing. Annex C says that the usual Lo/Ro downmix is its 2/0 reproduction. The command refuses `downmix=ltrt`, because Annex C has no Lt/Rt.

If a stream is not karaoke, it decodes as coded, and the report tells you. With an AC-4 stream, `decode` gives a warning and ignores the option.

**E-AC-3.** An E-AC-3 stream has the same signalling (`bsmod` in `infomdate`, Table E1.2), but A/52 does not specify how to reproduce it. The decoder of Dolby applies Annex C to it, and this decoder does the same. The programme must be **one independent substream** with no object layer. The levels are different from AC-3:

- The level of the vocals is `lorosurmixlev` of `mixmdate`.
- The level of the melody in the 2/0 form is `lorocmixlev`.
- If the stream has no `mixmdate`, the two levels are −3 dB, the same as in the decoder of Dolby.

If the programme has a dependent substream or an object layer, it decodes as coded, and the report gives the reason.

`eac3-encode` with `bsmod=7` above 1/0 always writes the `mixmdate` group, also without `mixmeta`. Its levels come from `cmixlev=` and `surmixlev=`. The defaults are −4.5 and −6 dB, the same as for an AC-3 karaoke stream. Thus a player gets the level that the author set.

With mono, `bsmod=7` is a voice-over (Table 5.7). With `1+1`, Annex A and Annex G do not permit it. The two encoders write it as you ask, and give a warning.

Other players can be different. A player that uses FFmpeg marks the stream as karaoke and plays the vocals from the surround channels.

**`karaoke=none|v1|v2|v1+v2`** decodes the stream as a karaoke-*capable* decoder (C.2.3.2, Table C.2.3). The listener selects the vocals, and `surmixlev` has no effect:

| Value | Default layout (L, C, R) | `channels=2` |
|---|---|---|
| `none` | M in the centre | M at `cmixlev` |
| `v1` or `v2` | M and that vocal in the centre | M, and the vocal at 0.7 in the two channels |
| `v1+v2` | V1 in the left and V2 in the right, with a gain of 1 | M, V1 in the left and V2 in the right, with a gain of 1 |

`channels=1` is the sum of the two channels. If the gains of an output have a sum above 1, all the gains decrease together. `karaoke=off` is the default.

```bash
forge decode sing-along.ac3 karaoke.wav karaoke       # L C R: melody centre, vocals at surmixlev
forge decode sing-along.ac3 stereo.wav channels=2     # the 2/0 reproduction, Lo/Ro
forge decode sing-along.ac3 backing.wav karaoke=none  # L C R with the vocals muted
forge decode sing-along.ac3 duet.wav karaoke=v1+v2    # V1 left, V2 right, melody centre
forge decode sing-along.ac3 lead.wav channels=2 karaoke=v1   # stereo with V1 in the middle
```

`karaoke-melody=<dB>`, `karaoke-v1=<dB>` and `karaoke-v2=<dB>` change the level of each part. Annex C.2.3 calls this "additional flexibility". 0 dB is the value of Table C.2.3. The maximum is 12 dB, and `-24` or `off` makes the part silent. The sliders of Hearth and the `karaoke_*_db` keys of its protocol have the same range and defaults.

If one part becomes much louder, the other parts become quieter, because the sum of the gains cannot be above 1 (§7.8.1). These options need `karaoke=none`, `v1`, `v2` or `v1+v2`. The command refuses them without it, and also refuses a value out of the range.

```bash
forge decode sing-along.ac3 sing.wav karaoke=none karaoke-melody=-6     # the guide melody 6 dB down
forge decode sing-along.ac3 lead.wav karaoke=v1 karaoke-v1=-12          # V1 a quarter as loud
forge decode sing-along.ac3 duet.wav karaoke=v1+v2 karaoke-v2=off       # V1 only, on the left
```

The other commands use `karaoke` as follows:

- `monitor` plays the same reproduction. For example, `forge monitor sing-along.ac3 karaoke=none` plays L, C, R and the LFE without the vocals. If the output has only two channels, it plays the 2/0 reproduction. The report shows which one it plays. `monitor` also refuses `downmix=ltrt`.
- `play` applies it only when it decodes to PCM. If it sends the coded stream, the receiver makes the reproduction. `play` then tells you on stderr that it does not apply `karaoke`. `spdif` does the same.
- `spatial` plays the objects of a stream, which has no karaoke bed, and tells you.

#### `downmix=auto`

With `downmix=auto`, the stream selects the stereo fold (A/52 §D3.1.1). The preference is the `dmixmod` of the stream (Table D2.2), from `xbsi1` in AC-3 or from `mixmdate` in E-AC-3. The decoder reads it one time, from the first `dmixmod` of the independent substream, and prints the selection:

```bash
forge decode surround.ec3 stereo.wav downmix=auto
```

```text
  downmix=auto: dmixmod 3 (reserved) -> Lo/Ro stereo (§D3.1.1)
```

If the stream prefers Lt/Rt, the output is Lt/Rt. In all other conditions, it is Lo/Ro:

- a preference for Lo/Ro
- no preference (`00`, or no `dmixmod`)
- the reserved code `11`.

A/52:2018 Table D2.2 and ETSI TS 102 366 V1.4.1 Table D.1.1 reserve the code `11`. §D2.3.1.2 permits a decoder to read it as "not indicated". A subsequent `downmix=`, `channels=1` or `channels=as-coded` on the same command line replaces `auto`.

#### `drcmode=` for AC-3 and E-AC-3

`drcmode=` selects one of the two modes of §7.7. Each mode sets the normalisation of the dialnorm, and selects `dynrng` or `compr`. `drc=` and `heavy` are the separate options.

```bash
forge decode programme.ec3 out.wav channels=2 drcmode=line   # §7.7.1
forge decode programme.ec3 out.wav channels=2 drcmode=rf     # §7.7.2, overload-protected
```

- `drcmode=line` puts the dialogue at −31 dBFS.
- `drcmode=rf` applies each `compr` word and adds 11 dB, which puts the dialogue at −20 dBFS. A syncframe without a `compr` word plays at the level of line mode. The RF mode of the Dolby Reference Player does the same (see [RF mode's level](../../library/decoding.md#rf-modes-level)).

#### The output stage of AC-4

AC-4 has a different model (ETSI TS 103 190-1 clauses 5.7.8 and 5.7.9). The system gives an output level, and the decoder moves the dialnorm of the stream to it. The gain is 2^((output level − dialnorm) / 6). The decoder then compresses with one of the DRC decoder modes of the stream.

`output-level=<dBFS>` sets the level. Without it, `decode` writes the coded level. With it, `drcmode=` selects the DRC mode:

| `drcmode=` | Mode |
|---|---|
| `default` | The mode of Table 161 for the level. Home theatre is −31 to −27 dBFS, flat panel TV is −26 to −17, and portable speakers is −16 to 0. |
| `home-theatre`, `flat-panel-tv`, `portable-speakers`, `portable-headphones` | That mode |
| `off` | The level only, without compression |

```bash
forge decode stream.ac4 out.wav output-level=-31                  # home theatre
forge decode stream.ac4 out.wav output-level=-14 drcmode=portable-headphones
forge decode stream.ac4 out.wav output-level=-24 drcmode=off      # the level, no compression
```

`headphones` tells the decoder that the listener uses headphones. At a portable output level, `drcmode=default` then selects portable headphones. A presentation that was rendered for headphones before the encode gets priority.

`dialogue-enhancement=<dB>` raises the dialogue if the stream has dialogue enhancement parameters (clause 5.7.8). The range is 0 (the default, no change) to 12 dB. The stream sets a maximum of 3, 6, 9 or 12 dB.

`channels=` and `downmix=` fold AC-4 with the matrices of clause 6.2.17 and the gains of the stream:

- `downmix=loro`, `ltrt` and `mono` select that fold.
- `downmix=auto`, or `channels=2` alone, uses the `preferred_dmx_method` of the stream, or Lo/Ro if there is none.
- Lt/Rt uses its Pro Logic II form if the stream prefers it. There is no 90-degree phase change.
- The LFE goes into the fold at the `lfe_mixgain` of the stream. `mix-lfe=off` removes it.
- `channels=5.1` folds the last pair of a 7.X stream into its 5.X channels (Table 219). It does not change other streams.

```bash
forge decode stream.ac4 out.wav channels=2 mix-lfe=off   # Lo/Ro or Lt/Rt without the LFE
forge decode stream_71.ac4 out.wav channels=5.1
```

`monitor` has the same options. It also folds automatically if the output device has fewer channels than the programme. Without this, the mixer of the platform would fold the audio, without the levels of the stream and without the normalisation of §7.8.1. If you give `channels=` or `downmix=`, `monitor` uses your value. If the backend does not show the number of channels of the device, `monitor` does not fold.

### AC-4 presentations: `presentation=`, `language=`, `associated=`

An AC-4 stream can have more than one presentation of its substreams (ETSI TS 103 190-2 clause 4.8). For example, one presentation has the music and effects with dialogue in one language, and a different one has audio description. `decode`, `monitor`, `play`, `qc`, `levels`, `loudness` and `transcode` select one presentation with the same options:

| Option | Selection |
|---|---|
| `presentation=<n>` | The position in the table of contents |
| `presentation-id=<id>` | The `presentation_id`, which stays the same when the table of contents changes |
| `language=<BCP 47 tag>` | The language that the listener wants |
| `associated=<service>` | The associated audio that the listener wants |

With `language=` and `associated=`, the decoder selects the nearest presentation. The language has priority over the associated audio. Without these options, it selects the first presentation that has no associated audio. It does not select these presentations:

- a presentation that it cannot decode
- a presentation that the stream disables
- a presentation above the compatibility level of the decoder (`md_compat`).

The status output shows the selected presentation:

```bash
forge decode broadcast.ac4 out.wav language=de
forge decode broadcast.ac4 out.wav associated=audio-description
forge decode broadcast.ac4 out.wav presentation-id=3
```

`associated=` accepts `visually-impaired`, `hearing-impaired` and `commentary` from ETSI TS 103 190-1 Table 91. From Table 92, it accepts `audio-description`, `audio-description-subtitles`, `spoken-subtitles` and `emergency-information`.

`md-compat=<0..7>` sets the compatibility level of the decoder. The default is 7. With `md-compat=3`, the selection is the same as in a receiver with the minimum level of DVB and ATSC (ETSI TS 103 190-2 Table 55).

The decoder mixes the substreams of a presentation as ETSI TS 103 190-1 clause 6.2.16 specifies, with the gains and pans of the stream. You can change two levels:

- `dialogue-gain=<dB>` is the level of the dialogue against the music and effects. The maximum comes from the stream, and is not more than 12 dB. It is 0 dB if the stream gives no maximum.
- `associated-gain=<dB>` is the level of the associated audio, 0 dB or less. It has no effect if the audio was mixed before the encode.

```bash
forge decode broadcast.ac4 out.wav language=en dialogue-gain=6
forge decode broadcast.ac4 out.wav associated=audio-description associated-gain=-6
```

### AC-4 immersive: `speakers=` and `decoding=`

An AC-4 stream in 7.0.4 or 7.1.4 has an immersive channel element, which also tells you which channels the source had. For example, the 5.1.4 streams of DEE are 7.1.4 streams with silent back channels. `decode` writes the layout of the source, which is 5.1.4 for those streams.

`speakers=` renders the element to a different layout: `5.1`, `5.1.2`, `5.1.4`, `7.1`, `7.1.2` or `7.1.4`. The LFE is there if the stream has one. The renderer is the channel renderer of ETSI TS 103 190-2 clause 5.10.2. It uses the custom downmix gains of the stream and its loudness correction for that layout.

`channels=2`, `channels=1` and `downmix=` first render to 5.1, and then do the stereo fold. They have priority over `speakers=`.

```bash
forge decode film_514.ac4 out.wav                     # 5.1.4, the source's layout
forge decode film_514.ac4 out.wav speakers=5.1        # the heights into the fronts and sides
forge decode film_514.ac4 out.wav speakers=7.1.4      # the silent backs as well
```

`decoding=core` decodes the 5.1.2 core of the element, as a low-complexity decoder does (clause 4.7). The back channels are in the sides, and each top pair is one top channel. The work for A-CPL and A-JCC is smaller. Core decoding can render only to 5.1.2 and 5.1. Thus a `speakers=` layout with top channels gives 5.1.2, and one without them gives 5.1. For the other channel elements, the two modes are the same.

### AC-4 objects

A presentation with A-JOC or direct-coded objects decodes to objects. Each object has a position and a gain from its metadata. `decode` renders the objects to speakers with the same layout renderer that Hearth uses for E-AC-3 objects. The layout comes from `speakers=`, `channels=` or `downmix=`, and the default is 7.1.4. For an A-JOC substream, `decoding=core` uses the downmix signals as the objects. The decoder renders an intermediate spatial format itself (ETSI TS 103 190-2 clause 5.10.3), to the same layouts.

```bash
forge decode ajoc.ac4 out.wav                   # 7.1.4
forge decode ajoc.ac4 out.wav speakers=5.1      # 5.1
forge decode ajoc.ac4 out.wav channels=2        # two channels
forge decode ajoc.ac4 out.wav decoding=core     # the downmix's signals as the objects
```

`decode` can also write the objects of an AC-4 stream, in addition to the rendered file:

- `objects_dir` gets the decoded PCM of each object as `object_NN.wav`.
- `adm_out` is an ADM BWF master with the Annex F properties of each object. The bed and LFE objects are on their speakers, and the dynamic objects have their movements. This needs `-DICLFORGE_BUILD_ADM=ON`.

The status output shows the number of objects. If the presentation has no objects, there is no `object_NN.wav`, and `adm_out` gives a warning.

Some options are for one codec family only:

| Stream | `decode` names these in a warning and ignores them | `decode` refuses these |
|---|---|---|
| AC-4 | `drc=`, `heavy`, `ltrt-phase=`, `fast-imdct`, `mode=`, `programme=`, `bed-only`, `joc-domain=` | `bap-census=`, `verify-objects`, `gate-objects` |
| AC-3 and E-AC-3 | `output-level=`, `dialogue-enhancement=`, `presentation=`, `presentation-id=`, `language=`, `dialogue-gain=`, `headphones`, `md-compat=` and the AC-4 names of `drcmode=` | `channels=5.1`, `syntax-trace=` |

`associated=` and `associated-gain=` are for the two. With AC-4, they select a presentation and its mix. With E-AC-3, they [mix a second programme into the first](metadata-options.md#programme-options-decode-qc-levels-programme).

```text
warning: stream.ac4 is AC-4: heavy is AC-3's and E-AC-3's, and ignored
```

### TrueHD and MLP

These commands read a TrueHD or MLP elementary stream (`.thd`, `.mlp`), from a file or from `-`. They find it from the major sync after the header of the first access unit. For the library, see [TrueHD and MLP](../../library/truehd.md).

| Command | Function for TrueHD and MLP |
|---|---|
| [`decode`](#decode-levels-and-loudness) | Writes a 24-bit PCM WAV file |
| [`levels`](#decode-levels-and-loudness), [`loudness`](#decode-levels-and-loudness) | Measure the 24-bit samples |
| [`probe`](#probe-of-a-truehd-or-mlp-stream) | Describes the stream |
| [`qc`](#qc-of-a-truehd-or-mlp-stream) | Does the integrity and loudness checks |
| [`mkv`, `mp4`, `ts`, `spdif`, `unspdif`, `demux`, `remux`](#containers-cut-cat-and-record) | Put the stream into a container, or remove it from one |
| [`cut`, `cat`](#containers-cut-cat-and-record) | Cut or join streams at access units |
| [`record`](#containers-cut-cat-and-record), [`live`](#live) | Record a lossless stream, with `codec=truehd` |
| [`monitor`](#playback-and-transcode) | Plays the decoded stream |
| [`transcode`](#playback-and-transcode) | Writes AC-3, E-AC-3 or AC-4 |
| [`truehd-encode`](#truehd-encode) | Encodes PCM |
| [`truehd-atmos`](#truehd-atmos) | Encodes objects (provisional) |
| [`metadata`, `normalize`](#metadata-and-normalize-of-truehd) | Change the channel meaning fields |

`fmp4` and `play` do not read it, and tell you so (exit status 1).

Many parts of the TrueHD support are **provisional**, because no other tool can show that they are correct. [`libs/truehd/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md) lists the open questions with their numbers. The numbers on this page refer to that file.

#### `decode`, `levels` and `loudness`

`decode` writes the channels in the WAV order, and the file has a channel mask that names the speakers. For 7.1, this order is L R C LFE Lrs Rrs Ls Rs: the back pair comes before the side pair. In the stream, the side pair comes first. If a WAV mask has no bit for one of the speakers (for example Lw), the channels stay in the order of the stream and the file has no mask. The status line shows the names of the channels in the order of the file.

| Option | Function |
|---|---|
| `truehd-presentation=` | The substreams to read: `best` (the default, substreams 0 to 2), `2ch`, `6ch`, `8ch` or `all` |
| `truehd-check=strict` | The default. The decode stops with exit status 2 at the first failed check (check nibble, CRC, parity or lossless check). It also stops at a byte that the reader does not know. |
| `truehd-check=lenient` | The decode counts the failed checks and continues. The status lines show the count. |
| `truehd-reading=` | For `decode` only, to compare the two possible readings of an open point (question 101): `seed-shr7-32`, `zero-histories`, `shift-by-position` or `fold-by-position`. With this option, a stream that depends on the reading gives different samples or fails its lossless check. |
| `channels=2` | For `decode` only. It writes the 2 channel presentation of the stream, the same as `truehd-presentation=2ch`. The decoder does not make a fold. |
| `channels=as-coded` | For `decode` only. This is the default. |

`loudness` shows the integrated loudness and the true peak, with the weights of BS.1770-5 Annex 3 for the speakers of the stream. For TrueHD, it also shows the dialnorm for that loudness (ATSC A/85 section 8) and the dialnorm that the stream has for that presentation.

#### `probe` of a TrueHD or MLP stream

`probe` describes the stream from its headers, and prints metadata only. With `json=1`, the same data is in a `truehd` member. The exit status is 1 if the header, the directory, the parity or the CRC of an access unit fails. The report contains:

| Data | JSON member |
|---|---|
| The duration, the average bit rate, and the rate of the largest access unit against the declared peak rate | `rate_model` |
| The number of access units that start before the previous unit is complete. This is from their own `input_timing` (TH spec section 18, entry 99). | `rate_model` |
| The presentations, with their speakers | `presentations` |
| The word length. MLP sends two values. A TrueHD decode gives 24-bit words, and the stream does not show the bit depth of the source. | |
| The number of access units between one major sync and the next | `restart_spacing` |
| The channel meaning (see below) | `channel_meaning` |
| The evolution frames (see below) | `evolution` |

**Channel meaning.** For a TrueHD stream, `probe` shows the fields of TH spec section 14.1. For MLP, `channel_meaning` is `null`, because the specification does not describe those bytes. There is one line for each presentation (2, 6 and 8 channels), and one line for the two DRC start-up gains. In JSON, the object has these members:

- `provisional`, `question`, `distinct_in_stream`, `heavy_drc_start_up_gain` and `drc_start_up_gain`
- `presentations`, with the keys `2ch`, `6ch` and `8ch`. Each has `in_stream`, `control_enabled`, `dialogue_norm`, `dialogue_norm_dbfs`, `mix_level` and `source_format`. `2ch` has no `source_format`.

The values are from the first major sync. If the other major syncs have different values, `distinct_in_stream` and a `note` line show it. The values are provisional until we have the DEE set, because the streams of FFmpeg contain zeros. `probe` shows the numbers as they are in the stream. The only unit is −n dBFS for a dialogue norm (questions 51 to 55).

**Evolution frames.** If access units carry extra data, the report has an `evolution` line. It shows:

- how many units have the data, and how many pass the check nibble, the framing and the parity
- how many are an evolution frame in each of the two readings of TH spec v3.6 section 15.4, and how many of those are clean. A clean frame has a payload, and only zero bits after the protection field.
- the payload ids. For id 11, the object audio metadata, also the number of objects, bed channels, dynamic objects and update blocks.
- the number of units between the frames
- the first four bytes of the first frame.

`probe` does not verify the protection bytes or a signature, and the report tells you. This reading is provisional, because no stream in this project has an evolution frame ("Atmos, spec v3.6", question 22). Use this report to examine a real Atmos track.

`detail=` adds more data. The values in this table are only for TrueHD and MLP, and `probe` refuses them for other streams (exit status 1):

| `detail=` | What it adds |
|---|---|
| `checks` | Decodes the stream and does the lossless check of each restart interval. The result is `lossless`, with the end of the stream in `lossless.terminators`. The exit status is 1 if an interval fails. |
| `evolution` | A list of the first evolution frames, and groups of all the frames with the same structure. For a payload that is not object audio metadata, it shows the field ids, types and lengths of the Thrift Binary structure, but no values. |
| `structure` | The different major syncs, the restart headers of each substream, and the result of a lenient decode. The result shows the lossless checks, the failed units, the matrices that bypass LSBs, and the data after the last block of each substream. |
| `format` | `evolution` and `structure` together |
| `matrix` | Each block header that sends matrices or `output_shift`, for all the substreams |
| `rate` | The arrival model for each restart interval |

`evolution` and `structure` do not print audio data, payload bytes, digests, certificates, signatures or protection bytes. Section H of "Atmos, spec v3.6" in the errata file shows which field answers which question.

`detail=matrix` first prints a `matrix` line with the number of headers, and one line for each substream with its counts. It then prints these lines for each header:

| Line | Content |
|---|---|
| Header | Its position: `unit`, `sub`, `block` in the segment, `sample` in the unit, and if there is a restart header |
| `output_shift` | The shift of each matrix channel, with the output channel from `ch_assign` (`m3->out5:-1`) |
| `matrix_set` | The matrix channels and the number of matrices. For object audio matrices, also if there are an extension, coefficients and deltas. |
| `matrix` | `out`, `frac_bits`, `f_shift`, `lsb_bypass`, `noise_shift`, `field_2b`, `field_m4`, `ext_width` and `ext_field2`. Then the coefficients as sent (`m<channel>:raw`, with `n0` and `n1` for the noise channels), and the change of each coefficient in each unit. |

The real value of a coefficient is the raw value divided by 2 to the power of `scale` (shown as `2^-N`). With `json=1`, a `matrix` member has the same data.

`detail=rate` uses the arrival model of TH spec §3.4 and §18. It prints one summary line, and then these values for each restart interval:

- the bit rate, and the rate of the largest access unit
- the smallest margin before a unit arrives more than 75 ms after its slot, in milliseconds. A negative value is late.
- the number of late units.

The model uses the declared rate of the first major sync, or `truehd-bitrate=KBPS`. With `json=1`, a `rate` member has the same data in bits per second and microseconds. The calculation uses integers, and thus the output is always the same. The model is provisional (entry 71).

#### Containers, `cut`, `cat` and `record`

| Command | Output for TrueHD and MLP |
|---|---|
| `mkv` | `A_TRUEHD` |
| `mp4` | An `mlpa` entry with its `dmlp` box, and an edit list that removes the padding samples of the last unit |
| `ts` | A Blu-ray transport stream (`stream_type` `0x83`, `HDMV` registration). The third argument is `bluray` or nothing. `dvb` and `atsc` are usage errors. |
| `remux` to `.ts` | The Blu-ray profile, if you do not give a profile |
| `spdif` | MAT 1.0 bursts of 61,440 bytes (IEC 61937 data type 22). For a `.wav` output, the file is PCM16 with eight channels, at four times 48 or 44.1 kHz. For other names, it is raw bursts, the same as the `spdif` muxer of FFmpeg. |
| `unspdif` | Reads the two forms of `spdif` |

These container formats agree with FFmpeg, which is the only tool that we compared them with. There is no recorded test with a receiver or a disc player ([`libs/containers/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/containers/ERRATA.md)).

If a file has more than one audio track, the commands that read TrueHD use the first TrueHD track. `transcode`, `qc`, `fmp4`, `monitor` and `play` use the first track of a different codec. Thus they read the AC-3 or E-AC-3 track of a Blu-ray remux. If a file has only TrueHD, `transcode`, `qc`, `monitor` and `play` read it, and `fmp4` refuses it.

`cut` and `cat` move full access units and do not change a byte. They read only elementary `.thd` and `.mlp` streams, and thus you must use `demux` first for a container. They have no options.

- `cut in.thd out.thd [start] [duration]` starts at the first access unit with a major sync at or after the start time. By default, one unit in 128 has a major sync. The command shows the time that it used. It ends at the end of the unit that contains the end time.
- `cat` joins streams with the same stream type, rate, substreams, channels and channel assignment. It refuses a stream that is different, and shows the difference. It also refuses a stream that does not start with a major sync.
- The two commands refuse a damaged stream. Use `forge probe` first to examine it.

In FFmpeg, the strict decode of a cut gives the same samples as that part of the full decode. For joined streams, it gives the two decodes in sequence. The strict decode of `forge` stops at a join, and `truehd-check=lenient` continues (question 20 and entry 80).

`record <out.thd> <seconds> <bitrate> <device> codec=truehd` records a lossless stream from a device. It accepts one to eight channels at 44.1, 48, 88.2, 96, 176.4 or 192 kHz. The program keeps the PCM in memory, and encodes it at the end of the take. The output is always a bare `.thd` stream. For a take that goes to the disk as it runs, or into a container, use [`live codec=truehd`](metadata-options.md#truehd-in-a-live-session).

#### Playback and transcode

`monitor` plays the presentation of `truehd-presentation=`. Without the option, it plays the largest one that the output has channels for. Thus a stereo output gets the 2 channel presentation of the stream. `best` plays the largest on each output. `monitor` asks the output for the number of channels and the sample rate of the stream. If a shared-mode device does not accept eight channels or 192 kHz, `monitor` tells you (exit status 4).

`play` sends a TrueHD stream as MAT bursts to an output that opens the link with eight channels. On a different output, it plays the decode. If that output accepts AC-3 and its PCM is stereo, `play` makes AC-3 from the decode ([Following the sink](#following-the-sink)). There is no recorded run of `play` that sends TrueHD to a receiver.

`transcode` reads a bare TrueHD or MLP stream, or a file with TrueHD only. It decodes the presentation of `truehd-presentation=` and writes AC-3, E-AC-3 or AC-4. The layout, the bit rate and the metadata have the same meaning as for `encode` with a WAV file. The dialogue norm of the presentation becomes the dialnorm:

- The 6 and 8 channel fields do not change.
- The 2 channel field decreases by 6.
- If the field is 0, as in the streams of FFmpeg, the encoder uses its default.
- `dialnorm=` or `dialnorm=auto` replaces the value.

`transcode` cannot write AC-4 with eight channels. For an 8 channel presentation, it uses the 6 channel presentation of the stream. No command transcodes to TrueHD. `fmp4` does not read TrueHD, and tells you so (exit status 1).

#### `truehd-encode`

`truehd-encode <in.wav> <out.thd|out.mlp|out.mkv|out.mp4|out.ts|out.m2ts>` encodes PCM with no loss. A TrueHD decoder gives back the same samples, bit for bit. The tests compare them with the strict decode of FFmpeg and with `forge decode`.

The channel mask of the WAV file gives the speakers:

- FL FR FC LFE SL SR becomes L R C LFE Ls Rs.
- A back pair becomes the surround pair. If the file also has side speakers, the back pair becomes Lrs Rrs.
- The encoder refuses a speaker that TrueHD does not have.
- A file without a mask must have the TrueHD order: L R C LFE Ls Rs Lrs Rrs.

The encoder reads the input as 24-bit integers. Files with 16 and 24 bits are exact, and a file with more bits is rounded. For a 16-bit source, the low bits are zero, and the encoder sends them as an output shift. The status line shows the access units, the restart intervals, the bytes, the percentage of the PCM and the substreams.

An `.mlp` output is an MLP stream, the format of DVD-Audio:

- It has 1 to 6 channels, in one substream. `truehd-encode` does not put MLP in a container.
- The stream declares its word length. The encoder uses 16 or 20 bits if the low bits of all the samples are zero, and 24 bits if not.
- The default of `truehd-peak-rate=` is 9600, the same as the streams of FFmpeg. If the source needs more, increase it.
- The encoder refuses `truehd-downmix=standard`, `truehd-stereo-mode=` and the options of the channel meaning, because an MLP stream has no field for them.

`truehd-encode` has these options. `truehd-atmos` also has them, except the options for more than one source:

| Option | What it sets |
|---|---|
| `truehd-downmix=none\|standard` | `none` (the default) puts the first two channels into substream 0 with no change, the same as FFmpeg. `standard` makes the 2 and 6 channel presentations downmixes. The later substreams undo them exactly. Thus `truehd-presentation=2ch` is then a stereo mix. |
| `truehd-downmix-gains=C,S,LFE,R` | The four gains of the downmix, 0 to −60 dB or `off`: C into L and R, then Ls and Rs, then LFE, then Lrs and Rrs into the surrounds. The default is `-3,-3,off,-3`. |
| `truehd-restart=N` | The access units between restart headers: 1, or 8 to 4096. The default is 128 (107 ms at 48 kHz). A longer interval makes a smaller file, and a shorter one makes a seek faster. |
| `truehd-fir-order=N` | The largest prediction order, 0 to 8 |
| `truehd-matrix=on\|off` | If the encoder uses a primitive matrix to decorrelate channel pairs |
| `truehd-stereo-mode=stereo\|ltrt\|headphone` | The 2 channel mode that the stream declares |
| `truehd-peak-rate=KBPS` | The declared maximum rate. The default is 18000, the Blu-ray value, and 9600 for MLP. The minimum is 1000. |
| `truehd-rate-check=strict\|lenient` | `strict` refuses a stream that is above that rate or the 75 ms of TH spec §18 (exit 1). `lenient` writes the stream and shows the count. |
| `truehd-bitrate=KBPS` | A limit for the bit rate in each 75 ms, 1000 to 100000. The default is the declared peak rate. |
| `truehd-major-sync=N` | The access units between major syncs. 0 (the default) puts one at each restart header. Other values must be a multiple of `truehd-restart=`. A restart header between two major syncs has no major sync. |
| `truehd-core=<in.ac3>\|<kbit/s>` | An AC-3 core for an `.m2ts` output ([Blu-ray files](#blu-ray-files)) |
| `verify` | Decodes each access unit after the encode and compares it with the input |
| `truehd-dialnorm-2ch=`, `-6ch=`, `-8ch=` | The dialogue norm of each presentation (TH spec section 12.5): 0 to 63 for 2 channels, and 0 to 31 for the others |
| `truehd-mix-level-2ch=`, `-6ch=`, `-8ch=` | The mix level of each presentation, 0 to 63. The specification gives no unit. |
| `truehd-source-format-6ch=`, `-8ch=` | The source format of the 6 channel (0 to 31) and 8 channel (0 to 63) presentation. The 2 channel one has none. |
| `truehd-control-2ch=`, `-6ch=`, `-8ch=` | `on` or `off`: the control-enabled bit of the presentation |
| `truehd-heavy-drc-start-up-gain=` | A DRC start-up gain, −32 to 31 (TH spec section 12.3) |
| `truehd-drc-start-up-gain=` | A DRC start-up gain, −64 to 63 |
| `src=`, `map=`, `offset=` | More than one source (see below) |

These options are for `truehd-atmos` only:

| Option | What it sets |
|---|---|
| `truehd-rate-mode=strict\|shape`, `truehd-shape-bits=N` | `strict` (the default) refuses a stream that does not fit. In the restart intervals that do not fit, `shape` removes low bits from the object channels of substream 3. The maximum is N bits (0 to 16, default 8). The encode of the objects is then not lossless in those intervals. The 7.1 bed does not change. Provisional. |
| `truehd-evo-frames=all\|every:N\|first\|none` | Which metadata frames (one in each 1536 samples) become an evolution frame. The default is `all`. |
| `sign-objects`, `signing-key=PATH` | Signs each evolution frame with your key (`signing-key=` or `ICLFORGE_SIGNING_KEY[_FILE]`). Without a key, the stream has no signature. |

The stream carries no tag for each frame unless you sign it. A licensed decoder that does a check of the frames shows "Consecutive Evo frames fail security check" when two frames in sequence fail. The signature of `sign-objects` is a scheme of this project and not a Dolby tag, and thus a licensed decoder can also refuse it. The stream always has its Atmos flag when it has object channels (TH spec §4.1.1).

**More than one source.** `src=`, `map=` and `offset=` have the same grammar as for the other encoders, with the channel names of TrueHD. An entry is `<source>.<channel>:<place>`. Source 0 is the positional input. The first channel is 0. The places are `L R C LFE Ls Rs Lvh Rvh Lc Rc Lrs Rrs Cs Ts Lsd Rsd Lw Rw Cvh LFE2`, in capital or small letters.

For example, `map=0.0:L,0.1:R,1.0:C,2.0:LFE,2.1:Ls,2.2:Rs` makes 5.1 from three files. These rules apply:

- The places must make one channel assignment (TH spec section 13.1). The pairs are L R, Ls Rs, Lvh Rvh, Lc Rc, Lrs Rrs, Lsd Rsd and Lw Rw. The single channels are C, LFE, Cs, Ts, Cvh and LFE2.
- The channels of the stream are in the order of the assignment, not of the map.
- If the places do not make an assignment, the encoder refuses them and shows the nearest sets. For `map=0.0:L,0.1:R,0.2:C,0.3:LFE,0.4:Ls`, it shows "Ls needs Rs. The nearest sets are L R C LFE Ls Rs or L R C LFE".
- With one WAV file, `map=` replaces the channel mask.
- `offset=<source>:<seconds>` puts silence before that source. Without `map=`, it applies to the one file.
- A source that is shorter than the longest one is silent after its end.

The encoder refuses these and writes no file (exit 1):

- a place that you give two times
- a source or a channel that is not there
- a source with no channel in the map
- sources with different sample rates
- `src=` without `map=`
- an `offset=` for a source that is not there.

In a project file, `assignments` and the `offsetSeconds` of the sources become these options.

**The channel meaning options are provisional.** TH spec section 14.1 puts these fields into the major sync, which occurs again at each restart, and the encoder writes them into each one. It refuses a value that is too large for its field. A field that you do not give is 0. FFmpeg writes zeros, and thus no tool outside this library reads the fields.

The specification does not give all the meanings. It gives a unit only for the 6 and 8 channel dialogue norms (n is −n dBFS). There is no unit for the mix level, no table for the source format, and no function for the control-enabled bit. It does not tell when each presentation applies. `forge` writes and shows the numbers with no conversion (questions 51 to 55). No decoder in this project applies them.

#### `truehd-atmos`

TrueHD Atmos is provisional (entries 60 to 64).

**To write it,** use `truehd-atmos <objects.wav> <out> [paths.txt]`. The input can also be an ADM or IAB master:

- The first channel of the WAV file is the LFE. With `truehd-objects-lfe=off`, each channel is an object.
- `paths.txt` is the scene file of `atmos-path`, for the objects after the LFE. An object that is not in the file has a default position. A master has its own movements and does not use a scene file.
- `truehd-bed=<7.1 WAV>` gives the bed, with the length and the rate of the objects. The channel mask of the file gives the speakers. A file without a mask must have the order L R C LFE Ls Rs Lrs Rrs. Without it, the renderer puts the objects on 7.1, with the metadata of the stream. Thus a decoder that plays the bed and a decoder that renders the objects play the same programme.
- The metadata is one evolution frame in each 1536 samples. The status line shows this, and tells you that the stream is provisional and not signed.

**To decode it,** use `decode ... truehd-presentation=all`. It writes the 12 to 16 channels of substream 3 in the order of the stream, with no channel mask. These arguments add more output:

| Argument | Output |
|---|---|
| `objects_dir` | Each channel as `object_NN.wav` |
| `adm_out` | An ADM master. The beds are DirectSpeakers, and the dynamic objects have the positions from the evolution frames. Channel i is object i. If the programme has only dynamic objects and an LFE, the LFE is first. This needs `-DICLFORGE_BUILD_ADM=ON`. With a different presentation, it contains only the bed. |
| `truehd-render=<layout>` | The speaker feeds for a layout, and not the channels. The layout is a name such as `7.1` or `7.1.4`, or a list such as `L,R,C,LFE,Ls,Rs,Lrs,Rrs`. An object keeps its last position until the next update. The gain of each speaker then changes during the ramp of the update. |

#### `metadata` and `normalize` of TrueHD

`metadata <in.thd> <out.thd>` changes the channel meaning fields of a completed stream, with the same `truehd-` options. It does not encode the audio again. It changes the fields in each major sync and calculates the CRC-16 again. No other check includes the major sync, and thus all the other bytes stay the same. `tools/checks/verify_truehd_interop.py` compares the strict decode of FFmpeg before and after.

- A field that you do not give keeps its value.
- The output can be the same file as the input, or `-`.
- The status lines show the number of major syncs, and the old and new value of each field.

`metadata` refuses these, with exit status 1 and no output:

- the options of E-AC-3 (`dialnorm=`, `compr=`, `bsmod=`, `insert` and the others)
- a command without a field
- a value that is too large for its field
- an MLP stream, because the specification does not describe those bytes
- a `truehd-` option with an AC-3 or E-AC-3 stream.

`normalize <in.thd> <out.thd>` measures the loudness and sets the dialogue norm from it. **It does not change the audio.** For each presentation of the stream (2, 6 and 8 channels), it does these steps:

1. It decodes the presentation and measures its integrated loudness, with the BS.1770-5 Annex 3 weights.
2. It calculates the dialogue norm (ATSC A/85 section 8). This is the loudness with the opposite sign, rounded, from 1 to 31.
3. It writes the value into the field of that presentation in each major sync.

For the 2 channel field, it adds 6 and sets the control-enabled bit, the same as DEE (questions 51 and 54). It does not change the mix level, the source format, the DRC start-up gains or the control-enabled bits of 6 and 8 channels.

The status lines show the loudness, and the old and new dialogue norm. If the control-enabled bit is off, they tell you that a decoder possibly does not apply the field. `metadata ... truehd-control-6ch=on` sets the bit, but its function is an open question.

`normalize` writes no output for a presentation with nothing above the −70 LKFS gate (exit status 5) or for a damaged stream (exit status 2). Its only options are `quiet` and `verbose`. It is provisional until we have the DEE set (question 51).

#### Options that a TrueHD or MLP run refuses

A command refuses each option that it does not apply to TrueHD or MLP. It gives the name of the option, with exit status 1 and no output. These are the options that each command accepts:

| Command | Options |
|---|---|
| `decode` | `truehd-presentation=`, `truehd-check=`, `truehd-reading=`, `truehd-render=`, `channels=2`, `channels=as-coded`, `strict`, `verify-objects`, `gate-objects` and `signing-key=` |
| `levels`, `loudness` | `truehd-presentation=` and `truehd-check=` |
| `truehd-encode` | The options above. It refuses the metadata and layout options of the other encoders, such as `dialnorm=` and `layout=`. |
| `transcode` | `truehd-presentation=`, `truehd-check=`, `dialnorm=`, `codec=` and `drc=` |
| `probe` | `json=`, `truehd-bitrate=` and `detail=` with `frames` or one of the values above |
| `play` | `follow=` |
| `qc` | `preset=`, `report=` and `truehd-presentation=` |
| `mkv`, `mp4`, `ts`, `spdif`, `remux`, `cut`, `cat` | None |

All of them accept `quiet` and `verbose`. `fast-mdct`, `fast-imdct` and `mode=` give a warning only, because TrueHD has no transform.

#### TrueHD object signing: `sign-objects`, `verify-objects`, `gate-objects`

The evolution frame of a TrueHD stream has a protection field. `iclforge::truehd::signing` writes a tag into it with your key, and does a check of the tag. The key comes from `signing-key=<path>` or `ICLFORGE_SIGNING_KEY[_FILE]`.

| Command | Function |
|---|---|
| `metadata <in> <out> sign-objects signing-key=<path>` | Signs each evolution frame. You can also change the channel meaning fields in the same run. No length changes. |
| `decode <in> <out> verify-objects signing-key=<path>` | Refuses the stream if a tag is not correct. You can give more than one `signing-key=`. |
| `decode <in> <out> gate-objects signing-key=<path>` | Keeps the units with a correct tag. It removes the object layer of the others, which then play as the bed. If it removed an object layer, it refuses `truehd-presentation=all`. |
| `probe` | Shows how many evolution frames have a tag, without a key (`truehd.evolution.protection.tagged_frames`) |

This is a scheme of ICL Forge and not a Dolby tag. A licensed decoder has other keys, and does not accept these tags as Dolby tags. See [Object signing](../../concepts/object-signing.md#sibling-truehd-evolution).

### AC-4 content signing: `ac4-sign`, `ac4-verify`

An AC-4 stream can carry one signature for the full stream. You make it with your own P-256 key and certificate chain. The signature is after the last sync frame, and thus the signed file plays the same as the original. No command signs a stream, or examines a signature, unless you ask for it. ICL Forge does not include a key or a chain.

If a signature is correct but no certificate that you trust is in its chain, the result is `chain unanchored`, and not valid. For the API and the checks, see [Signing](../../library/signing.md#ac-4-content-signing).

```bash
forge ac4-sign in.ac4 signed.ac4 content-key=signer.key content-chain=chain.pem publisher-uuid=<your publisher UUID>
forge ac4-verify signed.ac4 trust-anchor=root.pem          # exit 0: valid and anchored
forge ac4-verify signed.ac4                                # exit 6: checks out, chain unanchored
forge ac4-verify signed.ac4 unanchored-ok                  # exit 0, still reported as unanchored
forge ac4-verify signed.ac4 check-content                  # print what it finds, exit 0
forge ac4-verify signed.ac4 trust-anchor=root.pem verify-content   # also holds the signer information to CS spec 5.3
forge ac4-verify signed.ac4 trust-anchor=root.pem verify-content expect-publisher-uuid=<your publisher UUID>
forge ac4-encode in.wav out.ac4 192 sign-content content-key=signer.key content-chain=chain.pem
forge decode signed.ac4 out.wav verify-content trust-anchor=root.pem   # refuses before it decodes
```

**To sign.** `ac4-sign` signs a stream. `sign-content` signs the output of an encode, after the file is complete. `ac4-encode` has this option, and `atmos-encode`, `atmos-adm` and `atmos-iab` have it with `codec=ac4`. The program examines the key and the chain before the encode. It writes no file if the key does not agree with the chain, or if `signed-date=` is not in the validity of the certificates.

`sign-content` refuses a pipe (`-`), an E-AC-3 output and an MP4 output. CS spec v2.6 (§8.3.2) does not specify a signature for an MP4 file. Thus `ac4-sign` and `sign-content` exit with 1, and tell you to use the raw `.ac4` stream.

**To verify.** Three commands examine a signature:

| Command | Function |
|---|---|
| `ac4-verify` | Shows the result. The exit code is 0 for valid and anchored, and 6 for all other results. |
| `decode ... verify-content` | Stops before the decode (exit 2) unless the signature, the chain and an anchor are correct |
| `decode ... check-content` | Prints the checks and continues |

The `result:` line of `ac4-verify` is `valid`, `untrusted`, `no-signature`, `unreadable`, `chain-rejected`, `signature-invalid`, `content-altered`, `metadata-altered` or `refused-by-policy`. `untrusted` is a correct signature with no certificate that you trust. A signature with your own key has no link to the trust root of Dolby or PACE. See [Object signing](../../concepts/object-signing.md#sibling-ac-4).

**Who signed.** A signature names its publisher, product and platform (CS spec v2.6 §5.3). You give these values to `ac4-sign` and `sign-content`:

| Option | Value |
|---|---|
| `publisher-uuid=` | The UUID of your PACE publisher account |
| `publisher-name=` | The name of the publisher |
| `product-id=`, `product-name=` | The product |
| `wrapper-name=` | The wrapper, if there is one |
| `os-name=`, `os-version=`, `os-description=` | The operating system |

The program adds the signing application with its version and commit, a new nonce of 128 bytes, and the time.

The program refuses a `publisher-uuid=` that is not a UUID. The UUID is not in the signing certificate (§5.3 of v2.6), and thus the program does not compare the two. Without `publisher-uuid=`, the program signs the stream and gives a warning that a strict verifier will refuse it.

`signed-date=` writes a different date. §5.3 does not permit this, because it asks for "the actual signing time". Use it only for certificates that are out of date. The program gives a warning if the date is more than five minutes from the clock.

`ac4-verify` shows the publisher, the product, the platform and the application. It also shows two findings, `signer nonce` and `publisher UUID`, which do not change the result. With `verify-content`, they do: the signature is INVALID if the nonce is not 128 bytes, or if the publisher UUID is missing or incorrect.

`expect-publisher-uuid=` gives a publisher account that you accept. Give it again for more accounts. If the signature has a different UUID, `ac4-verify` shows a note, and `verify-content` makes the signature INVALID. Without this option, the program only shows the UUID.

**When the certificates must be valid.** `verify-time=` sets this time:

| Value | Time |
|---|---|
| `now` | The time of the check, as the specification says (§6.1 steps 3 and 4). It is the default of `ac4-verify` and `verify-content`. |
| `signed` | The date in the signature. You must trust the signer for this date. It is the default of `check-content`. |
| `ignore` | No check of the time |
| `YYYY-MM-DDTHH:MM:SS` | That time, in UTC |

The report shows the time that it used, and why.

**What to trust.** You can give each of these options more than once, except `leaf-title=`:

| Option | Function |
|---|---|
| `leaf-title=` | The title of the signing certificate. The default is `Code/Content Signer`. `any` does no check. |
| `pin=` | The SHA-1 (40 hex digits) or SHA-256 (64) fingerprint of a certificate. The program trusts that certificate at each position in the chain. |
| `trust-anchor=` | A certificate file |
| `trust-key=` | The P-256 public key of the signer, as a PEM "PUBLIC KEY" block or DER. Make it with `openssl pkey -in signer.key -pubout`. The program trusts a chain if its signing certificate has this key. |

[Options and grammars](metadata-options.md) lists all the options. The program refuses an option for a signature without a command that signs or verifies.

`probe` shows a signature without a key, and does no check of it. The table has a `content sig` line. The JSON has a `stream.content_signature` member, which is `null` if there is no signature. If there is one, `verified` is `false`, and the other members are `readable`, `size_bytes`, `problem`, `signer`, `signer_serial`, `signed_date`, `signing_method`, `certificates`, `publisher` and `application`. The signature is not a parse error.

### Damaged frames: `conceal=`

`decode`, `monitor` and `spatial` stop at a frame that does not decode. With `conceal=`, they replace the frame with other audio. They make it from the overlap of the previous block, and thus there is no click at the start or the end.

```bash
forge decode recovered.ac3 out.wav conceal=repeat   # repeat-and-fade
forge decode recovered.ac3 out.wav conceal=mute     # window-ramped silence
```

The run shows how many frames or access units it concealed. The option is off by default, so that you can see a damaged frame. See [Decoding → Concealing it instead](../../library/decoding.md#concealing-it-instead-decoderconfigconcealment).

`decode` also has `conceal=` for AC-4. With `repeat`, a concealed frame has the spectrum of the last good frame. Its level decreases by 20 dB for each 32 ms, the same as in the AC-3 and E-AC-3 decoders. With `mute`, it is silent. The frames that wait for an I-frame after a change of source are also concealed. If a frame fails before the first good frame, the run stops.

### Lost frames: `strict`

By default, a decode that loses frames continues and exits with 0. It shows the loss on stderr:

- For AC-4, the frames that wait for an I-frame: "N frames waiting for an I-frame produced no output, of T in the stream; the output holds the other M"
- With `conceal=`, the line `concealed N of T`
- For TrueHD, the number of units that a lenient decode did not use.
- For AC-3, E-AC-3 and AC-4, the byte where the last whole frame ends, if the file stops in the middle of a frame.

`strict` makes this an exit status:

```bash
forge decode programme.ac4 out.wav strict            # exit 2 if any frame was lost after the first one decoded
forge decode damaged.ec3 out.wav conceal=repeat strict
forge decode disc.thd out.wav truehd-check=lenient strict
```

With `strict`, the program first writes all the audio that it could decode. The WAV file is the same as without the option. It then exits with **2** if one of these occurred **after the first good frame or unit**:

- An AC-4 frame waited for an I-frame.
- A frame or unit was concealed (AC-3, E-AC-3 or AC-4).
- A TrueHD decode with `truehd-check=lenient` ignored bytes, could not read a unit, or had units that waited for a restart header.
- The last frame of an AC-3, E-AC-3 or AC-4 file was cut off, or bytes that are not a frame followed the last AC-4 frame.

The message shows the count and the cause. **Frames that wait before the first good frame are not a loss.** A stream that was cut between two I-frames always starts with such frames. Also, the part of a frame at the start of a file is not a loss.

A TrueHD decode with the default `truehd-check=strict` already exits with 2 at a failed check. Only `decode` has the `strict` option, and the other commands refuse it.

#### `probe` — what the stream says about itself

`levels`, `qc` and `decode` use the audio of a stream. `probe` shows what the bit stream *declares*, and does not render a sample:

```bash
forge probe programme.ec3
```

```text
file            programme.ec3
codec           E-AC-3 (bsid 16)
sample rate     48000 Hz
bsmod           0 (complete main)
layout          3/2 + LFE (acmod 7, lfeon 1)
renders         6 channel(s): L C R Ls Rs LFE
blocks          6 per syncframe (numblkscod 3)
substreams      1 per access unit
                independent id 0, 3/2 + LFE, 63 syncframe(s), -
access units    63 (63 syncframe(s)), 112896 bytes
duration        2.016 s
bit rate        448.0 kbit/s measured
rate control    constant (1792 .. 1792 bytes per access unit)
dialnorm        -31 dB
compr           absent
dynrng          absent
dmixmod         absent
EMDF            payload id(s) 11 (OAMD), 14 (JOC)
object audio    5 object(s): bed LFE only, 4 dynamic, in 63 frame(s)
complexity      5
JOC             present
authenticity    no tag
CRC             63 of 63 syncframe(s) valid
tools           378 block(s) parsed
  delta ba      372 of 378 block(s)
  skip field    63 of 378 block(s)
  exponents     reuse 1890, D15 378, D25 0, D45 0
```

`probe` reads an AC-3 or E-AC-3 stream in two parts:

- **The header part** reads the syncinfo and the full `bsi` of each syncframe. It operates also if the decoder cannot read the audio.
- **The parse part** uses the decoder without the inverse transform. It finds the `dynrng` words, the EMDF payload ids, the object layer and the tools of each block. If it cannot read a syncframe, it counts the frame (`parse errors` in the table, `parse_failures` in the JSON).

For example, in `testdata/external-baseline/eac3-51-256/dee.ec3`, the parse part reads each syncframe. The tool lines show the tools of the encoder: coupling, spectral extension and AHT.

**Exit code.** The exit code is 0 only when each syncframe passes its CRC *and* the parser can read it. Thus you can use `probe` as a gate in a pipeline:

```bash
forge probe delivery.ec3 || echo "stream is not clean"
```

All the failures exit with `1`, also for a file that `probe` cannot read. `probe` does not use the code `2` of [Exit codes](#exit-codes).

For an elementary AC-3 or E-AC-3 stream, the memory does not increase with the length of the file. `probe` reads the input in a window, and writes the dump at the same time. `-` reads the stream from stdin. For an AC-4 stream or a container, `probe` reads the full file into memory first.

##### Per-frame and per-block detail

`detail=frames` adds one entry for each access unit: its byte offset, size and time, and the header, CRC result and object layer of each syncframe. `detail=blocks` also adds the coding tools and the exponent strategies of each block. Use it for a report of a codec defect. `tools/references/eac3_parse.py` shows the same data.

```bash
forge probe programme.ec3 detail=blocks
```

```text
access unit 0 @ 0 (768 bytes, t=0.0000s)
  independent id 0 @ 0: 768 bytes, 2/0 stereo, crc ok, dialnorm -31 dB
    blk 0: cpl+dither+remat             exp [D45 D45 cpl:D45]
    blk 1: cpl+dither                   exp [D15 D15 cpl:D15]
    blk 2: cpl+dither                   exp [reuse reuse cpl:reuse]
```

##### JSON output (`json=1`)

`json=1` writes the same data as a JSON document. The schema is a **stable contract**, because other tools use it.

```bash
forge probe programme.ec3 json=1
```

There is no `--json` option. The program reads an unknown word as a positional argument and ignores it. Thus `forge probe programme.ec3 --json` exits with 0 and prints the table.

**Versions.** The top-level `schema` member is `"iclforge.probe/1"`. In one version, these rules apply:

- We can only *add* members.
- A member does not change its type, its unit or its meaning, and is not removed.
- A member that does not apply to a stream is there with the value `null`, `false` or `[]`.

A change that breaks one of these rules gets a new version.

**Order.** `access_units` comes *before* `stream`, because the summary is complete only after the last unit. The order of JSON members has no meaning, and your code must not use it.

**Units.**

| Member | Unit |
|---|---|
| `dialnorm_db`, `dialnorm2_db` | dB (negative), and not the code from 1 to 31 |
| `compr`, `compr2`, `dynrng`, `dynrng2` | The raw 8-bit words, because their gain curve is not linear (§7.7) |
| `bitrate_kbps` | The measured rate of the full stream |
| `nominal_bitrate_kbps` | The declared rate of AC-3 (Table 5.18). It is `null` for E-AC-3, which has no such field. |

**Top level:**

| Member | Type | Meaning |
|---|---|---|
| `schema` | string | `"iclforge.probe/1"` |
| `generator` | string | The `forge` version that wrote the document |
| `file` | string | The input path as you gave it |
| `container` | object or `null` | What a Matroska, MP4 or MPEG-TS input says about its audio track. `null` for an elementary stream. |
| `access_units` | array | Only with `detail=` (see below) |
| `stream` | object | The summary |

**`container`:**

| Member | Meaning |
|---|---|
| `format` | `"matroska"`, `"mp4"` or `"mpegts"` |
| `codec_id` | The Matroska CodecID or the MP4 sample entry, such as `"A_EAC3"`, `"ec-3"` or `"ac-4"`. `null` for MPEG-TS. |
| `track`, `language`, `samples`, `sample_rate_hz`, `channels` | The values of the track. Each is `null` if the container does not give it. MPEG-TS does not. |
| `protection` | The protection of the track that `forge` decrypted with your key, or `null`. Refer to its members below. |
| `other_tracks` | The other tracks of the file, in the order of the file, 64 maximum. It is empty for MPEG-TS. |
| `mp4` | The MP4 data. `null` for the other formats. |
| `mpegts` | The MPEG-TS data. `null` for the other formats. |

An entry of `other_tracks` has `track`, `kind` (`"audio"`, `"video"`, `"text"` or `"other"`), `codec_id` (such as `"avc1"`, `"tx3g"` or `"S_TEXT/UTF8"`), `language` and `protection`. `protection` is `null` for a track that is not protected. For a protected track, it has these members:

- `entry_type`: `"enca"` or `"encv"` in MP4, and `null` in the other formats
- `scheme`: for MP4 `"cenc"`, `"cbc1"`, `"cens"`, `"cbcs"`, or `null` if the entry gives none. For the other formats `"webm"`, `"sample-aes"` or `"cissa"`
- `original_format`: for example `"ec-3"`, or `null`
- `default_kid`: hexadecimal digits in groups of 8-4-4-4-12, or `null` without a `tenc`
- `default_iv_size`, `crypt_byte_block`, `skip_byte_block` and `has_clear_entry`.

`mp4` has `timescale`, `movie_timescale`, `edits` and `codec_box`. `codec_box` is the `dac3`, `dec3` or `dac4` box of the sample entry. The media information of Hearth has the same members. They are:

- `type`, `bytes`, `fscod`, `bsid`, `bsmod`, `bsmod_label`, `acmod`, `lfeon`, `bit_rate_code`, `data_rate_kbps`
- `independent_substreams`, `num_dep_sub`, `chan_loc`, `asvc`, `asvc_label`, `complexity_index`.

For a `dac4` box, the fields of AC-3 and E-AC-3 are zero. `complexity_index` is `null` if the box does not have it.

`mpegts` has `program_number`, `pmt_pid`, `stream_type`, `signalling`, `packet_size` and `service`. `service` is the AC-3 or E-AC-3 descriptor, or `null` if there is none. Its members are `bsmod`, `bsmod_present`, `full_service`, `bsid`, `mainid`, `priority`, `asvc` and `mix_metadata`.

**`stream`:**

| Member | Type | Meaning |
|---|---|---|
| `codec` | `"ac3"`, `"eac3"` or `"ac4"` | The codec, from `bsid` or from the sync word of AC-4. For AC-4, `stream` has a different structure ([see below](#ac-4)). |
| `bsid`, `bsmod` | int | As transmitted (§5.4.1.3, §5.4.2.1). `bsmod_label` gives the name (Table 5.7). |
| `sample_rate_hz` | int | 48000, 44100 or 32000, or the Annex E rates 24000, 22050 and 16000 |
| `reduced_rate` | bool | The rate comes from `fscod2` (§E2.3.1.3) |
| `acmod`, `lfeon` | int, bool | As transmitted. `layout_label` gives the name of the pair. |
| `numblkscod`, `blocks_per_syncframe` | int | §E2.3.1.4. Always 6 blocks for AC-3. |
| `coded_channels` | int | The channels that the independent substream codes |
| `rendered_channels` | int | The channels that the programme renders, with the `chanmap` of each dependent substream (§E3.8.2) |
| `layout` | array of string | The locations of Table E2.5, in order. It is empty for 1+1 dual mono, which has no layout. |
| `substreams` | array | One entry for each pair of `stream_type` and `substream_id`. It has `bsid`, `bsmod`, `acmod`, `lfeon`, `numblkscod`, `chanmap` and the number of `syncframes`. |
| `substreams_per_access_unit` | int | The substreams in the first access unit |
| `access_units`, `syncframes`, `bytes` | int | The size of the stream |
| `duration_seconds` | float | From the number of coded blocks, and not from the time in a container |
| `bitrate_kbps` | float | The measured rate of the full stream |
| `nominal_bitrate_kbps` | int or null | The declared rate of AC-3. `null` for E-AC-3. |
| `variable_bitrate` | bool | The access units have different sizes |
| `access_unit_bytes` | `{min, max}` | The smallest and the largest access unit |
| `metadata` | object | See the next table |
| `objects` | object | See the next table |
| `authenticity` | `{present, tagged_syncframes}` | If frames have an authenticity tag. This does not need a key. To do a check of the tag, use `decode ... verify-objects`. |
| `integrity` | object | `crc_valid`, `crc_failures`, `parse_failures`, `first_parse_error` |
| `tools` | object | See the next table |

| Object | Members |
|---|---|
| `metadata` | `dialnorm_db`, `dialnorm2_db`, `compr`, `compr2`, `dynrng` and `dynrng2`. Each is `{present, min, max}`, and `min` and `max` are `null` when `present` is false. |
| `metadata.dmixmod` | `{present, code, label}`, from the first `dmixmod` of the independent substream (Table D2.2). `code` is 0 to 3. `label` is `"not indicated"`, `"Lt/Rt"`, `"Lo/Ro"` or `"reserved"`. The two are `null` if no syncframe has the field. |
| `objects` | `complexity_index` (TS 103 420 §8.3.2.2, from `addbsi`), `oamd`, `joc` and `emdf_payload_ids`. From the first OAMD payload: `total`, `dynamic`, `bed`, `bed_mask` and `lfe`. Also the number of `frames` that had one. |
| `tools` | `blocks`, and then the number of blocks with `coupling`, `enhanced_coupling`, `spectral_extension`, `block_switch`, `dither`, `rematrixing`, `delta_bit_alloc` and `skip_field` |
| `tools`, in frames | `aht_syncframes` and `transient_prenoise_syncframes`, because Table E1.3 sets them for each frame |
| `tools.exponent_strategy` | The totals of `reuse`, `D15`, `D25` and `D45` for each coded stream of each block |

**`access_units[]`** (with `detail=`) has `index`, `byte_offset`, `bytes`, `start_seconds` and `syncframes[]`. Each syncframe has these members:

- `byte_offset`, `bytes`, `stream_type`, `substream_id`, `bsid`, `bsmod`, `acmod`, `lfeon`, `numblkscod`
- `dialnorm_db`, `compr`, `dmixmod`, `chanmap`, `crc_valid`, `authenticity_tag`, `parse_error`, `objects`.

With `detail=blocks`, each syncframe also has:

- `frame_tools`: the frame flags of Table E1.3, `aht_streams`, `snroffststr` and `per_block_exp_strategy`
- `blocks[]`: `parsed`, `coupling`, `enhanced_coupling`, `spectral_extension`, `block_switch`, `dither`, `rematrixing`, `delta_bit_alloc`, `skip_field`, `skip_bytes`, `exponent_strategy` and `coupling_exponent_strategy`.

`block_switch` and `dither` are bit masks with one bit for each channel. `exponent_strategy` has one entry for each coded channel, with the LFE last.

##### AC-4

`probe` finds AC-4 from its first byte, `0xAC`. The first byte of AC-3 and E-AC-3 is `0x0B`. Thus you do not need an option, also for `-`.

`probe` reads the sync frame, the table of contents, the presentations and the substream groups. The groups can be channel-coded, A-JOC, direct-coded objects or OAMD. The decoder (`iclforge::ac4`) also reads each frame, without the audio, for the data that only the substreams have. There is no `detail=frames` or `detail=blocks` for AC-4. For what this reading includes, see [Verification](../../verification.md#ac-4).

```bash
forge probe testdata/external-baseline/ac4-51-film-96/dee.ac4
```

DEE encoded this stream, and it is in the test data:

```text
file            testdata/external-baseline/ac4-51-film-96/dee.ac4
codec           AC-4
access units    120 (120 sync frame(s)), 62160 bytes
CRC             120 of 120 valid
bs version      2
sample rate     48000 Hz
frame rate      23.438 fps, 2048 samples a frame at 48000.00 Hz
bit rate        96.0 kbps
I-frames        7, every 1 to 24 frames
splices         0
presentations   1
                5.1
presentation 0  id 0, md_compat 1, L R C LFE Ls Rs; main; selected
dialnorm        -19 dBFS
loudness        -18.6 LKFS integrated
true peak       -5.7 dBTP
DRC             profile 2, modes 0 default profile, 1 default profile, 2 default profile, 3 default profile
dialogue enh.   method 0, C up to 9 dB
downmix         Lo/Ro centre -3 dB, surround -3 dB; Lt/Rt centre -3 dB, surround -3 dB
```

| Line | Meaning |
|---|---|
| `frame rate` | From Part 1 Tables 83 and 84, with the frame length and the internal rate |
| `I-frames` | The frames whose substreams do not need an earlier frame, and the distance between them |
| `splices` | The frames whose `sequence_counter` does not continue the stream. A decoder removes its history there. |

With `json=1`, `stream.codec` is `"ac4"`, and the data is in `stream.ac4`. The members of the AC-3 and E-AC-3 `stream` are not there, because they do not apply. Read `stream.codec` first, and then use the structure for that codec.

`stream.ac4` has `bitstream_version`, `sample_rate_hz`, `frame_rate_index`, `n_presentations`, `substream_groups[]` and `presentations_v0[]`. `presentations_v0[]` is for `bitstream_version` 0 and 1, and is empty in all the streams that we found.

| Entry | Members |
|---|---|
| `presentations_v0[]` | `presentation_version`, `substreams[]` (the members of `chan` below, with a `role`) and `decoded` (the members of `presentations_v1[]` below) |
| `substream_groups[]` | `b_substreams_present`, `b_channel_coded`, `oamd` and `substreams[]` |
| `oamd` | `b_oamd_ndot`, `substream_index` and `oamd_common_data`. It is `null` if the group has no OAMD substream. |

Each substream entry of a group has a `kind`: `"chan"`, `"ajoc"` or `"obj"`. The member with that name has the data, and the other two are `null`:

| Member | Content |
|---|---|
| `chan` | `channel_mode`, `channel_mode_name`, `ch_mode`, `bitrate_kbps`, `substream_index` and `original_content` |
| `ajoc` | `b_lfe`, `b_static_dmx`, `n_fullband_dmx_signals`, `static_objects[]`, `oamd_common_data`, `n_fullband_upmix_signals`, `upmix_objects[]`, `sf_multiplier`, `bitrate_kbps` and `substream_index` |
| `obj` | `objects[]`, `b_dynamic_objects`, `sf_multiplier`, `bitrate_kbps` and `substream_index` |

`original_content` has `b_4_back_channels_present`, `b_centre_present` and `top_channels_present`. They show if the channels of `channel_mode` contain audio or silence. For example, a 5.1.4 source can be in a 7.1.4 substream. Each entry of an object list is `{kind: "bed"|"dyn"|"isf", lfe, ajoc_coded}`.

The decoder adds these members:

| Member | Content |
|---|---|
| `frame_rate` | `fps`, `frame_length` and `internal_sample_rate_hz` |
| `bitrate_kbps` | The rate of the full stream |
| `iframes`, `iframe_interval_frames` | The number of I-frames, and the `min` and `max` distance. The distance is `null` for fewer than two I-frames. |
| `splices` | The number of splices |
| `presentations_v1[]` | One entry for each presentation in the last table of contents (see below) |
| `selected_presentation` | The index of the presentation that the decoder selects by default, or `null` |
| `metadata` | The metadata of that presentation, up to the last frame (see below) |

An entry of `presentations_v1[]` has these members:

- `index`, `presentation_id`, `presentation_version`, `presentation_config`, `md_compat`, `enabled`, `alternative`, `pre_virtualized`
- `name`, `language`, `substream_groups`, `decodable`, `selectable`
- `channels`: the speakers of the decoded presentation (`L`, `R`, `C`, `LFE`, `Ls`, `Rs` and others)
- `members[]`: `substream`, `role`, `group`, `content_classifier`, `language` and `channels`. The `role` is `main`, `music_and_effects`, `dialogue`, `dialogue_enhancement` or `associated`.

`metadata` has these members. Each is `null` if the stream does not have it:

- `presentation`: the index of the presentation
- `loudness`: `dialnorm_dbfs` and the other values of Part 1 clause 4.3.12.3
- `drc`: `eac3_profile`, `modes[]` (the output level range and the compression of each decoder mode) and `applied_mode`
- `dialogue_enhancement`: `method`, `left`, `right`, `centre` and `max_gain_db`
- `downmix`: the centre and surround gains of Lo/Ro and Lt/Rt, `lfe_db`, `preferred` and the loudness corrections.

**`oamd_common_data`.** An A-JOC substream can have this structure in the table of contents (§6.2.8.1). A substream group can also have an OAMD substream with a second one (`oamd_substream()`, §6.2.2.4). `probe` shows the first on the substream, and the second on the `oamd` member of the group. The members are:

- `b_default_screen_size_ratio`
- `master_screen_size_ratio_code`, which is `null` with the default ratio
- `b_bed_object_chan_distribute`
- `trim_present`, `bed_render_info_present` and `headphone_present`, which show if `add_data` has those parts.

`probe` does not show the other data of an OAMD substream, such as its times and the metadata of each object.

**`stream.integrity`** has the same four members as for AC-3 and E-AC-3, but two are different:

- `crc_valid` is a boolean. It is true when no sync frame failed its CRC. For AC-3 and E-AC-3, it is a number of syncframes.
- `parse_failures` is 0 or 1, because `probe` keeps only the first error. `first_parse_error` gives its name (`truncated`, `lost_sync` or `unsupported_bitstream_version`), or `null`.

The exit code is 0 only when each sync frame passes its CRC and `probe` can read each frame. A content signature after the last sync frame is not an error (see `stream.content_signature`).

#### `qc` of an AC-3, E-AC-3 or AC-4 stream

`loudness` measures a *source* before the encode. `qc` decodes a stream, measures what it *delivers*, and compares that with its metadata:

```bash
forge qc programme.ec3
```

```text
qc: programme.ec3 (E-AC-3, 3/2 + LFE, 48000 Hz, 938 access unit(s), 30.02 s)
  layout=bed  (BS.1770 Annex 1, Table 3 weights over the Table 5.8 bed)
measured (BS.1770-4 gated / EBU Tech 3342 / BS.1770-4 Annex 2):
  integrated loudness    -22.87 LKFS
  loudness range          4.31 LU
  true peak               -1.62 dBTP
embedded metadata:
  dialnorm              24  (claims dialogue at -24.00 LKFS)
  compr                absent
dialnorm check:
  claimed                -24.00 LKFS  (from dialnorm 24)
  delta                   +1.13 dB    (measured - claimed; positive = measured is louder)
  measurement-derived dialnorm would be 23, not 24
```

**A delivery specification.** `preset=<name>` or `preset=all` compares the measurement with the limits of a specification. The presets are `ebu-r128-s2`, `atsc-a85`, `atsc-a85-streaming`, `netflix` and `apple-music-atmos`. The result shows the version and the date of the document. For the limits, see [Options & grammars](metadata-options.md#qc-options-qc-preset-layout-objects).

**The channels.** `layout=bed`, the default, measures the bed of Table 5.8. It does not include the height, wide and rear channels of the dependent substreams, and the report tells you. `layout=rendered` measures the full programme, with a weight for the position of each channel (BS.1770-5 Annex 3):

```bash
forge qc atmos.ec3 layout=rendered preset=apple-music-atmos
```

```text
qc: atmos.ec3 (E-AC-3, L C R Ls Rs Lrs Rrs Vhl Vhr Lts Rts LFE, 48000 Hz, 62 access unit(s), 1.98 s)
  layout=rendered  (BS.1770-5 Annex 3, weighted by channel position)
```

For a 5.1 stream, the two give the same number. See [Options & grammars](metadata-options.md#layoutbed-default-and-layoutrendered) for the weights.

**The objects.** `layout=` does not use the *position* of an object, because the encoder of this project folds each object onto the 5.1 ring. `objects=<layout>` renders the objects at their OAMD positions onto a layout, and measures that (BS.1770-5 Annex 4):

```bash
forge qc atmos.ec3 objects=514
```

```text
qc: atmos.ec3 (E-AC-3, 3/2 + LFE, 48000 Hz, 62 access unit(s), 1.98 s)
  layout=bed  (BS.1770 Annex 1, Table 3 weights over the Table 5.8 bed)
  ...
  objects=5.1.4  (BS.1770-5 Annex 4: objects re-rendered by their own OAMD
  position, via iclforge::spatial's direction panner, then Annex 3)
```

`objects=` is for the JOC objects of an E-AC-3 stream with dynamic objects only (see [Options & grammars](metadata-options.md#objectslayout)). `qc` refuses it for an AC-4 stream (exit `1`) and for an AC-3 stream (exit `2`). `layout=` and `preset=` operate with all three codecs.

**Exit code.** The exit code is 0 only when the file decodes with no errors **and** each gate passes. Without `preset=`, there is no gate. `6` tells you that a gate failed, and `2` that `qc` could not read the stream (see [Exit codes](#exit-codes)):

```bash
forge qc out.ec3 preset=ebu-r128-s2
case $? in
  0) echo "in spec" ;;
  6) echo "out of spec" ;;
  *) echo "qc could not run at all" ;;
esac
```

#### `qc` of a TrueHD or MLP stream

For a TrueHD or MLP stream, `qc` has an integrity gate and the same loudness presets. It decodes the stream in the lenient mode, and thus counts all the failures:

```text
integrity (TH spec 6.2 parity and CRC, 7.3 lossless check, 18 data rate):
  access units         2400 read, 0 byte(s) skipped, 0 unreadable  PASS
  checks               0 failed (check nibble, major sync, restart header, parity, segment CRC)  PASS
  lossless check       36 interval(s) ok, 0 failed  PASS
  data rate            18.00 Mbit/s declared (field 6000, ...), largest unit 3.30 Mbit/s, 0 unit(s) start before the unit ahead has arrived (worst 0.00 ms short)  PASS
  stream end           1 terminator word(s) at most in a substream, 0 not in the last unit, 0 illegal word(s) after the last block, 0 zero_samples count(s) of 4096 or more  PASS
  integrity verdict: PASS
```

**The integrity gate** fails for each of these:

- an access unit or a byte that the reader cannot use
- a failed check in a substream
- a restart interval that fails its lossless check. Two joined streams fail at the join (question 20).
- a stream that cannot be sent in the declared peak rate and the 75 ms of TH spec section 18
- an incorrect end of the stream (see below).

The declared rate in bits per second is `(raw x sample rate + 8) >> 4` (TH spec v3.9 section 4.4, question 12). **The rate check is provisional**, because the model is the one of our encoder, and there is no recorded test with a player.

These are the incorrect ends of a stream (TH spec section 16.5). The DEE findings report spec-answers-2026-11-04, D10, says that a licensed player refuses them:

- a terminator word in an access unit that is not the last. The words are `terminatorA` with its `zero_samples` count, and `0xD234D234`.
- data that is not zero after the last block of the last unit, if it is not one of those words
- a `zero_samples` value of 4096 or more.

A stream without a terminator word is correct. The decoder accepts all of these, and only `qc` counts them. The 'illegal word' of the report is a word in the last unit that starts with `0xD234` and is not one of the two. `qc` does not examine the `0x1234` word of the object substream.

**The loudness.** For each presentation of the stream, `qc` shows the integrated loudness, the loudness range and the true peak, with the BS.1770-5 Annex 3 weights. It also compares the dialogue norm of the stream with the measurement, and shows if the control-enabled bit is off. This comparison is not a gate. It is provisional until we have the DEE set (questions 51 to 55).

`preset=` applies to the largest presentation, or to the one of `truehd-presentation=2ch|6ch|8ch`. For an MLP stream, the report tells you that the bytes of the channel meaning are not described.

| Exit status | Meaning |
|---|---|
| `0` | All the gates pass |
| `6` | The integrity gate or a preset gate failed |
| `2` | The input is not a TrueHD or MLP stream |

`qc` refuses `layout=`, `objects=`, `programme=` and the other options, and gives their names.

### Stream tools — an encoded stream in, an encoded stream out

These five commands read an encoded AC-3, E-AC-3 or AC-4 elementary stream. Only `transcode` changes the coded audio.

| Command | What it does |
|---|---|
| `transcode` | Decodes and encodes again. Use it to change between DD+ and DD, for example for an optical link or for an HDMI device that accepts only AC-3. It also changes between AC-4 and AC-3 or E-AC-3 (see [below](#transcode-and-ac-4)). |
| `metadata` | Writes `dialnorm`, `compr`, `bsmod` or `dsurmod` into a stream and calculates its CRCs again. For AC-4, see [below](#cut-cat-metadata-and-normalize-of-ac-4). For TrueHD, see [`metadata` and `normalize` of TrueHD](#metadata-and-normalize-of-truehd). |
| `normalize` | Measures the BS.1770-4 integrated loudness and writes the `dialnorm` of ATSC A/85 §8. It changes no other data. For AC-4 and TrueHD, see the same sections. |
| `cut` | Copies a part of a stream, in full access units |
| `cat` | Joins streams |

```bash
forge transcode programme.ec3 programme.ac3 448
```

```bash
forge metadata programme.ac3 delivered.ac3 dialnorm=24 bsmod=2
```

`transcode` keeps the metadata of the source:

| Data | What `transcode` does |
|---|---|
| `dialnorm` | Keeps the value. If it changed to 31, a system that uses the level could play the programme up to 30 dB too loud (§5.4.2.8). |
| `compr` | Keeps the 8-bit word of the source, because the ceiling of §7.7.2 describes the *programme*. With `heavy`, the encoder calculates a new word. |
| Mix metadata | Converts it. AC-3 has two levels in `bsi`, and E-AC-3 has the `mixmdate` group. The Lo/Ro pair goes to the nearest linear value of the target. If `dmixmod` prefers Lt/Rt, that pair is used. |
| `dmixmod`, LFE mix level | Keeps them |
| `dynrng` | Does not keep it, because it is a value for each *block* of the audio. To make a new one, give `drc=<profile>`. The command shows what the source had. |

`dialnorm=<n>` writes that value. `dialnorm=auto` measures the source with the meter of `normalize`, before the routing and the fold.

§5.4.2.8 reserves the value 0, and the encoders do not write it. If the source has 0 in `dialnorm` or `dialnorm2`, the command stops with an error. Then give `dialnorm=` or `dialnorm2=`.

AC-3 cannot code 7.1, 5.1.4 or 7.1.4. `transcode` folds these layouts to 5.1 as §7.8 specifies, with the mix levels of the source, and tells you on stderr. The extension of the output name selects the codec (`.ac3`, `.ec3`, `.ac4`). For stdout or a different name, give `codec=ac3|eac3|ac4`. The input can be a Matroska, MP4 or MPEG-TS container.

#### `transcode` and AC-4

**From AC-4.** The output has one programme. `presentation=`, `presentation-id=`, `language=` and `associated=` select the presentation, the same as for [`decode`](#ac-4-presentations-presentation-language-associated). `dialogue-gain=` and `associated-gain=` set the mix.

`transcode` decodes the presentation at the coded level, without DRC. This is the rule of ETSI TS 103 190-1 clause 5.7.9.4. The AC-3 or E-AC-3 encoder then gets the DRC profile of the stream. The profile is in `drc_eac3_profile` (`libs/ac4/ERRATA.md` tells you why). These data go to the output:

- **`dialnorm`.** AC-4 has steps of 0.25 dB, and AC-3 and E-AC-3 have steps of 1 dB. Thus −23.5 dBFS becomes 24. `dialnorm=<n>` or `dialnorm=auto` replaces the value. `auto` measures the presentation at the coded level.
- **The DRC profile.** The profile (film standard, film light, music standard, music light or speech) becomes `drc=` of the new encode. "None" and the reserved values give no DRC. `drc=<profile>` replaces it.
- **The downmix values.** The Lo/Ro and Lt/Rt gains become the mixing metadata of E-AC-3. For AC-3, the preferred pair becomes the two `bsi` levels. A surround gain of 0 dB becomes −1.5 dB, because E-AC-3 reserves that code. Lt/Rt for Pro Logic II becomes Lt/Rt. The LFE gain increases by 0.5 dB to a full dB.

In E-AC-3, a 7.X presentation keeps its last pair at the locations of Table E2.5:

| AC-4 pair | E-AC-3 locations |
|---|---|
| Back | `Lrs` / `Rrs` |
| Wide | `Lw` / `Rw` |
| Top front | `Vhl` / `Vhr` |

AC-3 does not have these locations. For AC-3, the 7.X presentation folds to 5.X (TS 103 190-1 Table 219). `channels=5.1` does the same fold for E-AC-3. If you give `[layout]`, the program routes the decoded channels the same as from a WAV file.

**To AC-4.** The encoder accepts mono, stereo, 5.0 and 5.1 at 48 or 44.1 kHz:

- A source from 3/0 to 3/2 without an LFE becomes 5.0. A wider source folds to 5.1 as §7.8 specifies.
- `dialnorm` goes to AC-4 in full dB.
- If the output is 5.X, the downmix values become the custom downmix data of AC-4 (Part 2 clause 6.2.9). The two `bsi` levels of AC-3 become the Lo/Ro pair, and `dmixmod` becomes the preferred downmix. The LFE gain decreases by 0.5 dB. Thus a transcode in the two directions gives the initial values.
- The `dynrng` and `compr` words do not name a profile. Thus the AC-4 stream has DRC only if you give `drc=<profile>`.

`transcode` to AC-4 refuses 1+1, because AC-4 needs two presentations for two programmes. It also refuses 32 kHz and the options that AC-4 does not have (`heavy`, `drc2=`, `dialnorm2=`, `mixmeta`, `infomdat`, `annexd`).

The default bit rate is 192 kbps for AC-4, and 448 kbps for AC-3 and E-AC-3.

```bash
forge transcode broadcast.ac4 optical.ac3 448 language=en
forge transcode programme.ec3 programme.ac4 256 drc=film-light
```

#### `cut` and `cat`

`cut` and `cat` move full access units. An access unit of E-AC-3 is an independent substream *and its dependent substreams*. If the start time is in a unit, the cut starts with that full unit. Thus you can cut a stream and join the parts again with the same bytes:

```bash
forge cut programme.ac3 head.ac3 0 0.512
forge cut programme.ac3 tail.ac3 0.512
forge cat rejoined.ac3 head.ac3 tail.ac3
cmp programme.ac3 rejoined.ac3   # identical
```

`cat` has its **output first**, because the number of inputs can change. A decoder cannot know that the format changed at a join. Thus all the inputs must have the same:

- codec and sample rate
- coding mode and LFE
- number of rendered channels
- number of substreams in each unit.

`cat` refuses an input that is different from the first.

**Convertible substreams (`strmtyp 2`).** A substream of this type was AC-3 before (§E2.3.1.1). The five commands use it as an independent substream. `metadata` and `normalize` keep its `blkid` and `frmsizecod`, and `probe` shows the AC-3 frame size code. No command converts to or from AC-3 with this type, because the standard does not specify the process.

`strip-objects` refuses AC-4, and a stream of only AC-3 frames (exit `2`), because only Annex E frames can have an object layer.

#### `cut`, `cat`, `metadata` and `normalize` of AC-4

These commands read a raw `.ac4` stream. For an MP4 or a transport stream, use `demux` first. They keep the coded audio and the size of each frame.

- **`cut`** starts at the first I-frame at or after the start time, because a decoder can start only there. By default, `ac4-encode` writes an I-frame each 24 frames, which is about one second. The command shows the time that it used. The frames do not change. In the efficient high frame rate mode, a cut keeps all the frames of a unit.
- **`cat`** joins streams with the same frame rate, sample rate, presentations and channel modes. Each input must start with an I-frame. The command sets the `sequence_counter` of the first frame of each later input to 0. This value tells a decoder that a different stream starts (TS 103 190-1 clause 4.3.3.2.2). It changes no other data.
- **`metadata`** writes over the values in each presentation. It adds no field: if the stream does not send a value, the command refuses the option and gives the name of the field.
- **`normalize`** decodes and measures each presentation, and writes its `dialnorm` in steps of 0.25 dB. It measures at 44.1 and 48 kHz only.

`metadata` takes these options for AC-4, with the values of `ac4-encode`:

| Option | Value |
|---|---|
| `dialnorm=` | 0 to 31.75, in dB below full scale, in steps of 0.25 |
| `drc=` | The DRC profile of the stream. A DRC mode with its own profile keeps it |
| `lorocmixlev=` (or `cmixlev=`), `lorosurmixlev=` (or `surmixlev=`) | The gains of the Lo/Ro downmix |
| `ltrtcmixlev=`, `ltrtsurmixlev=` | The gains of the Lt/Rt downmix |
| `lfemix=` | The gain of the LFE in the stereo downmix |
| `dmixmod=` | The preferred downmix |
| `loro-correction=`, `ltrt-correction=` | The loudness corrections of the downmixes |

`metadata` and `normalize` refuse the efficient high frame rate mode, and a frame with an incorrect CRC.

A [content signature](#ac-4-content-signing-ac4-sign-ac4-verify) is for one stream only. Thus these commands do not copy it, and tell you so. Sign the new stream with `ac4-sign`.

```bash
forge cut programme.ac4 part.ac4 60 30
forge metadata part.ac4 delivered.ac4 dialnorm=23.5 drc=film-light
```

#### Fields that `metadata` can change

`metadata` changes only the fields that are in the stream. The flag `compre` controls `compr`, and `infomdate` controls `bsmod` and `dsurmod` of E-AC-3. If the stream does not have a field, `metadata` refuses the change and tells you about `insert`.

With `insert`, an E-AC-3 stream gets the field in each independent substream. Each changed syncframe becomes one or two words longer, and thus the bit rate increases by a maximum of 16 bits for each frame. `insert` refuses an E-AC-3 frame with block start information or auxiliary data.

An AC-3 frame has a fixed size. With `insert`, it uses a byte of its own padding for `compr=` or `compr2=`. AC-3 always has the other fields. In most AC-3 streams, some frames have no byte that is free, and the command refuses the stream. For these, use `insert=next-rate`. It moves each frame up one bit rate, for example from 448 to 512 kbit/s, and the audio keeps the same bits. A stream at 640 kbit/s has no higher rate.

`dsurmod` is only for coding mode 2/0 (§5.4.2.7). To write `bsmod` and `dsurmod` during an E-AC-3 encode, use `infomdat` (see [Options & grammars](metadata-options.md#bit-stream-information-annexd-infomdat-and-the-service-fields)).

### Projects — a Forge project file, run

`project` encodes a Forge project file (`.forgeproj`, see [the format](../gui/projects.md)). The file contains the sources, the channel plan, the assignments and the encode settings. `project` runs the commands for them.

| Command | What it does |
|---|---|
| `forge project song.forgeproj` | Writes the output adjacent to the project, with the name of the project |
| `forge project song.forgeproj out.ac3` | Writes the output that you give |
| `forge project song.forgeproj print` | Shows the commands, and does not run them |

```bash
forge project examples/karaoke/auld-lang-syne/auld-lang-syne.forgeproj out.ac3
forge project examples/karaoke/auld-lang-syne/auld-lang-syne.forgeproj print
```

The commands are the same as in the command bar of the [Forge GUI](../gui/index.md) for the same settings. Thus the errors and the output bytes are also the same. The project uses the words of the command line:

- The `encode` settings are options such as `dialnorm=`, `drc=` and `bsmod=`.
- `tools` and `vbr` are the arguments of `eac3-encode`.
- If the GUI has no control for an option that `forge` knows, `project` uses the option as it is.

The paths in a project are relative to its folder. A project does not contain the output path.

| Codec | Commands |
|---|---|
| `truehd` | `truehd-encode`, and `mkv`, `mp4`, `ts` or `spdif` for a container |
| AC-4 | `ac4-encode` with the options of the project. It also writes the MP4 file. |
| AC-4 with objects | `atmos-encode ... codec=ac4`, with the scene, `src=`, `map=` and the offsets |

If there is more than one source, the project must give the position of each channel (`bed` and `assignments`). The GUI writes them when you save the project.

A karaoke project can give only the `part` of each source (`backing`, `melody`, `vocal1`, `vocal2`). `project` then uses the positions of Annex C Table C.2.1, and sets `bsmod` 7 if the project gives no service. The karaoke flow of the GUI does the same.

If the file is not a project, or is from a newer version, `project` refuses it with the reason (exit code 2). If there is nothing to encode, or `forge` cannot run a setting, the exit code is 1.

### Containers

| Command | What it does |
|---|---|
| [`spdif`](#spdif-and-unspdif) | Puts AC-3, E-AC-3 or AC-4 into a PCM16 WAV file as IEC 61937 bursts |
| [`unspdif`](#spdif-and-unspdif) | Gets the elementary stream back from IEC 61937 bursts |
| [`mkv`](#mkv-mp4-and-remux) | Writes AC-3 or E-AC-3 to Matroska |
| [`mp4`](#mkv-mp4-and-remux) | Writes AC-3, E-AC-3 or AC-4 to MP4 |
| [`ts`](#ts-broadcast-profiles) | Writes AC-3, E-AC-3 or AC-4 to an MPEG-2 Transport Stream |
| [`remux`](#mkv-mp4-and-remux) | Changes one container to a different one |
| [`demux`](#demux) | Writes the elementary stream of a container |
| [`fmp4`](#fmp4) | Writes fragmented MP4/CMAF with HLS and DASH manifests |

The input of `mkv`, `mp4` and `ts` can also be a container. The commands find the type from the content and not from the name. They read the format, the packet limits, the sample rate and the number of channels from the bit stream.

For a stream with more than one programme, `programme=<0..7>` writes one programme with the substream number 0. Without it:

| Command | Programmes in the output |
|---|---|
| `spdif` | The first programme. The command tells you which one (`programme 0 of 2 (0, 1)`). |
| `mkv` | The first programme, with a warning, because the command writes one track |
| `mp4`, `fmp4` | All the programmes (TS 102 366 F.2) |
| `ts` | All the programmes, in each PES payload (A/52 Annex G §3.3). The `substream1` to `substream3` fields of the descriptor describe them. |

#### `spdif` and `unspdif`

`spdif` finds the codec from the `bsid` of the stream, or from the sync word of AC-4. Use its output to send a stream to a receiver through an ordinary audio path.

- The E-AC-3 carrier has four times the sample rate of the content.
- An AC-3 core with E-AC-3 dependent substreams (A/52 §E2.3.1.2, the 7.1 form of Blu-ray) goes as E-AC-3, with each full access unit in one burst.
- AC-4 uses the bursts of IEC 61937-14: the smallest of AC-4, AC-4 HBR4 and AC-4 HBR16 that can contain the largest frame. The frame rate sets the link rate. HBR16 has eight channels at one quarter of the link rate.
- For more than one programme, `spdif` writes only one, the same as `play`. A receiver would play two sets of bursts as one programme at half speed.

`unspdif` reads the bursts and writes the elementary stream, byte for byte. Its input can be the output of `spdif`, a capture of an S/PDIF or HDMI input, or raw carrier bytes without a RIFF header. The data type in `Pc` gives the codec. The command reads the two orders of the 16-bit words. `-` is permitted for the input and the output, and the report then goes to stderr.

#### `mkv`, `mp4` and `remux`

`mkv` refuses these streams:

- AC-4, because Matroska has no codec ID for it. No other reader could read a file with an ID of this project.
- An AC-3 core with E-AC-3 dependent substreams (A/52 §E2.3.1.2). `A_AC3` is for `bsid` 10 and below, and `A_EAC3` is for 11 to 16. No ID is for the two together.

`mp4` writes the `dac3` or `dec3` box from the bit stream, and not from the container of the input. Thus it corrects a file with an incorrect Atmos flag in its `dec3` box. These are the properties of the output:

| Stream | Sample entry |
|---|---|
| E-AC-3 with Atmos | `dec3` with the complexity index extension |
| E-AC-3 with more than one programme | A sample has the syncframes of all the substreams. `dec3` has one block for each programme, and `data_rate` is their sum. |
| An AC-3 core with E-AC-3 dependents | `ec-3`. `dec3` has the `bsid` of the core, and `chan_loc` comes from the `chanmap` of the dependents (Table F.6.1). |
| AC-4 | `ac-4` with `dac4` (TS 103 190-2 Annex E). The report shows the codecs string of Annex E.13. |

`remux` uses `mkv`, `mp4` or `ts`. The extension of the output selects the command: `.mkv` or `.webm`, `.mp4`, `.m4a` or `.mov`, and `.ts`, `.m2ts` or `.mts`. `[dvb|atsc|bluray]` applies only to a Transport Stream. The default is DVB for AC-3, E-AC-3 and AC-4, and Blu-ray for TrueHD and MLP.

For an `.m2ts` output, the default is Blu-ray for all the codecs. Blu-ray does not carry AC-4.

##### Blu-ray files

`ts`, `remux`, `truehd-encode` and `truehd-atmos` write an output with the name `.m2ts` in the 192-byte packets of Blu-ray. Such a file is not a disc, because it has no playlist.

A TrueHD track on a disc also has an AC-3 "core", for a player without a TrueHD decoder. `truehd-core=` adds one:

```bash
forge truehd-encode in.wav out.m2ts truehd-core=640       # encode the core from the stream, at 640 kbit/s
forge ts in.thd out.m2ts truehd-core=downmix.ac3          # use an AC-3 file at 48 kHz
```

The TrueHD must be at 48, 96 or 192 kHz. An encoded core has the 5.1 or smaller presentation of the stream, resampled to 48 kHz.

#### `demux`

`demux` reads a container and writes the elementary stream. An AC-4 track becomes sync frames. It finds the type of the container from **its first bytes**, and never from the name. It reads these containers:

- Matroska and WebM
- MP4, plain and fragmented
- MPEG-2 Transport Stream, with packets of 188, 192 or 204 bytes and the DVB, ATSC or registration-descriptor signalling.

The command reads the input in parts of 64 KiB and writes each access unit immediately. Thus it uses the same memory for a file of any length. In some MP4 files, the `moov` box comes after `mdat`. `demux` can read such a file from a path, but refuses it from a pipe, because it cannot go back in a pipe.

For protected audio, supply your keys. The output is the clear stream:

```bash
forge demux film.mp4 film.ec3 decryption-keys=keys.txt
```

Without the correct key, `demux` stops with the exit code `2` and writes no file. The error gives the track and the key ID, but never a key. This is also so for a track that has a clear part and a protected part. `probe`, `decode`, `qc` and the other commands that open a container do the same. [Protected files](../../concepts/protected-files.md) tells which protections `forge` can read, and gives the form of the list of keys.

For MPEG-TS, the output is the PES payloads in sequence. A payload is not always one access unit. The status line does not show the sample rate or the channels, because the PMT does not have them.

#### `fmp4`

`fmp4` writes an init segment and one media segment for each fragment. It also writes an HLS media playlist, an HLS master playlist and a DASH MPD for the same segments. `[frames_per_fragment]` is 48 access units by default, which is 1.5 s at 48 kHz.

For Atmos, the command writes all the signals automatically:

- `CHANNELS="<N>/JOC"` in the HLS playlists
- the `EC3_ExtensionType` and `EC3_ExtensionComplexityIndex` descriptors in the MPD (ETSI TS 103 420 clause D.2)
- the `ceao` brand on the segments (Annex E).

Each representation also gives its channel configuration with the Dolby scheme of TS 102 366 clause I.1.2.1. `fallback-51` also writes the 5.1 version.

An AC-4 stream, elementary or in MP4, becomes a CMAF track as ETSI TS 103 190-2 Annex H specifies:

- Each fragment starts at an I-frame. A fragment ends at the first I-frame after `frames_per_fragment` frames.
- The flags of each sample that is not an I-frame are in the list of samples.
- The time scale is from Table E.1 (240 000 at 29.97, 59.94 and 119.88 fps).
- The brands are `ca4m` and `ca4s`.
- The manifests have the codecs parameter, the channel configuration (Table G.1 of Annex G, or the Dolby 2015 scheme) and the frame rate. These are for the presentation with the widest compatibility.

If Annex H.1.2 does not permit the stream in a CMAF track, `fmp4` refuses it and names the rule.

#### `ts` broadcast profiles

ATSC and DVB have different signals for AC-3 and E-AC-3 in MPEG-TS, and the two are not compatible. The output has a PAT, a PMT and one audio PID with PES packets. The third argument selects the profile. AC-4 has the DVB profile only (EN 300 468 Annex D.7), and `ts` refuses `atsc` for it.

```bash
forge ts programme.ec3 programme.ts atsc
```

There is also a third profile, `bluray`. It writes `stream_type` `0x81` for AC-3, `0x84` for E-AC-3 and `0x83` for TrueHD, with an `HDMV` registration descriptor. It has no service data, so `mainid=` and `asvc=` are refused ([Blu-ray files](#blu-ray-files)).

| | `dvb` (default) | `atsc` |
|---|---|---|
| AC-3 `stream_type` | `0x06` (PES private data) | `0x81` (A/52 Annex A §A4.1) |
| E-AC-3 `stream_type` | `0x06` | `0x87` (A/52 Annex G §G3.1) |
| AC-3 descriptor | `AC3_descriptor`, tag `0x6A` (ETSI EN 300 468 Table D.6) | `AC-3_audio_stream_descriptor`, tag `0x81` (A/52 Table A4.1) |
| E-AC-3 descriptor | `enhanced_AC-3_descriptor`, tag `0x7A` (Table D.7) | `E-AC-3_audio_descriptor`, tag `0xCC` (A/52 Table G.1) |

These fields of the descriptor come from the bit stream:

- the service type (`bsmod`) and `bsid`
- the channel mode and the number of rendered channels
- the surround mode (`dsurmod`)
- the mixing metadata and the independent substreams.

Two values are not in a bit stream, because they describe the *relation* between the services of a multiplex. They are only in the output if you give them:

| Option | Meaning |
|---|---|
| `mainid=<0-7>` | The number of this **main** service |
| `asvc=<mask>` | The main services that this **associated** service can play with. Give a decimal mask, a `0xNN` mask, or a list of numbers (`asvc=0,2`). |

`ts` compares them with the `bsmod` of the stream (Table 5.7). `asvc=` for a main service, or `mainid=` for an associated service, is a usage error.

```bash
forge ts commentary.ac3 commentary.ts atsc asvc=0,2
```

When you read a `.ts` file (`iclforge::containers::mpegts::demux` or `Reader`), the same descriptor goes into `ReadStream::service`. For the data that you get back, see [Muxing and sinks](../../library/muxing-and-sinks.md#demuxing-iclforgecontainersmpegtsdemux-iclforgecontainersmpegtsreader).

### Live & hardware

These commands need the capture, passthrough, monitor or spatial backend of the platform. For what has a test on real hardware, see [Windows](../../platforms/windows.md), [Linux](../../platforms/linux.md), [Raspberry Pi](../../platforms/raspberry-pi.md), [macOS](../../platforms/macos.md) and [Android](../../platforms/android.md).

| Command | What it does |
|---|---|
| `devices` | Lists the capture devices: microphones, and the loopback of playback devices. If there are MIDI inputs or game controllers for `live positions=`, it lists them too. |
| `outputs` | Lists the output devices, and shows which of them accept AC-3 or E-AC-3 passthrough |
| `identify` | Plays noise on one speaker at a time (see [`identify`](#identify-hearing-which-speaker-a-channel-reaches)) |
| `record` | Captures from a device to a file and shows the levels |
| `play` | Sends a file to a receiver as IEC 61937 in exclusive mode |
| `monitor` | Decodes a file and plays it on an ordinary output |
| `spatial` | Plays the objects of an E-AC-3 stream through the spatial renderer of the platform. Windows only (see [`spatial`](#spatial-objects-on-the-platform-renderer)). |
| `live` | Captures, encodes and writes a file. At the same time, it can monitor the audio and send it to a receiver. |

`play` and `monitor` read an elementary stream or a container.

#### `record`

`layout=` and `codec=` set the output: a layout up to 7.1.4 in AC-3 or E-AC-3, or mono, stereo, 5.0 or 5.1 in AC-4. `container=` sets the container, and `watchdog=` sets how long a device can be silent.

If the device supplies IEC 61937 bursts and not PCM, `record` writes the **elementary stream**. It finds this in a quarter of a second. See [Passthrough capture](#passthrough-capture).

#### `play` and `monitor`

`play` finds AC-3 or E-AC-3 from `bsid`. An AC-3 core with E-AC-3 dependent substreams plays as E-AC-3. If you give a `device_index`, it changes the format when the device does not accept it (see [Following the sink](#following-the-sink)). We did not find a receiver that accepts AC-4 over IEC 61937. Thus `play` decodes AC-4 and plays it as PCM, the same as `monitor`. With `follow=off`, it refuses AC-4 (exit `4`).

`monitor` plays these parts of a stream:

- **An Atmos stream:** the 5.1 **bed**, with the number of objects in the report. This is what a decoder without Atmos plays. For the audio of the objects, use `decode` with `objects_dir`.
- **An AC-4 stream:** the presentation that `presentation=` and the other options select. The options for the output level, DRC, dialogue enhancement and downmix are the same as for `decode`. If the device has fewer channels, `monitor` folds with the downmix of the stream. `monitor` and `play` do not render the objects of AC-4. `decode` and Hearth do.
- **An E-AC-3 stream with more than one programme:** one programme, from `programme=<0..7>` or the first. `play` sends the same programme to a receiver, with the substream number 0.

#### `live`

`live` has all the options of `record`. It also has a second capture device (`capture2=`), object slots (`objects=`, `map=`) and a 5.1 AC-3 stream for a receiver that accepts only AC-3 (`downmix=`).

`monitor_device` and `passthrough_device` accept these values. You can use none, one or the two:

| Value | Meaning |
|---|---|
| `-2` | Off (the default) |
| `-1` | The default output device |
| 0 or more | A number from `outputs` |

The mode has two values:

- `channels` (the default) encodes the captured channels onto `layout=`. The default is stereo, and the maximum is 7.1.4. It uses the direction of each channel, the same as `encode`.
- `atmos` makes each captured channel an object and pans it into a 5.1 bed. The objects move in each frame, the same as with the `atmos` command. With `positions=`, they get their positions from a live source. The stream is E-AC-3 with the structure of TS 103 420, or [AC-4 objects](metadata-options.md#ac-4-objects-in-a-live-session) with `codec=ac4`. This mode refuses `layout=` and `codec=ac3`.

**Containers.** `record` and `live` write each container **while the capture runs**. They use the memory of one frame, or of one fragment for `fmp4`. If a device stops, the session ends with exit `5`, and the captured audio stays on the disk. For all the rules, and for `codec=ac4`, see
[Options & grammars](metadata-options.md#recordlive-options-record-live-container-layout-codec-watchdog).

**Objects.** The number of object slots is set at the start of the session. `objects=<N>` sets the number, and `map=` connects the capture channels to the slots. A slot without a channel is silent. See [Options & grammars](metadata-options.md#objects-and-map-modeatmos).

**TrueHD.** `live codec=truehd` writes the channels of the device without a loss. See [Options & grammars](metadata-options.md#truehd-in-a-live-session).

**A receiver that accepts only AC-3.** If the session makes E-AC-3 or AC-4, `live` sends a parallel 5.1 AC-3 encode to the receiver. The file and the monitor get the full stream. `downmix=off` stops this.

**Live object positions.** `positions=<source>` gets the positions of the objects from an external source. It is only for `mode=atmos`:

| `positions=` | Source |
|---|---|
| `osc:[<bind>:]<port>` | OSC 1.0 over UDP: a show-control system, a DAW or a different sender |
| `midi:<device>` | [Control changes from a MIDI input](#positions-from-midi) |
| `gamepad:<device>` | [A game controller](#positions-from-a-game-controller), one object at a time |

`<device>` is a number or a part of a name from `forge devices`. On Linux, it can also be the path of a device node (`/dev/snd/midiC1D0`, `/dev/input/js0`).

**OSC.** `<bind>` selects the network interface:

| `<bind>` | Address |
|---|---|
| `local` | `127.0.0.1`, this computer only (the default) |
| `any` | `0.0.0.0`, all the network interfaces. Each computer that can connect to this one can then send positions. |
| An IPv4 address | That address |

A host name is not permitted, because the program does no DNS lookup. `<port>` is 1 to 65535.

```text
positions=osc:9000                 # loopback, port 9000 (the default bind)
positions=osc:any:9000             # every interface
positions=osc:192.168.1.50:9000    # bind to one specific local address
```

These are the OSC addresses. `<n>` is the number of the object, and the first object is 0:

| Address | OSC type tag | Arguments |
|---|---|---|
| `/object/<n>/xyz` | `,fff` | x, y, z (float32), with the same axes as [the scene file](#synthesis-generate-a-stream-from-nothing) (see also [Library → Spatial & Atmos](../../library/spatial-and-atmos.md)) |
| `/object/<n>/gain` | `,f` | A linear gain (float32), not dB |
| `/object/<n>/lfe` | `,f` | A linear `lfe_send` (float32) |
| `/object/<n>/release` | `,` | None. The object goes back to its start position. |

These rules apply:

- The program ignores and counts a message with a different address, or with incorrect arguments. The session continues.
- If `/gain` or `/lfe` comes before the first `/xyz` of an object, it applies when the position comes.
- If the port is not available, the program refuses the session (exit `4`). It does not use the usual movement, because the file would then have an incorrect scene. This is different from the monitor and the passthrough, which have no effect on the file.
- An object without a message stays at its start position, with the usual gain (`0.7 / sqrt(N)`). The start positions are apart from each other, because JOC cannot separate objects in the same direction.

The status lines at the start and the end show what occurred:

```text
positions: OSC on 127.0.0.1:9000, objects 0-3 (/object/<n>/xyz|gain|lfe|release)
...
positions: 812 datagrams, 796 updates applied, 12 dropped
```

**To test it,** use an OSC 1.0 sender such as TouchOSC or a DAW, or this Python code:

```python
import socket, struct

def osc_xyz(obj, x, y, z):
    addr = f"/object/{obj}/xyz".encode() + b"\0"
    addr += b"\0" * (-len(addr) % 4)          # pad to a 4-byte boundary
    tags = b",fff\0\0\0\0"                    # ",fff" padded the same way
    return addr + tags + struct.pack(">fff", x, y, z)

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.sendto(osc_xyz(0, 0.8, 0.2, 0.0), ("127.0.0.1", 9000))
```

```bash
forge live out.ec3 0 60 192 -2 -2 atmos positions=osc:9000
```

The command starts a session of 60 seconds that listens on port 9000. The Python code moves object 0 to `x=0.8, y=0.2, z=0.0`, which is at the front right, at the height of the listener.

#### Positions from MIDI

MIDI channel 1 is object 0, channel 2 is object 1, and so on. Each control change moves one axis:

| Controller | Function |
|---|---|
| 16, 17, 18 (General Purpose 1 to 3) | x, y and z, with the same ranges as OSC. 64 is the middle of the room. |
| 48, 49, 50 | The least significant halves of those three, for a sender with 14-bit controls |
| 7 (Channel Volume) | The gain, 0 to 1 |
| 19 (General Purpose 4) | The LFE send, 0 to 1 |
| 121 (Reset All Controllers) | The object goes back to its start position |

The program ignores and counts all other controllers, and a channel without an object. An axis without a message stays at its start position.

```bash
forge devices                                              # MIDI inputs (live mode=atmos positions=midi:<idx>)
forge live out.ec3 0 60 384 -2 -2 atmos positions=midi:0
forge live out.ec3 0 60 384 -2 -2 atmos positions=midi:nanokontrol
```

- **Linux:** the program reads the raw MIDI node of the kernel. It does not need the ALSA library. Only one program at a time can use the port. If a DAW has only a sequencer port, use the `snd-virmidi` module.
- **Windows:** the input is a WinMM input.
- **macOS:** the input is a CoreMIDI source.

#### Positions from a game controller

| Control | Function |
|---|---|
| Left stick | Moves the object across the room. Up is to the front. |
| Right stick | Moves the object up and down |
| Shoulder buttons | Select the next or the previous object |
| B (circle), the button on the right | The object goes back to its start position |

A stick sets a speed. At its limit, the object goes from wall to wall in two seconds. When you release the stick, the object stays at its position. The status line shows the selected object.

- **Linux:** the program reads the joystick interface (`/dev/input/js*`).
- **Windows:** the program reads XInput. A controller that is not an Xbox type needs a driver for this.
- **macOS:** the program reads the controller as a HID device.

These rules apply to MIDI and game controllers:

- If the device disconnects, the session continues, and each object keeps its last position. A status line tells you, and the program opens the device again when it is back.
- If the device is not there at the start, the program refuses the session, the same as for an OSC port in use.

There is no recorded test with a MIDI device or a game controller. The tests write to a stand-in for the device node on Linux. For Windows and macOS, CI only compiles the code.

### `identify` — hearing which speaker a channel reaches

`identify` tests if each channel goes to the correct speaker. It plays pink noise on one channel at a time, at the level of the test tone of an AVR. For the LFE, the noise is from 30 to 80 Hz. The command prints the channel and the output of each burst:

```bash
forge identify                       # the default endpoint, its own speakers, 2 s each
forge identify 0 7.1.4 3             # endpoint 0 from 'outputs', a 7.1.4 layout, 3 s each
forge identify 0 - 2 1,0,2,3,4,5     # the same, with the front pair swapped
forge identify 0 5.1 2 - -30         # quieter: -30 dB RMS instead of -20
```

The command opens the stream with the number of channels of the **device**, and not of the programme. A routing patch gives the output of each channel (`iclforge::audio::PcmOutput`, `iclforge::render::Routing`). Thus an HDMI device with eight channels gets eight outputs, and no mixer changes them. If a channel has no output, the report shows `not patched`.

If the backend gives the speaker mask of the device, the command makes the patch from it. For example, a 5.1 programme on a 7.1 device goes to the front, centre, LFE and **side** outputs, and the rear pair is silent. `layout` with the value `-` uses the speakers of the device. A named layout shows which channels the device cannot play.

If you hear a tone from a different speaker than the line shows, the room does not agree with the patch. Give your own patch, with one value for each channel: the number of an output, or `-`.

### `spatial` — objects on the platform renderer

`spatial` decodes the object layer of an E-AC-3 stream. It sends each object with its OAMD position to the spatial renderer of the operating system. On Windows, this is `ISpatialAudioObjectRenderStream`, through `iclforge::audio::SpatialObjectSink`. Linux, macOS and Android have no such backend, and there the command shows that it is not available.

```bash
forge spatial programme.ec3       # the default endpoint
forge spatial programme.ec3 2     # an index from 'forge outputs'
```

The command refuses these before it decodes:

- An AC-3 input, because only E-AC-3 has the object layer. The error tells you to use `monitor`.
- An AC-4 input (exit `2`), because `spatial` does not read the objects of AC-4.
- A device without a spatial format (`GetMaxDynamicObjectCount` is zero, exit `4`). The command does not change to an ordinary output, because that is the function of `monitor`.

**The positions.** Each dynamic object has its own position, which the command converts from the room of TS 103 420 §4.2.1 to metres from the listener. The LFE of the bed is a static object, because §6.3.2.2 does not make it a JOC output.

The directions are exact. The distances are not, because OAMD gives no size for the room. The command uses a small room: 2 m to each wall, and 1 m to the ceiling and the floor.

At the start, the session shows the number of objects and the device. At the end, it shows the access units, the active dynamic objects and the underruns.

**The options.** `spatial` has the decode options of `decode` and `monitor`, such as `drc=`, `heavy`, `conceal=`, `fast-imdct=off`, `verify-objects` and `gate-objects`. With `gate-objects`, a frame that does not verify plays as the bed. Two options have no effect: `fast-mdct=off` and `joc-domain=`. The JOC reconstruction always uses the defaults.

Do not use `channels=` and `downmix=` with this command. They have no function for objects. The command gets the LFE from the last decoded channel, and a fold changes that channel. There is no recorded test of the result.

**Tests.** The [Windows](../../platforms/windows.md#audio-backend-wasapi) page shows what has a test on hardware. The command played an Atmos stream of this project on a device with Windows Sonic. The refusal of a device without a spatial format has a test on two devices. There is no recorded listening test of the positions.

### Following the sink

When you give a `device_index` to `play`, it finds out which formats the device accepts. Where the backend can read them, it uses the CEA-861 Short Audio Descriptors in the EDID or ELD of the device. At this time, only ALSA supplies them (see [Linux](../../platforms/linux.md)). For the other backends, it uses the live probe of `outputs`, and tells you on stderr.

If the device does not accept the source format, `play` changes it:

- **E-AC-3 on a device that accepts only AC-3.** `play` transcodes the stream to AC-3 in a temporary file, and plays that. The result is the same as with `forge transcode`, and thus keeps the dialnorm, `compr` and the mix metadata. An optical link can carry AC-3 up to 640 kbit/s, but not PCM with more than two channels.
- **A device that accepts neither AC-3 nor E-AC-3.** `play` decodes the stream to PCM, the same as `monitor`. It folds the programme to the number of channels of the device, as §7.8 specifies.
- **A device that also does not accept PCM.** `play` refuses the stream.

`follow=off` stops these changes, and `play` refuses the stream. Use it for a script that must get an error. Without a `device_index`, `play` does not examine the default device, and `follow=` has no effect.

**TrueHD.** If the device does not accept MAT, `play` plays the decode, or AC-3 for a device whose PCM is stereo. `follow=off` refuses the stream.

AC-4 does not use these rules. `play` always decodes it to PCM on an ordinary output, and refuses it with `follow=off` (exit `4`).

```bash
forge play programme.ec3 2 follow=off   # refuse instead of adapting
```

### Passthrough capture

If a device receives IEC 61937, it supplies the bursts as ordinary PCM. No capture API shows that the data is Dolby Digital. An encode of these samples would give noise. Thus `record` and `live` look for the bursts in the first quarter of a second. A burst has a `Pa` and `Pb` preamble in each period, with a `0x0B77` syncframe after it.

- **`record`** then writes the elementary stream, with the same bits as the source. The `bitrate` argument has no effect. The recording starts at the first burst. The capture can have a sample rate that AC-3 cannot encode, such as 192 kHz, which is the E-AC-3 carrier rate for 48 kHz.
- **`live`** stops with an error that names `record` and `unspdif`. A live session mixes, resamples and pans the audio, and you cannot do that with burst data.

For a capture that is already in a file, use `unspdif`.

There is no recorded test with an HDMI or S/PDIF capture device (see [Windows](../../platforms/windows.md#audio-backend-wasapi)). The burst format has a test in the two directions against the `spdif` muxer of FFmpeg.

### Self-description & scripting

| Command | What it does |
|---|---|
| `help` | Shows all the usage text. With the name of a command, it shows that command and its options only. `help exit-codes` shows the exit codes. |
| `man` | Writes a man page (section 1) to stdout. `cmake --build` writes it to `forge.1`, and `cmake --install` puts it into `share/man/man1`. |
| `completions` | Writes a completion script for `bash`, `zsh`, `fish` or `powershell` to stdout. The install puts the scripts into the usual directory of each shell. The Homebrew formula installs the bash and fish scripts. |

All three come from the same table of commands. `forge <command> --help` (or `-h`) is the same as `forge help <command>`. It operates also if the other arguments are not correct.

Each command also has `quiet` (no status output) and `verbose` (always shows the progress line on stderr). See
[Options & grammars](metadata-options.md#common-options-every-command-quiet-verbose-decryption-keys).

### Exit codes

| Code | Meaning |
|---|---|
| `0` | Success |
| `1` | Usage: an incorrect or missing argument, an unknown command or option, or a configuration that the encoder cannot make |
| `2` | Input: a missing file, a file that the program cannot read, or a stream that is not valid |
| `3` | Output: the program could not make, write or complete the file |
| `4` | Not available: this build or this computer cannot do the command |
| `5` | Runtime: the run started and then failed. Examples are a device that stopped, or a measurement with no audio to measure. |
| `6` | A QC gate failed |
| `7` | Internal: an exception came out of a command |

`forge help exit-codes` prints this table. For full descriptions and an example with `qc`, see [Options & grammars](metadata-options.md#exit-codes).

## Next

[Options & grammars](metadata-options.md): the options of the commands, and the `layout`, `tools` and `vbr` arguments.
