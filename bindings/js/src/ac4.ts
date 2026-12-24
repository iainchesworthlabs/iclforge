// A typed wrapper over the AC-4 embind module apps/demos/wasm/ac4_bindings.cpp
// builds (apps/demos/wasm/CMakeLists.txt's `iclforge_wasm_ac4` target,
// `-sEXPORT_NAME=createIclForgeAc4Module`) - the AC-4 counterpart of
// push-decoder.ts, not of decoder-worker.ts.
//
// NO WORKER PROTOCOL HERE, unlike decoder-worker.ts's realtime AudioWorklet
// pipeline (a dedicated module Worker, postMessage init/push/flush/close, a
// SharedArrayBuffer ring buffer for the audio-rendering thread to drain).
// That protocol is shaped specifically for one job: continuous PCM feeding a
// live Web Audio graph from a single decode-only class with a "channels" vs
// "fold" output choice (types.ts's WriteTarget). Nothing about this module
// matches that shape - it covers BOTH decode AND encode, the decoder's own
// surface is wider and unrelated to a fold (presentations, concealment,
// object audio), and there is no existing encode-side Worker/ring-buffer
// precedent anywhere in this package to extend either: encoder_bindings.cpp's
// own consumer (apps/demos/wasm/encode/app.js) drives its `Encoder` class directly
// from the page, no Worker involved. Rather than force AC-4's shape onto a
// protocol built for a different job, or invent a second, unrelated Worker
// protocol from nothing, this is a plain ES module: it loads the glue and
// exposes Ac4Decoder/Ac4Encoder directly, the same "thin typed class wrapping
// the native embind class 1:1" shape push-decoder.ts's PushDecoder already
// uses. A Worker-based pipeline - if AC-4 ever needs realtime playback the
// way the AC-3 side does - belongs beside this file later, built ON TOP of
// these two classes exactly as decoder-worker.ts is built on push-decoder.ts,
// not folded into this one.
//
// The one piece of decoder-worker.ts's technique this file DOES need, and
// copies exactly: loadEmscriptenGlue()'s fetch-text/Blob/import() dance and
// its `locateFile` override. `-sMODULARIZE=1` output is a classic/UMD
// script, not an ES module, so it cannot be `import`ed directly; and without
// `locateFile`, the glue's own relative `.wasm` fetch resolves against the
// `blob:` URL it was imported from rather than against `glueUrl`, and fails
// silently deep inside the glue's own async init chain (see memory note
// feedback-emscripten-worker-blob-locatefile.md for the exact failure mode
// this avoids).
//
// Two conventions cross into the native calls below - see ac4_bindings.cpp's
// own header comment for the reasons. The decoder's constructor and setters
// take flat primitives with two sentinels, because neither AC-3 binding had
// an existing convention to copy: NaN for "no output level set" (the wire
// value a JS `undefined` already coerces to for a `double` parameter, so
// passing either works), and -1 for "no presentation id/index chosen" (ints
// have no NaN of their own, and 0 is a real id/index). The encoder's
// constructor and its metadata updates are plain objects, the caller's
// options as given: a field left out keeps the C++ struct's default, so the
// defaults live in one place, the C++ header, and are not repeated here.

/** iclforge::ac4::DrcMode's own numeric order (decoder.hpp) - kept in sync by hand. */
export enum Ac4DrcMode {
  Off = 0,
  Default = 1,
  HomeTheatre = 2,
  FlatPanelTv = 3,
  PortableSpeakers = 4,
  PortableHeadphones = 5,
}

/** iclforge::ac4::DownmixTarget's own numeric order (decoder.hpp) - kept in sync by hand. */
export enum Ac4DownmixTarget {
  AsCoded = 0,
  FiveX = 1,
  Stereo = 2,
  LoRo = 3,
  LtRt = 4,
  Mono = 5,
  SevenX4 = 6,
  SevenX2 = 7,
  SevenX0 = 8,
  FiveX4 = 9,
  FiveX2 = 10,
}

/** iclforge::ac4::DecodingMode's own numeric order (decoder.hpp) - kept in sync by hand. */
export enum Ac4DecodingMode {
  Full = 0,
  Core = 1,
}

/** iclforge::ac4::ConcealmentPolicy's own numeric order (decoder.hpp) - kept in sync by hand. */
export enum Ac4ConcealmentPolicy {
  None = 0,
  RepeatFade = 1,
  Mute = 2,
}

/** iclforge::ac4::CodecMode's own numeric order (encoder.hpp) - kept in sync by hand. */
export enum Ac4CodecMode {
  Auto = 0,
  Simple = 1,
  Aspx = 2,
  AspxAcpl1 = 3,
  AspxAcpl2 = 4,
  AspxAcpl3 = 5,
  Scpl = 6,
  AspxScpl = 7,
  AspxAjcc = 8,
}

/** iclforge::ac4::RateMode's own numeric order (encoder.hpp) - kept in sync by hand. */
export enum Ac4RateMode {
  Constant = 0,
  Average = 1,
  Variable = 2,
}

/** iclforge::ac4::BedChannel's own codes, Part 2 Table 66's nonstd_bed_channel_assignment (encoder.hpp) - kept in sync by hand. */
export enum Ac4BedChannel {
  Left = 0,
  Right = 1,
  Centre = 2,
  LeftSurround = 4,
  RightSurround = 5,
  LeftBack = 6,
  RightBack = 7,
  TopFrontLeft = 8,
  TopFrontRight = 9,
  TopSideLeft = 10,
  TopSideRight = 11,
  TopBackLeft = 12,
  TopBackRight = 13,
  LeftWide = 14,
  RightWide = 15,
}

/** iclforge::ac4::ObjectCoding's own numeric order (encoder.hpp) - kept in sync by hand. */
export enum Ac4ObjectCoding {
  /** An A-JOC substream (Part 2 clause 5.7): a downmix and the matrices that rebuild the objects from it. */
  Ajoc = 0,
  /** Direct-coded object substreams (clause 6.2.1.11): dynamic objects and the LFE, no bed objects. */
  Direct = 1,
}

/** iclforge::ac4::AjocDownmix's own numeric order (encoder.hpp) - kept in sync by hand. */
export enum Ac4AjocDownmix {
  /** Downmix signals the encoder computes, each the sum of a group of objects. */
  Computed = 0,
  /** A static 5.0 bed the objects are panned onto by X and Y (no LFE object). */
  Static50 = 1,
  /** A static 5.1 bed, the LFE object onto the LFE. */
  Static51 = 2,
}

/** iclforge::ac4::AdditionalPair's own numeric order (encoder.hpp, Part 1 Table 88) - kept in sync by hand. */
export enum Ac4AdditionalPair {
  None = 0,
  /** 3/4/0: Lb and Rb. */
  Back = 1,
  /** 5/2/0: Lw and Rw. */
  Wide = 2,
  /** 3/2/2: Tfl and Tfr. */
  TopFront = 3,
}

/** iclforge::ac4::LoudnessPractice's own codes, Part 1 Table 156 (encoder.hpp) - kept in sync by hand. */
export enum Ac4LoudnessPractice {
  NotIndicated = 0,
  AtscA85 = 1,
  EbuR128 = 2,
  AribTrB32 = 3,
  FreeTvOp59 = 4,
  Manual = 14,
  ConsumerLeveller = 15,
}

/** iclforge::ac4::DialogueGating's own numeric order (encoder.hpp) - kept in sync by hand. */
export enum Ac4DialogueGating {
  NotIndicated = 0,
  /** Automated, on the centre or on the power sum of left and right. */
  CentreOrLeftRight = 1,
  /** Automated, on each front channel. */
  LeftCentreRight = 2,
  Manual = 3,
}

/** iclforge::ac4::DrcProfile's own numeric order (encoder.hpp) - kept in sync by hand. */
export enum Ac4DrcProfile {
  None = 0,
  FilmStandard = 1,
  FilmLight = 2,
  MusicStandard = 3,
  MusicLight = 4,
  Speech = 5,
}

/** iclforge::ac4::PreferredDownmix's own numeric order (encoder.hpp) - kept in sync by hand. */
export enum Ac4PreferredDownmix {
  NotIndicated = 0,
  LoRo = 1,
  LtRt = 2,
  LtRtProLogicII = 3,
}

/** iclforge::ac4::HeightDownmix's own numeric order (encoder.hpp) - kept in sync by hand. */
export enum Ac4HeightDownmix {
  Front = 0,
  Surround = 1,
  FrontAndSurround = 2,
}

/** iclforge::ac4::DialogueSource's own numeric order (encoder.hpp) - kept in sync by hand. */
export enum Ac4DialogueSource {
  /** The channels {@link Ac4DialogueConfig} marks hold the dialogue. */
  MarkedChannels = 0,
  /** The dialogue on its own, given to {@link Ac4Encoder.encodeDialogue}. */
  Stem = 1,
}

/** iclforge::ac4::DialogueMethod's own numeric order (encoder.hpp) - kept in sync by hand. */
export enum Ac4DialogueMethod {
  ChannelIndependent = 0,
  Mid = 1,
  CrossChannel = 2,
}

/** iclforge::ac4::ContentClassifier's own numeric order (encoder.hpp) - kept in sync by hand. */
export enum Ac4ContentClassifier {
  CompleteMain = 0,
  MusicAndEffects = 1,
  VisuallyImpaired = 2,
  HearingImpaired = 3,
  Dialogue = 4,
  Commentary = 5,
  Emergency = 6,
  VoiceOver = 7,
}

export interface Ac4PresentationChoice {
  /** iclforge::ac4::PresentationChoice::presentation_id; unset (or omitted) selects by index/preference instead. */
  presentationId?: number;
  /** iclforge::ac4::PresentationChoice::index, a position in the table of contents. */
  index?: number;
  /** An IETF BCP 47 tag; empty (the default) for none. */
  language?: string;
}

export interface Ac4OutputOptions {
  /** iclforge::ac4::OutputConfig::output_level_dbfs; unset leaves the stream at its coded level. */
  outputLevelDbfs?: number;
  drc?: Ac4DrcMode;
  headphones?: boolean;
  dialogueEnhancementDb?: number;
  downmix?: Ac4DownmixTarget;
  mixLfe?: boolean;
  dialogueGainDb?: number;
  associatedGainDb?: number;
}

export interface Ac4DecoderOptions {
  outputLevelDbfs?: number;
  drc?: Ac4DrcMode;
  downmix?: Ac4DownmixTarget;
  decodingMode?: Ac4DecodingMode;
  concealment?: Ac4ConcealmentPolicy;
  presentation?: Ac4PresentationChoice;
  /** iclforge::ac4::DecoderConfig::level (md_compat); default 7, matching the C++ struct default. */
  mdCompatLevel?: number;
}

/**
 * iclforge::ac4::ObjectProperties (Part 2 Annex F.2 to F.10 and add_per_object_md()'s
 * data), as the decoder returns it and the encoder takes it; every field is
 * optional for the encoder and keeps iclforge::ac4::ObjectProperties{}'s default (active,
 * 0 dB, priority 1, the room's centre, depth exponent 1) when left out. Each
 * value is written to the nearest its code has and refused off its range:
 * gainDb +15 to -49 dB in steps of 1, or -Infinity; priority 0 to 1 in steps of
 * 1/31; position X and Y 0 to 1 in steps of 1/62, Z -1 to 1 in steps of 1/15
 * (a dynamic object's); zoneMask 0 to 7; width 0 to 1 in steps of 1/31 per
 * axis; screenFactor 0 or 1/8 to 1 in steps of 1/8; depthExponent exactly
 * 0.25, 0.5, 1 or 2; distance 1 or more, or Infinity, null for none;
 * divergence 0 to 1; headphoneRenderMode 0 to 3, null for none.
 */
export interface RawAc4ObjectProperties {
  active: boolean;
  gainDb: number;
  priority: number;
  /** [x, y, z], Annex F.2. */
  position: [number, number, number];
  zoneMask: number;
  enableElevation: boolean;
  snap: boolean;
  /** The object's width in X, Y and Z, Annex F.6. */
  width: [number, number, number];
  screenFactor: number;
  depthExponent: number;
  distance: number | null;
  divergence: number;
  trimDisabled: boolean;
  headphoneRenderMode: number | null;
  headTrackDisabled: boolean;
}

/** An object's metadata for the encoder: the fields to change from iclforge::ac4::ObjectProperties{}'s defaults. */
export type Ac4ObjectProperties = Partial<RawAc4ObjectProperties>;

/** iclforge::ac4::ObjectConfig: one object of an {@link Ac4ObjectsConfig}, the input channel at its index. */
export interface Ac4ObjectConfig {
  /** A bed object from this loudspeaker; a dynamic object where left out. */
  bed?: Ac4BedChannel;
  /** The LFE, at most one object's: its bed channel and position are ignored. */
  lfe?: boolean;
  /** What is in force from the first sample. */
  properties?: Ac4ObjectProperties;
}

/**
 * iclforge::ac4::ObjectsConfig: the objects of the one object substream a stream can
 * have, and how they are coded. The limits are the encoder's: 1 to 64
 * objects, at most one the LFE and at least one not; as A-JOC a computed
 * downmix of `downmixSignals` signals (1 to 11, no more than the full-band
 * objects) or a static 5.0 bed (no LFE object) or 5.1 bed (with one), and
 * `parameterBands` one of 23, 15, 12, 9, 7, 5, 3 or 1; direct-coded, dynamic
 * objects and the LFE only; frameRateIndex 13 only. {@link Ac4Encoder.constructionError}
 * names the rule a configuration breaks.
 */
export interface Ac4ObjectsConfig {
  objects: Ac4ObjectConfig[];
  coding?: Ac4ObjectCoding;
  downmix?: Ac4AjocDownmix;
  /** A computed downmix's signals; one a 32 kbps of the substream's rate, up to 10, where left out. */
  downmixSignals?: number;
  /** A-JOC's decorrelators (Part 2 clause 5.7.3.5). */
  decorrelation?: boolean;
  /** A-JOC's parameter bands (Table 78); 23, 15 or 12 by the rate where left out. */
  parameterBands?: number;
  coarse?: boolean;
  /** oamd_common_data()'s master_screen_size_ratio_code, 0 to 31. */
  screenSizeRatioCode?: number;
  bedObjectChanDistribute?: boolean;
}

/**
 * iclforge::ac4::ObjectMetadataUpdate: a change to an object's metadata, given to
 * {@link Ac4Encoder.encode} with the input it belongs to. From input sample
 * `sample` of that call's channels (0 its first, and any later one) the object
 * `object` - an index into {@link Ac4ObjectsConfig.objects} - moves to
 * `properties` over `rampSamples` (0 to 2047, or 2048). The decoder reports it
 * at the output sample the input sample comes out at ({@link Ac4Encoder.delaySamples}
 * plus {@link Ac4Encoder.decoderDelaySamples} later), to within 32 samples.
 */
export interface Ac4ObjectMetadataUpdate {
  object: number;
  sample: number;
  rampSamples?: number;
  properties?: Ac4ObjectProperties;
}

/**
 * iclforge::ac4::EncoderConfig::Experimental: syntax only this project's readers have
 * read from this encoder, off unless asked for.
 */
export interface Ac4Experimental {
  /** The ASPX mode's pairs as sum and balance where that is fewer bits. */
  aspxBalance?: boolean;
  /** The ASPX mode's VARVAR framing. */
  aspxVarvar?: boolean;
  /** Frequency interleaved waveform coding above the crossover. */
  aspxInterleave?: boolean;
  /** The 5.X and 7.X elements' coding_config 1 to 3 and 2ch_mode 1. */
  codingConfigs?: boolean;
  /** Seven or eight input channels, with this pair beyond L R C Ls Rs. */
  sevenX?: Ac4AdditionalPair;
  /** The A-CPL modes DEE's streams do not use (ASPX_ACPL_1, stereo A-CPL). */
  acpl?: boolean;
  /** 7.0.4 and 7.1.4 with the back pair: eleven or twelve input channels. */
  backPair?: boolean;
  /** The immersive element's ASPX_AJCC. */
  ajcc?: boolean;
  /** Object audio; required by {@link Ac4EncoderOptions.objects}. */
  objects?: boolean;
  /** 9.0.4 and 9.1.4: thirteen or fourteen input channels. */
  nineX4?: boolean;
  /** Allows {@link Ac4DrcModeConfig.gainsConfig}. */
  drcGains?: boolean;
  /** A 3.0 substream, three input channels (L R C), for the dialogue of a music and effects presentation. */
  threeZero?: boolean;
  /** Spectral noise fill, in bands that quantise to zero (Part 1 clause 5.1.4). */
  noiseFill?: boolean;
  /** The efficient high frame rate mode (Part 2 clause 5.1.3): each codec frame sent as 2 or 4 raw frames, at frameRateIndex 5 to 12; 1, the default, is off. */
  frameRateFraction?: number;
  /** The 22.2 element: twenty-four input channels, and no other count. */
  twentyTwoTwo?: boolean;
}

/** iclforge::ac4::FurtherLoudness: measured loudness beyond `dialnormDb` (Part 1 clause 4.3.13). A value left out is not sent. */
export interface Ac4FurtherLoudness {
  practice?: Ac4LoudnessPractice;
  correctedWithGating?: Ac4DialogueGating;
  correctedInRealTime?: boolean;
  /** BS.1770, relative gated. */
  integratedLkfs?: number;
  /** Gated as `speechGating` says. */
  speechGatedLkfs?: number;
  speechGating?: Ac4DialogueGating;
  maxShortTermLufs?: number;
  maxTruePeakDbtp?: number;
  /** EBU Tech 3342. */
  loudnessRangeLu?: number;
  /** Whether `loudnessRangeLu` is EBU Tech 3342 version 2, the default, and not version 1. */
  loudnessRangeV2?: boolean;
  maxMomentaryLufs?: number;
}

/** iclforge::ac4::DrcModeConfig: one DRC decoder mode the stream carries (Part 1 Table 161). */
export interface Ac4DrcModeConfig {
  /** 0 home theatre, 1 flat panel TV, 2 portable speakers, 3 portable headphones; 4 to 7 for the output levels below, 0 to -31 dBFS. */
  id: number;
  outputLevelFromDb?: number;
  outputLevelToDb?: number;
  /** The mode's own curve, in place of {@link Ac4DrcConfig.profile}. */
  profile?: Ac4DrcProfile;
  /** The id of an earlier mode to repeat. */
  repeatOf?: number;
  /** Sends the gains the profile gives the input in place of its curve, as drc_gains_config 0 to 3 (Part 1 Table 163); needs `experimental.drcGains`. */
  gainsConfig?: number;
}

/** iclforge::ac4::DrcConfig: the DRC metadata of a stream or a presentation. */
export interface Ac4DrcConfig {
  /** Default {@link Ac4DrcProfile.FilmLight}. */
  profile?: Ac4DrcProfile;
  modes?: Ac4DrcModeConfig[];
}

/** iclforge::ac4::DownmixConfig: the downmix gains the stream carries, in dB. One with no default is not sent where left out. */
export interface Ac4DownmixConfig {
  /** Default -3. */
  loroCentreDb?: number;
  /** Default -3. */
  loroSurroundDb?: number;
  ltrtCentreDb?: number;
  ltrtSurroundDb?: number;
  lfeDb?: number;
  /** Default {@link Ac4PreferredDownmix.LoRo}. */
  preferred?: Ac4PreferredDownmix;
  loroCorrectionDb2?: number;
  ltrtCorrectionDb2?: number;
  /** Where the height channels go. */
  height?: Ac4HeightDownmix;
  /** Default -3. */
  heightDb?: number;
  /** Default -3. */
  backDb?: number;
}

/** iclforge::ac4::DialogueConfig: dialogue enhancement (Part 1 clause 5.7.8), which lets a decoder raise the dialogue. */
export interface Ac4DialogueConfig {
  method?: Ac4DialogueMethod;
  source?: Ac4DialogueSource;
  /** Whether the left channel holds dialogue. */
  left?: boolean;
  /** Whether the right channel holds dialogue. */
  right?: boolean;
  /** Whether the centre channel holds dialogue; the default is that it does. */
  centre?: boolean;
  /** The most a decoder may raise the dialogue by: 3, 6, 9 (the default) or 12. */
  maxGainDb?: number;
  /** Codes the dialogue itself too, in a substream that `enhances` this one. */
  hybrid?: boolean;
  /** The waveform's share of the enhancement with `hybrid`, 0 to 1 in steps of 1/31. */
  waveformShare?: number;
}

/** iclforge::ac4::DialogueMix: how a dialogue substream goes into the mix. */
export interface Ac4DialogueMix {
  /** The most a listener may raise the dialogue by: 3, 6, 9 or 12; 0 dB where left out. */
  maxGainDb?: number;
  /** Where the dialogue sits, clockwise from the front, 0 to 358.5 in steps of 1.5 (330 is left, 30 right): one angle for a mono dialogue, two for a stereo one. */
  panDegrees?: number[];
}

/** iclforge::ac4::EmdfPayload: data of the caller's own, carried in every frame of a substream or a presentation. */
export interface Ac4EmdfPayload {
  /** 1 and up. */
  id: number;
  bytes: Uint8Array;
  sampleOffset?: number;
  duration?: number;
  groupId?: number;
  codecData?: number;
  /** Default `true`. */
  discardUnknown?: boolean;
  frameAligned?: boolean;
  createDuplicate?: boolean;
  removeDuplicate?: boolean;
  priority?: number;
  processingAllowed?: number;
}

/**
 * iclforge::ac4::SubstreamConfig: one independently coded part of the programme. The
 * substreams' channels are the encoder's input channels, in the order of the
 * list.
 */
export interface Ac4SubstreamConfig {
  /** Default 2. */
  channels?: number;
  /** The substream's part of the stream's rate; shared by channel count where left out. */
  bitrateKbps?: number;
  codecMode?: Ac4CodecMode;
  content?: Ac4ContentClassifier;
  /** An IETF BCP 47 tag. */
  language?: string;
  dialogue?: Ac4DialogueConfig;
  /** For a dialogue substream. */
  dialogueMix?: Ac4DialogueMix;
  /** Makes this a dialogue enhancement substream: the waveform of that substream's `hybrid` dialogue enhancement. It takes no input channels, and `channels` is ignored. */
  enhances?: number;
  emdf?: Ac4EmdfPayload[];
  /** An object substream in place of channels: the stream's only one. */
  objects?: Ac4ObjectsConfig;
}

/** iclforge::ac4::AssociatedMix: the main audio's gains while the associated audio plays, 0 to -76.2 dB in steps of 0.3, or -Infinity. */
export interface Ac4AssociatedMix {
  mainDb?: number;
  mainCentreDb?: number;
  mainFrontDb?: number;
  /** Where a mono associated audio sits, as {@link Ac4DialogueMix.panDegrees}. */
  panDegrees?: number;
}

/** iclforge::ac4::PresentationConfig: a set of substreams a decoder plays together. */
export interface Ac4PresentationConfig {
  /**
   * Part 2 Table 53: 0 music and effects with dialogue, 1 main with dialogue enhancement, 2 main
   * with associated audio, 3 music and effects with dialogue and associated audio, 4 main with
   * dialogue enhancement and associated audio, 5 roles by each substream's `content`, 6 EMDF
   * payloads alone. Left out for one substream alone.
   */
  config?: number;
  /** Indexes into {@link Ac4EncoderOptions.substreams}, in Table 53's order; none for `config` 6. */
  substreams?: number[];
  /** What a player selects the presentation by, no two the same; the least free number where left out. */
  presentationId?: number;
  /** The least decoder level that plays it; computed where left out. */
  mdCompat?: number;
  enabled?: boolean;
  preVirtualized?: boolean;
  /** Makes this an alternative presentation of this name: UTF-8, at most 31 bytes. */
  name?: string;
  /** In place of the stream's, as `loudness`, `drc` and `downmix` are. */
  dialnormDb?: number;
  loudness?: Ac4FurtherLoudness;
  drc?: Ac4DrcConfig;
  downmix?: Ac4DownmixConfig;
  /** One gain for each of `substreams`: 0 to -15.5 dB in steps of 0.25, or -Infinity. 0 dB where left out. */
  gainsDb?: number[];
  associated?: Ac4AssociatedMix;
  emdf?: Ac4EmdfPayload[];
}

/** iclforge::ac4::EncoderConfig. A field left out keeps the C++ default. */
export interface Ac4EncoderOptions {
  /** 1, 2, 5, 6, 9 or 10 (see iclforge::ac4::EncoderConfig::channels); ignored with `objects`. */
  channels?: number;
  sampleRateHz?: number;
  frameRateIndex?: number;
  bitrateKbps?: number;
  rateMode?: Ac4RateMode;
  /** With `objects`, the object substream's. */
  codecMode?: Ac4CodecMode;
  iframeInterval?: number;
  dialnormDb?: number;
  /** Frames, counted from 0, that must be I-frames besides those `iframeInterval` makes. */
  iframes?: number[];
  /** Where the caller's fragments start, in samples of the decoded output from its first: the frame whose output starts there, or the first to start after it, is an I-frame. */
  fragmentStarts?: number[];
  experimental?: Ac4Experimental;
  /** The stream's one object substream in place of channels; needs `experimental.objects`. */
  objects?: Ac4ObjectsConfig;
  loudness?: Ac4FurtherLoudness;
  drc?: Ac4DrcConfig;
  downmix?: Ac4DownmixConfig;
  /** With `substreams`, set each substream's own instead. */
  dialogue?: Ac4DialogueConfig;
  /** The parts of the programme, in place of `channels`; more than one needs `presentations`. */
  substreams?: Ac4SubstreamConfig[];
  /** What a decoder can choose from: 1 to 64, which between them play every substream. */
  presentations?: Ac4PresentationConfig[];
}

/** iclforge::ac4::PresentationInfo, as Ac4Decoder.presentations() returns it. */
export interface RawAc4Presentation {
  index: number;
  presentationId: number | null;
  mdCompat: number | null;
  enabled: boolean;
  alternative: boolean;
  name: string;
  language: string;
  decodable: boolean;
  selectable: boolean;
  /** Channel layout as strings (iclforge::ac4::describe(Speaker)), the same convention decoder_bindings.cpp uses for AC-3. */
  speakers: string[];
}

export interface RawAc4Concealment {
  error: string;
  action: "repeatFade" | "mute";
}

/** iclforge::ac4::ObjectUpdate (Part 2 Annex F.11): one block update within a decoded frame. */
export interface RawAc4ObjectUpdate {
  /** The output sample of the frame the update takes effect at, counted with the decoder's delay as the frame's channels are. */
  sample: number;
  /** The samples a renderer takes to move to `properties` from what was in force. */
  rampSamples: number;
  properties: RawAc4ObjectProperties;
}

export interface RawAc4Object {
  kind: "bed" | "dyn" | "isf";
  lfe: boolean;
  /** A bed object's loudspeaker (iclforge::ac4::describe(Speaker)); null otherwise. */
  speaker: string | null;
  samples: Float32Array;
  /** What is in force at the frame's first sample. */
  properties: RawAc4ObjectProperties;
  /** The block updates within the frame, in the order they take effect. */
  updates: RawAc4ObjectUpdate[];
}

/** What Ac4Decoder.decodeFrame() returns for a decoded (or concealed) frame. */
export interface RawAc4DecodedFrame {
  sampleRate: number;
  sequenceCounter: number;
  /** Index of the decoded presentation in the frame's table of contents. */
  presentation: number;
  presentationId: number | null;
  samples: number;
  channels: Float32Array[];
  speakers: string[];
  concealed: RawAc4Concealment | null;
  /** In the decoder's order, not the encoder's input order: the LFE first, then the bed objects, then the dynamic objects, each group in the order the encoder's {@link Ac4ObjectsConfig} lists it. */
  objects: RawAc4Object[];
}

export interface RawAc4EncodedFrame {
  data: Uint8Array;
  /** PCM samples per channel this frame decodes to, at the input's rate. */
  samples: number;
  iframe: boolean;
}

/** The Embind class ac4_bindings.cpp's `Ac4Decoder` builds. */
export interface NativeAc4Decoder {
  decodeFrame(bytes: Uint8Array): RawAc4DecodedFrame | null;
  setOutput(
    outputLevelDbfs: number,
    drc: number,
    headphones: boolean,
    dialogueEnhancementDb: number,
    downmix: number,
    mixLfe: boolean,
    dialogueGainDb: number,
    associatedGainDb: number,
  ): void;
  setPresentation(presentationId: number, presentationIndex: number, language: string): void;
  reset(): void;
  refusalReason(): string;
  latencySamples(): number;
  presentations(): RawAc4Presentation[];
  delete(): void;
}

/** The Embind class ac4_bindings.cpp's `Ac4Encoder` builds. */
export interface NativeAc4Encoder {
  encode(channels: Float32Array[], updates: Ac4ObjectMetadataUpdate[]): RawAc4EncodedFrame[];
  encodeDialogue(channels: Float32Array[], dialogue: Float32Array[]): RawAc4EncodedFrame[];
  flush(): RawAc4EncodedFrame[];
  error(): string;
  constructionError(): string;
  codecMode(): number;
  delaySamples(): number;
  decoderDelaySamples(): number;
  buildDac4(): Uint8Array;
  dac4Refusal(): string;
  delete(): void;
}

/** The Embind module `apps/demos/wasm/ac4_bindings.cpp` builds - what `createIclForgeAc4Module()` resolves to. */
export interface Ac4EmbindModule {
  Ac4Decoder: new (
    outputLevelDbfs: number,
    drc: number,
    downmix: number,
    decodingMode: number,
    concealment: number,
    presentationId: number,
    presentationIndex: number,
    language: string,
    level: number,
  ) => NativeAc4Decoder;
  Ac4Encoder: new (options: Ac4EncoderOptions) => NativeAc4Encoder;
  syncFrame(rawFrame: Uint8Array, crc: boolean): Uint8Array;
  scanSyncFrames(data: Uint8Array): {
    frames: { offset: number; size: number; crcOk: boolean | null }[];
    stoppedAt: number | null;
  };
}

/** The MODULARIZE factory Emscripten attaches as `createIclForgeAc4Module` - see apps/demos/wasm/CMakeLists.txt's link options. */
export type Ac4ModuleFactory = (moduleOverrides?: Record<string, unknown>) => Promise<Ac4EmbindModule>;

async function loadEmscriptenGlue(glueUrl: string): Promise<Ac4ModuleFactory> {
  const source = await (await fetch(glueUrl)).text();
  // createIclForgeAc4Module is the MODULARIZE+EXPORT_NAME global the glue
  // defines when evaluated as a plain script (apps/demos/wasm/CMakeLists.txt's
  // link options for iclforge_wasm_ac4) - re-exporting it is what makes the
  // Blob URL below `import`able, the same technique decoder-worker.ts uses
  // for createIclForgeModule.
  const blob = new Blob([source, "\nexport default createIclForgeAc4Module;\n"], {
    type: "text/javascript",
  });
  const blobUrl = URL.createObjectURL(blob);
  try {
    const namespace = (await import(/* webpackIgnore: true */ blobUrl)) as { default: Ac4ModuleFactory };
    return namespace.default;
  } finally {
    URL.revokeObjectURL(blobUrl);
  }
}

/**
 * Fetches, loads and instantiates the AC-4 Embind module from `glueUrl`
 * (the compiled `iclforge_ac4.js`). `locateFile` is set so the glue's own
 * `.wasm` fetch resolves beside `glueUrl` rather than against the Blob URL
 * it was imported from - see this file's header comment.
 */
export async function loadAc4Module(glueUrl: string): Promise<Ac4EmbindModule> {
  const factory = await loadEmscriptenGlue(glueUrl);
  return factory({ locateFile: (path: string) => new URL(path, glueUrl).href });
}

const DEFAULT_DECODER_OPTIONS: Ac4DecoderOptions = {};
const DEFAULT_PRESENTATION_CHOICE: Ac4PresentationChoice = {};

/** A thin, typed wrapper over the Embind `Ac4Decoder` class - see this file's header comment. */
export class Ac4Decoder {
  readonly #native: NativeAc4Decoder;
  #closed = false;

  constructor(module: Ac4EmbindModule, options: Ac4DecoderOptions = DEFAULT_DECODER_OPTIONS) {
    const presentation = options.presentation ?? DEFAULT_PRESENTATION_CHOICE;
    this.#native = new module.Ac4Decoder(
      options.outputLevelDbfs ?? Number.NaN,
      options.drc ?? Ac4DrcMode.Default,
      options.downmix ?? Ac4DownmixTarget.AsCoded,
      options.decodingMode ?? Ac4DecodingMode.Full,
      options.concealment ?? Ac4ConcealmentPolicy.None,
      presentation.presentationId ?? -1,
      presentation.index ?? -1,
      presentation.language ?? "",
      options.mdCompatLevel ?? 7,
    );
  }

  /**
   * Decodes one raw_ac4_frame (an iclforge::ac4::SyncFrame's raw_ac4_frame, or an MP4
   * sample - strip any container/sync-frame wrapper first). Null for a
   * frame with no output and for a decode error with no concealment
   * configured - {@link refusalReason} says why in either case.
   *
   * The channel/object Float32Arrays on the returned frame are zero-copy
   * views into the WASM heap, valid only until the next `decodeFrame()`/
   * `reset()` call on this instance - copy them out if you need them later.
   */
  decodeFrame(bytes: Uint8Array): RawAc4DecodedFrame | null {
    return this.#native.decodeFrame(bytes);
  }

  /** Changes the output processing from the next frame (iclforge::ac4::Decoder::set_output()). */
  setOutput(options: Ac4OutputOptions = {}): void {
    this.#native.setOutput(
      options.outputLevelDbfs ?? Number.NaN,
      options.drc ?? Ac4DrcMode.Default,
      options.headphones ?? false,
      options.dialogueEnhancementDb ?? 0,
      options.downmix ?? Ac4DownmixTarget.AsCoded,
      options.mixLfe ?? true,
      options.dialogueGainDb ?? 0,
      options.associatedGainDb ?? 0,
    );
  }

  /** Changes which presentation is decoded from the next frame (iclforge::ac4::Decoder::set_presentation()). */
  setPresentation(choice: Ac4PresentationChoice = DEFAULT_PRESENTATION_CHOICE): void {
    this.#native.setPresentation(choice.presentationId ?? -1, choice.index ?? -1, choice.language ?? "");
  }

  /** Forgets everything carried between frames (iclforge::ac4::Decoder::reset()). */
  reset(): void {
    this.#native.reset();
  }

  /** Why the last decodeFrame() failed, returned nothing or returned a concealed frame; empty otherwise. */
  get refusalReason(): string {
    return this.#native.refusalReason();
  }

  /** The decoder's delay at the output rate for the stream as last decoded. */
  get latencySamples(): number {
    return this.#native.latencySamples();
  }

  /** The presentations of the last frame read, in table-of-contents order; empty before one. */
  get presentations(): RawAc4Presentation[] {
    return this.#native.presentations();
  }

  /** Releases the underlying WASM object. Call when done - Embind instances are not garbage collected. */
  close(): void {
    if (this.#closed) return;
    this.#closed = true;
    this.#native.delete();
  }
}

/** A thin, typed wrapper over the Embind `Ac4Encoder` class - see this file's header comment. */
export class Ac4Encoder {
  readonly #native: NativeAc4Encoder;
  #closed = false;

  /**
   * A configuration the encoder refuses leaves no encoder to encode with:
   * {@link constructionError} says why, and encode()/flush() return no frames.
   */
  constructor(module: Ac4EmbindModule, options: Ac4EncoderOptions = {}) {
    this.#native = new module.Ac4Encoder(options);
  }

  /**
   * Planar samples at full scale 1.0, one Float32Array per input channel (or
   * per object of the object substream), any length, and for an encoder of
   * objects the changes to the objects' metadata within this input or after
   * it, in any order ({@link Ac4ObjectMetadataUpdate}). One the encoder
   * refuses - an object it lacks, a sample before this input's first, a
   * property off its range - fails the whole call: no frames, and
   * {@link error} says why. Returns the frames this input completes, in
   * order; the encoder's delay holds back the frames the last input still
   * needs. Each returned frame's `data` is an owned copy (unlike
   * decodeFrame()'s PCM views) - see ac4_bindings.cpp's own comment on why.
   */
  encode(channels: Float32Array[], updates: Ac4ObjectMetadataUpdate[] = []): RawAc4EncodedFrame[] {
    return this.#native.encode(channels, updates);
  }

  /**
   * {@link encode} for an encoder whose dialogue enhancement comes from a stem
   * ({@link Ac4DialogueSource.Stem}), which takes no other call: the programme
   * and, sample for sample, the dialogue in it, in the programme's channels
   * (every input channel, with several substreams; one without a stem ignores
   * its own).
   */
  encodeDialogue(channels: Float32Array[], dialogue: Float32Array[]): RawAc4EncodedFrame[] {
    return this.#native.encodeDialogue(channels, dialogue);
  }

  /** Ends the stream: returns the frames the delay still held. Takes no input after this. */
  flush(): RawAc4EncodedFrame[] {
    return this.#native.flush();
  }

  /** Why the last encode()/flush() call produced no frames when some were expected; empty otherwise. */
  get error(): string {
    return this.#native.error();
  }

  /** Why the constructor made no encoder - the first rule the configuration breaks, or the option it could not read; empty once construction succeeded. */
  get constructionError(): string {
    return this.#native.constructionError();
  }

  /** The codec mode the stream is coded in: what Ac4CodecMode.Auto resolved to, never Auto itself. */
  get codecMode(): number {
    return this.#native.codecMode();
  }

  /** Samples of silence the encoder puts before the input, at the input's rate. */
  get delaySamples(): number {
    return this.#native.delaySamples();
  }

  /** The delay iclforge::ac4::Decoder adds on top of {@link delaySamples}, at the input's rate. */
  get decoderDelaySamples(): number {
    return this.#native.decoderDelaySamples();
  }

  /** The 'dac4' box for the stream as encoded so far (iclforge::ac4::build_dac4()); empty where {@link dac4Refusal} is non-empty. */
  buildDac4(): Uint8Array {
    return this.#native.buildDac4();
  }

  /** Why buildDac4() has nothing to describe; empty once construction succeeded and every presentation can be described whole. */
  dac4Refusal(): string {
    return this.#native.dac4Refusal();
  }

  /** Releases the underlying WASM object. Call when done - Embind instances are not garbage collected. */
  close(): void {
    if (this.#closed) return;
    this.#closed = true;
    this.#native.delete();
  }
}

/** iclforge::ac4::sync_frame(): wraps `rawFrame` with the sync word, optional CRC and frame_size, for a raw .ac4 file or MPEG-2 TS. */
export function syncFrame(module: Ac4EmbindModule, rawFrame: Uint8Array, crc: boolean): Uint8Array {
  return module.syncFrame(rawFrame, crc);
}

/** One sync frame of a raw .ac4 stream. */
export interface Ac4SyncFrame {
  /** What {@link Ac4Decoder.decodeFrame} takes: a view into the bytes that were scanned. */
  rawFrame: Uint8Array;
  /** Whether the frame's CRC matches; null for a frame that carries none. */
  crcOk: boolean | null;
}

/**
 * iclforge::ac4::scan(): the frames of a raw .ac4 stream held in memory, front to back. `stoppedAt` is
 * the offset the walk stopped at where the data is not a whole number of sync
 * frames to its end, and null where it is.
 */
export function scanSyncFrames(
  module: Ac4EmbindModule,
  data: Uint8Array,
): { frames: Ac4SyncFrame[]; stoppedAt: number | null } {
  const { frames, stoppedAt } = module.scanSyncFrames(data);
  return {
    frames: frames.map(({ offset, size, crcOk }) => ({ rawFrame: data.subarray(offset, offset + size), crcOk })),
    stoppedAt,
  };
}
