//! The AC-4 encoder's metadata, substreams, presentations and dialogue stem through the safe crate.
//!
//! `libs/capi/tests/test_capi_ac4_presentations.cpp` holds the C API to `iclforge::ac4::Encoder`
//! byte for byte. Here each of the crate's fields is shown to reach the C API (a stream with it set
//! is not the stream without it), its defaults to be the C `_init()` functions', and a decoder to
//! play each presentation with only its own substreams in it.

use iclforge::ac4::{
    AssociatedMix, CodecMode, ContentClassifier, Decoder, DecoderConfig, DialogueConfig,
    DialogueGating, DialogueMethod, DialogueMix, DialogueSource, DownmixConfig, DrcConfig,
    DrcModeConfig, DrcProfile, EmdfPayload, Encoder, EncoderConfig, Experimental, FurtherLoudness,
    HeightDownmix, LoudnessPractice, OutputConfig, PreferredDownmix, PresentationChoice,
    PresentationConfig, SubstreamConfig,
};
use iclforge::Error;
use iclforge_sys as sys;

const RATE: f64 = 48_000.0;
const FRAME: usize = 2048;
const SAMPLES: usize = 8 * FRAME;

fn tone(hz: f64) -> Vec<f32> {
    (0..SAMPLES)
        .map(|n| (0.1 * (std::f64::consts::TAU * hz * n as f64 / RATE).sin()) as f32)
        .collect()
}

fn tones(hz: &[f64]) -> Vec<Vec<f32>> {
    hz.iter().map(|hz| tone(*hz)).collect()
}

fn views(channels: &[Vec<f32>]) -> Vec<&[f32]> {
    channels.iter().map(Vec::as_slice).collect()
}

fn encode_with(
    config: &EncoderConfig,
    channels: &[Vec<f32>],
    dialogue: Option<&[Vec<f32>]>,
) -> Vec<Vec<u8>> {
    let mut encoder =
        Encoder::new(config).unwrap_or_else(|e| panic!("{e}: {}", Encoder::refusal_reason(config)));
    let mut frames = match dialogue {
        Some(stem) => encoder.encode_dialogue(&views(channels), &views(stem)),
        None => encoder.encode(&views(channels)),
    }
    .unwrap();
    frames.extend(encoder.flush().unwrap());
    frames.iter().map(|frame| frame.data().to_vec()).collect()
}

fn encode(config: &EncoderConfig, channels: &[Vec<f32>]) -> Vec<Vec<u8>> {
    encode_with(config, channels, None)
}

/// The first channel of a decode with `config`.
fn first_channel(frames: &[Vec<u8>], config: &DecoderConfig) -> Vec<f32> {
    let mut decoder = Decoder::new(config).unwrap();
    let mut out = Vec::new();
    for frame in frames {
        if let Some(decoded) = decoder.decode(frame).unwrap() {
            out.extend_from_slice(decoded.channel_samples(0));
        }
    }
    out
}

fn presentation_of(frames: &[Vec<u8>], id: i32) -> Vec<f32> {
    first_channel(
        frames,
        &DecoderConfig {
            presentation: PresentationChoice {
                presentation_id: Some(id),
                ..Default::default()
            },
            ..Default::default()
        },
    )
}

/// The amplitude of the tone at `hz`, through a Hann window, past the stream's start.
fn level(samples: &[f32], hz: f64) -> f64 {
    let samples = &samples[3 * FRAME..];
    let step = std::f64::consts::TAU / (samples.len() - 1) as f64;
    let (mut re, mut im, mut weight) = (0.0, 0.0, 0.0);
    for (n, sample) in samples.iter().enumerate() {
        let window = 0.5 - 0.5 * (step * n as f64).cos();
        let phase = std::f64::consts::TAU * hz * n as f64 / RATE;
        re += window * f64::from(*sample) * phase.cos();
        im += window * f64::from(*sample) * phase.sin();
        weight += window;
    }
    2.0 * re.hypot(im) / weight
}

const MUSIC: [f64; 2] = [331.0, 457.0];
const ENGLISH: f64 = 1117.0;
const GERMAN: f64 = 1373.0;
const DESCRIPTION: f64 = 1531.0;

fn substream(channels: i32, kbps: i32, content: ContentClassifier, tag: &str) -> SubstreamConfig {
    SubstreamConfig {
        channels,
        bitrate_kbps: Some(kbps),
        content: Some(content),
        language: tag.to_string(),
        ..Default::default()
    }
}

fn presentation(config: Option<i32>, substreams: &[i32], id: i32) -> PresentationConfig {
    PresentationConfig {
        config,
        substreams: substreams.to_vec(),
        presentation_id: Some(id),
        ..Default::default()
    }
}

/// Stereo music and effects, mono dialogue in two languages and audio description.
fn broadcast() -> (EncoderConfig, Vec<Vec<f32>>) {
    let mut english = substream(1, 96, ContentClassifier::Dialogue, "en");
    english.dialogue_mix = Some(DialogueMix {
        max_gain_db: Some(6),
        pan_degrees: vec![0.0],
    });
    english.emdf = vec![EmdfPayload {
        id: 3,
        bytes: vec![9, 8],
        ..Default::default()
    }];
    let mut german = presentation(Some(0), &[0, 2], 2);
    german.name = "Deutsch".to_string();
    german.dialnorm_db = Some(-20.0);
    let mut described = presentation(Some(3), &[0, 1, 3], 3);
    described.gains_db = vec![-6.0, 0.0, 0.0];
    described.associated = Some(AssociatedMix {
        main_db: Some(-6.0),
        pan_degrees: Some(0.0),
        ..Default::default()
    });
    let mut hidden = presentation(None, &[3], 10);
    hidden.enabled = Some(false);
    let config = EncoderConfig {
        bitrate_kbps: 448,
        dialnorm_db: -27.0,
        substreams: vec![
            substream(2, 192, ContentClassifier::MusicAndEffects, ""),
            english,
            substream(1, 96, ContentClassifier::Dialogue, "de"),
            substream(1, 64, ContentClassifier::VisuallyImpaired, "en"),
        ],
        presentations: vec![
            presentation(Some(0), &[0, 1], 1),
            german,
            described,
            presentation(None, &[0], 9),
            hidden,
        ],
        ..Default::default()
    };
    let input = tones(&[MUSIC[0], MUSIC[1], ENGLISH, GERMAN, DESCRIPTION]);
    (config, input)
}

#[test]
fn each_presentation_plays_its_own_substreams() {
    let (config, input) = broadcast();
    let frames = encode(&config, &input);

    let mut decoder = Decoder::new(&DecoderConfig::default()).unwrap();
    decoder.decode(&frames[0]).unwrap();
    let presentations = decoder.presentations();
    let ids: Vec<_> = presentations.iter().map(|p| p.presentation_id).collect();
    assert_eq!(ids, [1, 2, 3, 9, 10].map(Some));
    assert_eq!(presentations[1].name, "Deutsch");
    assert_eq!(presentations[0].language, "en");
    assert!(presentations[3].enabled && !presentations[4].enabled);

    const SILENT: f64 = 1e-4;
    let english = presentation_of(&frames, 1);
    let german = presentation_of(&frames, 2);
    let described = presentation_of(&frames, 3);
    let alone = presentation_of(&frames, 9);
    assert!(level(&english, ENGLISH) > 0.03 && level(&english, GERMAN) < SILENT);
    assert!(level(&german, GERMAN) > 0.03 && level(&german, ENGLISH) < SILENT);
    assert!(level(&described, DESCRIPTION) > 0.03);
    assert!(level(&alone, ENGLISH) < SILENT && level(&alone, DESCRIPTION) < SILENT);
    // Music and effects at -6 dB in its group and -6 dB under the associated audio.
    let ratio = level(&described, MUSIC[0]) / level(&alone, MUSIC[0]);
    assert!((ratio - 0.25).abs() < 0.005, "{ratio}");
}

#[test]
fn the_encoder_names_the_rule_a_configuration_breaks() {
    let (mut config, input) = broadcast();
    let mut encoder = Encoder::new(&config).unwrap();
    assert!(matches!(
        encoder.encode(&views(&input[..2])), // not every substream's channels
        Err(Error::Ac4EncodeInvalidInput)
    ));
    config.presentations.clear(); // which several substreams need
    assert!(!Encoder::refusal_reason(&config).is_empty());
    assert!(matches!(
        Encoder::new(&config),
        Err(Error::Ac4EncodeInvalidConfig)
    ));
}

/// A change to a configuration, and the name of what it changes.
type Change<'a, C> = (&'a str, &'a dyn Fn(&mut C));

/// Each change to `base` gives a stream of its own, and one that decodes.
fn each_reaches_the_stream<C: Clone>(
    base: &C,
    config_of: impl Fn(&C) -> EncoderConfig,
    input: &[Vec<f32>],
    changes: &[Change<'_, C>],
) {
    let plain = encode(&config_of(base), input);
    for (what, change) in changes {
        let mut changed = base.clone();
        change(&mut changed);
        let frames = encode(&config_of(&changed), input);
        assert!(frames != plain, "{what} changed nothing");
        first_channel(&frames, &DecoderConfig::default());
    }
}

#[test]
fn every_metadata_field_reaches_the_stream() {
    let surround = tones(&[331.0, 457.0, 613.0, 47.0, 787.0, 953.0]);
    let of_51 = || EncoderConfig {
        channels: 6,
        bitrate_kbps: 384,
        ..Default::default()
    };

    let loudness = FurtherLoudness {
        practice: LoudnessPractice::EbuR128,
        speech_gated_lkfs: Some(-22.4),
        loudness_range_lu: Some(7.5),
        ..Default::default()
    };
    each_reaches_the_stream(
        &loudness,
        |loudness| EncoderConfig {
            loudness: Some(*loudness),
            ..of_51()
        },
        &surround,
        &[
            ("practice", &|l| l.practice = LoudnessPractice::AtscA85),
            ("corrected_with_gating", &|l| {
                l.corrected_with_gating = Some(DialogueGating::Manual)
            }),
            ("corrected_in_real_time", &|l| {
                l.corrected_in_real_time = true
            }),
            ("integrated_lkfs", &|l| l.integrated_lkfs = Some(-23.0)),
            ("speech_gated_lkfs", &|l| l.speech_gated_lkfs = None),
            ("speech_gating", &|l| {
                l.speech_gating = DialogueGating::LeftCentreRight
            }),
            ("max_short_term_lufs", &|l| {
                l.max_short_term_lufs = Some(-18.5)
            }),
            ("max_true_peak_dbtp", &|l| l.max_true_peak_dbtp = Some(-1.2)),
            ("loudness_range_lu", &|l| l.loudness_range_lu = Some(8.5)),
            ("loudness_range_v2", &|l| l.loudness_range_v2 = false),
            ("max_momentary_lufs", &|l| {
                l.max_momentary_lufs = Some(-16.3)
            }),
        ],
    );

    let mode = |id| DrcModeConfig {
        id,
        ..Default::default()
    };
    let drc = DrcConfig {
        modes: vec![mode(0), mode(1)],
        ..Default::default()
    };
    each_reaches_the_stream(
        &drc,
        |drc| EncoderConfig {
            drc: Some(drc.clone()),
            experimental: Experimental {
                drc_gains: true,
                ..Default::default()
            },
            ..of_51()
        },
        &surround,
        &[
            ("profile", &|d| d.profile = DrcProfile::Speech),
            ("no modes", &|d| d.modes.clear()),
            ("a mode's profile", &|d| {
                d.modes[1].profile = Some(DrcProfile::MusicLight)
            }),
            ("repeat_of", &|d| d.modes[1].repeat_of = Some(0)),
            ("gains_config", &|d| d.modes[1].gains_config = Some(0)),
            ("the output levels", &|d| {
                d.modes.push(DrcModeConfig {
                    id: 5,
                    output_level_from_db: -20,
                    output_level_to_db: -12,
                    ..Default::default()
                })
            }),
        ],
    );

    each_reaches_the_stream(
        &DownmixConfig::default(),
        |downmix| EncoderConfig {
            downmix: Some(*downmix),
            ..of_51()
        },
        &surround,
        &[
            ("loro_centre_db", &|d| d.loro_centre_db = 0.0),
            ("loro_surround_db", &|d| {
                d.loro_surround_db = f64::NEG_INFINITY
            }),
            ("ltrt_centre_db", &|d| d.ltrt_centre_db = Some(-4.5)),
            ("ltrt_surround_db", &|d| d.ltrt_surround_db = Some(-6.0)),
            ("lfe_db", &|d| d.lfe_db = Some(-10.5)),
            ("preferred", &|d| d.preferred = PreferredDownmix::LtRt),
            ("loro_correction_db2", &|d| {
                d.loro_correction_db2 = Some(1.5)
            }),
            ("ltrt_correction_db2", &|d| {
                d.ltrt_correction_db2 = Some(-2.0)
            }),
        ],
    );

    let height = DownmixConfig {
        height: Some(HeightDownmix::Front),
        ..Default::default()
    };
    each_reaches_the_stream(
        &height,
        |downmix| EncoderConfig {
            channels: 10,
            bitrate_kbps: 512,
            downmix: Some(*downmix),
            ..Default::default()
        },
        &tones(&[
            331.0, 457.0, 613.0, 47.0, 787.0, 953.0, 1117.0, 1373.0, 1531.0, 1699.0,
        ]),
        &[
            ("height", &|d| d.height = Some(HeightDownmix::Surround)),
            ("height_db", &|d| d.height_db = -4.5),
        ],
    );

    each_reaches_the_stream(
        &DialogueConfig::default(),
        |dialogue| EncoderConfig {
            dialogue: Some(*dialogue),
            ..of_51()
        },
        &surround,
        &[
            ("left and right", &|d| {
                d.left = true;
                d.right = true;
            }),
            ("max_gain_db", &|d| d.max_gain_db = 12),
        ],
    );
}

#[test]
fn every_substream_and_presentation_field_reaches_the_stream() {
    let (config, input) = broadcast();
    each_reaches_the_stream(
        &config,
        Clone::clone,
        &input,
        &[
            ("bitrate_kbps", &|c| {
                c.substreams[0].bitrate_kbps = None;
                c.substreams[1].bitrate_kbps = Some(80)
            }),
            ("codec_mode", &|c| {
                c.substreams[0].codec_mode = CodecMode::Aspx
            }),
            ("content", &|c| {
                c.substreams[3].content = Some(ContentClassifier::Commentary)
            }),
            ("language", &|c| c.substreams[2].language = "fr".to_string()),
            ("a substream's dialogue", &|c| {
                c.substreams[1].dialogue = Some(DialogueConfig::default())
            }),
            ("dialogue_mix's gain", &|c| {
                c.substreams[1].dialogue_mix.as_mut().unwrap().max_gain_db = Some(9)
            }),
            ("dialogue_mix's angle", &|c| {
                c.substreams[1].dialogue_mix.as_mut().unwrap().pan_degrees = vec![30.0]
            }),
            ("a payload's id", &|c| c.substreams[1].emdf[0].id = 4),
            ("a payload's bytes", &|c| {
                c.substreams[1].emdf[0].bytes = vec![1]
            }),
            ("sample_offset", &|c| {
                c.substreams[1].emdf[0].sample_offset = Some(17)
            }),
            ("duration", &|c| {
                c.substreams[1].emdf[0].duration = Some(512)
            }),
            ("group_id", &|c| c.substreams[1].emdf[0].group_id = Some(4)),
            ("codec_data", &|c| {
                c.substreams[1].emdf[0].codec_data = Some(200)
            }),
            ("the payload's processing", &|c| {
                let payload = &mut c.substreams[1].emdf[0];
                payload.discard_unknown = false;
                payload.frame_aligned = true;
                payload.priority = 5;
                payload.processing_allowed = 2;
            }),
            ("a presentation's substreams", &|c| {
                c.presentations[0].substreams = vec![0, 2]
            }),
            ("presentation_id", &|c| {
                c.presentations[0].presentation_id = Some(7)
            }),
            ("md_compat", &|c| c.presentations[0].md_compat = Some(3)),
            ("enabled", &|c| c.presentations[4].enabled = Some(true)),
            ("pre_virtualized", &|c| {
                c.presentations[0].pre_virtualized = true
            }),
            ("name", &|c| c.presentations[1].name = "German".to_string()),
            ("dialnorm_db", &|c| {
                c.presentations[1].dialnorm_db = Some(-24.0)
            }),
            ("a presentation's loudness", &|c| {
                c.presentations[0].loudness = Some(FurtherLoudness {
                    integrated_lkfs: Some(-23.0),
                    ..Default::default()
                })
            }),
            ("a presentation's drc", &|c| {
                c.presentations[0].drc = Some(DrcConfig::default())
            }),
            ("gains_db", &|c| c.presentations[2].gains_db[1] = -1.0),
            ("associated", &|c| {
                c.presentations[2].associated = Some(AssociatedMix {
                    main_centre_db: Some(-3.0),
                    main_front_db: Some(-1.5),
                    ..Default::default()
                })
            }),
            ("a presentation's payloads", &|c| {
                c.presentations[0].emdf = vec![EmdfPayload::default()]
            }),
        ],
    );
}

#[test]
fn a_dialogue_stem_goes_with_the_programme() {
    let config = EncoderConfig {
        bitrate_kbps: 192,
        codec_mode: CodecMode::Simple,
        dialogue: Some(DialogueConfig {
            method: DialogueMethod::Mid,
            source: DialogueSource::Stem,
            left: true,
            right: true,
            centre: false,
            ..Default::default()
        }),
        ..Default::default()
    };
    let stem = tones(&[1000.0, 1000.0]);
    let mut programme = tones(&[90.0, 9000.0]);
    for (channel, dialogue) in programme.iter_mut().zip(&stem) {
        for (sample, dialogue) in channel.iter_mut().zip(dialogue) {
            *sample += dialogue;
        }
    }
    let frames = encode_with(&config, &programme, Some(&stem));
    let raised = DecoderConfig {
        output: OutputConfig {
            dialogue_enhancement_db: 9.0,
            ..Default::default()
        },
        ..Default::default()
    };
    let db = |hz| {
        let raised = level(&first_channel(&frames, &raised), hz);
        let coded = level(&first_channel(&frames, &DecoderConfig::default()), hz);
        20.0 * (raised / coded).log10()
    };
    assert!((db(1000.0) - 9.0).abs() < 0.5, "{}", db(1000.0));

    // The stem is given where one is configured, and only there, a slice for each channel.
    let mut encoder = Encoder::new(&config).unwrap();
    assert!(matches!(
        encoder.encode(&views(&programme)),
        Err(Error::Ac4EncodeInvalidInput)
    ));
    assert!(matches!(
        encoder.encode_dialogue(&views(&programme), &views(&stem[..1])),
        Err(Error::InvalidArgument)
    ));
    let short = [stem[0].as_slice(), &stem[1][1..]];
    assert!(matches!(
        encoder.encode_dialogue(&views(&programme), &short),
        Err(Error::InvalidArgument)
    ));
    let mut plain = Encoder::new(&EncoderConfig::default()).unwrap();
    assert!(matches!(
        plain.encode_dialogue(&views(&programme), &views(&stem)),
        Err(Error::Ac4EncodeInvalidInput)
    ));
}

#[test]
fn a_hybrid_waveform_goes_in_a_substream_of_its_own() {
    let mut main = substream(2, 128, ContentClassifier::CompleteMain, "");
    main.dialogue = Some(DialogueConfig {
        method: DialogueMethod::Mid,
        left: true,
        right: true,
        centre: false,
        hybrid: true,
        waveform_share: 8.0 / 31.0,
        ..Default::default()
    });
    let config = EncoderConfig {
        substreams: vec![
            main,
            SubstreamConfig {
                bitrate_kbps: Some(48),
                enhances: Some(0),
                ..Default::default()
            },
        ],
        presentations: vec![presentation(Some(1), &[0, 1], 1)],
        ..Default::default()
    };
    each_reaches_the_stream(
        &config,
        Clone::clone,
        &tones(&[997.0, 997.0]),
        &[("waveform_share", &|c| {
            c.substreams[0].dialogue.as_mut().unwrap().waveform_share = 1.0
        })],
    );
}

#[test]
fn the_further_experiments_reach_the_encoder() {
    let accepted = |config: &EncoderConfig| Encoder::refusal_reason(config).is_empty();
    let experimental = |config: &EncoderConfig, set: &dyn Fn(&mut Experimental)| {
        let mut config = config.clone();
        set(&mut config.experimental);
        config
    };
    for (channels, bitrate_kbps, set) in [
        (
            14,
            768,
            &(|e: &mut Experimental| e.nine_x_4 = true) as &dyn Fn(&mut Experimental),
        ),
        (24, 1024, &|e| e.twenty_two_two = true),
    ] {
        let config = EncoderConfig {
            channels,
            bitrate_kbps,
            ..Default::default()
        };
        assert!(!accepted(&config));
        assert!(accepted(&experimental(&config, set)));
    }
    let plain = EncoderConfig::default();
    assert!(accepted(&experimental(&plain, &|e| e.noise_fill = true)));
    assert!(accepted(&experimental(&plain, &|e| {
        e.frame_rate_fraction = 1
    })));
    assert!(!accepted(&experimental(&plain, &|e| {
        e.frame_rate_fraction = 3
    })));

    let (mut config, _) = broadcast();
    config.substreams[0].channels = 6;
    config.substreams[1].channels = 3;
    config.substreams[1].dialogue_mix = None;
    assert!(!accepted(&config));
    let with_30 = experimental(&config, &|e| e.three_zero = true);
    assert_eq!(Encoder::refusal_reason(&with_30), "");
}

/// What a C `_init()` function writes.
fn initialised<T>(init: unsafe extern "C" fn(*mut T)) -> T {
    // SAFETY: every _init() overwrites every field of the struct it is given.
    unsafe {
        let mut raw = std::mem::zeroed();
        init(&mut raw);
        raw
    }
}

#[test]
fn the_defaults_are_the_c_apis() {
    let raw = initialised(sys::iclforge_ac4_further_loudness_init);
    let loudness = FurtherLoudness::default();
    assert_eq!(raw.practice, 0);
    assert_eq!(loudness.practice, LoudnessPractice::NotIndicated);
    assert_eq!(raw.loudness_range_v2 != 0, loudness.loudness_range_v2);

    let raw = initialised(sys::iclforge_ac4_drc_config_init);
    assert_eq!(
        raw.profile,
        sys::iclforge_ac4_drc_profile_ICLFORGE_AC4_DRC_PROFILE_FILM_LIGHT
    );
    assert_eq!(DrcConfig::default().profile, DrcProfile::FilmLight);

    let raw = initialised(sys::iclforge_ac4_downmix_config_init);
    let downmix = DownmixConfig::default();
    assert_eq!(
        (raw.loro_centre_db, raw.loro_surround_db),
        (downmix.loro_centre_db, downmix.loro_surround_db)
    );
    assert_eq!(
        (raw.height_db, raw.back_db),
        (downmix.height_db, downmix.back_db)
    );
    assert_eq!(
        raw.preferred,
        sys::iclforge_ac4_preferred_downmix_ICLFORGE_AC4_PREFERRED_DOWNMIX_LORO
    );
    assert_eq!(downmix.preferred, PreferredDownmix::LoRo);

    let raw = initialised(sys::iclforge_ac4_dialogue_config_init);
    let dialogue = DialogueConfig::default();
    assert_eq!(
        (
            raw.left != 0,
            raw.right != 0,
            raw.centre != 0,
            raw.hybrid != 0
        ),
        (
            dialogue.left,
            dialogue.right,
            dialogue.centre,
            dialogue.hybrid
        )
    );
    assert_eq!(raw.max_gain_db, dialogue.max_gain_db);
    assert_eq!(raw.waveform_share, dialogue.waveform_share);

    let raw = initialised(sys::iclforge_ac4_emdf_payload_init);
    let payload = EmdfPayload::default();
    assert_eq!(raw.id, payload.id);
    assert_eq!(raw.discard_unknown != 0, payload.discard_unknown);

    let raw = initialised(sys::iclforge_ac4_substream_config_init);
    assert_eq!(raw.channels, SubstreamConfig::default().channels);
}
