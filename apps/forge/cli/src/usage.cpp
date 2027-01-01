#include "usage.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <fmt/base.h>
#include <fmt/format.h>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/ac3/encoder/assignment.hpp"
#include "iclforge/ac3/encoder/plan.hpp"
#include "iclforge/ac3/meta/qc.hpp"
#include "iclforge/ac3/meta/drc.hpp"
#include "iclforge/ac3/version.hpp"
#include "exit_codes.hpp"

namespace forge_cli {

namespace plan = iclforge::ac3::plan;

namespace {

// Every option token parse_options() accepts, in the order the help prints
// them, with the value grammar the completion scripts suggest. This is the
// list the man page's OPTIONS section and all four completion scripts are
// generated from.
//
// It is a second statement of what parse_options() accepts (that function is
// one long if-chain over `key`, with no list to read), so it can drift. Two
// things hold it: parse_options' own unknown-option path prints
// print_meta_usage(), which is generated from the same prose the entries here
// describe, and apps/forge/cli/tests's completion test asserts every bare (valueless)
// token below is actually accepted by a real invocation. A key= token cannot
// be checked that cheaply - its value grammar differs per option - so those
// are checked by eye against parse_options when either changes.
struct OptionToken {
    std::string_view spelling;  // "drc=" for a key=value option, "couple" for a bare flag
    std::string_view summary;
};

constexpr std::array<OptionToken, 177> kOptionTokens{{
    {"couple", "use channel coupling in each encode of this command"},
    {"heavy", "§7.7.2 heavy compression"},
    {"heavy2", "Ch2's own heavy compression (layout 1+1)"},
    {"mixmeta", "E-AC-3: emit the mixmdate group (Table E1.2)"},
    {"keep-partial", "keep a failed run's already-encoded frames as <name>.partial.<ext>"},
    {"sign-objects", "write a keyed EMDF object signature (needs signing-key=)"},
    {"verify-objects",
     "check the EMDF object signature of each frame, and stop if one is not correct"},
    {"gate-objects",
     "play the objects of the frames with a correct EMDF signature, and the bed of the others"},
    {"sign-content",
     "ac4-encode/atmos-encode: sign the AC-4 file with your own key and chain (needs "
     "content-key=, content-chain=)"},
    {"verify-content",
     "decode/ac4-verify: stop unless the AC-4 content signature, its chain and an anchor are "
     "correct. The nonce must be 128 bytes, and the publisher UUID must be there (CS spec 5.3). "
     "With expect-publisher-uuid=, it must be one of those."},
    {"check-content",
     "decode/ac4-verify: print the results of the checks of the AC-4 content signature, and "
     "continue. The certificates must be valid at the signed date, unless verify-time= gives a "
     "different time."},
    {"unanchored-ok",
     "with verify-content: also accept a correct signature whose chain gets to no trust-anchor= "
     "or pin="},
    {"content-key=", "your private key for the AC-4 content signature (PEM or DER, P-256)"},
    {"content-chain=", "the certificates for content-key=, in one file; repeat it for more"},
    {"trust-anchor=",
     "a certificate that you trust as the top of a content signature chain; repeat it for more"},
    {"trust-key=",
     "a P-256 public key (PEM or DER) that you trust to sign content. A chain is anchored if its "
     "signing certificate has this key. Repeat it for more."},
    {"pin=",
     "the SHA-1 (40 hex) or SHA-256 (64 hex) fingerprint of a certificate that you trust, at "
     "each position in the chain"},
    {"leaf-title=", "the title of the signing certificate (default Code/Content Signer), or any"},
    {"signed-date=",
     "the date in a content signature, YYYY-MM-DDTHH:MM:SS UTC. The default is now, as CS spec "
     "5.3 asks. A different date gives a warning."},
    {"publisher-uuid=",
     "ac4-sign/sign-content: the UUID of your publisher account, for the publisherUUID of the "
     "signature (CS spec 5.3). The signing certificate does not have it. Without it, there is a "
     "warning."},
    {"expect-publisher-uuid=",
     "decode/ac4-verify: a publisher account UUID that you accept; repeat it for more. A "
     "different UUID is a finding in ac4-verify, and verify-content refuses it. Without this "
     "option, the report only shows the UUID."},
    {"publisher-name=",
     "ac4-sign/sign-content: your legal name or trade name, for the publisherName of the "
     "signature"},
    {"product-id=", "ac4-sign/sign-content: your product identifier, a whole number (default 0)"},
    {"product-name=",
     "ac4-sign/sign-content: the product name that goes with the signing credentials"},
    {"wrapper-name=", "ac4-sign/sign-content: the name of the PACE wrapper binary, if you use one"},
    {"os-name=",
     "ac4-sign/sign-content: the operating system of the computer that signs, for the osName of "
     "the signature"},
    {"os-version=",
     "ac4-sign/sign-content: the version of the operating system of the computer that signs"},
    {"os-description=",
     "ac4-sign/sign-content: a description of the operating system of the computer that signs"},
    {"verify-time=", "when every certificate must be valid: now (default; signed for check-content), signed, ignore, or YYYY-MM-DDTHH:MM:SS UTC"},
    {"mix-lfe", "decode/monitor: fold the LFE into the §7.8 output-stage downmix too"},
    {"mix-lfe=",
     "decode/monitor: on, or off to keep the LFE out of a downmix. For AC-4, the default is on."},
    {"karaoke",
     "decode/monitor: play an AC-3 or E-AC-3 karaoke stream (Annex C) as a karaoke-aware decoder "
     "does, in L, C, R. play, spdif and spatial send the stream without it, and tell you so."},
    {"karaoke=", "decode/monitor: on or aware; none, v1, v2 or v1+v2 for the karaoke-capable decoder's vocals; off (the default)"},
    {"karaoke-melody=",
     "decode/monitor: the level of the guide melody in the capable decoder, relative to Table "
     "C.2.3, -24 (off) to 12 dB (default 0)"},
    {"karaoke-v1=",
     "decode/monitor: the level of V1 in the capable decoder, relative to Table C.2.3, -24 (off) "
     "to 12 dB (default 0)"},
    {"karaoke-v2=",
     "decode/monitor: the level of V2 in the capable decoder, relative to Table C.2.3, -24 (off) "
     "to 12 dB (default 0)"},
    {"fast-mdct", "names the default forward MDCT (the fast §7.9.4 path)"},
    {"fast-imdct", "names the default inverse MDCT (the fast §7.9.4 step 3)"},
    {"strict",
     "decode: exit 2 if a frame or unit was lost after the first one that decoded. The output "
     "still has all that decoded. A lost unit is an AC-4 frame that waits for an I-frame, a "
     "concealed unit, a TrueHD unit that a lenient decode dropped, or a last frame that is cut "
     "off. Without strict, such a decode exits 0 with a warning."},
    {"quiet", "print no status: only the errors and the payload"},
    {"verbose", "always print the progress line on stderr"},
    {"decryption-keys=", "a file with your decryption keys, for a protected input"},
    {"decryption-key=", "one decryption key for a protected input, <key ID>:<key>; repeat it for more"},
    {"drc=", "§7.7.1 DRC profile (encode) or partial-compression scale (decode)"},
    {"drc2=", "Ch2's own DRC profile (layout 1+1)"},
    {"ceiling=", "heavy compression's peak ceiling, dBFS"},
    {"ceiling2=", "Ch2's heavy-compression peak ceiling, dBFS"},
    {"dialogue=", "where heavy compression puts dialogue, dBFS"},
    {"dialogue2=", "Ch2's heavy-compression dialogue target, dBFS"},
    {"dialnorm=", "auto, or 1..31 (§5.4.2.8); AC-4: 0..31.75 in steps of 0.25"},
    {"dialnorm2=", "Ch2's own dialnorm, auto or 1..31 (§5.4.2.16)"},
    {"cmixlev=", "-3, -4.5 or -6 (Table 5.9)"},
    {"surmixlev=", "-3, -6 or off (Table 5.10)"},
    {"lfemix=", "0..31 or off (§E2.3.1.11); ac4-encode: +5.5..-25.5 dB or off"},
    {"dmixmod=", "ltrt, loro or none (Table D2.2); ac4-encode: pl2 besides"},
    {"mode=", "performance (default) or reference - both transforms at once"},
    {"dither=", "off pins §7.3.4 dithflag at 0 wherever this command encodes"},
    {"joc-domain=", "atmos*/decode: mdct estimates JOC over 256 MDCT bins, not §7.1's QMF"},
    {"numblkscod=", "atmos* encode: 0-3 (default 3), §E2.3.1.4 short syncframes of 1/2/3/6 blocks"},
    {"search=",
     "AC-3 encode, and eac3-encode with CBR: the search of the bit allocation; off is the "
     "default"},
    {"fgaincod=", "encode: auto (default) or 0..7, one fast gain (§7.2.2.4) for the full encode"},
    {"verify",
     "eac3-encode, truehd-encode and truehd-atmos: decode each access unit after its encode, and "
     "compare the two"},
    {"channels=",
     "decode/monitor: 2 or 1 apply the output stage of §7.8. as-coded (default) does nothing. "
     "decode of AC-4: 5.1 folds a 7.X stream to 5.X."},
    {"ltrt-phase=", "decode/monitor: off skips §7.8.2's real 90° surround phase shift"},
    {"drcmode=", "decode/monitor: line or rf, §7.7's two named consumer DRC modes; AC-4: a DRC decoder mode"},
    {"output-level=", "decode of AC-4: the output level in dBFS for the dialnorm (Lout)"},
    {"dialogue-enhancement=",
     "decode of AC-4: make the dialogue 0 to 12 dB louder. The stream sets the maximum."},
    {"decoding=", "decode of AC-4: full (default) or core, the immersive element's 5.X.2 core"},
    {"speakers=", "decode of AC-4: 5.1, 5.1.2, 5.1.4, 7.1, 7.1.2 or 7.1.4, an immersive element's layout"},
    {"truehd-presentation=",
     "decode, levels and loudness of TrueHD or MLP: the substreams to read: best (the default), "
     "2ch, 6ch, 8ch or all. qc: the presentation for the preset gates: best, 2ch, 6ch or 8ch."},
    {"truehd-render=",
     "decode of a TrueHD Atmos stream with truehd-presentation=all: render the objects to this "
     "speaker layout, and write that as the output WAV. The layout is a name such as 7.1.4, or a "
     "list such as L,R,C,LFE,Ls,Rs,Lrs,Rrs (provisional)."},
    {"truehd-bed=",
     "truehd-atmos: the 7.1 bed as a WAV, with the length and rate of the objects. The channel "
     "mask gives the speakers. Without a mask, the order is L R C LFE Ls Rs Lrs Rrs. Without "
     "this option, the renderer puts the objects on 7.1 for the bed."},
    {"truehd-objects-lfe=",
     "truehd-atmos: on (the default) uses the first channel of the objects WAV as the LFE. off "
     "makes each channel an object."},
    {"truehd-check=",
     "decode, levels and loudness of TrueHD or MLP: strict (the default) stops at the first "
     "failed check. lenient counts them."},
    {"truehd-reading=",
     "decode of TrueHD or MLP: a different reading of an open point in the specification, to "
     "compare the two. The values are seed-shr7-32, zero-histories, shift-by-position and "
     "fold-by-position (ERRATA.md question 101)."},
    {"truehd-downmix=",
     "truehd-encode: none (the default) keeps the first two channels as substream 0. standard "
     "makes a stereo and a 5.1 downmix, and the later substreams undo it exactly."},
    {"truehd-downmix-gains=",
     "truehd-encode: the four gains of the downmix, in dB, 0 to -60 or off. They are for C, for "
     "Ls and Rs, for LFE, and for Lrs and Rrs (default -3,-3,off,-3)."},
    {"truehd-core=",
     "ts, remux, truehd-encode and truehd-atmos with an .m2ts output of TrueHD: the AC-3 core of a "
     "Blu-ray track, for a player without TrueHD. Give an AC-3 file at 48 kHz, or a bit rate in "
     "kbit/s (448, 640) to encode one from the stream."},
    {"truehd-restart=", "truehd-encode: access units between restart headers, 1 or 8 to 4096 (default 128)"},
    {"truehd-peak-rate=",
     "truehd-encode: the maximum rate that the stream declares, kbit/s (default 18000)"},
    {"truehd-rate-check=",
     "truehd-encode: strict (the default) refuses a stream that is too large for the peak rate. "
     "lenient writes it and counts."},
    {"truehd-rate-mode=",
     "truehd-atmos: strict (the default) refuses a stream that does not fit. shape removes low "
     "bits from the object channels of substream 3, one at a time, in the restart intervals that "
     "do not fit. The 7.1 bed does not change. This is provisional, and has a loss for the "
     "objects."},
    {"truehd-shape-bits=",
     "truehd-atmos with truehd-rate-mode=shape: the maximum number of low bits to remove from "
     "the objects of an interval, 0 to 16 (default 8)"},
    {"truehd-bitrate=",
     "truehd-encode, truehd-atmos: keep the stream to this bit rate in each 75 ms, kbit/s, 1000 "
     "to 100000 (default: the peak rate). probe detail=rate: run the arrival model at this rate."},
    {"truehd-major-sync=",
     "truehd-encode, truehd-atmos: access units between major syncs. 0 (the default) is one at "
     "each restart header. Other values are a multiple of truehd-restart=."},
    {"truehd-evo-frames=",
     "truehd-atmos: which metadata frames (one each 1536 samples) get an evolution frame: all "
     "(the default), every:N, first or none. A stream has no Dolby signature. If a licensed "
     "decoder reads two frames with a wrong tag, one after the other, it reports an error."},
    {"truehd-fir-order=",
     "truehd-encode: the largest FIR prediction order, 0 (off) to 8 (the default)"},
    {"truehd-matrix=",
     "truehd-encode: on (the default) or off, a primitive matrix that decorrelates pairs of "
     "channels"},
    {"truehd-stereo-mode=", "truehd-encode: stereo (the default), ltrt or headphone, the 2 channel mode the stream declares"},
    {"truehd-dialnorm-2ch=",
     "truehd-encode and metadata: the dialogue norm of the 2 channel presentation, 0 to 63 (TH "
     "spec 12.5; provisional, with no reference)"},
    {"truehd-dialnorm-6ch=", "truehd-encode and metadata: the 6 channel presentation's dialogue norm, 0 to 31 (-n dBFS; provisional)"},
    {"truehd-dialnorm-8ch=", "truehd-encode and metadata: the 8 channel presentation's dialogue norm, 0 to 31 (-n dBFS; provisional)"},
    {"truehd-mix-level-2ch=",
     "truehd-encode and metadata: the mix level of the 2 channel presentation, 0 to 63 (the "
     "specification gives no unit; provisional)"},
    {"truehd-mix-level-6ch=", "truehd-encode and metadata: the 6 channel presentation's mix level, 0 to 63 (provisional)"},
    {"truehd-mix-level-8ch=", "truehd-encode and metadata: the 8 channel presentation's mix level, 0 to 63 (provisional)"},
    {"truehd-source-format-6ch=",
     "truehd-encode and metadata: the source format of the 6 channel presentation, 0 to 31 (the "
     "specification gives no table; provisional)"},
    {"truehd-source-format-8ch=", "truehd-encode and metadata: the 8 channel presentation's source format, 0 to 63 (provisional)"},
    {"truehd-control-2ch=",
     "truehd-encode and metadata: on or off, the control-enabled bit of the 2 channel "
     "presentation (the specification does not tell its function; provisional)"},
    {"truehd-control-6ch=", "truehd-encode and metadata: on or off, the 6 channel presentation's control-enabled bit (provisional)"},
    {"truehd-control-8ch=", "truehd-encode and metadata: on or off, the 8 channel presentation's control-enabled bit (provisional)"},
    {"truehd-heavy-drc-start-up-gain=", "truehd-encode and metadata: the heavy DRC start-up gain, -32 to 31 (TH spec 12.3; provisional)"},
    {"truehd-drc-start-up-gain=", "truehd-encode and metadata: the DRC start-up gain, -64 to 63 (TH spec 12.3; provisional)"},
    {"presentation=", "decode of AC-4: the presentation at this position of the table of contents"},
    {"presentation-id=", "decode of AC-4: the presentation with this presentation_id"},
    {"language=", "decode of AC-4: prefer the presentation in this language, a BCP 47 tag"},
    {"associated=",
     "decode of AC-4: prefer the presentation with this associated audio service. decode and "
     "monitor of E-AC-3: mix that programme into the main one (§E3.10). Give a substream id "
     "0..7, or a service name for its bsmod."},
    {"dialogue-gain=",
     "decode of AC-4: g_dialog, the level of the dialogue relative to the music and effects, dB"},
    {"associated-gain=",
     "decode of AC-4: g_assoc, the level of the associated audio, 0 dB or less. decode and "
     "monitor of E-AC-3: the same for the programme of associated=."},
    {"headphones",
     "decode of AC-4: the listener has headphones. This selects their DRC mode, and "
     "presentations for headphones."},
    {"md-compat=", "decode of AC-4: the md_compat level of the decoder, 0 to 7 (default 7)"},
    {"syntax-trace=", "ac4-encode, and decode of AC-4: write each syntax element to a file"},
    {"codec-mode=",
     "ac4-encode: simple, aspx or aspx-acpl-1 to 3. For 5.1.4, also scpl, aspx-scpl or "
     "aspx-ajcc."},
    {"experimental=", "ac4-encode: tools and layouts that no external program checked"},
    {"objects=",
     "ac4-encode: a scene file that makes the channels of the WAV objects (experimental=objects)"},
    {"frame-rate=", "ac4-encode: a frame rate of Table 83 in fps, or native (2 048-sample frames)"},
    {"rate-mode=", "ac4-encode: constant, average or variable"},
    {"iframe-interval=",
     "ac4-encode: the number of frames from one I-frame to the next (default 24)"},
    {"iframes=", "ac4-encode: more I-frames, at these frames. The first frame is 0."},
    {"fragment=", "ac4-encode: an I-frame at the start of each fragment of this length in seconds"},
    {"loudness=", "ac4-encode: measure and send the loudness values, with this practice"},
    {"drc-home-theatre=", "ac4-encode: the profile of that DRC decoder mode"},
    {"drc-flat-panel-tv=", "ac4-encode: the profile of that DRC decoder mode"},
    {"drc-portable-speakers=", "ac4-encode: the profile of that DRC decoder mode"},
    {"drc-portable-headphones=", "ac4-encode: the profile of that DRC decoder mode"},
    {"loro-correction=", "ac4-encode, metadata: the Lo/Ro downmix's loudness correction, dB"},
    {"ltrt-correction=", "ac4-encode, metadata: the Lt/Rt downmix's loudness correction, dB"},
    {"height-downmix=",
     "ac4-encode of 5.1.4: front, surround or front-and-surround, where the top channels go in "
     "the downmix to 5.X"},
    {"height-gain=",
     "ac4-encode of 5.1.4: the gain of the top channels in that downmix, 0 to -12 dB or off"},
    {"dialogue-channels=", "ac4-encode: the channels of l, r and c that have only dialogue"},
    {"dialogue-stem=", "ac4-encode: a WAV file of the dialogue, in the channels of the programme"},
    {"dialogue-method=", "ac4-encode: independent, mid or cross"},
    {"dialogue-max-gain=",
     "ac4-encode: the maximum gain for the dialogue in a decoder, 3 to 12 dB"},
    {"dialogue-hybrid=",
     "ac4-encode: a hybrid dialogue enhancement. The value is the part that its waveform makes, "
     "0 to 1."},
    {"crc=",
     "ac4-encode, atmos-encode with codec=ac4: on (the default) or off, the Annex G CRC in the "
     "sync frames of a raw stream"},
    {"substream2=",
     "ac4-encode: one more input WAV file, as substream 2. substream3= to substream32= work the "
     "same."},
    {"substream2-<option>=",
     "ac4-encode: bitrate=, codec-mode=, content=, language=, dialogue-...=, enhances= and "
     "others for that substream (see 'help ac4-encode'). substream1-<option>= is for the input."},
    {"presentation1=",
     "ac4-encode: the substreams of a presentation, with commas. The first substream is 1. "
     "presentation2= to presentation64= work the same."},
    {"presentation1-<option>=",
     "ac4-encode: config=, id=, md-compat=, name=, dialnorm=, gains=, emdf= and others for that "
     "presentation (see 'help ac4-encode')"},
    {"conceal=", "decode/monitor: repeat or mute, the error concealment of §7.10 for a bad frame"},
    {"src=", "one more input file; repeat it for more (truehd-encode too, with map=)"},
    {"lyrics=",
     "encode/eac3-encode/ac4-encode: a lyrics file (.lrc, .srt, .ass, .kar), written adjacent to "
     "the stream as a UTF-8 .lrc"},
    {"lyrics-encoding=",
     "encode/eac3-encode/ac4-encode/lyrics-to-lrc: the code page of a lyrics file that is not "
     "UTF-8 or UTF-16 (windows-1252, shift-jis, gbk, big5, ...)"},
    {"overwrite=", "lyrics-to-lrc: 1 replaces the output file if there is one"},
    {"imf-title=", "imf-package: the title of the composition"},
    {"imf-base=", "imf-package: a CPL that has pictures, to add the IAB track to"},
    {"imf-language=", "imf-package: the spoken language, a BCP 47 tag; repeat it for more"},
    {"imf-kind=", "imf-package: the kind of content (feature, episode, trailer, test, ...)"},
    {"imf-app=", "imf-package: an application identifier (a URI); repeat it for more"},
    {"imf-issuer=", "imf-package: who issues the package"},
    {"map=",
     "the destination of each source channel. For truehd-encode, use TrueHD channel names, for "
     "example 0.0:L,0.1:R,1.0:C,2.0:LFE,2.1:Ls,2.2:Rs."},
    {"offset=", "<sourceIndex>:<seconds> silence before that source"},
    {"capture2=", "live: a second capture device, which follows the timing of the first"},
    {"container=", "record/live: raw, mkv, ts, spdif or fmp4"},
    {"fmp4-window=",
     "record/live container=fmp4: the number of segments in the lists; 0 keeps all of them"},
    {"layout=", "record/live: the encoded layout (default stereo)"},
    {"codec=",
     "record/live: ac3, eac3, ac4 or truehd. Without it, layout= selects the codec. transcode: the "
     "output codec, if the file name does not give it. atmos-encode/atmos-adm/atmos-iab and "
     "live mode=atmos: ac4 writes AC-4 objects (A-JOC or direct-coded), and not E-AC-3 with JOC."},
    {"coding=",
     "atmos-encode/atmos-adm/atmos-iab and live mode=atmos, with codec=ac4: ajoc (default) or "
     "direct"},
    {"watchdog=",
     "record/live: the time without audio before the session stops, in seconds (0 sets it to "
     "off)"},
    {"bed-only",
     "decode: play the 5.1 bed of an Atmos stream, and not its objects. The JOC reconstruction "
     "of §6 needs about 233 KB of memory, and the bed does not."},
    {"objects=", "live mode=atmos: the number of object slots, 1..15"},
    {"positions=", "live mode=atmos: osc:[<bind>:]<port>, midi:<device> or gamepad:<device>"},
    {"downmix=",
     "live: off refuses a receiver that accepts only AC-3, and does not send it a 5.1 downmix. "
     "decode/monitor: loro, ltrt or mono fold the output (§7.8), and auto uses the dmixmod of "
     "the stream."},
    {"follow=",
     "play: off refuses a device that does not accept the source format. Without it, play "
     "transcodes to AC-3 or plays decoded PCM."},
    {"preset=", "qc: compare the measurement with a delivery specification"},
    {"report=",
     "qc: also write the measurement and the results to a .json or .html file; repeat it for the "
     "two"},
    {"json=", "probe: write the JSON document, and not the table"},
    {"detail=",
     "probe: frames or blocks add the data of each access unit or block. TrueHD: evolution, "
     "structure, format, matrix, checks or rate."},
    {"fallback-51", "fmp4: also write the 5.1 version without objects"},
    {"insert",
     "metadata: add a field that is not in the stream (compr=, compr2=, bsmod=, dsurmod=), and "
     "do not refuse it. An E-AC-3 syncframe with a new field becomes longer by a word or two. An "
     "AC-3 syncframe uses its own padding, and the command refuses it if there is none."},
    {"insert=next-rate",
     "metadata: the same as insert, but each AC-3 syncframe moves up one bit rate to make the "
     "room. The audio does not change."},
    {"mainid=", "ts: the A/52 Annex A main service number of this service"},
    {"asvc=",
     "ts: the main services that this one goes with (A/52 Annex A). Give a mask of 0-255 or "
     "0x00-0xFF, or a list of main service numbers such as asvc=0,2."},
    {"programme=",
     "decode/qc/levels/monitor/spatial/play/transcode/spdif: the independent substream (0..7) of "
     "a stream with more than one programme. The default is the first. mkv/mp4/fmp4/ts: write "
     "only that programme, as substream 0. Without it, mp4, fmp4 and ts keep all the programmes, "
     "and mkv keeps the first."},
    {"programme2=",
     "eac3-encode: one more input file, as its own independent substream (I1 of §E2.3.1.2). "
     "programme3= to programme8= work the same, for I2 to I7."},
    {"programme2-layout=",
     "eac3-encode: the layout of that programme (default stereo; not 1+1). programme3-layout= "
     "and the others work the same."},
    {"programme2-bitrate=",
     "eac3-encode: the bit rate of that programme in kbit/s. programme3-bitrate= and the others "
     "work the same."},
    {"programme2-<field>=",
     "eac3-encode: the metadata of that programme, with the same keys as the first programme. "
     "The keys are dialnorm=<1..31>|auto, bsmod=, mixdef=, pgmscl= and others (see 'help "
     "eac3-encode'). programme3-<field>= and the others work the same."},
}};

// The note column of the usage listing starts here; a row whose spec already
// runs past it gets one hand-placed space instead (see print_row).
constexpr std::size_t kNoteColumn = 62;

void print_row(const CommandInfo& c) {
    // Wide enough that the LONGEST command name still gets a separating
    // space: 'strip-objects' is 13 characters, so a 13-wide field padded
    // nothing at all and ran the name straight into its own spec.
    std::string line = fmt::format("  forge {:<14}{}", c.name, c.spec);
    // A command the platform cannot run is listed, not hidden: hiding it
    // makes 'forge play' answer "unknown command", which is a lie about a
    // command that exists and would work elsewhere. The note slot says so
    // instead, and the reasons follow once below rather than being repeated
    // on every affected row.
    const std::string_view note = c.available ? c.note : std::string_view{"UNAVAILABLE HERE"};
    if (!note.empty()) {
        // 'record' has a spec longer than the note column and no padding is
        // applied to a line already past the stop - so guarantee the
        // separating space by hand rather than letting the note run into the
        // last argument.
        if (line.size() >= kNoteColumn) {
            line += ' ';
        }
        line = fmt::format("{:<{}}({})", line, kNoteColumn, note);
    }
    fmt::println("{}", line);
}

void print_unavailable_reasons(std::span<const CommandInfo> commands) {
    std::vector<std::string_view> seen;
    for (const auto& c : commands) {
        if (c.available || c.unavailable_reason.empty()) {
            continue;
        }
        bool already = false;
        for (const auto& reason : seen) {
            already = already || reason == c.unavailable_reason;
        }
        if (!already) {
            seen.push_back(c.unavailable_reason);
        }
    }
    if (seen.empty()) {
        return;
    }
    fmt::println("");
    for (const auto& reason : seen) {
        fmt::println("UNAVAILABLE HERE: {}.", reason);
    }
    fmt::println("All the other commands use files, and work the same on each platform.");
    fmt::println("For example, you can play the output of 'spdif' to a receiver without an audio backend.");
}

void print_stdio_topic() {
    fmt::println("");
    fmt::println("'-' in place of an input or output path means stdin or stdout. With a '-'");
    fmt::println("output, the report of the run goes to stderr. For example:");
    fmt::println("  forge encode - - 448 couple < in.wav > out.ac3");
    fmt::println("");
    fmt::println("A '-' input reads:");
    fmt::println("  WAV                 encode, eac3-encode, ac4-encode, atmos-encode, atmos-cbi");
    fmt::println("  IEC 61937 bursts    unspdif");
    fmt::println("  a stream or         decode, probe, qc, levels, loudness, transcode,");
    fmt::println("  a container         metadata, normalize, cut, cat (one input),");
    fmt::println("                      strip-objects, spdif, mkv, mp4, ts, fmp4, demux, remux");
    fmt::println("levels and loudness do not read a WAV from '-'.");
    fmt::println("");
    fmt::println("A '-' output writes stdout for:");
    fmt::println("  encode, eac3-encode, ac4-encode, atmos-encode, atmos-cbi, atmos,");
    fmt::println("  atmos-path, silence, sine, orbit, eac3-silence, eac3-sine, decode,");
    fmt::println("  transcode (with codec=), metadata, normalize, cut, cat, strip-objects,");
    fmt::println("  unspdif, demux");
    fmt::println("For mkv, mp4, ts and spdif, '-' is the name of a file to write. remux");
    fmt::println("refuses it.");
}

void print_live_topic() {
    fmt::println("");
    fmt::println("live monitor_device and passthrough_device: -2 (the default) sets that output");
    fmt::println("to off, -1 is the default output device, and N is a device from 'outputs'.");
    fmt::println("You can use the two at the same time. live always writes the file too.");
    fmt::println("");
    fmt::println("live mode:");
    fmt::println("  channels   (default) encodes the captured channels as they are, onto");
    fmt::println("             layout= (stereo by default, 7.1.4 at most)");
    fmt::println("  atmos      makes each captured channel an object in a 5.1 bed. The objects");
    fmt::println("             move in each frame as with 'atmos', or as positions= tells them.");
    fmt::println("");
    fmt::println("live positions=osc:[<bind>:]<port> (mode=atmos only): OSC 1.0 messages over UDP");
    fmt::println("move the objects, from a show-control system or a DAW. <n> is the object, and");
    fmt::println("the first one is 0:");
    fmt::println("  /object/<n>/xyz      ,fff  x, y and z, with the axes of the room: [0,1],");
    fmt::println("                             [0,1] and [-1,1]");
    fmt::println("  /object/<n>/gain     ,f    a linear gain, not dB");
    fmt::println("  /object/<n>/lfe      ,f    a linear send to the LFE");
    fmt::println("  /object/<n>/release        gives the object back to its start position");
    fmt::println("<bind> is 'local' (the default, 127.0.0.1, this computer only), 'any' (0.0.0.0,");
    fmt::println("all the interfaces) or an IPv4 address. A host name is not possible, because a");
    fmt::println("session does no DNS lookup. If the port does not open, live refuses the session.");
    fmt::println("");
    fmt::println("live positions=midi:<device>: MIDI control changes move the objects. MIDI");
    fmt::println("channel n is object n-1. <device> is a number or part of a name from 'devices'.");
    fmt::println("  16, 17, 18   x, y and z (48, 49 and 50 are the fine halves)");
    fmt::println("  7            the gain");
    fmt::println("  19           the send to the LFE");
    fmt::println("  121          gives the object back");
    fmt::println("");
    fmt::println("live positions=gamepad:<device>: a game controller moves one object at a time.");
    fmt::println("  left stick         across the room");
    fmt::println("  right stick        up and down");
    fmt::println("  shoulder buttons   select the object");
    fmt::println("  B (circle)         gives the object back");
    fmt::println("");
    fmt::println("live capture2=<index>: adds a second capture device. The first device");
    fmt::println("(capture_device) controls the timing. The stream of the second one is resampled");
    fmt::println("to follow it, and the end of the session prints the measured drift.");
    fmt::println("");
    fmt::println("live downmix: if the session makes E-AC-3 and the receiver accepts only AC-3,");
    fmt::println("live also encodes a parallel 5.1 AC-3 stream. The receiver then plays that");
    fmt::println("downmix, and the file keeps the full stream. With downmix=off, live refuses the");
    fmt::println("receiver.");
    fmt::println("");
    fmt::println("monitor and live play the 5.1 BED of an Atmos stream. The decoder reads the");
    fmt::println("object layer (OAMD and JOC, TS 103 420) and shows the number of objects, but");
    fmt::println("this path does not render them. Thus you hear what a decoder without Atmos");
    fmt::println("plays.");
}

void print_play_topic() {
    fmt::println("");
    fmt::println("play follow: if you give a device_index, 'play' first finds out which formats");
    fmt::println("the device accepts. ALSA reads this from the EDID or ELD of the device. The");
    fmt::println("other backends use the same live probe as 'outputs', and stderr tells you so.");
    fmt::println("");
    fmt::println("If the device does not accept the source format, 'play' changes the format:");
    fmt::println("  - E-AC-3 on a device that accepts only AC-3: 'play' transcodes to AC-3 first.");
    fmt::println("    Thus an optical output can play 5.1.");
    fmt::println("  - A device that accepts neither: 'play' decodes to PCM, as 'monitor' does. It");
    fmt::println("    folds the programme to the channels of the device (§7.8).");
    fmt::println("With follow=off, 'play' refuses the device.");
}

void print_take_topic() {
    fmt::println("");
    fmt::println("record/live container=: the container of the file.");
    fmt::println("  raw     (default) the elementary stream alone");
    fmt::println("  mkv     Matroska");
    fmt::println("  ts      an MPEG-2 Transport Stream");
    fmt::println("  spdif   an IEC 61937 WAV");
    fmt::println("  fmp4    a DIRECTORY of fragmented MP4/CMAF segments, with live HLS playlists");
    fmt::println("          and a dynamic DASH MPD. fmp4-window=<n> keeps only the last <n>");
    fmt::println("          segments in the lists. 0, the default, keeps all of them.");
    fmt::println("The session writes all of these while it runs. Thus a take is safe if the");
    fmt::println("program stops, and a long take does not use more memory. For a file that is");
    fmt::println("already encoded, use the commands 'mkv', 'ts', 'spdif' and 'fmp4'.");
    fmt::println("");
    fmt::println("record/live layout=: the encoded layout, stereo by default. A layout that AC-3");
    fmt::println("cannot carry changes the stream to E-AC-3. codec=eac3 selects E-AC-3 for a");
    fmt::println("narrow layout too. If the device has fewer channels than the layout, the others");
    fmt::println("are silent.");
    fmt::println("");
    fmt::println("record/live codec=ac4: AC-4 (ETSI TS 103 190) in mono, stereo, 5.0");
    fmt::println("(layout=L,C,R,Ls,Rs) or 5.1, at 48 or 44.1 kHz. dialnorm= and the profile of");
    fmt::println("drc= apply. There is an I-frame each 24 frames.");
    fmt::println("  raw     sync frames with their CRC");
    fmt::println("  ts      the DVB signalling of 'ts'");
    fmt::println("  spdif   the bursts of IEC 61937-14");
    fmt::println("  fmp4    a CMAF track with fragments at the I-frames (TS 103 190-2 Annex H)");
    fmt::println("  mkv     not possible, because Matroska has no codec ID for AC-4");
    fmt::println("The monitor of live decodes the AC-4. No receiver takes AC-4 over IEC 61937 at");
    fmt::println("this time, so the receiver gets the 5.1 AC-3 stream.");
    fmt::println("With mode=atmos, live codec=ac4 writes AC-4 objects, without a bed. coding= is");
    fmt::println("ajoc (the default) or direct. The monitor plays the objects in 5.1. A receiver");
    fmt::println("gets the objects as E-AC-3, or their 5.1 bed as AC-3.");
    fmt::println("");
    fmt::println("record/live codec=truehd: TrueHD, which is lossless. The stream has the channels");
    fmt::println("of the device, one to eight, so there is no layout= and no metadata. record");
    fmt::println("writes a bare .thd at 44.1 to 192 kHz. live needs 44.1 or 48 kHz, and also has");
    fmt::println("container=mkv, ts and spdif (MAT bursts). Its monitor decodes the TrueHD. A");
    fmt::println("receiver that takes TrueHD gets the stream. Another one gets an AC-3 stream at");
    fmt::println("[bitrate_kbps], stereo or 5.1.");
    fmt::println("");
    fmt::println("record/live watchdog=<seconds>: the session stops with a failure if the device");
    fmt::println("gives no audio for this time. The default is 3, and 0 sets it to off. The audio");
    fmt::println("up to that time stays on the disk.");
    fmt::println("");
    fmt::println("live objects=<N>: the number of object slots for mode=atmos, 1 to 15. The LFE of");
    fmt::println("the bed is the 16th (TS 103 420 §8.3.2.2 permits 16). The number does not change");
    fmt::println("during the session. The default is one slot for each captured channel. map=");
    fmt::println("connects channels to slots, and a slot without a channel is silent.");
}

void print_layout_topic() {
    fmt::println("");
    fmt::println("layout: {}", plan::layout_names(plan::Codec::kEac3));
    fmt::println("        AC-3 has only {}.", plan::layout_names(plan::Codec::kAc3));
    fmt::println("        All other layouts need the dependent substreams of E-AC-3.");
    for (const auto& info : plan::kLayouts) {
        if (info.transmitted == info.rendered) {
            continue;
        }
        // Where the two differ, say so: a dependent that REPLACES a bed
        // channel spends coded channels a listener never counts.
        fmt::println("        {} has {} speakers, from {} coded channels", info.name,
                     info.rendered, info.transmitted);
    }
    fmt::println("        For 'sine' and 'eac3-sine', each speaker has its own tone. Add 'c' to a");
    fmt::println("        'sine' layout (stereoc, 51c) for channel coupling.");
    fmt::println("");
    fmt::println("        For 'encode' and 'eac3-encode', the layout is that of the OUTPUT. If the");
    fmt::println("        source has fewer channels, the others are silent. If it has more, the");
    fmt::println("        encoder folds them down (§7.8) with cmixlev and surmixlev.");
    fmt::println("");
    fmt::println("        [layout] can also be a list of the locations in Table E2.5, with commas,");
    fmt::println("        for a layout that has no name here. For example: L,C,R,LFE,Vhl,Vhr or");
    fmt::println("        L,C,R,LFE,LFE2,Vhc. AC-3 accepts a list that needs no dependent");
    fmt::println("        substream, for example L,R,Cs or L,C,R,Cs (Table 5.8).");
    fmt::println("        Locations: L C R Ls Rs Lc Rc Lrs Rrs Cs Ts Lsd Rsd Lw Rw Vhl Vhr Vhc Lts");
    fmt::println("        Rts LFE2 LFE. Give the two halves of each pair: Lc/Rc, Lrs/Rrs, Lsd/Rsd,");
    fmt::println("        Lw/Rw, Vhl/Vhr, Lts/Rts.");
    fmt::println("");
    fmt::println("        Without [layout], 'encode' and 'eac3-encode' use the layout of the");
    fmt::println("        source. If the WAV has a channel mask (WAVE_FORMAT_EXTENSIBLE), the mask");
    fmt::println("        gives the speakers: FL FR BC is 2/1, and FL FR FC BC is 3/1. 'decode'");
    fmt::println("        writes this mask for three channels or more. Without a mask, the number");
    fmt::println("        of channels gives the layout.");
}

void print_tools_topic() {
    fmt::println("");
    fmt::println("tools:  Annex E coding tools, with '+' between them:");
    fmt::println("        {}", plan::kToolsSyntax);
    fmt::println("        auto selects the tools from the bit rate for each channel, and ignores");
    fmt::println("        the tokens that set a tool to on or off. Use it for usual streams.");
    fmt::println("        cpl:N and spx:N set the band edge of the tool (for example");
    fmt::println("        cpl:4+spx:5).");
    fmt::println("        ecpl uses enhanced coupling, together with cpl (cpl+ecpl).");
    fmt::println("        aht:N sets the GAQ mode. aht:0 is AHT without GAQ.");
    fmt::println("        tpn is transient pre-noise processing.");
    fmt::println("        atten:N sets the depth of the SPX notch. noatten removes it.");
    fmt::println("        nofastmdct uses the direct forward MDCT, and not the fast §7.9.4 path.");
    fmt::println("        nodither sets dithflag to 0. nodelta does not use delta bit");
    fmt::println("        allocation. These three are not coding tools, so none and all do not");
    fmt::println("        change them. fastmdct (the old name of the default) has no effect.");
    fmt::println("        numblkscod:N (0-3, default 3) makes a syncframe of 1, 2, 3 or 6 blocks");
    fmt::println("        (5.3, 10.7, 16 or 32 ms). Each substream of the access unit has the");
    fmt::println("        same value. Below 3, there is no AHT (Table E1.3 has no ahte bit");
    fmt::println("        there). none and all do not change this value.");
}

void print_vbr_topic() {
    fmt::println("");
    fmt::println("vbr (eac3-encode only):");
    fmt::println("        {}", plan::kVbrSyntax);
    fmt::println("        The quality is relative to the encoder, and is not a fixed target.");
    fmt::println("        Above about half the range, it needs many more bits. A high quality with");
    fmt::println("        no max frequently refuses real audio.");
    fmt::println("        In vbr mode, bitrate_kbps is not a target rate. It sets the default");
    fmt::println("        frequencies of coupling and spx.");
    fmt::println("        avg:kbps is the average rate (ABR) mode. The encoder changes the SNR");
    fmt::println("        offset to keep that average, with a bit reservoir. A quiet frame uses");
    fmt::println("        few bits, and a complex frame can use more. avg has no quality, so you");
    fmt::println("        cannot use q: and avg: together. win:frames sets the window (default");
    fmt::println("        32 frames, about one second at 48 kHz). min and max apply to each");
    fmt::println("        frame.");
}

void print_atmos_topic() {
    fmt::println("");
    fmt::println("atmos: makes objects that move around the room at different heights and speeds.");
    fmt::println("atmos-encode: makes an object from each channel of a file.");
    fmt::println("The two write a 5.1 E-AC-3 bed with JOC and OAMD data (TS 103 420). FFmpeg shows");
    fmt::println("it as \"Dolby Digital Plus + Dolby Atmos\".");
    fmt::println("");
    fmt::println("atmos mode: 'objects' (the default) writes the JOC and OAMD container. 'bed51'");
    fmt::println("does not write it. Use it for a decoder that refuses an object container that it");
    fmt::println("cannot check, and does not play the bed.");
    fmt::println("");
    fmt::println("atmos-encode codec=ac4: writes the objects as AC-4 objects.");
    fmt::println("  - coding=ajoc (the default) uses A-JOC. coding=direct codes each object.");
    fmt::println("  - The output is a raw stream, or an MP4 file for a name with .mp4, .m4a or");
    fmt::println("    .mov. crc=off removes the CRC of the sync frames of a raw stream.");
    fmt::println("  - A frame has 2 048 samples and one update of the metadata. The maximum is 64");
    fmt::println("    objects.");
    fmt::println("  - dialnorm=1..31 sets the dialnorm.");
    fmt::println("With map=, a channel for a speaker is an object that stays at the position of");
    fmt::println("that speaker, with a gain of 1. The position is on the ring that ADM's polar");
    fmt::println("coordinates give. A channel for an LFE goes to the one LFE object of the stream.");
    fmt::println("The order is the obj and objm items of map=, then the speakers, then the LFE.");
    fmt::println("A source that is shorter than the longest one is silent after its end.");
}

void print_paths_topic() {
    fmt::println("");
    fmt::println("atmos-path and atmos-encode scene files have two forms. The first character of");
    fmt::println("the file tells them apart, and not its name:");
    fmt::println("  - Lines with the columns 'object_index time_s x y z gain lfe_send'. '#' starts");
    fmt::println("    a comment. The index is the object for atmos-path, and the channel of the");
    fmt::println("    WAV for atmos-encode.");
    fmt::println("  - A scene in JSON, which starts with '{{'. Its objects have names, each segment");
    fmt::println("    has an interpolation, and the scene has an orientation.");
    fmt::println("The GUI writes the two forms. An object that is not in the file keeps the");
    fmt::println("default position of the command, and is not silent.");
}

void print_decode_topic() {
    fmt::println("");
    fmt::println("For decode, drc=<scale> applies the partial compression of §7.7.1. 0 is none,");
    fmt::println("and 1 is as encoded. 'heavy' uses compr if the stream has it.");
    fmt::println("decode objects_dir: writes each decoded object as object_NN.wav, and also the");
    fmt::println("WAV of the bed. For E-AC-3 Atmos, JOC makes the objects. For AC-4, they are the");
    fmt::println("A-JOC or direct-coded objects.");
    fmt::println("");
    fmt::println("decode and monitor also have the output stage of §7.8. It is off by default, and");
    fmt::println("then the output is the coded channels.");
    fmt::println("  channels=2|1            applies dialnorm and folds down to 2 or 1 channels.");
    fmt::println("                          as-coded is the default.");
    fmt::println("  downmix=loro|ltrt|mono  selects the fold, and also sets channels=");
    fmt::println("  downmix=auto            uses the dmixmod of the stream (§D3.1.1): Lt/Rt if it");
    fmt::println("                          prefers Lt/Rt, or else Lo/Ro");
    fmt::println("  ltrt-phase=off          uses the matrix of §7.8.2 with signs only, and not the");
    fmt::println("                          real 90° phase shift of the surrounds");
    fmt::println("  mix-lfe                 also folds the LFE");
    fmt::println("  drcmode=line|rf         applies a DRC mode of §7.7, with dialnorm");
    fmt::println("  conceal=repeat|mute     replaces a frame that does not decode. Without it, the");
    fmt::println("                          command fails.");
    fmt::println("monitor also folds if the output has fewer channels than the programme.");
    fmt::println("");
    fmt::println("karaoke (or karaoke=on) is for decode and monitor of an AC-3 or E-AC-3 karaoke");
    fmt::println("stream: bsmod 7 with an acmod above 1/0 (Annex C). It plays what a karaoke-aware");
    fmt::println("decoder plays: L, C, R and the LFE.");
    fmt::println("  - The guide melody M is in the centre.");
    fmt::println("  - The vocals V1 and V2 have the surround level of the stream. One vocal goes");
    fmt::println("    to the centre, and a pair goes to the left and the right (Table C.2.2).");
    fmt::println("  - channels=2 or 1 gives the Lo/Ro downmix, which is the 2/0 form of Annex C.");
    fmt::println("    downmix=ltrt is not possible, because Annex C has no Lt/Rt.");
    fmt::println("If the stream is not karaoke, the command decodes it as coded and tells you so.");
    fmt::println("");
    fmt::println("karaoke=none|v1|v2|v1+v2 is what a karaoke-capable decoder plays, with the vocals");
    fmt::println("that you select (C.2.3.2, Table C.2.3):");
    fmt::println("  - In the default layout, only the selected vocals are in L, C, R. V1 or V2");
    fmt::println("    alone is in the centre. A pair is at the left and the right, with a gain");
    fmt::println("    of 1.");
    fmt::println("  - With channels=2 or 1, the melody has the level clev. One vocal has the level");
    fmt::println("    0.7 in the two channels.");
    fmt::println("");
    fmt::println("karaoke-melody=<dB>, karaoke-v1=<dB> and karaoke-v2=<dB> change the level of one");
    fmt::println("part from Table C.2.3. 0 is the table, 12 is the maximum, and -24 or off is");
    fmt::println("silence. If the sum of an output is more than 1, the other parts become quieter.");
    fmt::println("These options need a selection of vocals. The command refuses them with karaoke");
    fmt::println("alone or with karaoke=off.");
    fmt::println("");
    fmt::println("E-AC-3 karaoke uses the same rules if the stream is one independent substream.");
    fmt::println("A/52 gives E-AC-3 the signalling but not the reproduction, and Dolby's decoder");
    fmt::println("applies Annex C to it. The levels are the Lo/Ro levels of mixmdate, or -3 dB");
    fmt::println("without them. A stream with a dependent substream or objects decodes as coded,");
    fmt::println("and the report tells you so.");
    fmt::println("");
    fmt::println("These commands do different things with karaoke:");
    fmt::println("  monitor   plays L, C, R if the device has the channels, or else the 2/0 form");
    fmt::println("  play      applies it only when it decodes to PCM");
    fmt::println("  spdif     sends the coded stream to the receiver, and tells you that karaoke");
    fmt::println("            does not apply. A receiver plays it as coded, if it is not");
    fmt::println("            karaoke-capable. This is also true for 'play' as a bitstream.");
    fmt::println("  spatial   has no karaoke, and tells you so");
}

void print_truehd_topic() {
    fmt::println("");
    fmt::println("TrueHD and MLP: the program finds the format from the stream. The input can be");
    fmt::println("an elementary stream, or in Matroska, MP4 or a transport stream.");
    fmt::println("");
    fmt::println("decode, levels and loudness read the best presentation, or the one of");
    fmt::println("truehd-presentation=best|2ch|6ch|8ch|all. They stop at the first failed check.");
    fmt::println("With truehd-check=lenient, they count the failed checks and continue.");
    fmt::println("");
    fmt::println("truehd-encode codes a WAV without loss. These are its options:");
    fmt::println("  truehd-downmix=none|standard");
    fmt::println("  truehd-downmix-gains=<C,Ls/Rs,LFE,Lrs/Rrs in dB>");
    fmt::println("  truehd-core=<in.ac3>|<kbit/s> (an .m2ts output)");
    fmt::println("  truehd-restart=<access units>");
    fmt::println("  truehd-peak-rate=<kbit/s>");
    fmt::println("  truehd-rate-check=strict|lenient");
    fmt::println("  truehd-bitrate=<kbit/s>");
    fmt::println("  truehd-major-sync=<access units>");
    fmt::println("  truehd-fir-order=0..8");
    fmt::println("  truehd-evo-frames=all|every:N|first|none (truehd-atmos)");
    fmt::println("  truehd-matrix=on|off");
    fmt::println("  truehd-stereo-mode=stereo|ltrt|headphone");
    fmt::println("  verify             decodes each access unit and compares it with the input");
    fmt::println("  src=, map=, offset=");
    fmt::println("                     put the channels of more than one WAV at TrueHD channels,");
    fmt::println("                     for example map=0.0:L,0.1:R,1.0:C,2.0:LFE,2.1:Ls,2.2:Rs.");
    fmt::println("                     The channels must make one channel assignment. Use each");
    fmt::println("                     name only once.");
    fmt::println("");
    fmt::println("truehd-encode and metadata also write the channel meaning (TH spec 14) into each");
    fmt::println("major sync, for each presentation:");
    fmt::println("  truehd-dialnorm-2ch|6ch|8ch=       the dialogue norm");
    fmt::println("  truehd-mix-level-2ch|6ch|8ch=      the mix level");
    fmt::println("  truehd-source-format-6ch|8ch=      the source format");
    fmt::println("  truehd-control-2ch|6ch|8ch=on|off  the control-enabled bit");
    fmt::println("  truehd-heavy-drc-start-up-gain=    the start gain of the heavy DRC");
    fmt::println("  truehd-drc-start-up-gain=          the start gain of the DRC");
    fmt::println("The command refuses a value that is too large for its field. Without the option,");
    fmt::println("a field is 0 and a control bit is off, as in the streams of FFmpeg.");
    fmt::println("metadata changes a finished stream. It writes each major sync and its CRC again,");
    fmt::println("and copies all the other data, so the audio does not change.");
    fmt::println("");
    fmt::println("normalize measures the loudness of each presentation (BS.1770-5) and writes its");
    fmt::println("dialogue norm, 1 to 31, as for E-AC-3. Only the field changes. There is no gain,");
    fmt::println("because the stream is lossless.");
    fmt::println("");
    fmt::println("These fields are PROVISIONAL, because we have no reference for them. The units");
    fmt::println("and the use of each field are open questions (libs/truehd/ERRATA.md, questions");
    fmt::println("51 to 55).");
    fmt::println("");
    fmt::println("A TrueHD or MLP run refuses each option that does not apply, with a usage error");
    fmt::println("that gives its name. A check such as verify-content does not pass without a");
    fmt::println("check. fast-mdct, fast-imdct and mode= give a warning only, because TrueHD has");
    fmt::println("no transform.");
    fmt::println("");
    fmt::println("qc does these checks of a TrueHD or MLP stream:");
    fmt::println("  - the lossless check of each restart interval");
    fmt::println("  - the check nibbles, the CRCs and the parity");
    fmt::println("  - the data rate against the peak rate of the stream (TH spec section 18)");
    fmt::println("It also measures each presentation, and compares its dialogue norm with the");
    fmt::println("result. preset= applies to the presentation of truehd-presentation=, or to the");
    fmt::println("largest one. The exit code is {} if a check fails.", kExitQcGate);
    fmt::println("");
    fmt::println("monitor plays the presentation of truehd-presentation=.");
    fmt::println("play sends the stream as MAT bursts to a receiver that accepts TrueHD. On all");
    fmt::println("other outputs, it plays the decode, or AC-3 that it makes from the decode.");
    fmt::println("cut starts at the first access unit with a major sync at or after the start");
    fmt::println("time, and shows the time that it used.");
    fmt::println("cat joins streams with the same properties. Each one must start with a major");
    fmt::println("sync. No byte changes.");
    fmt::println("fmp4 does not read TrueHD or MLP, and tells you so.");
}

void print_ac4_decode_topic() {
    fmt::println("");
    fmt::println("AC-4 (decode, monitor, play, qc, levels, loudness, transcode)");
    fmt::println("");
    fmt::println("If a stream has more than one presentation, these options select one:");
    fmt::println("  presentation=<n>       its position");
    fmt::println("  presentation-id=<id>   its presentation_id");
    fmt::println("  language=<BCP 47 tag>  the best match for a language");
    fmt::println("  associated=<service>   the best match for an associated audio service:");
    fmt::println("                         visually-impaired, audio-description,");
    fmt::println("                         audio-description-subtitles, spoken-subtitles,");
    fmt::println("                         emergency-information, hearing-impaired or commentary");
    fmt::println("Without them, the first one without associated audio plays (ETSI TS 103 190-2");
    fmt::println("4.8.2). These options also have an effect on the selection:");
    fmt::println("  md-compat=<0..7>       the md_compat level of the decoder (7 by default). A");
    fmt::println("                         presentation above it is not possible.");
    fmt::println("  headphones             the listener has headphones. This selects a");
    fmt::println("                         presentation for headphones first. It also selects the");
    fmt::println("                         portable headphones DRC mode, if the output level is in");
    fmt::println("                         the portable range.");
    fmt::println("");
    fmt::println("The substreams of the presentation are mixed (TS 103 190-1 6.2.16):");
    fmt::println("  dialogue-gain=<dB>     the dialogue against the music and effects, up to the");
    fmt::println("                         maximum of the stream");
    fmt::println("  associated-gain=<dB>   the associated audio, 0 or less");
    fmt::println("  conceal=repeat|mute    replaces a frame that does not decode, as for E-AC-3");
    fmt::println("");
    fmt::println("decode, monitor and play also have:");
    fmt::println("  output-level=<dBFS>    the level for the dialnorm of the stream (TS 103 190-1");
    fmt::println("                         5.7.9.3.3). It can make the audio louder or quieter.");
    fmt::println("                         Without it, the level is as coded.");
    fmt::println("  drcmode=default|home-theatre|flat-panel-tv|portable-speakers|");
    fmt::println("          portable-headphones|off");
    fmt::println("                         the DRC at that level. default is the mode of Table 161");
    fmt::println("                         for the output level. off has no compression.");
    fmt::println("  dialogue-enhancement=<dB>");
    fmt::println("                         makes the dialogue louder, 0 to 12 dB, if the stream");
    fmt::println("                         has the parameters (5.7.8). The stream sets the maximum.");
    fmt::println("  decoding=full|core     core decodes only the 5.X.2 core of an immersive");
    fmt::println("                         element, as a low-complexity decoder does (ETSI TS 103");
    fmt::println("                         190-2 4.7). full is the default.");
    fmt::println("  speakers=5.1|5.1.2|5.1.4|7.1|7.1.2|7.1.4");
    fmt::println("                         renders an immersive element to that layout (190-2");
    fmt::println("                         5.10.2), with the downmix gains and the loudness");
    fmt::println("                         correction of the stream. The LFE is there if the");
    fmt::println("                         stream has one. Core decoding gives 5.1.2 at most.");
    fmt::println("                         Without speakers=, the layout is that of the source.");
    fmt::println("                         channels= and downmix= have priority.");
    fmt::println("  channels=2|1, downmix=loro|ltrt|mono|auto");
    fmt::println("                         fold as for E-AC-3 (6.2.17). auto uses the method that");
    fmt::println("                         the stream prefers. This can be the Pro Logic II form");
    fmt::println("                         of Lt/Rt. The LFE goes into the fold at the lfe_mixgain");
    fmt::println("                         of the stream, unless mix-lfe=off.");
    fmt::println("  channels=5.1           folds the last pair of a 7.X stream into 5.X");
    fmt::println("");
    fmt::println("A presentation with objects (A-JOC or direct-coded, 190-2 4.8.3) comes out on");
    fmt::println("speakers. Its metadata sets the position and the gain of each object. The layout");
    fmt::println("is that of speakers=, channels= or downmix=, or 7.1.4 without them.");
    fmt::println("");
    fmt::println("decode syntax-trace=<file> writes each syntax element that it reads. For AC-4,");
    fmt::println("decode ignores the options of AC-3 and E-AC-3 only (drc=, heavy, ltrt-phase=,");
    fmt::println("programme= and others) and gives their names. For AC-3 and E-AC-3, it ignores");
    fmt::println("those of AC-4.");
    fmt::println("");
    fmt::println("qc, levels, loudness and transcode read the presentation as coded. There is no");
    fmt::println("output level, DRC, dialogue enhancement or downmix. But channels=5.1 of");
    fmt::println("transcode folds a 7.X element. A transcode to AC-3 or E-AC-3 uses the");
    fmt::println("drc_eac3_profile of the presentation (5.7.9.4). It also keeps the downmix values");
    fmt::println("and the dialnorm, in full dB.");
}

void print_ac4_encode_topic() {
    fmt::println("");
    fmt::println("ac4-encode gets the layout from the number of channels of the input:");
    fmt::println("  1    mono                       6    5.1");
    fmt::println("  2    stereo                     9    5.0.4");
    fmt::println("  5    5.0                        10   5.1.4");
    fmt::println("5.0.4 and 5.1.4 use the immersive element of TS 103 190-2 without the back pair,");
    fmt::println("as DEE does.");
    fmt::println("");
    fmt::println("codec-mode=simple|aspx|aspx-acpl-1|aspx-acpl-2|aspx-acpl-3 selects the codec");
    fmt::println("mode. 5.0.4 and 5.1.4 have these modes:");
    fmt::println("  aspx-acpl-2   codes the sum of each pair, and A-CPL makes the pair again. This");
    fmt::println("                is the default below 480 kbps.");
    fmt::println("  aspx-scpl     codes the sum and the difference, with A-SPX from 12.75 kHz.");
    fmt::println("                This is the default from 480 to below 640 kbps.");
    fmt::println("  scpl          codes the sum and the difference in the full band. This is the");
    fmt::println("                default from 640 kbps.");
    fmt::println("");
    fmt::println("experimental=<tools> selects syntax that no external program checked:");
    fmt::println("  aspx-balance, aspx-varvar, aspx-interleave, coding-configs");
    fmt::println("  acpl          ASPX_ACPL_1 in 5.X and the immersive layouts, and A-CPL in");
    fmt::println("                stereo");
    fmt::println("  7x-back|7x-wide|7x-top-front");
    fmt::println("                7.0 and 7.1");
    fmt::println("  back-pair     7.0.4 and 7.1.4 (11 and 12 channels, with Lb and Rb)");
    fmt::println("  nine-x-4      9.0.4 and 9.1.4 (13 and 14 channels, with Lscr and Rscr)");
    fmt::println("  ajcc          codec-mode=aspx-ajcc");
    fmt::println("  three-zero    3.0 (L R C)");
    fmt::println("  noise-fill    a level for each band that quantises to zero. The decoder fills");
    fmt::println("                the band with noise (ETSI TS 103 190-1 5.1.4).");
    fmt::println("  hfr-2, hfr-4  the efficient high frame rate mode (TS 103 190-2 5.1.3). With");
    fmt::println("                frame-rate=47.95 to 120, each audio frame goes out as 2 or 4");
    fmt::println("                frames.");
    fmt::println("  twenty-two-two");
    fmt::println("                22.2 (24 channels, TS 103 190-2 6.2.4.3), with");
    fmt::println("                codec-mode=simple|aspx. aspx is the default below 76.8 kbps for");
    fmt::println("                each full-band channel. The order of the channels is that of");
    fmt::println("                decode.");
    fmt::println("  drc-gains-0 to drc-gains-3");
    fmt::println("                the DRC modes send gains (ETSI TS 103 190-1 Table 163)");
    fmt::println("  objects       objects=<scene file> makes the channels of the WAV objects. The");
    fmt::println("                output is a raw stream of one object substream.");
    fmt::println("The scene file has these lines:");
    fmt::println("  coding ajoc|direct");
    fmt::println("  downmix computed|5.0|5.1");
    fmt::println("  downmix-signals <n>");
    fmt::println("  decorrelation on|off");
    fmt::println("  object <channel> dynamic <x> <y> <z> [<gain dB>]");
    fmt::println("  object <channel> bed L|R|C|Ls|Rs|Lb|Rb|Tfl|Tfr|Tsl|Tsr|Tbl|Tbr|Lw|Rw");
    fmt::println("                       [<gain dB>]");
    fmt::println("  object <channel> lfe");
    fmt::println("  update <channel> <sample> <ramp> <x> <y> <z> [<gain dB>]");
    fmt::println("");
    fmt::println("Frames and rate:");
    fmt::println("  frame-rate=23.976|24|25|29.97|30|47.95|48|50|59.94|60|100|119.88|120|native");
    fmt::println("                     native is the default: frames of 2 048 samples. At 44.1");
    fmt::println("                     kHz, only native is possible (Table 83).");
    fmt::println("  rate-mode=constant|average|variable");
    fmt::println("                     constant is the default. In average, the frames share the");
    fmt::println("                     rate in the buffer of the decoder (6.2.4). In variable,");
    fmt::println("                     they share it in two seconds.");
    fmt::println("  iframe-interval=<frames>");
    fmt::println("                     an I-frame at this interval (24 by default)");
    fmt::println("  iframes=<n,...>    more I-frames, at these frames. The first frame is 0.");
    fmt::println("  fragment=<seconds> an I-frame at the start of each fragment of this length. An");
    fmt::println("                     MP4 has the I-frames in its list of sync samples.");
    fmt::println("  crc=off            removes the CRC of TS 103 190-2 Annex G from the sync frames");
    fmt::println("                     of a raw stream. An MP4 sample has no CRC.");
    fmt::println("");
    fmt::println("Loudness and DRC:");
    fmt::println("  dialnorm=auto|<0..31.75>");
    fmt::println("                     in steps of 0.25");
    fmt::println("  loudness=atsc-a85|ebu-r128|arib-tr-b32|freetv-op59|manual|");
    fmt::println("           consumer-leveller|not-indicated");
    fmt::println("                     measures the loudness and sends the values with that");
    fmt::println("                     practice. The values are the integrated loudness, the");
    fmt::println("                     loudness range, the true peak, and the highest momentary");
    fmt::println("                     and short-term loudness. Without dialnorm=, it also sets");
    fmt::println("                     the dialnorm.");
    fmt::println("  drc=<profile>|none sends the four DRC decoder modes of Table 161 with that");
    fmt::println("                     profile");
    fmt::println("  drc-home-theatre=, drc-flat-panel-tv=, drc-portable-speakers=,");
    fmt::println("  drc-portable-headphones=");
    fmt::println("                     give one mode its own profile");
    fmt::println("");
    fmt::println("Downmix, for 5.X and 7.X. The immersive layouts use these for their stereo");
    fmt::println("downmix:");
    fmt::println("  cmixlev= or lorocmixlev=      +3 to -6 dB or off");
    fmt::println("  surmixlev= or lorosurmixlev=  0 to -6 dB or off");
    fmt::println("  ltrtcmixlev=, ltrtsurmixlev=  the levels of Lt/Rt, if they are different");
    fmt::println("  lfemix=<+5.5..-25.5 dB>|off");
    fmt::println("  dmixmod=loro|ltrt|pl2|none");
    fmt::println("  loro-correction=, ltrt-correction=");
    fmt::println("                     the loudness corrections of the downmixes, -7.5 to +7.5 dB");
    fmt::println("                     in steps of 0.5");
    fmt::println("Downmix of the immersive layouts to 5.X (TS 103 190-2 custom downmix data, in");
    fmt::println("I-frames, as DEE sends it):");
    fmt::println("  height-downmix=front|surround|front-and-surround");
    fmt::println("                     front puts the two top pairs into L and R. surround puts");
    fmt::println("                     them into Ls and Rs. front-and-surround puts the front pair");
    fmt::println("                     into L and R, and the back pair into Ls and Rs.");
    fmt::println("  height-gain=0|-1.5|-3|-4.5|-6|-9|-12|off");
    fmt::println("                     the default is -3");
    fmt::println("");
    fmt::println("Dialogue enhancement:");
    fmt::println("  dialogue-channels=<l,r,c>");
    fmt::println("                     the channels that have only dialogue");
    fmt::println("  dialogue-stem=<wav>");
    fmt::println("                     the dialogue alone, in the channels of the programme. Each");
    fmt::println("                     sample must be at the same time as in the programme.");
    fmt::println("  dialogue-method=independent|mid|cross");
    fmt::println("                     mid uses the Mid of L and R. cross uses a stem over two or");
    fmt::println("                     three channels.");
    fmt::println("  dialogue-max-gain=3|6|9|12");
    fmt::println("                     the default is 9");
    fmt::println("  dialogue-hybrid=<0..1>");
    fmt::println("                     a hybrid method. The value is the part of the enhancement");
    fmt::println("                     that a waveform makes. A dialogue enhancement substream has");
    fmt::println("                     this waveform (see substreamN-enhances= below).");
    fmt::println("");
    fmt::println("Substreams: the input is substream 1. substream2=<wav> to substream32= add more.");
    fmt::println("Each one has its own layout, and the sample rate and length of the input.");
    fmt::println("substreamN-<option>= sets the options of substream N:");
    fmt::println("  bitrate=<kbps>     its part of the rate. The substreams without it share the");
    fmt::println("                     remaining rate.");
    fmt::println("  codec-mode=");
    fmt::println("  content=main|music-and-effects|visually-impaired|hearing-impaired|dialogue|");
    fmt::println("          commentary|emergency|voice-over");
    fmt::println("                     TS 103 190-1 Table 91");
    fmt::println("  language=<BCP 47 tag>");
    fmt::println("  dialogue-...=      the dialogue options above");
    fmt::println("  max-dialogue-gain=3|6|9|12");
    fmt::println("                     for a dialogue substream: how much louder a listener can");
    fmt::println("                     make it");
    fmt::println("  pan=<degrees>[,<degrees>]");
    fmt::println("                     the direction of each channel, clockwise from the front");
    fmt::println("  emdf=<id>:<hex bytes>");
    fmt::println("                     an EMDF payload in each frame. Repeat it for more.");
    fmt::println("  enhances=<M>       in place of an input. Substream N is the waveform for the");
    fmt::println("                     hybrid dialogue enhancement of substream M.");
    fmt::println("");
    fmt::println("Presentations: these are necessary for more than one substream.");
    fmt::println("presentationN=<substreams> (N is 1 to 64) is the list of the substreams that it");
    fmt::println("plays, in the order of TS 103 190-2 Table 53. The first substream is 1.");
    fmt::println("presentationN-<option>= sets the options of presentation N:");
    fmt::println("  config=0..6        Table 53. 6 has only EMDF payloads and plays no substream.");
    fmt::println("  id=<presentation_id>");
    fmt::println("  md-compat=0..3|7   Table 55");
    fmt::println("  enabled=on|off");
    fmt::println("  pre-virtualized=on|off");
    fmt::println("  name=<text>        for an alternative presentation");
    fmt::println("  dialnorm=<0..31.75>");
    fmt::println("  gains=<dB>,...     the group gain of each substream, 0 or less, or off");
    fmt::println("  main-gain=, main-centre-gain=, main-front-gain=, associated-pan=<degrees>");
    fmt::println("                     for associated audio");
    fmt::println("  emdf=<id>:<hex bytes>");
    fmt::println("Without a number, an option applies to all the presentations. The downmix applies");
    fmt::println("to those of 5.X and 7.X. dialnorm=auto and loudness= measure one programme, and");
    fmt::println("so they need one substream only.");
    fmt::println("The sample entry of an MP4 describes each presentation (TS 103 190-2 Annex");
    fmt::println("E.10). The command refuses a stream that it cannot describe.");
}

void print_qc_topic() {
    fmt::println("");
    fmt::println("qc decodes a stream and measures its loudness (BS.1770-4 and EBU Tech 3342). It");
    fmt::println("compares the result with the dialnorm and compr of the stream.");
    fmt::println("  preset=<name>      also compares it with a delivery specification:");
    fmt::println("                     {}", iclforge::ac3::meta::kQcPresetNames);
    fmt::println("  preset=all         compares it with each of them");
    fmt::println("  Without preset=, there is no PASS or FAIL.");
    fmt::println("  layout=bed         (default) measures the Table 5.8 bed of the independent");
    fmt::println("                     substream (BS.1770 Annex 1)");
    fmt::println("  layout=rendered    measures the full programme, with the height, wide and rear");
    fmt::println("                     channels of the dependent substreams (BS.1770-5 Annex 3)");
    fmt::println("  objects=<layout>   also renders the dynamic objects at their OAMD positions");
    fmt::println("                     onto that layout, and measures it (BS.1770-5 Annex 4). The");
    fmt::println("                     programme must have dynamic objects only.");
    fmt::println("The exit code is 0 if each gate passes, or if there is no gate and the stream");
    fmt::println("decodes. It is {} if a gate fails, and {} if qc cannot read the stream.",
                 kExitQcGate, kExitInput);
}

void print_probe_topic() {
    fmt::println("");
    fmt::println("probe shows what a stream DECLARES, and does not decode its audio. For AC-3 and");
    fmt::println("E-AC-3, it shows:");
    fmt::println("  - bsid, the sample rate (also the half rates of fscod2), acmod, lfeon, the");
    fmt::println("    layout, bsmod and chanmap");
    fmt::println("  - the substreams, the number of frames and access units, and the duration");
    fmt::println("  - the measured bit rate and the range of VBR");
    fmt::println("  - the ranges of dialnorm, compr and dynrng");
    fmt::println("  - the EMDF payload ids, and OAMD and JOC with complexity_index and the objects");
    fmt::println("  - if there is an authenticity tag");
    fmt::println("  - the CRC of each frame, and how many times each coding tool occurs");
    fmt::println("For AC-4, it shows:");
    fmt::println("  - the sync frames, the first table of contents, the frame rate, the bit rate,");
    fmt::println("    the I-frames and the splices");
    fmt::println("  - each presentation: its id, name, language, level, channels and substreams");
    fmt::println("  - for the selected presentation: the dialnorm, the loudness, the DRC modes, the");
    fmt::println("    dialogue enhancement and the stereo downmix values");
    fmt::println("For TrueHD and MLP, it shows:");
    fmt::println("  - the codec, the number of access units, the duration and the sample rate");
    fmt::println("  - the measured bit rate (TH spec section 18) and the restart interval");
    fmt::println("  - the substreams, their channels, and how many segments pass the parity and");
    fmt::println("    the CRC");
    fmt::println("json=1 writes an iclforge.probe/1 document. docs/forge/cli/commands.md describes");
    fmt::println("it, and it is a stable contract. detail=frames adds each access unit.");
    fmt::println("detail=blocks adds the Annex E tools and the exponent strategies of each block.");
    fmt::println("TrueHD has no blocks, and probe refuses detail=blocks for it. TrueHD has its own");
    fmt::println("values: evolution, structure, format, matrix, checks and rate.");
    fmt::println("The exit code is not 0 if a CRC is not correct or the parser refuses a frame.");
    fmt::println("Thus you can use probe as a gate.");
}

void print_mkv_topic() {
    fmt::println("");
    fmt::println("mkv puts an AC-3 or E-AC-3 elementary stream in Matroska. The format, the packet");
    fmt::println("boundaries, the sample rate and the number of channels come from the bitstream.");
    fmt::println("The dependent substreams of E-AC-3 go with their access unit, and the number of");
    fmt::println("channels is that of the rendered layout.");
}

void print_fmp4_topic() {
    fmt::println("");
    fmt::println("fmp4 writes an init segment and media segments (fragmented MP4/CMAF). Each");
    fmt::println("segment has frames_per_fragment access units. The default is 48, about 1.5 s at");
    fmt::println("48 kHz. It also writes HLS playlists (media and master) and a DASH MPD for the");
    fmt::println("same segments. An HLS or DASH server can use the folder as it is.");
    fmt::println("");
    fmt::println("For Dolby Atmos, the HLS playlists have CHANNELS=\"<N>/JOC\", as the HLS Authoring");
    fmt::println("Specification of Apple tells you.");
    fmt::println("fallback-51 also writes a 5.1 version without objects (see 'strip-objects').");
    fmt::println("Apple's specification asks for this version in the same group.");
}

void print_ts_topic() {
    fmt::println("");
    fmt::println("ts puts the same elementary stream in an MPEG-2 Transport Stream: a PAT, a PMT");
    fmt::println("and one audio PID with PES packets. There is a PCR in each access unit.");
    fmt::println("[dvb|atsc|bluray] selects the profile:");
    fmt::println("  dvb    (default) stream_type 0x06, with the AC3_descriptor or");
    fmt::println("         Enhanced_AC3_descriptor of ETSI EN 300 468 Annex D");
    fmt::println("  atsc   stream_type 0x81 or 0x87, with the AC-3_audio_stream_descriptor of A/52");
    fmt::println("         Annex A or the E-AC-3_audio_descriptor of Annex G");
    fmt::println("  bluray stream_type 0x81 for AC-3, 0x84 for E-AC-3 and 0x83 for TrueHD, with an");
    fmt::println("         HDMV registration");
    fmt::println("An output with the name .m2ts is the file form of Blu-ray: 192-byte packets with");
    fmt::println("arrival times. truehd-core=<in.ac3>|<kbit/s> puts the AC-3 core of a TrueHD track");
    fmt::println("in it. The command writes no playlist and no clip information, so the file is not");
    fmt::println("a disc.");
    fmt::println("The fields of the descriptor come from the bitstream. mainid= and asvc= give the");
    fmt::println("service associations, which the stream does not have.");
}

void print_stream_tools_topic() {
    fmt::println("");
    fmt::println("transcode, metadata, normalize, cut and cat work on a stream that is ALREADY");
    fmt::println("encoded.");
    fmt::println("");
    fmt::println("transcode decodes and encodes again, because DD+ and DD are different codecs. It");
    fmt::println("keeps dialnorm, compr and the mix metadata. It folds a layout that AC-3 cannot");
    fmt::println("code down to 5.1 (§7.8).");
    fmt::println("metadata and normalize change bsi fields and write the CRCs again. cut and cat");
    fmt::println("move full access units. These four do not change the audio.");
    fmt::println("A convertible substream (strmtyp 2, §E2.3.1.1) was AC-3 before. The five");
    fmt::println("commands use it as an independent substream, and transcode reads it as E-AC-3.");
    fmt::println("");
    fmt::println("metadata can change only a field that is in the stream. It refuses a field that");
    fmt::println("is not there, for example compr if compre is 0, or bsmod and dsurmod if");
    fmt::println("infomdate is 0. For E-AC-3, 'insert' adds the field to each independent");
    fmt::println("substream. Each syncframe then becomes longer by a word or two. The command");
    fmt::println("refuses a frame with block start information or auxiliary data, because it cannot");
    fmt::println("become longer. An AC-3 syncframe has a fixed size, and thus 'insert' puts compr in");
    fmt::println("its padding. If a syncframe has no padding, use insert=next-rate, which moves the");
    fmt::println("stream up one bit rate.");
    fmt::println("");
    fmt::println("AC-4: cut starts at the first I-frame at or after the start time. cat marks the");
    fmt::println("start of each later input as a splice. metadata changes these values, if the");
    fmt::println("stream has them: dialnorm= (0..31.75), drc=, lorocmixlev=, lorosurmixlev=,");
    fmt::println("ltrtcmixlev=, ltrtsurmixlev=, lfemix=, dmixmod=, loro-correction= and");
    fmt::println("ltrt-correction=. normalize measures each presentation. None of the four copies a");
    fmt::println("content signature.");
}

void print_objects_topic() {
    fmt::println("");
    fmt::println("sign-objects, verify-objects and gate-objects use a signature with a key for the");
    fmt::println("EMDF object container. The encoder writes it, and decode or monitor checks it:");
    fmt::println("  verify-objects   stops the command if a signature is not correct");
    fmt::println("  gate-objects     plays the bed for each frame that does not pass, and the");
    fmt::println("                   objects for the others");
    fmt::println("They need a key: signing-key=<path>, ICLFORGE_SIGNING_KEY_FILE or");
    fmt::println("ICLFORGE_SIGNING_KEY. For a check, you can give more than one signing-key=. The");
    fmt::println("program does not store a key. See docs/concepts/object-signing.md.");
}

void print_content_signature_topic() {
    fmt::println("");
    fmt::println("An AC-4 content signature is one signature for the full stream. You make it with");
    fmt::println("your own P-256 key and certificate chain. It is after the last sync frame, and");
    fmt::println("the frames do not change. Thus a signed file plays the same as the unsigned one.");
    fmt::println("");
    fmt::println("Nothing signs or checks without ac4-sign, sign-content, ac4-verify,");
    fmt::println("verify-content or check-content.");
    fmt::println("");
    fmt::println("The key and the chain are yours: content-key= and content-chain=, or");
    fmt::println("ICLFORGE_CONTENT_KEY_FILE, ICLFORGE_CONTENT_KEY and ICLFORGE_CONTENT_CHAIN_FILE.");
    fmt::println("The program does not store them. If no trust-anchor= or pin= agrees with the");
    fmt::println("chain, the report tells you so, and does not call the signature valid.");
    fmt::println("");
    fmt::println("Each certificate must be valid at the time of the check, for ac4-verify and");
    fmt::println("verify-content. verify-time= changes this. check-content uses the date that the");
    fmt::println("signer wrote, and you must trust the signer for that date.");
    fmt::println("");
    fmt::println("A signature gives its publisher (publisher-uuid=, publisher-name=), product and");
    fmt::println("platform (CS spec v2.6 section 5.3). ac4-verify shows them. verify-content also");
    fmt::println("refuses these signatures:");
    fmt::println("  - a nonce that is not 128 bytes");
    fmt::println("  - no publisher UUID");
    fmt::println("  - a UUID that is not one of expect-publisher-uuid=, if you give that option.");
    fmt::println("    The signing certificate does not have the UUID, so without the option there");
    fmt::println("    is no comparison.");
    fmt::println("");
    fmt::println("Only a raw .ac4 stream can have this signature. An MP4 cannot (section 8.3.2).");
    fmt::println("This is not an object signature: sign-objects is for E-AC-3 and TrueHD. See");
    fmt::println("docs/concepts/object-signing.md.");
}

// The per-topic sections, in the order both the full listing and a single
// command's help print them. One table, so the two orders cannot diverge.
struct TopicSection {
    std::uint32_t bit;
    void (*print)();
};

constexpr std::array<TopicSection, 19> kTopicSections{{
    {topic::kStdio, print_stdio_topic},
    {topic::kLive, print_live_topic},
    {topic::kPlay, print_play_topic},
    {topic::kTake, print_take_topic},
    {topic::kAtmos, print_atmos_topic},
    {topic::kPaths, print_paths_topic},
    {topic::kTools, print_tools_topic},
    {topic::kVbr, print_vbr_topic},
    {topic::kLayout, print_layout_topic},
    {topic::kMkv, print_mkv_topic},
    {topic::kFmp4, print_fmp4_topic},
    {topic::kTs, print_ts_topic},
    {topic::kDecode, print_decode_topic},
    {topic::kAc4Decode, print_ac4_decode_topic},
    {topic::kTruehd, print_truehd_topic},
    {topic::kAc4Encode, print_ac4_encode_topic},
    {topic::kQc, print_qc_topic},
    {topic::kProbe, print_probe_topic},
    {topic::kStreamTools, print_stream_tools_topic},
}};

void print_topic_sections(std::uint32_t mask) {
    for (const auto& section : kTopicSections) {
        if ((mask & section.bit) != 0) {
            section.print();
        }
    }
    if ((mask & topic::kObjects) != 0) {
        print_objects_topic();
    }
    if ((mask & topic::kContentSignature) != 0) {
        print_content_signature_topic();
    }
}

// The option blocks a topic mask selects, printed after the prose sections
// because they are reference tables rather than explanation.
void print_option_blocks(std::uint32_t mask) {
    if ((mask & topic::kMeta) != 0) {
        fmt::println("");
        fmt::println("metadata options (any order, after the positional arguments):");
        fmt::println("  drc=<profile>     §7.7.1 dynamic range control for each block:");
        fmt::println("                    {}", iclforge::ac3::meta::kProfileNames);
        fmt::println("  heavy             §7.7.2 heavy compression: a peak limit in the mono downmix,");
        fmt::println("                    for each syncframe");
        fmt::println("  ceiling=<dBFS>    that limit (default -0.5)");
        fmt::println("  dialogue=<dBFS>   the dialogue level of heavy compression (default -20)");
        fmt::println("  drc2=<profile>    the DRC profile of Ch2, layout 1+1 only (§7.7.1). It does");
        fmt::println("                    not come from drc=. Set the two if you want the same");
        fmt::println("                    compression.");
        fmt::println("  heavy2            the heavy compression of Ch2, layout 1+1 only (§7.7.2.2)");
        fmt::println("  ceiling2=<dBFS>   that limit for Ch2 (default -0.5)");
        fmt::println("  dialogue2=<dBFS>  the dialogue level of heavy compression for Ch2 (default");
        fmt::println("                    -20)");
        fmt::println("  dialnorm=auto     measures the BS.1770 loudness and sets dialnorm from it");
        fmt::println("                    (§5.4.2.8)");
        fmt::println("  dialnorm=<1..31>  sets dialnorm (default 31)");
        fmt::println("  dialnorm2=auto|<1..31>");
        fmt::println("                    the dialnorm of Ch2, layout 1+1 only (§5.4.2.16, default");
        fmt::println("                    31)");
        fmt::println("  cmixlev=-3|-4.5|-6");
        fmt::println("                    the centre downmix level (Table 5.9)");
        fmt::println("  surmixlev=-3|-6|off");
        fmt::println("                    the surround downmix level (Table 5.10)");
        fmt::println("  mixmeta           E-AC-3 only: writes the mixmdate group (Table E1.2)");
        fmt::println("  lfemix=<0..31>|off");
        fmt::println("                    the LFE mix level of E-AC-3, 10-code dB (§E2.3.1.11)");
        fmt::println("  dmixmod=ltrt|loro|none");
        fmt::println("                    the stereo downmix that the stream prefers (Table D2.2)");
        fmt::println("  keep-partial      encode, eac3-encode, atmos-encode, atmos-cbi: if the run");
        fmt::println("                    fails, keeps the frames that are already encoded. The file");
        fmt::println("                    is adjacent to the output, with the name");
        fmt::println("                    <name>.partial.<ext>. The default is off. The GUI has the");
        fmt::println("                    same preference.");
        fmt::println("  fast-mdct=off     uses the direct §8.2.3.2 forward MDCT, and not the fast");
        fmt::println("                    §7.9.4 path. The maximum relative error of the fast path is");
        fmt::println("                    about 3e-12, so a stream changes only if that changes a");
        fmt::println("                    quantisation. This applies to each encode, and to the JOC");
        fmt::println("                    objects of a decode with joc-domain=mdct. For eac3-encode,");
        fmt::println("                    nofastmdct in [tools] does the same. fast-mdct alone is the");
        fmt::println("                    default.");
        fmt::println("  mode=reference    uses the direct calculations of the specification for each");
        fmt::println("                    transform: the §8.2.3.2 forward MDCT, and the §7.9.4 step-3");
        fmt::println("                    inverse in 'decode'. The tests of the fast paths use these.");
        fmt::println("                    Select it if agreement with the specification is more");
        fmt::println("                    important than speed. mode=performance is the default. It");
        fmt::println("                    has an SNR of 215 to 285 dB against reference on programmes");
        fmt::println("                    of 180 s, and decodes 4.5 to 4.7 times as fast. The order");
        fmt::println("                    of the options is important: a later fast-mdct=off or");
        fmt::println("                    fast-imdct=off still changes one part.");
        fmt::println("  fast-imdct=off    decode: uses only the direct §7.9.4 step-3 inverse, the");
        fmt::println("                    decode part of mode=reference. fast-imdct alone is the");
        fmt::println("                    default.");
        fmt::println("  joc-domain=mdct   atmos* and decode: calculates the JOC matrix over 256 MDCT");
        fmt::println("                    bins, and not over the §7.1 complex QMF of 64 bands (the");
        fmt::println("                    default). It uses less time, but it is about 5 dB worse for");
        fmt::println("                    each object. A licensed decoder does not use this domain.");
        fmt::println("                    mode= does not change it, because the result is different,");
        fmt::println("                    and not only the speed.");
        fmt::println("  bed-only          decode: plays the 5.1 bed of an Atmos stream, and does not");
        fmt::println("                    make the JOC objects (§6). The bed is the same, bit for");
        fmt::println("                    bit. Use it to save MEMORY: the objects need about 233 KB.");
        fmt::println("                    This is an oba::joc::ReconstructionState (147,504 bytes in");
        fmt::println("                    one block) and a QMF pair. Some targets do not have this");
        fmt::println("                    memory (see docs/platforms/bare-metal/esp32-s3.md). It has");
        fmt::println("                    no effect on a stream without objects.");
        fmt::println("  numblkscod=<N>    atmos* encode: 0 to 3 (default 3), the short syncframes of");
        fmt::println("                    section E2.3.1.4 with 1, 2, 3 or 6 blocks (5.3, 10.7, 16 or");
        fmt::println("                    32 ms). The OAMD ramp and the JOC matrix use the same short");
        fmt::println("                    frame, so objects get more updates. The headers use more");
        fmt::println("                    bits, as with numblkscod:N in the tools of eac3-encode.");
        fmt::println("  search=<what>     selects the bit allocation parameters of §7.2.2 for each");
        fmt::println("                    frame, from the error that a decoder will have. distortion");
        fmt::println("                    makes that error as small as possible. perceptual first");
        fmt::println("                    applies a weight from a tonality and masking model. off");
        fmt::println("                    (the default) uses values from the bit rate. The search");
        fmt::println("                    makes the encode slower (see docs/library/quality.md). For");
        fmt::println("                    eac3-encode, it applies to CBR only. It tries the two");
        fmt::println("                    values of dbpbcod in Table E1.4, and fgaincod with its cost");
        fmt::println("                    in bits. With vbr= or perceptual, it does nothing there.");
        fmt::println("  fgaincod=<code>   the fast gain of §7.2.2.4 (Table 7.11) for the full encode:");
        fmt::println("                    auto (the default) or 0..7. A higher code uses more of the");
        fmt::println("                    fast masking curve. With auto, AC-3 follows a measured rate");
        fmt::println("                    curve, because it sends this value in each block. With");
        fmt::println("                    auto, E-AC-3 uses the 0x4 of Table E1.4 and writes nothing.");
        fmt::println("                    A different code in E-AC-3 costs 1 + 3*(nchans + cplinu)");
        fmt::println("                    bits in each of the six blocks. search= then does not");
        fmt::println("                    change the code.");
        fmt::println("  dither=off        sets dithflag (§7.3.4) to 0, and does not select it for");
        fmt::println("                    each channel and block. This applies to each encode. For");
        fmt::println("                    eac3-encode, nodither in [tools] does the same. Each");
        fmt::println("                    decoder makes its own dither values. Use this if you must");
        fmt::println("                    have the same bits from two decoders");
        fmt::println("                    (tools/checks/verify_gold_reference.sh does this).");
        fmt::println("  delta=off         does not use the delta bit allocation of §7.2.2.6: the");
        fmt::println("                    corrections from the real coefficients, and the second fit");
        fmt::println("                    that compares them. This applies to each encode. For");
        fmt::println("                    eac3-encode, nodelta in [tools] does the same. It is the");
        fmt::println("                    first step to make an encode faster, for a processor with");
        fmt::println("                    little time. The ESP32-S3 page has the measurements.");
        fmt::println("  sign-objects      atmos, atmos-path, atmos-encode, atmos-cbi: writes an EMDF");
        fmt::println("                    object signature with your key (needs signing-key=). For");
        fmt::println("                    truehd-atmos, and for metadata with a TrueHD stream, it");
        fmt::println("                    signs the evolution frames. The tag is that of iclforge,");
        fmt::println("                    and not that of Dolby. A truehd-atmos stream has the Atmos");
        fmt::println("                    flag (0x1000) with or without a tag. Thus a licensed");
        fmt::println("                    decoder checks its frames and writes \"Consecutive Evo");
        fmt::println("                    frames fail security check\" in its log. See");
        fmt::println("                    docs/concepts/object-signing.md.");
        fmt::println("  verify-objects    decode and monitor (also decode of TrueHD): checks the");
        fmt::println("                    object signature of each frame with signing-key=. If one is");
        fmt::println("                    not correct, the command stops. Without this option, signed");
        fmt::println("                    and unsigned streams decode the same, without a check.");
        fmt::println("  gate-objects      decode, monitor and spatial: the behaviour of a licensed");
        fmt::println("                    decoder. A frame with a correct signature plays its");
        fmt::println("                    objects. All other frames (unsigned, a different key,");
        fmt::println("                    changed) play the 5.1 bed, and the decode continues. You");
        fmt::println("                    cannot use it with verify-objects.");
        fmt::println("  signing-key=<path>");
        fmt::println("                    the key file for sign-objects, verify-objects and");
        fmt::println("                    gate-objects (or ICLFORGE_SIGNING_KEY_FILE,");
        fmt::println("                    ICLFORGE_SIGNING_KEY). For verify-objects and gate-objects,");
        fmt::println("                    repeat it for more keys. A frame passes with one of them.");
        fmt::println("                    sign-objects takes one key.");
    }
    if ((mask & topic::kMulti) != 0) {
        fmt::println("");
        fmt::println("source options (encode, eac3-encode, atmos-encode, truehd-encode, live; any order, after");
        fmt::println("    the positional arguments):");
        fmt::println("  src=<path>        one more input file. Repeat it for more.");
        fmt::println("  map=<spec>        {}", plan::kAssignmentSyntax);
        fmt::println("                    <dest> is a channel name, obj, objm, p1, p2 or none. A");
        fmt::println("                    range of channels is possible only with obj, objm and none.");
        fmt::println("                    @<trim> is a gain in dB for that channel, -24 to 24, for");
        fmt::println("                    example L@-3.5. If you use map=, it must have each channel");
        fmt::println("                    of the sources. 'none' is for a channel that goes nowhere,");
        fmt::println("                    and stops the warning. On atmos-encode and live mode=atmos,");
        fmt::println("                    obj makes an object from one channel. objm makes one mono");
        fmt::println("                    object from adjacent channels. The objects have the order");
        fmt::println("                    of map=.");
        fmt::println("  offset=<sourceIndex>:<seconds>");
        fmt::println("                    silence before the channels of that source (seconds >= 0).");
        fmt::println("                    The first source is 0, and src= adds the others. The");
        fmt::println("                    programme is as long as the longest source with its offset.");
        fmt::println("  lyrics=<path>     encode, eac3-encode, ac4-encode: a lyrics file (.lrc, .srt,");
        fmt::println("                    .ass or .kar). The command writes it adjacent to the stream");
        fmt::println("                    as <stream>.lrc in UTF-8, where Hearth finds it. If that");
        fmt::println("                    file is already there, it does not change.");
        fmt::println("  lyrics-encoding=<page>");
        fmt::println("                    the code page of a lyrics= file that is not UTF-8 or UTF-16");
        fmt::println("                    (windows-1252, windows-1251, shift-jis, gbk, big5, euc-kr,");
        fmt::println("                    ...). The output is UTF-8. Without this option, the command");
        fmt::println("                    refuses such a file, because it does not guess. It reads");
        fmt::println("                    UTF-8 and UTF-16 as they are.");
    }
    if ((mask & topic::kTake) != 0) {
        fmt::println("");
        fmt::println("record/live options (record, live; any order, after the positional arguments):");
        fmt::println("  container=raw     the elementary stream alone (the default)");
        fmt::println("  container=mkv     Matroska, written while the take runs");
        fmt::println("  container=ts      an MPEG-2 Transport Stream, with the DVB profile of 'ts'");
        fmt::println("  container=spdif   an IEC 61937 WAV, with the bursts of 'spdif'");
        fmt::println("  container=fmp4    a DIRECTORY of fragmented MP4/CMAF segments, with live HLS");
        fmt::println("                    playlists and a dynamic DASH MPD. The output path is the");
        fmt::println("                    name of the folder.");
        fmt::println("  fmp4-window=<n>   container=fmp4 only: keeps only the last <n> segments in");
        fmt::println("                    the playlist and the MPD. 0, the default, keeps all of");
        fmt::println("                    them.");
        fmt::println("  layout=<name>     the encoded layout (default stereo). A layout that AC-3");
        fmt::println("                    cannot carry changes the stream to E-AC-3.");
        fmt::println("  codec=ac3|eac3|ac4");
        fmt::println("                    the codec. Without it, layout= selects the codec.");
        fmt::println("  watchdog=<sec>    stops the session if the device gives no audio for this");
        fmt::println("                    time (default 3, 0 sets it to off)");
    }
    if ((mask & topic::kLive) != 0) {
        fmt::println("");
        fmt::println("live options (live; any order, after the positional arguments):");
        fmt::println("  capture2=<index>  a second capture device, which follows the timing of the");
        fmt::println("                    first (see 'devices')");
        fmt::println("  objects=<N>       the number of object slots for mode=atmos (1..15)");
        fmt::println("  positions=osc:<port> | midi:<device> | gamepad:<device>");
        fmt::println("                    mode=atmos only: an external source moves the objects (see");
        fmt::println("                    'help live' for the messages)");
        fmt::println("  downmix=off       refuses a receiver that accepts only AC-3, and does not");
        fmt::println("                    send it a parallel 5.1 AC-3 stream");
    }
    if ((mask & topic::kPlay) != 0) {
        fmt::println("");
        fmt::println("play options (play; after the positional arguments):");
        fmt::println("  follow=off        refuses a device that does not accept the source format.");
        fmt::println("                    Without it, 'play' transcodes to AC-3 or plays decoded PCM.");
    }
    if ((mask & topic::kQc) != 0) {
        fmt::println("");
        fmt::println("qc options (qc; any order, after the positional arguments):");
        fmt::println("  preset=<name>     compares the measurement with a delivery specification:");
        fmt::println("                    {}", iclforge::ac3::meta::kQcPresetNames);
        fmt::println("  preset=all        compares it with each of them. Without preset=, qc only");
        fmt::println("                    measures and reports.");
        fmt::println("  report=<file>     also writes the measurement and the results to a file:");
        fmt::println("                    .json for a script, .html for a person. Repeat it for the");
        fmt::println("                    two. It writes the file also if a gate fails.");
        fmt::println("  layout=bed        (default) measures the Table 5.8 bed of the independent");
        fmt::println("                    substream (BS.1770 Annex 1)");
        fmt::println("  layout=rendered   measures the full programme, with the height, wide and rear");
        fmt::println("                    channels of the dependent substreams (BS.1770-5 Annex 3)");
        fmt::println("  objects=<layout>  also renders the dynamic objects at their OAMD positions");
        fmt::println("                    onto <layout> (71|512|514|714), and measures that");
        fmt::println("                    (BS.1770-5 Annex 4). The programme must have dynamic");
        fmt::println("                    objects only.");
    }
    if ((mask & topic::kLyricsConvert) != 0) {
        fmt::println("");
        fmt::println("lyrics-to-lrc options (lyrics-to-lrc; any order, after the positional arguments):");
        fmt::println("  lyrics-encoding=<page>");
        fmt::println("                    the code page of an input that is not UTF-8 or UTF-16");
        fmt::println("                    (windows-1252, windows-1251, shift-jis, gbk, big5, euc-kr,");
        fmt::println("                    ...). Without this option, the command refuses such a file,");
        fmt::println("                    because it does not guess. It reads UTF-8 and UTF-16 as");
        fmt::println("                    they are.");
        fmt::println("  overwrite=1       replaces the output file if there is one. The command never");
        fmt::println("                    writes over its input.");
    }
    if ((mask & topic::kImfPackage) != 0) {
        fmt::println("");
        fmt::println("imf-package options (imf-package; any order, after the positional arguments):");
        fmt::println("  imf-title=<text>  the title of the composition. The default is the title in");
        fmt::println("                    the MXF file, or the name of the file.");
        fmt::println("  imf-base=<cpl.xml>");
        fmt::println("                    makes a new version of a composition that has pictures, with");
        fmt::println("                    the IAB track added. The IAB must be as long as the pictures.");
        fmt::println("                    The pictures stay in their own package. An IMF composition");
        fmt::println("                    must have pictures. Without this option, the CPL has the IAB");
        fmt::println("                    track only.");
        fmt::println("  imf-language=<tag>");
        fmt::println("                    the spoken language, a BCP 47 tag. Repeat it for more.");
        fmt::println("  imf-kind=<kind>   feature, episode, trailer, teaser, short, test, documentary");
        fmt::println("                    or a different kind of SMPTE ST 2067-3");
        fmt::println("  imf-app=<uri>     an application that the composition conforms to. Repeat it");
        fmt::println("                    for more.");
        fmt::println("  imf-issuer=<text> who issues the package (default: iclforge)");
        fmt::println("  imf-kind=, imf-language= and imf-app= do not go with imf-base=, because the base");
        fmt::println("  has its own.");
    }
    if ((mask & topic::kProbe) != 0) {
        fmt::println("");
        fmt::println("probe options (probe; any order, after the positional arguments):");
        fmt::println("  json=1            writes the JSON document, and not the table (schema");
        fmt::println("                    iclforge.probe/1, docs/forge/cli/commands.md)");
        fmt::println("  detail=frames     adds each access unit: offset, size, CRC, substream headers");
        fmt::println("                    and the object layer");
        fmt::println("  detail=blocks     the same, with the coding tools and exponent strategies of");
        fmt::println("                    each block. Use this for a report of a codec error.");
        fmt::println("  detail=evolution  TrueHD and MLP: the structure of the evolution frames in");
        fmt::println("                    the extra data. This is the container fields, the payload");
        fmt::println("                    ids and sizes, the shapes, and the field ids and types of");
        fmt::println("                    each Thrift payload.");
        fmt::println("  detail=structure  TrueHD and MLP: the extension of the major sync, the");
        fmt::println("                    restart headers, a decode check, and the data after each");
        fmt::println("                    last block");
        fmt::println("  detail=format     the two above. Metadata only, and no content.");
        fmt::println("  detail=matrix     TrueHD: each matrix section and output_shift of the block");
        fmt::println("                    headers, in all the substreams (needs a decode)");
        fmt::println("  detail=checks     TrueHD and MLP: decodes the stream for the lossless check");
        fmt::println("                    of each restart interval. The exit code is 1 if one fails.");
        fmt::println("  detail=rate       TrueHD, for each restart interval: the bit rate, the rate");
        fmt::println("                    of the largest unit, and the smallest margin in the 75 ms");
        fmt::println("                    arrival model. truehd-bitrate= sets the rate of the model.");
    }
    if ((mask & topic::kContentSignature) != 0) {
        fmt::println("");
        fmt::println("AC-4 content signature options (ac4-sign, ac4-verify, ac4-encode, atmos-encode, decode;");
        fmt::println("    any order, after the positional arguments):");
        fmt::println("  sign-content      ac4-encode, atmos-encode: signs the file after the encode.");
        fmt::println("                    It needs content-key= and content-chain=.");
        fmt::println("  verify-content    decode: stops (exit 2) if the signature, its chain or its");
        fmt::println("                    anchor is not correct. ac4-verify exits with 6. It also");
        fmt::println("                    refuses a signer nonce that is not 128 bytes, and a");
        fmt::println("                    signature without a publisher UUID. If you give");
        fmt::println("                    expect-publisher-uuid=, the UUID must be one of those (CS");
        fmt::println("                    spec v2.6 section 5.3).");
        fmt::println("  check-content     decode: shows the result of the checks and continues. The");
        fmt::println("                    certificates must be valid at the signed date, or as");
        fmt::println("                    verify-time= tells it.");
        fmt::println("  unanchored-ok     with verify-content: also accepts a correct signature whose");
        fmt::println("                    chain gets to no trust-anchor= or pin=. The report calls it");
        fmt::println("                    unanchored, and never valid.");
        fmt::println("  content-key=<path>");
        fmt::println("                    your private key, P-256, PEM or DER (or");
        fmt::println("                    ICLFORGE_CONTENT_KEY_FILE, ICLFORGE_CONTENT_KEY)");
        fmt::println("  content-chain=<path>");
        fmt::println("                    the certificates for that key, in one file. Repeat it for");
        fmt::println("                    more (or ICLFORGE_CONTENT_CHAIN_FILE).");
        fmt::println("  trust-anchor=<path>");
        fmt::println("                    a certificate that you trust as the top of the chain.");
        fmt::println("                    Repeat it for more.");
        fmt::println("  trust-key=<path>  a P-256 public key (PEM or DER) that you trust. A chain is");
        fmt::println("                    anchored if its signing certificate has this key. Repeat it");
        fmt::println("                    for more.");
        fmt::println("  pin=<hex>         the SHA-1 (40 hex) or SHA-256 (64 hex) fingerprint of a");
        fmt::println("                    certificate that you trust, at each position in the chain");
        fmt::println("  leaf-title=<text|any>");
        fmt::println("                    the title of the signing certificate (default Code/Content");
        fmt::println("                    Signer)");
        fmt::println("  signed-date=<YYYY-MM-DDTHH:MM:SS>");
        fmt::println("                    the date in a new signature, in UTC. The default is now,");
        fmt::println("                    the time of signing that CS spec v2.6 section 5.3 asks for.");
        fmt::println("                    A different date gives a warning.");
        fmt::println("  publisher-uuid=<UUID>");
        fmt::println("                    ac4-sign, sign-content: the UUID of your publisher account");
        fmt::println("                    (section 5.3). The signing certificate does not have it.");
        fmt::println("                    Without it, there is a warning, and verify-content refuses");
        fmt::println("                    the result.");
        fmt::println("  expect-publisher-uuid=<UUID>");
        fmt::println("                    ac4-verify, decode: a publisher account that you accept.");
        fmt::println("                    Repeat it for more. ac4-verify reports a different UUID as");
        fmt::println("                    a finding, and verify-content refuses it. Without this");
        fmt::println("                    option, the report only shows the UUID.");
        fmt::println("  publisher-name=<text>");
        fmt::println("                    your legal name or trade name");
        fmt::println("  product-id=<n>, product-name=<text>, wrapper-name=<text>");
        fmt::println("                    the product, and the PACE wrapper if you use one");
        fmt::println("                    (product-id is 0 by default)");
        fmt::println("  os-name=<text>, os-version=<text>, os-description=<text>");
        fmt::println("                    the operating system of the computer that signs, for a");
        fmt::println("                    later audit of the signature");
        fmt::println("  verify-time=now|signed|ignore|<YYYY-MM-DDTHH:MM:SS>");
        fmt::println("                    the time at which each certificate must be valid. now is");
        fmt::println("                    the default (signed for check-content). signed uses the");
        fmt::println("                    date that the signer wrote.");
    }
}

// fish's -d description is a single-quoted word, and several command notes
// and option summaries here contain an apostrophe ("objects it doesn't
// mention", "Ch2's own DRC profile"). fish accepts a backslash-escaped quote
// inside single quotes, so that is what this produces - the alternative,
// rewording every string that has one, would make the help worse to read in
// order to make one generator simpler.
std::string fish_quote(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 4);
    for (const char ch : text) {
        if (ch == '\\' || ch == '\'') {
            out += '\\';
        }
        out += ch;
    }
    return out;
}

// One man-page line, with groff's own escapes applied. Only two characters
// actually need it: a leading '.' or '\'' would start a request, and a
// backslash starts an escape sequence.
std::string roff_escape(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (const char ch : text) {
        if (ch == '\\') {
            out += "\\e";
            continue;
        }
        if (ch == '-') {
            out += "\\-";
            continue;
        }
        out += ch;
    }
    if (!out.empty() && (out.front() == '.' || out.front() == '\'')) {
        out.insert(out.begin(), '\\');
        out.insert(out.begin() + 1, '&');
    }
    return out;
}

}  // namespace

void print_common_options() {
    fmt::println("");
    fmt::println("common options (every command; any order, after the positional arguments):");
    fmt::println("  quiet             prints no status. Errors go to stderr. If the output is");
    fmt::println("                    '-', the payload goes to stdout. There is nothing else.");
    fmt::println("  verbose           always shows the progress line on stderr, and names each");
    fmt::println("                    source and each routing decision. Without quiet and");
    fmt::println("                    verbose, only a run of more than a few seconds shows that");
    fmt::println("                    line.");
    fmt::println("  decryption-keys=<file>");
    fmt::println("                    your keys for a protected input: Matroska/WebM, MP4 or");
    fmt::println("                    MPEG-TS. Each line of the file is one of these, in hex:");
    fmt::println("                      <key ID>:<key>         Common Encryption, WebM");
    fmt::println("                      sample-aes:<key>:<IV>  HLS SAMPLE-AES in MPEG-TS");
    fmt::println("                      cissa:<key>            DVB-CISSA in MPEG-TS. For two");
    fmt::println("                                             keys: cissa-even:, cissa-odd:");
    fmt::println("                    Without it: ICLFORGE_DECRYPTION_KEYS_FILE, or the list in");
    fmt::println("                    ICLFORGE_DECRYPTION_KEYS. The output is not protected.");
    fmt::println("  decryption-key=<key ID>:<key>");
    fmt::println("                    one such line. Repeat it for more keys. Other users of the");
    fmt::println("                    computer can see a command line, so a file is safer.");
    fmt::println("  --profile[=PORT]  lets a Tracy 0.15.1 profiler on this computer connect, to");
    fmt::println("                    record where the time goes. Without it nothing listens.");
    fmt::println("                    ICLFORGE_PROFILE=1 does the same. --profile-wait=SEC waits");
    fmt::println("                    for the profiler first, --profile-remote lets another");
    fmt::println("                    computer connect, and --no-profile never starts it.");
    fmt::println("  --help, -h        the help of this command. 'forge help <command>' is the");
    fmt::println("                    same.");
    fmt::println("Exit codes: 0 success, {} usage, {} input, {} output, {} unavailable here,",
                 kExitUsage, kExitInput, kExitOutput, kExitUnavailable);
    fmt::println("            {} runtime, {} QC gate failed, {} internal. 'forge help "
                 "exit-codes' explains each.",
                 kExitRuntime, kExitQcGate, kExitInternal);
}

void print_exit_codes() {
    fmt::println("forge exit codes");
    fmt::println("");
    fmt::println("  {}  success.", kExitOk);
    fmt::println("  {}  usage: a bad or missing argument, an unknown command or option, or a",
                 kExitUsage);
    fmt::println("     configuration that the encoder cannot use (an incorrect bit rate for a");
    fmt::println("     layout, or too many objects for a stream). The same command will not");
    fmt::println("     work a second time.");
    fmt::println("  {}  input: the program cannot read the input, or it is not a correct AC-3, E-AC-3,",
                 kExitInput);
    fmt::println("     AC-4, TrueHD, WAV or ADM file. Or the decode stopped before the end.");
    fmt::println("  {}  output: the program cannot make, write or complete the output.",
                 kExitOutput);
    fmt::println("  {}  unavailable here: this build or this computer cannot run the command.",
                 kExitUnavailable);
    fmt::println("     There is no audio backend or device, the device refuses the format, or");
    fmt::println("     the build does not have a library. The same command can work on a");
    fmt::println("     different computer.");
    fmt::println("  {}  runtime: the run started, and then failed for a different reason. For",
                 kExitRuntime);
    fmt::println("     example, a capture device stopped (the watchdog of record and live), or an");
    fmt::println("     output device disconnected. Or a loudness measurement found no audio");
    fmt::println("     above the gate, or the program could not complete a signature.");
    fmt::println("  {}  a QC gate failed. This is different from {}, so that a CI step can tell a",
                 kExitQcGate, kExitInput);
    fmt::println("     stream out of limits (a result) from a file that qc cannot read (a fault).");
    fmt::println("  {}  internal: an error in the program (an exception).", kExitInternal);
}

void print_meta_usage() {
    print_option_blocks(topic::kMeta | topic::kMulti | topic::kTake | topic::kLive | topic::kQc |
                        topic::kProbe | topic::kContentSignature);
    print_common_options();
}

void print_command_index(std::span<const CommandInfo> commands) {
    fmt::println("Usage:");
    fmt::println("  forge --version    print the version and the git commit");
    fmt::println("  forge help [<command>|exit-codes]   this list, or the help of one command");
    for (const auto& c : commands) {
        print_row(c);
    }
}

void print_usage(std::span<const CommandInfo> commands) {
    fmt::println("Forge — the ICL Forge encoder tools: clean-room AC-3 / E-AC-3 (ATSC A/52) and "
                 "AC-4 (ETSI TS 103 190) encoder/decoder, and a TrueHD / MLP lossless "
                 "encoder/decoder");
    fmt::println("");
    print_command_index(commands);
    print_unavailable_reasons(commands);
    print_topic_sections(topic::kAll);
    fmt::println("");
    fmt::println("Without a layout, encode and eac3-encode use the channels of the source: 1 is");
    fmt::println("mono, 2 is stereo, and 3 to 6 is 5.1. For eac3-encode only, 8 is 7.1, 10 is");
    fmt::println("5.1.4 and 12 is 7.1.4. encode refuses more than 3/2 and LFE.");
    fmt::println("Commands with PCM show the level of each channel at the end, and 'record' also");
    fmt::println("during the run. 'couple' sets channel coupling to on for each encode.");
    print_option_blocks(topic::kAll);
    print_common_options();
}

void print_command_help(const CommandInfo& command) {
    print_row(command);
    if (!command.available && !command.unavailable_reason.empty()) {
        fmt::println("");
        fmt::println("UNAVAILABLE HERE: {}.", command.unavailable_reason);
    }
    print_topic_sections(command.topics);
    print_option_blocks(command.topics);
    print_common_options();
}

void print_man_page(std::span<const CommandInfo> commands) {
    // Generated, never hand-edited: apps/forge/cli/CMakeLists.txt runs this at
    // build time into forge.1. The .TH date is deliberately the project
    // version rather than a build date - a date would make the file differ
    // between two builds of the same source, which is exactly what a
    // packaging diff should not see.
    fmt::println(R"(.\" Generated by `forge man` - do not edit.)");
    fmt::println(".TH FORGE 1 \"iclforge {}\" \"iclforge\" \"User Commands\"",
                 roff_escape(iclforge::ac3::version_full));
    fmt::println(".SH NAME");
    fmt::println("forge \\- clean\\-room AC\\-3 / E\\-AC\\-3 (ATSC A/52) and AC\\-4 (ETSI TS 103 190) "
                 "encoder, decoder and Atmos object tool, and a TrueHD / MLP lossless encoder and "
                 "decoder");
    fmt::println(".SH SYNOPSIS");
    fmt::println(".B forge");
    fmt::println(".I command");
    fmt::println("[\\fIarguments\\fR]... [\\fIoption\\fR=\\fIvalue\\fR]...");
    fmt::println(".SH DESCRIPTION");
    fmt::println("forge encodes, decodes, wraps, measures and plays AC\\-3, E\\-AC\\-3 and AC\\-4");
    fmt::println("(Dolby Digital, Dolby Digital Plus and AC\\-4, including E\\-AC\\-3's Atmos object");
    fmt::println("layer and AC\\-4's object audio), and decodes, encodes and wraps the lossless");
    fmt::println("TrueHD and MLP.");
    fmt::println("The positional arguments come first. The options come after them, in any order. An option");
    fmt::println("is either a bare word or a");
    fmt::println(".IR key = value");
    fmt::println("token.");
    fmt::println(".PP");
    fmt::println("A lone");
    fmt::println(".B \\-");
    fmt::println("in place of an input or output path means standard input or standard output,");
    fmt::println("and a");
    fmt::println(".B \\-");
    fmt::println("output sends the report of the run to standard error. As an input, it reads a WAV file");
    fmt::println("for encode, eac3\\-encode, ac4\\-encode, atmos\\-encode and atmos\\-cbi. It reads IEC 61937");
    fmt::println("bursts for unspdif. It reads an encoded stream or a container for decode, probe, qc,");
    fmt::println("levels, loudness, transcode, metadata, normalize, cut, cat (one input),");
    fmt::println("strip\\-objects, spdif, mkv, mp4, ts, fmp4, demux and remux. levels and loudness");
    fmt::println("do not read a WAV file from");
    fmt::println(".BR \\- .");
    fmt::println("As an output, it writes standard output for encode, eac3\\-encode, ac4\\-encode,");
    fmt::println("atmos\\-encode, atmos\\-cbi, atmos, atmos\\-path, silence, sine, orbit,");
    fmt::println("eac3\\-silence, eac3\\-sine, decode, transcode (with codec=), metadata, normalize,");
    fmt::println("cut, cat, strip\\-objects, unspdif and demux. mkv, mp4, ts and spdif use");
    fmt::println(".B \\-");
    fmt::println("as the name of a file. remux refuses it.");
    fmt::println(".SH COMMANDS");
    for (const auto& c : commands) {
        fmt::println(".TP");
        fmt::println(".B forge {} {}", roff_escape(c.name), roff_escape(c.spec));
        if (!c.available) {
            fmt::println("Not available in this build or on this platform: {}.",
                         roff_escape(c.unavailable_reason));
            continue;
        }
        fmt::println("{}", c.note.empty() ? std::string{"See "} +
                                                std::string{"\\fBforge help "} +
                                                std::string{c.name} + "\\fR."
                                          : roff_escape(c.note));
    }
    fmt::println(".SH OPTIONS");
    for (const auto& option : kOptionTokens) {
        fmt::println(".TP");
        fmt::println(".B {}", roff_escape(option.spelling));
        fmt::println("{}", roff_escape(option.summary));
    }
    fmt::println(".SH EXIT STATUS");
    fmt::println(".TP");
    fmt::println(".B {}", kExitOk);
    fmt::println("Success.");
    fmt::println(".TP");
    fmt::println(".B {}", kExitUsage);
    fmt::println("Usage: a bad or missing argument, an unknown command or option, or a "
                 "configuration that the encoder cannot use.");
    fmt::println(".TP");
    fmt::println(".B {}", kExitInput);
    fmt::println("Input: the file is not there, the program cannot read it, or it is not a correct stream.");
    fmt::println(".TP");
    fmt::println(".B {}", kExitOutput);
    fmt::println("Output: the program cannot make, write or complete the output.");
    fmt::println(".TP");
    fmt::println(".B {}", kExitUnavailable);
    fmt::println("Unavailable: this build or computer cannot run the command.");
    fmt::println(".TP");
    fmt::println(".B {}", kExitRuntime);
    fmt::println("Runtime: the run started, and then failed. For example, the capture stopped, there "
                 "was nothing to measure, or the program could not complete a signature.");
    fmt::println(".TP");
    fmt::println(".B {}", kExitQcGate);
    fmt::println("A QC gate failed.");
    fmt::println(".TP");
    fmt::println(".B {}", kExitInternal);
    fmt::println("Internal: an error in the program (an exception).");
    fmt::println(".SH ENVIRONMENT");
    fmt::println(".TP");
    fmt::println(".B ICLFORGE_SIGNING_KEY_FILE");
    fmt::println("The path of the object signing key for");
    fmt::println(".B sign\\-objects");
    fmt::println("and");
    fmt::println(".BR verify\\-objects ,");
    fmt::println("if no");
    fmt::println(".B signing\\-key=");
    fmt::println("is there.");
    fmt::println(".TP");
    fmt::println(".B ICLFORGE_SIGNING_KEY");
    fmt::println("The same key as text, if there is no file.");
    fmt::println(".SH SEE ALSO");
    fmt::println("The full documentation is at");
    fmt::println(".UR https://github.com/iainchesworthlabs/iclforge");
    fmt::println(".UE");
}

int print_completions(std::string_view shell, std::span<const CommandInfo> commands) {
    // Every command name, and every option spelling, as one space-separated
    // word list each - all four scripts below are the same two lists wearing
    // that shell's own syntax, so a new command or option reaches all four at
    // once.
    std::string names;
    for (const auto& c : commands) {
        if (!names.empty()) {
            names += ' ';
        }
        names += std::string{c.name};
    }
    std::string options;
    for (const auto& option : kOptionTokens) {
        if (!options.empty()) {
            options += ' ';
        }
        options += std::string{option.spelling};
    }

    if (shell == "bash") {
        fmt::println("# forge bash completion - generated by `forge completions bash`.");
        fmt::println("# Install as /usr/share/bash-completion/completions/forge, or source it.");
        fmt::println("_forge() {{");
        fmt::println("    local cur prev");
        fmt::println("    COMPREPLY=()");
        fmt::println("    cur=\"${{COMP_WORDS[COMP_CWORD]}}\"");
        fmt::println("    if [ \"$COMP_CWORD\" -eq 1 ]; then");
        fmt::println("        COMPREPLY=( $(compgen -W \"{} --version --help\" -- "
                     "\"$cur\") )", names);
        fmt::println("        return 0");
        fmt::println("    fi");
        fmt::println("    if [[ \"$cur\" == *=* || \"$cur\" == -* ]]; then");
        fmt::println("        COMPREPLY=( $(compgen -W \"{} --help\" -- \"$cur\") )", options);
        fmt::println("        compopt -o nospace 2>/dev/null");
        fmt::println("        return 0");
        fmt::println("    fi");
        fmt::println("    COMPREPLY=( $(compgen -f -- \"$cur\") $(compgen -W \"{}\" -- "
                     "\"$cur\") )", options);
        fmt::println("    return 0");
        fmt::println("}}");
        fmt::println("complete -F _forge forge");
        return kExitOk;
    }

    if (shell == "zsh") {
        fmt::println("#compdef forge");
        fmt::println("# Generated by `forge completions zsh`. Install as _forge on $fpath.");
        fmt::println("_forge() {{");
        fmt::println("    local -a _forge_commands _forge_options");
        fmt::println("    _forge_commands=({})", names);
        fmt::println("    _forge_options=({} --help)", options);
        fmt::println("    if (( CURRENT == 2 )); then");
        fmt::println("        _describe -t commands 'forge command' _forge_commands");
        fmt::println("        return");
        fmt::println("    fi");
        fmt::println("    _alternative \\");
        fmt::println("        'files:file:_files' \\");
        fmt::println("        'options:option:compadd -S \"\" -a _forge_options'");
        fmt::println("}}");
        fmt::println("_forge \"$@\"");
        return kExitOk;
    }

    if (shell == "fish") {
        fmt::println("# forge fish completion - generated by `forge completions fish`.");
        fmt::println("# Install as ~/.config/fish/completions/forge.fish.");
        fmt::println("complete -c forge -f");
        for (const auto& c : commands) {
            const std::string_view note = c.note.empty() ? c.spec : c.note;
            fmt::println("complete -c forge -n '__fish_use_subcommand' -a '{}' -d '{}'", c.name,
                         fish_quote(note));
        }
        for (const auto& option : kOptionTokens) {
            fmt::println("complete -c forge -n 'not __fish_use_subcommand' -a '{}' -d '{}'",
                         option.spelling, fish_quote(option.summary));
        }
        fmt::println("complete -c forge -n 'not __fish_use_subcommand' -F");
        return kExitOk;
    }

    if (shell == "powershell") {
        fmt::println("# forge PowerShell completion - generated by "
                     "`forge completions powershell`.");
        fmt::println("# Add to $PROFILE, or dot-source it from there.");
        fmt::println("Register-ArgumentCompleter -Native -CommandName forge -ScriptBlock {{");
        fmt::println("    param($wordToComplete, $commandAst, $cursorPosition)");
        fmt::println("    $commands = @('{}')", names);
        fmt::println("    $options  = @('{}', '--help')", options);
        fmt::println("    $words = $commandAst.CommandElements.Count");
        fmt::println("    $pool = if ($words -le 2 -and -not $wordToComplete.Contains('=')) "
                     "{{ $commands + $options }} else {{ $options }}");
        fmt::println("    $pool | Where-Object {{ $_ -like \"$wordToComplete*\" }} | "
                     "ForEach-Object {{");
        fmt::println("        [System.Management.Automation.CompletionResult]::new("
                     "$_, $_, 'ParameterValue', $_)");
        fmt::println("    }}");
        fmt::println("}}");
        return kExitOk;
    }

    fmt::println(stderr, "error: unknown shell '{}' ({})", shell, kCompletionShells);
    return kExitUsage;
}

}  // namespace forge_cli
