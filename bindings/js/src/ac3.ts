// A typed wrapper over the AC-3 and E-AC-3 encoder Embind module that
// apps/demos/wasm/ac3_bindings.cpp builds (apps/demos/wasm/CMakeLists.txt's `iclforge_wasm_ac3`
// target, `-sEXPORT_NAME=createIclForgeAc3Module`): the two encoders with all their metadata, and
// the edits of the metadata of a finished stream. The decoder is push-decoder.ts's, in the decode
// module.
//
// A plain ES module like truehd.ts, with its conventions: a failure is thrown, what leaves the
// module is owned, and the glue is loaded with the loadEmscriptenGlue() technique ac4.ts explains.
//
// The options carry the names of the C++ fields in camel case, which are the names of A/52
// (`dialnorm`, `bsmod`, `dmixmod`), and a field left out keeps the C++ default. An enumeration is
// its number in the bit stream, so the enums below are those of the tables of A/52.

/**
 * iclforge::ac3::Acmod (A/52 Table 5.8): the channels of a stream, in the order that they are
 * given to the encoder. The LFE, if there is one, comes last.
 */
export enum Ac3Acmod {
    /** Two mono programmes. */
    DualMono = 0,
    /** C */
    Mono = 1,
    /** L, R */
    Stereo = 2,
    /** L, C, R */
    Front3 = 3,
    /** L, R, S */
    Front2Surround1 = 4,
    /** L, C, R, S */
    Front3Surround1 = 5,
    /** L, R, SL, SR */
    Front2Surround2 = 6,
    /** L, C, R, SL, SR */
    Front3Surround2 = 7,
}

/** iclforge::ac3::meta::ProfileId's own numeric order (drc.hpp) - kept in sync by hand. */
export enum Ac3DrcProfile {
    FilmStandard = 0,
    FilmLight = 1,
    MusicStandard = 2,
    MusicLight = 3,
    Speech = 4,
}

/**
 * What an encoder that searches its own parameters makes smallest
 * (iclforge::ac3::quality::Criterion).
 */
export enum Ac3SearchCriterion {
    None = 0,
    Distortion = 1,
    Perceptual = 2,
}

/** bsmod (A/52 Table 5.7): the type of service. */
export enum Ac3BitstreamMode {
    CompleteMain = 0,
    MusicAndEffects = 1,
    VisuallyImpaired = 2,
    HearingImpaired = 3,
    Dialogue = 4,
    Commentary = 5,
    Emergency = 6,
    /** Voice over with one channel, karaoke with more. */
    VoiceOverOrKaraoke = 7,
}

/** dsurmod (A/52 Table 5.11). */
export enum Ac3SurroundMode {
    NotIndicated = 0,
    NotDolbySurround = 1,
    DolbySurround = 2,
}

/** dsurexmod (A/52 Table D2.7). */
export enum Ac3SurroundExMode {
    NotIndicated = 0,
    NotSurroundEx = 1,
    SurroundEx = 2,
    ProLogicIIz = 3,
}

/** dheadphonmod (A/52 Table D2.8). */
export enum Ac3HeadphoneMode {
    NotIndicated = 0,
    NotDolbyHeadphone = 1,
    DolbyHeadphone = 2,
}

/** adconvtyp (A/52 Table D2.9). */
export enum Ac3AdConverterType {
    Standard = 0,
    Hdcd = 1,
}

/** roomtyp (A/52 Table 5.12). */
export enum Ac3RoomType {
    NotIndicated = 0,
    LargeRoomXCurve = 1,
    SmallRoomFlat = 2,
}

/** cmixlev (A/52 Table 5.9): the centre in a stereo downmix. */
export enum Ac3CentreMixLevel {
    Minus3dB = 0,
    Minus4_5dB = 1,
    Minus6dB = 2,
}

/** surmixlev (A/52 Table 5.10): the surrounds in a stereo downmix. */
export enum Ac3SurroundMixLevel {
    Minus3dB = 0,
    Minus6dB = 1,
    Silent = 2,
}

/** A 3-bit mix level (A/52 Tables D2.3 to D2.6). A surround level is -1.5 dB or less. */
export enum Ac3MixLevel {
    Plus3dB = 0,
    Plus1_5dB = 1,
    Unity = 2,
    Minus1_5dB = 3,
    Minus3dB = 4,
    Minus4_5dB = 5,
    Minus6dB = 6,
    Silent = 7,
}

/** dmixmod (A/52 Table D2.2): the stereo downmix that the producer prefers. */
export enum Ac3DownmixMode {
    NotIndicated = 0,
    LtRt = 1,
    LoRo = 2,
}

/** mixdef (A/52 Annex E): how much mixing data follows. */
export enum Ac3MixDefinition {
    None = 0,
    Premix = 1,
    Reserved = 2,
    Extended = 3,
}

/** iclforge::ac3::FrameError's own numeric order (silent_frame.hpp) - kept in sync by hand. */
export enum Ac3EncodeErrorKind {
    /** The wrapper refused an option or the input: the detail names it. */
    InvalidArgument = -1,
    InvalidBitrate = 0,
    InvalidDialnorm = 1,
    InvalidSubstream = 2,
    InvalidChannelMap = 3,
    TooManyChannels = 4,
    InvalidMixLevel = 5,
    InvalidObjectAudio = 6,
    InvalidBsi = 7,
}

/** iclforge::ac3::io::EditError's own numeric order (metadata_edit.hpp) - kept in sync by hand. */
export enum Ac3EditErrorKind {
    /** The wrapper refused a value: the detail names it. */
    InvalidArgument = -1,
    BadSyncWord = 0,
    Truncated = 1,
    UnsupportedBsid = 2,
    ReservedValue = 3,
    /** No frame has the field. {@link ac3InsertStreamMetadata} can add it. */
    FieldAbsent = 4,
    OutOfRange = 5,
    /** A frame cannot take the field. */
    CannotInsert = 6,
    /** An AC-3 frame has too little padding for the field. */
    NoSpareBits = 7,
}

/** What the encoder refused, as the library says it. */
export class Ac3EncodeError extends Error {
    readonly kind: Ac3EncodeErrorKind;
    readonly detail: string;

    constructor(kind: Ac3EncodeErrorKind, message: string, detail: string) {
        super(detail === '' ? message : `${message}: ${detail}`);
        this.name = 'Ac3EncodeError';
        this.kind = kind;
        this.detail = detail;
    }
}

/** Why the metadata of a stream could not be read or changed. */
export class Ac3EditError extends Error {
    readonly kind: Ac3EditErrorKind;
    readonly detail: string;

    constructor(kind: Ac3EditErrorKind, message: string, detail: string) {
        super(detail === '' ? message : `${message}: ${detail}`);
        this.name = 'Ac3EditError';
        this.kind = kind;
        this.detail = detail;
    }
}

/** iclforge::ac3::meta::HeavyConfig: the compr words, for a decoder in RF mode. */
export interface Ac3HeavyCompression {
    /** The level of the dialogue in RF mode. */
    dialogueTargetDbfs?: number;
    /** The mono downmix stays below this level. Default -0.5. */
    peakCeilingDbfs?: number;
    /** How fast the gain comes back after a peak. Default 20. */
    releaseDbPerSecond?: number;
}

/** The level and the room of the mix (A/52 §5.4.2.13 to 15). */
export interface Ac3AudioProduction {
    /** 0 to 31, for 80 to 111 dB SPL. */
    mixlevel?: number;
    roomtyp?: Ac3RoomType;
    /** E-AC-3 only: AC-3 has it in {@link Ac3ExtendedBsi}. */
    adconvtyp?: Ac3AdConverterType;
}

/**
 * What a stream says about its programme: the bsi fields of AC-3, and the infomdat group of
 * E-AC-3.
 */
export interface Ac3ProgrammeInfo {
    bsmod?: Ac3BitstreamMode;
    dsurmod?: Ac3SurroundMode;
    /** E-AC-3 only. */
    dheadphonmod?: Ac3HeadphoneMode;
    /** E-AC-3 only. */
    dsurexmod?: Ac3SurroundExMode;
    /** AC-3 only: whether a language code is sent. */
    langcod?: boolean;
    /** The same for the second programme of dual mono. */
    langcod2?: boolean;
    audprod?: Ac3AudioProduction;
    audprod2?: Ac3AudioProduction;
    copyrightb?: boolean;
    /** An original, and not a copy. Default `true`. */
    origbs?: boolean;
    /** AC-3 only: hours, minutes and periods of 8 seconds. */
    timecod1?: {hours?: number; minutes?: number; eightSeconds?: number};
    /** AC-3 only: seconds in the period of 8, frames of 1/30 s, and 1/64 frames. */
    timecod2?: {seconds?: number; frames?: number; sixtyFourths?: number};
    /** E-AC-3 only: the source had twice this sample rate. */
    sourcefscod?: boolean;
}

/** How to compress the programme before the mix. */
export interface Ac3PremixCompression {
    /** 0 the dynrng words, 1 the compr words. */
    premixcmpsel?: number;
    /** 0 the external programme, 1 this substream. */
    drcsrc?: number;
    premixcmpscl?: number;
}

/** The mixing data. `mixdef` selects the members that the stream has. */
export interface Ac3MixingParameters {
    mixdef?: Ac3MixDefinition;
    premix?: Ac3PremixCompression;
    reserved?: number;
    /** The scale of each channel of the external programme, as a code from 0 to 15. */
    external?: {
        premix?: Ac3PremixCompression;
        left?: number;
        centre?: number;
        right?: number;
        leftSurround?: number;
        rightSurround?: number;
        lfe?: number;
        dmixscl?: number;
        /** Two codes, or `null` for one that is not sent. */
        auxiliary?: (number | null)[];
    };
    speech?: {
        spchdat?: number;
        additional?: {
            spchdat1?: number;
            spchan1att?: number;
            more?: {spchdat2?: number; spchan2att?: number};
        };
    };
}

/** The direction of a mono programme. */
export interface Ac3PanInfo {
    /** 0 to 239, in steps of 1.5 degrees. */
    panmean?: number;
    paninfo?: number;
}

/** The mixmdat group of E-AC-3 (A/52 Annex E): the downmix levels and the mixing data. */
export interface Ac3MixMetadata {
    dmixmod?: Ac3DownmixMode;
    ltrtcmixlev?: Ac3MixLevel;
    lorocmixlev?: Ac3MixLevel;
    ltrtsurmixlev?: Ac3MixLevel;
    lorosurmixlev?: Ac3MixLevel;
    /** 0 to 31, for +10 to -21 dB. */
    lfemixlevcod?: number;
    /** 0 to 63: 0 is silence, and 1 to 63 are -50 to +12 dB. */
    pgmscl?: number;
    /** The same for the second programme of dual mono. */
    pgmscl2?: number;
    extpgmscl?: number;
    mixing?: Ac3MixingParameters;
    pan?: Ac3PanInfo;
    pan2?: Ac3PanInfo;
    /** Six codes, one for each block, or `null` for one that is not sent. */
    blkmixcfginfo?: (number|null)[];
}

/** The second group of AC-3's alternate syntax (A/52 Annex D). */
export interface Ac3ExtendedBsi {
    dsurexmod?: Ac3SurroundExMode;
    dheadphonmod?: Ac3HeadphoneMode;
    adconvtyp?: Ac3AdConverterType;
    encinfo?: boolean;
}

/** The variable bit rate of E-AC-3. The encoder then does not use `bitrateKbps`. */
export interface Eac3VariableRate {
    /** 0 to 1. Default 0.5. */
    quality?: number;
    minKbps?: number;
    maxKbps?: number;
    nominalKbps?: number;
    /** Holds a mean bit rate over a window of frames, in place of `quality`. */
    abr?: {targetKbps?: number; windowFrames?: number};
}

/** The options that the two codecs share. */
export interface Ac3CommonOptions {
    /** 48000 (the default), 44100 or 32000. E-AC-3 also has 24000, 22050 and 16000. */
    sampleRate?: number;
    /** Default 192. */
    bitrateKbps?: number;
    /** Default {@link Ac3Acmod.Stereo}. */
    acmod?: Ac3Acmod;
    lfe?: boolean;
    /** 1 to 31: the dialogue level is minus this number, in dBFS. Default 31. */
    dialnorm?: number;
    /** The second programme of dual mono, which needs it. */
    dialnorm2?: number;
    /** 0 to 60, or -1 (the default) for the choice of the encoder. */
    chbwcod?: number;
    /** 0 to 7, or -1 (the default) for the choice of the encoder. */
    fgaincod?: number;
    coupling?: boolean;
    /** 0 to 15, or -1 (the default) for the choice of the encoder. */
    cplbegf?: number;
    /** Writes dynamic range words with this profile. */
    drc?: Ac3DrcProfile;
    /** Writes compr words, for a decoder in RF mode. `{}` takes the defaults. */
    heavy?: Ac3HeavyCompression;
    /** The two for the second programme of dual mono. */
    drc2?: Ac3DrcProfile;
    heavy2?: Ac3HeavyCompression;
    /** Encodes each frame with more than one set of parameters, and keeps the best. Slower. */
    search?: Ac3SearchCriterion;
    /** Default `true`. */
    dither?: boolean;
    /** Default `true`. */
    deltaAllocation?: boolean;
    info?: Ac3ProgrammeInfo;
}

/** iclforge::ac3::EncoderConfig. A field left out keeps the C++ default. */
export interface Ac3EncoderOptions extends Ac3CommonOptions {
    eac3?: false;
    cplendf?: number;
    /** Default {@link Ac3CentreMixLevel.Minus4_5dB}. */
    cmixlev?: Ac3CentreMixLevel;
    /** Default {@link Ac3SurroundMixLevel.Minus6dB}. */
    surmixlev?: Ac3SurroundMixLevel;
    /**
     * The alternate syntax (bsid 6), in place of the time codes. `mix` uses only `dmixmod` and the
     * four mix levels.
     */
    alternateBsi?: {mix?: Ac3MixMetadata; extended?: Ac3ExtendedBsi};
}

/**
 * iclforge::ac3::eac3::FrameConfig, for one independent substream. A field left out keeps the C++
 * default.
 */
export interface Eac3EncoderOptions extends Ac3CommonOptions {
    eac3: true;
    vbr?: Eac3VariableRate;
    /** 1, 2, 3 or 6 (the default) blocks of 256 samples in each frame. */
    blocksPerFrame?: number;
    mixing?: Ac3MixMetadata;
    /** The encoder selects the coding tools itself. */
    autoTools?: boolean;
    /** Enhanced coupling. */
    enhanced?: boolean;
    /** Spectral extension. */
    spx?: boolean;
    spxbegf?: number;
    spxAtten?: boolean;
    spxattencod?: number;
    /** The adaptive hybrid transform. */
    aht?: boolean;
    gaqmod?: number;
    /** Transient pre-noise processing. */
    transientPrenoise?: boolean;
}

/** The downmix fields of a frame. A field that the frame does not have is null. */
export interface Ac3FrameMix {
    dmixmod: Ac3DownmixMode|null;
    ltrtcmixlev: Ac3MixLevel|null;
    lorocmixlev: Ac3MixLevel|null;
    ltrtsurmixlev: Ac3MixLevel|null;
    lorosurmixlev: Ac3MixLevel|null;
    lfemixlevcod: number|null;
}

/**
 * The metadata of one syncframe, read without a decode. A field that the frame does not have is
 * null.
 */
export interface Ac3FrameMetadata {
    eac3: boolean;
    bsid: number;
    /** The length of the syncframe. */
    bytes: number;
    sampleRate: number;
    /** 0 an independent substream, 1 a dependent one, 2 one that came from AC-3. */
    strmtyp: number;
    substreamid: number;
    blocksPerFrame: number;
    acmod: Ac3Acmod;
    lfe: boolean;
    dialnorm: number;
    compr: number|null;
    dialnorm2: number|null;
    compr2: number|null;
    bsmod: Ac3BitstreamMode|null;
    dsurmod: Ac3SurroundMode|null;
    /** AC-3 only. */
    cmixlev: Ac3CentreMixLevel|null;
    /** AC-3 only. */
    surmixlev: Ac3SurroundMixLevel|null;
    /** E-AC-3 only. */
    mix: Ac3FrameMix|null;
}

/** The fields to change. A field left out stays as it is. */
export interface Ac3MetadataEdit {
    /** 1 to 31. */
    dialnorm?: number;
    dialnorm2?: number;
    /** The 8-bit word of A/52 §7.7.2. */
    compr?: number;
    compr2?: number;
    bsmod?: Ac3BitstreamMode;
    dsurmod?: Ac3SurroundMode;
}

export interface Ac3EditedStream {
    /** The edited stream. The data given is not changed. */
    data: Uint8Array;
    syncframes: number;
    /** Syncframes whose bytes changed. */
    changed: number;
}

export interface Ac3InsertedStream extends Ac3EditedStream {
    /** Syncframes that got longer. */
    grown: number;
    /** The bytes that the stream is longer by. */
    addedBytes: number;
}

interface RawFailure {
    error: number;
    message: string;
    detail: string;
}

/** The Embind class ac3_bindings.cpp's `Ac3Encoder` builds. */
export interface NativeAc3Encoder {
    failure(): RawFailure|null;
    encodeFrame(channels: Float32Array[]): Uint8Array|RawFailure;
    channelCount(): number;
    samplesPerFrame(): number;
    latencySamples(): number;
    delete(): void;
}

/**
 * The Embind module `apps/demos/wasm/ac3_bindings.cpp` builds - what `createIclForgeAc3Module()`
 * resolves to.
 */
export interface Ac3EmbindModule {
    Ac3Encoder: new(options: Ac3EncoderOptions|Eac3EncoderOptions) => NativeAc3Encoder;
    readFrameMetadata(frame: Uint8Array): Ac3FrameMetadata|RawFailure;
    editStreamMetadata(stream: Uint8Array, edit: Ac3MetadataEdit): Ac3EditedStream|RawFailure;
    insertStreamMetadata(stream: Uint8Array, edit: Ac3MetadataEdit, nextBitRate: boolean):
        Ac3InsertedStream|RawFailure;
}

/**
 * The MODULARIZE factory Emscripten attaches as `createIclForgeAc3Module` - see
 * apps/demos/wasm/CMakeLists.txt's link options.
 */
export type Ac3ModuleFactory = (moduleOverrides?: Record<string, unknown>) =>
    Promise<Ac3EmbindModule>;

async function loadEmscriptenGlue(glueUrl: string): Promise<Ac3ModuleFactory> {
    const source = await (await fetch(glueUrl)).text();
    const blob = new Blob([source, '\nexport default createIclForgeAc3Module;\n'], {
        type: 'text/javascript',
    });
    const blobUrl = URL.createObjectURL(blob);
    try {
        const namespace =
            (await import(/* webpackIgnore: true */ blobUrl)) as {default: Ac3ModuleFactory};
        return namespace.default;
    } finally {
        URL.revokeObjectURL(blobUrl);
    }
}

/**
 * Loads the module from `glueUrl` (the `iclforge_ac3.js` the build wrote). Its `.wasm` is found
 * next to it.
 */
export async function loadAc3Module(glueUrl: string): Promise<Ac3EmbindModule> {
    const factory = await loadEmscriptenGlue(glueUrl);
    return factory({locateFile: (path: string) => new URL(path, glueUrl).href});
}

function isFailure(value: object): value is RawFailure { return 'error' in value; }

function raiseEncode(failure: RawFailure): never {
    throw new Ac3EncodeError(failure.error as Ac3EncodeErrorKind, failure.message, failure.detail);
}

function edited<T extends object>(result: T|RawFailure): T {
    if (isFailure(result)) {
        throw new Ac3EditError(result.error as Ac3EditErrorKind, result.message, result.detail);
    }
    return result;
}

/**
 * Encodes AC-3, or E-AC-3 with `eac3: true`, one syncframe at a time. The frames, joined, are a
 * stream.
 *
 * ```ts
 * const encoder = new Ac3Encoder(module, { eac3: true, bitrateKbps: 128, dialnorm: 27 });
 * const frame = encoder.encodeFrame([left, right]); // encoder.samplesPerFrame samples in each
 * encoder.close();
 * ```
 */
export class Ac3Encoder {
    readonly #native: NativeAc3Encoder;
    #closed = false;

    /** Throws {@link Ac3EncodeError} for options that the encoder does not write. */
    constructor(module: Ac3EmbindModule, options: Ac3EncoderOptions|Eac3EncoderOptions = {}) {
        const native = new module.Ac3Encoder(options);
        const failure = native.failure();
        if (failure !== null) {
            native.delete();
            raiseEncode(failure);
        }
        this.#native = native;
    }

    /**
     * One syncframe, from {@link samplesPerFrame} samples of each of the {@link channelCount}
     * channels, in the order of {@link Ac3Acmod} with the LFE last. 1 is full scale. Throws
     * {@link Ac3EncodeError} for another count.
     */
    encodeFrame(channels: Float32Array[]): Uint8Array {
        const frame = this.#native.encodeFrame(channels);
        if (isFailure(frame)) {
            raiseEncode(frame);
        }
        return frame;
    }

    get channelCount(): number { return this.#native.channelCount(); }

    /** 1536, or 256 for each block of a short E-AC-3 frame. */
    get samplesPerFrame(): number { return this.#native.samplesPerFrame(); }

    /** The delay from the input of a sample to the output of a decoder. */
    get latencySamples(): number { return this.#native.latencySamples(); }

    /**
     * Releases the underlying WASM object. Call when done - Embind instances are not garbage
     * collected.
     */
    close(): void {
        if (this.#closed) return;
        this.#closed = true;
        this.#native.delete();
    }
}

/**
 * The metadata of the AC-3 or E-AC-3 syncframe at the start of `frame`. Throws {@link
 * Ac3EditError} for data that is not one.
 */
export function ac3ReadFrameMetadata(module: Ac3EmbindModule, frame: Uint8Array): Ac3FrameMetadata {
    return edited(module.readFrameMetadata(frame));
}

/**
 * Changes fields that a complete AC-3 or E-AC-3 stream already has, and calculates the check words
 * again. The audio stays the same bit for bit. Throws {@link Ac3EditError}, of kind
 * {@link Ac3EditErrorKind.FieldAbsent} for a field that no frame has.
 */
export function ac3EditStreamMetadata(
    module: Ac3EmbindModule, stream: Uint8Array, edit: Ac3MetadataEdit): Ac3EditedStream {
    return edited(module.editStreamMetadata(stream, edit));
}

/**
 * As {@link ac3EditStreamMetadata}, and adds a field to a frame that does not have it. An E-AC-3
 * frame gets longer. An AC-3 frame takes the field from its padding; with `nextBitRate`, each AC-3
 * frame goes one bit rate up instead.
 */
export function ac3InsertStreamMetadata(
    module: Ac3EmbindModule,
    stream: Uint8Array,
    edit: Ac3MetadataEdit,
    options: {nextBitRate?: boolean} = {},
    ): Ac3InsertedStream {
    return edited(module.insertStreamMetadata(stream, edit, options.nextBitRate ?? false));
}
