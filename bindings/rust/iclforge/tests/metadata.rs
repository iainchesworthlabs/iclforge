//! Service metadata through the encoders and decoders, the settings of the E-AC-3 encoder beside it
//! (variable bit rate, short frames, bit allocation, the convertible substream), and the edits of a
//! finished stream.

mod common;

use common::tone;
use iclforge::ac3;
use iclforge::eac3::{
    AccessUnitEncoder, AverageBitRate, Eac3Decoder, Eac3Encoder, Eac3FrameConfig, FrameBlocks,
    StreamType, VariableBitRate,
};
use iclforge::metadata::{
    edit_stream, insert_stream, read_frame, AdConverterType, AdditionalSpeech, AlternateBsi,
    AudioProduction, BitstreamMode, BsiInfo, DownmixMode, EditErrorKind, ExtendedBsi,
    ExternalScales, HeadphoneMode, MetadataEdit, MixDefinition, MixDrcSource, MixLevel,
    MixMetadata, MoreSpeech, PanInfo, PremixCompression, PremixCompressionSource, RoomType,
    SpeechEnhancement, SurroundExMode, SurroundMode, TimeCode1, TimeCode2,
};
use iclforge::stream;
use iclforge::types::{Acmod, DecoderConfig, DrcProfile, EncoderSearch, HeavyConfig, SampleRate};
use iclforge::{Error, SAMPLES_PER_FRAME};

/// `channels` tones of `samples` samples from frame `index` on.
fn pcm(channels: usize, samples: usize, index: usize) -> Vec<Vec<f32>> {
    (0..channels)
        .map(|channel| {
            let all = tone(330.0 * (channel + 1) as f32, 48_000.0, 0.25, 0);
            (0..samples)
                .map(|i| all[(index * samples + i) % SAMPLES_PER_FRAME])
                .collect()
        })
        .collect()
}

fn slices(channels: &[Vec<f32>]) -> Vec<&[f32]> {
    channels.iter().map(Vec::as_slice).collect()
}

fn eac3_frame(config: &Eac3FrameConfig, index: usize) -> Result<Vec<u8>, Error> {
    let mut encoder = Eac3Encoder::new(config)?;
    let channels = pcm(encoder.channel_count(), encoder.samples_per_frame(), index);
    Ok(encoder
        .encode_frame(&slices(&channels), None, None)?
        .to_vec())
}

fn eac3_stream(config: &Eac3FrameConfig, frames: usize) -> Vec<Vec<u8>> {
    let mut encoder = Eac3Encoder::new(config).unwrap();
    (0..frames)
        .map(|index| {
            let channels = pcm(encoder.channel_count(), encoder.samples_per_frame(), index);
            encoder
                .encode_frame(&slices(&channels), None, None)
                .unwrap()
                .to_vec()
        })
        .collect()
}

fn ac3_frame(config: &ac3::EncoderConfig) -> Result<Vec<u8>, Error> {
    let mut encoder = ac3::Encoder::new(config)?;
    let channels = pcm(encoder.channel_count(), SAMPLES_PER_FRAME, 0);
    Ok(encoder.encode_frame(&slices(&channels))?.to_vec())
}

fn full_mixing() -> MixMetadata {
    MixMetadata {
        dmixmod: DownmixMode::LoRo,
        ltrtcmixlev: MixLevel::Minus4_5Db,
        lorocmixlev: MixLevel::Unity,
        ltrtsurmixlev: MixLevel::Minus6Db,
        lorosurmixlev: MixLevel::Silent,
        lfemixlevcod: Some(10),
        pgmscl: Some(51),
        extpgmscl: Some(12),
        mixdef: MixDefinition::Extended {
            external: Some(ExternalScales {
                premix: PremixCompression {
                    premixcmpsel: PremixCompressionSource::Compr,
                    drcsrc: MixDrcSource::ThisSubstream,
                    premixcmpscl: 5,
                },
                left: Some(1),
                centre: Some(2),
                lfe: Some(15),
                auxiliary: Some([Some(3), None]),
                ..Default::default()
            }),
            speech: Some(SpeechEnhancement {
                spchdat: 17,
                additional: Some(AdditionalSpeech {
                    spchdat1: 9,
                    spchan1att: 2,
                    more: Some(MoreSpeech {
                        spchdat2: 30,
                        spchan2att: 6,
                    }),
                }),
            }),
        },
        blkmixcfginfo: Some([Some(4), None, Some(31), None, None, Some(0)]),
        ..Default::default()
    }
}

fn eac3_info() -> BsiInfo {
    BsiInfo {
        bsmod: BitstreamMode::MusicAndEffects,
        dsurexmod: SurroundExMode::SurroundEx,
        audprod: Some(AudioProduction {
            mixlevel: 21,
            roomtyp: RoomType::SmallFlat,
            adconvtyp: AdConverterType::Hdcd,
        }),
        copyrightb: true,
        origbs: false,
        sourcefscod: true,
        ..Default::default()
    }
}

#[test]
fn eac3_metadata_comes_back_from_both_decodes() {
    let config = Eac3FrameConfig {
        bitrate_kbps: 448,
        acmod: Acmod::Channels3_2,
        lfe: true,
        mixing: Some(full_mixing()),
        info: Some(eac3_info()),
        ..Default::default()
    };
    let frame = eac3_frame(&config, 0).unwrap();
    let mut decoder = Eac3Decoder::new(&DecoderConfig::default()).unwrap();
    let substream = decoder.decode_substream(&frame).unwrap().unwrap();
    assert_eq!(substream.mixing().unwrap(), full_mixing());
    assert_eq!(substream.info().unwrap(), eac3_info());
    let mut decoder = Eac3Decoder::new(&DecoderConfig::default()).unwrap();
    let unit = decoder.decode_access_unit(&frame).unwrap().unwrap();
    assert_eq!(unit.mixing().unwrap(), full_mixing());
    assert_eq!(unit.info().unwrap(), eac3_info());

    // Neither group is in a stream that was not given one.
    let frame = eac3_frame(&Eac3FrameConfig::default(), 0).unwrap();
    let substream = decoder.decode_substream(&frame).unwrap().unwrap();
    assert_eq!(substream.mixing(), None);
    assert_eq!(substream.info(), None);

    let config = Eac3FrameConfig {
        mixing: Some(MixMetadata {
            pgmscl: Some(64),
            ..Default::default()
        }),
        ..Default::default()
    };
    assert_eq!(eac3_frame(&config, 0).unwrap_err(), Error::EncodeInvalidBsi);
}

#[test]
fn the_other_mix_definitions_and_the_pans_come_back() {
    let premix = PremixCompression {
        premixcmpsel: PremixCompressionSource::Dynrng,
        drcsrc: MixDrcSource::External,
        premixcmpscl: 7,
    };
    for mixdef in [
        MixDefinition::None,
        MixDefinition::Premix(premix),
        MixDefinition::Reserved(0xABC),
    ] {
        let mixing = MixMetadata {
            mixdef,
            pgmscl2: Some(3),
            pan: Some(PanInfo {
                panmean: 239,
                paninfo: 5,
            }),
            pan2: Some(PanInfo {
                panmean: 20,
                paninfo: 0,
            }),
            ..Default::default()
        };
        let config = Eac3FrameConfig {
            bitrate_kbps: 192,
            acmod: Acmod::DualMono,
            dialnorm2: Some(20),
            mixing: Some(mixing.clone()),
            ..Default::default()
        };
        let frame = eac3_frame(&config, 0).unwrap();
        let mut decoder = Eac3Decoder::new(&DecoderConfig::default()).unwrap();
        let read = decoder.decode_substream(&frame).unwrap().unwrap();
        // The levels of a downmix are not in a stream of this layout, so they read as the defaults.
        assert_eq!(read.mixing().unwrap(), mixing);
    }
}

#[test]
fn ac3_metadata_comes_back() {
    let info = BsiInfo {
        bsmod: BitstreamMode::Commentary,
        dsurmod: SurroundMode::DolbySurround,
        langcod: true,
        audprod: Some(AudioProduction {
            mixlevel: 25,
            roomtyp: RoomType::LargeXCurve,
            adconvtyp: AdConverterType::Standard,
        }),
        timecod1: Some(TimeCode1 {
            hours: 23,
            minutes: 59,
            eight_seconds: 7,
        }),
        timecod2: Some(TimeCode2 {
            seconds: 7,
            frames: 24,
            sixty_fourths: 63,
        }),
        ..Default::default()
    };
    let mut config = ac3::EncoderConfig {
        bitrate_kbps: 192,
        acmod: Acmod::Stereo,
        lfe: false,
        info: Some(info.clone()),
        ..Default::default()
    };
    let mut decoder = ac3::Decoder::new(&DecoderConfig::default()).unwrap();
    let decoded = decoder.decode_frame(&ac3_frame(&config).unwrap()).unwrap();
    assert_eq!(decoded.info(), info);
    assert_eq!(decoded.alternate_bsi(), None);

    let alternate = AlternateBsi {
        mix: Some(MixMetadata {
            dmixmod: DownmixMode::LtRt,
            ltrtcmixlev: MixLevel::Plus3Db,
            ..Default::default()
        }),
        extended: Some(ExtendedBsi {
            dheadphonmod: HeadphoneMode::DolbyHeadphone,
            adconvtyp: AdConverterType::Hdcd,
            encinfo: true,
            ..Default::default()
        }),
    };
    config.alternate_bsi = Some(alternate.clone());
    // The alternate syntax and a time code use the same bits.
    assert_eq!(ac3_frame(&config).unwrap_err(), Error::EncodeInvalidBsi);
    config.info = None;
    let decoded = decoder.decode_frame(&ac3_frame(&config).unwrap()).unwrap();
    assert_eq!(decoded.alternate_bsi(), Some(alternate));
}

#[test]
fn a_variable_bit_rate_keeps_to_its_limits() {
    let stream = |vbr| {
        eac3_stream(
            &Eac3FrameConfig {
                vbr: Some(vbr),
                ..Default::default()
            },
            8,
        )
    };
    let bytes = |frames: &[Vec<u8>]| frames.iter().map(Vec::len).sum::<usize>();
    let low = stream(VariableBitRate {
        quality: 0.3,
        ..Default::default()
    });
    let high = stream(VariableBitRate {
        quality: 0.5,
        ..Default::default()
    });
    assert!(bytes(&low) < bytes(&high));
    // 96 kbit/s is 384 bytes a frame at 48 kHz, and 256 kbit/s is 1024.
    let limited = stream(VariableBitRate {
        quality: 0.9,
        min_kbps: Some(96),
        max_kbps: Some(256),
        ..Default::default()
    });
    assert!(limited
        .iter()
        .all(|frame| (384..=1024).contains(&frame.len())));

    let averages = AverageBitRate::default();
    assert_eq!((averages.target_kbps, averages.window_frames), (192, 32));
    let constant = stream(VariableBitRate {
        average: Some(AverageBitRate {
            target_kbps: 128,
            window_frames: 1,
        }),
        ..Default::default()
    });
    assert!(constant.iter().all(|frame| frame.len() <= 512));
}

#[test]
fn short_frames_have_fewer_samples_everywhere() {
    for (blocks, samples) in [
        (FrameBlocks::One, 256),
        (FrameBlocks::Two, 512),
        (FrameBlocks::Three, 768),
        (FrameBlocks::Six, 1536),
    ] {
        assert_eq!(blocks.samples(), samples);
        let bed = Eac3FrameConfig {
            bitrate_kbps: 640,
            blocks,
            ..Default::default()
        };
        let encoder = Eac3Encoder::new(&bed).unwrap();
        assert_eq!(encoder.samples_per_frame(), samples);
        let mut decoder = Eac3Decoder::new(&DecoderConfig::default()).unwrap();
        for frame in eac3_stream(&bed, 3) {
            let substream = decoder.decode_substream(&frame).unwrap().unwrap();
            assert_eq!(substream.samples_per_channel(), samples);
            assert_eq!(substream.channel_samples(0).len(), samples);
        }

        // 7.1: a 5.1 bed and the two rear pairs.
        let bed = Eac3FrameConfig {
            acmod: Acmod::Channels3_2,
            lfe: true,
            ..bed
        };
        let rear = Eac3FrameConfig {
            bitrate_kbps: 384,
            acmod: Acmod::Channels2_2,
            lfe: false,
            chanmap: Some(0x1A00),
            ..bed.clone()
        };
        let mut encoder = AccessUnitEncoder::new(&bed, &[rear]).unwrap();
        assert_eq!(encoder.samples_per_frame(), samples);
        assert_eq!(encoder.channel_count(), 10);
        let long = pcm(10, SAMPLES_PER_FRAME + 1, 0);
        assert_eq!(
            encoder.encode(&slices(&long), None).err(),
            Some(Error::InvalidArgument)
        );
        let channels = pcm(10, samples, 0);
        let unit = encoder.encode(&slices(&channels), None).unwrap();
        let mut decoder = Eac3Decoder::new(&DecoderConfig::default()).unwrap();
        let decoded = decoder.decode_access_unit(&unit).unwrap().unwrap();
        assert_eq!(decoded.channel_count(), 8);
        assert_eq!(decoded.samples_per_channel(), samples);
        assert_eq!(decoded.channel_samples(7).len(), samples);
    }
}

#[test]
fn the_other_eac3_settings_reach_the_encoder() {
    let plain = eac3_frame(&Eac3FrameConfig::default(), 0).unwrap();
    let differs = |config: Eac3FrameConfig, what: &str| {
        assert_ne!(eac3_frame(&config, 0).unwrap(), plain, "{what}");
    };
    differs(
        Eac3FrameConfig {
            chbwcod: Some(10),
            ..Default::default()
        },
        "chbwcod",
    );
    differs(
        Eac3FrameConfig {
            fgaincod: Some(1),
            ..Default::default()
        },
        "fgaincod",
    );
    differs(
        Eac3FrameConfig {
            search: EncoderSearch::Distortion,
            ..Default::default()
        },
        "search",
    );
    differs(
        Eac3FrameConfig {
            heavy: Some(HeavyConfig::default()),
            ..Default::default()
        },
        "heavy",
    );
    differs(
        Eac3FrameConfig {
            drc: Some(DrcProfile::Speech),
            ..Default::default()
        },
        "drc",
    );
    assert_eq!(
        eac3_frame(
            &Eac3FrameConfig {
                chbwcod: Some(61),
                ..Default::default()
            },
            0
        )
        .unwrap_err(),
        Error::InvalidArgument
    );

    let convertible = Eac3FrameConfig {
        strmtyp: StreamType::Convertible,
        ac3_frmsizecod: Some(20),
        ..Default::default()
    };
    let frame = eac3_frame(&convertible, 0).unwrap();
    assert_eq!(read_frame(&frame).unwrap().stream_type, 2);

    let coarse = ac3::EncoderConfig {
        fgaincod: Some(0),
        ..Default::default()
    };
    assert_ne!(
        ac3_frame(&coarse).unwrap(),
        ac3_frame(&ac3::EncoderConfig::default()).unwrap()
    );
}

#[test]
fn a_finished_stream_is_edited_in_place() {
    let config = ac3::EncoderConfig {
        bitrate_kbps: 192,
        acmod: Acmod::Stereo,
        lfe: false,
        ..Default::default()
    };
    let mut stream = ac3_frame(&config).unwrap();
    stream.extend(stream.clone());
    let before = stream.clone();

    let edit = MetadataEdit {
        dialnorm: Some(27),
        bsmod: Some(BitstreamMode::Dialogue),
        ..Default::default()
    };
    let summary = edit_stream(&mut stream, &edit).unwrap();
    assert_eq!((summary.syncframes, summary.changed), (2, 2));
    assert_eq!((summary.grown, summary.added_bytes), (0, 0));
    assert_eq!(stream.len(), before.len());
    for frame in stream::split_frames(&stream).unwrap() {
        let read = read_frame(frame).unwrap();
        assert!(!read.is_eac3);
        assert_eq!(read.bytes, frame.len());
        assert_eq!(read.sample_rate, Some(SampleRate::Hz48000));
        assert_eq!(read.acmod, Some(Acmod::Stereo));
        assert_eq!(read.blocks, 6);
        assert_eq!(read.fields.dialnorm, Some(27));
        assert_eq!(read.fields.bsmod, Some(BitstreamMode::Dialogue));
        assert_eq!(read.fields.compr, None);
        // The CRCs were made again.
        let mut decoder = ac3::Decoder::new(&DecoderConfig::default()).unwrap();
        assert_eq!(decoder.decode_frame(frame).unwrap().dialnorm(), 27);
    }

    // The stream has no compr: an edit in place says so and changes nothing, and an insert adds it.
    let edited = stream.clone();
    let compr = MetadataEdit {
        compr: Some(0x5A),
        ..Default::default()
    };
    assert_eq!(
        edit_stream(&mut stream, &compr).unwrap_err(),
        Error::Edit(EditErrorKind::FieldAbsent)
    );
    assert_eq!(stream, edited);
    let (longer, summary) = insert_stream(&stream, &compr, true).unwrap();
    assert_eq!(summary.syncframes, 2);
    assert_eq!(longer.len(), stream.len() + summary.added_bytes);
    assert_eq!(read_frame(&longer).unwrap().fields.compr, Some(0x5A));

    assert_eq!(
        edit_stream(
            &mut stream,
            &MetadataEdit {
                dialnorm: Some(32),
                ..Default::default()
            }
        )
        .unwrap_err(),
        Error::Edit(EditErrorKind::OutOfRange)
    );
    assert_eq!(
        read_frame(&[0u8; 64]).unwrap_err(),
        Error::Edit(EditErrorKind::BadSyncWord)
    );

    // E-AC-3 grows, and its mixing codes are read.
    let config = Eac3FrameConfig {
        mixing: Some(MixMetadata {
            lfemixlevcod: Some(10),
            ..Default::default()
        }),
        acmod: Acmod::Channels3_2,
        lfe: true,
        bitrate_kbps: 384,
        ..Default::default()
    };
    let frame = eac3_frame(&config, 0).unwrap();
    let (longer, summary) = insert_stream(&frame, &compr, false).unwrap();
    assert_eq!(summary.grown, 1);
    let read = read_frame(&longer).unwrap();
    assert!(read.is_eac3);
    assert_eq!(read.fields.compr, Some(0x5A));
    assert_eq!(read.lfemixlevcod, Some(10));
    assert_eq!(read.ltrtcmixlev, Some(4));
    assert_eq!(read.centre_mix_level, None);
}
