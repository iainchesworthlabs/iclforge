//! Files written and read back in each container, encrypted files of `testdata/protected` with and
//! without their keys, and IEC 61937 bursts.

mod common;

use std::path::PathBuf;

use common::tone;
use iclforge::ac3;
use iclforge::containers::{
    codec_config, demux, mux, truehd_codec_config, Codec, Container, DemuxErrorKind, DemuxOptions,
    Demuxer, MuxEdit, MuxErrorKind, MuxOptions, Muxer, Track, TsProfile, TsService,
};
use iclforge::eac3::{Eac3Encoder, Eac3FrameConfig};
use iclforge::iec61937::{self, BurstPacker, BurstType};
use iclforge::stream;
use iclforge::truehd;
use iclforge::types::Acmod;
use iclforge::Error;

const KEY: &str = "a1b2c3d4-e5f6-0718-293a-4b5c6d7e8f90:00112233445566778899aabbccddeeff";
const WRONG_KEY: &str = "a1b2c3d4-e5f6-0718-293a-4b5c6d7e8f90:00112233445566778899aabbccddeefe";

fn testdata(name: &str) -> Vec<u8> {
    let path = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("../../../testdata")
        .join(name);
    std::fs::read(&path).unwrap_or_else(|error| panic!("{}: {error}", path.display()))
}

fn eac3_frames(count: usize) -> Vec<Vec<u8>> {
    let config = Eac3FrameConfig {
        bitrate_kbps: 192,
        acmod: Acmod::Stereo,
        lfe: false,
        ..Default::default()
    };
    let mut encoder = Eac3Encoder::new(&config).unwrap();
    (0..count)
        .map(|index| {
            let left = tone(440.0, 48_000.0, 0.25, index);
            let right = tone(660.0, 48_000.0, 0.25, index);
            encoder
                .encode_frame(&[&left, &right], None, None)
                .unwrap()
                .to_vec()
        })
        .collect()
}

fn ac3_frames(count: usize) -> Vec<Vec<u8>> {
    let config = ac3::EncoderConfig {
        bitrate_kbps: 192,
        acmod: Acmod::Stereo,
        lfe: false,
        ..Default::default()
    };
    let mut encoder = ac3::Encoder::new(&config).unwrap();
    (0..count)
        .map(|index| {
            let left = tone(440.0, 48_000.0, 0.25, index);
            encoder.encode_frame(&[&left, &left]).unwrap().to_vec()
        })
        .collect()
}

fn slices(frames: &[Vec<u8>]) -> Vec<&[u8]> {
    frames.iter().map(Vec::as_slice).collect()
}

fn mux_piecewise(
    container: Container,
    track: &Track,
    options: Option<&MuxOptions>,
    frames: &[Vec<u8>],
) -> Vec<u8> {
    let mut muxer = Muxer::new(container, track, options).unwrap();
    let mut file = muxer.header().unwrap().to_vec();
    for frame in frames {
        file.extend_from_slice(&muxer.push(frame, None).unwrap());
    }
    file.extend_from_slice(&muxer.finish().unwrap());
    assert_eq!(muxer.finish().err(), Some(Error::InvalidArgument));
    file
}

/// Reads `file` whole and in pieces, checks that the two agree, and gives the frames.
fn read_both(container: Container, file: &[u8], options: &DemuxOptions) -> Vec<Vec<u8>> {
    let demuxed = demux(container, file, options).unwrap();
    let whole: Vec<Vec<u8>> = demuxed.frames().map(<[u8]>::to_vec).collect();
    assert_eq!(whole.len(), demuxed.frame_count());
    assert!(demuxed.frame(whole.len()).is_none());

    let mut demuxer = Demuxer::new(container, options).unwrap();
    assert!(demuxer.contents().is_none());
    let mut pieces: Vec<Vec<u8>> = Vec::new();
    for piece in file.chunks(777) {
        demuxer.push(piece).unwrap();
        pieces.extend(demuxer.frames().map(<[u8]>::to_vec));
    }
    demuxer.finish().unwrap();
    pieces.extend(demuxer.frames().map(<[u8]>::to_vec));
    assert_eq!(pieces, whole);
    let contents = demuxer.contents().unwrap();
    assert_eq!(contents.codec, demuxed.contents().codec);
    assert_eq!(contents.codec_id, demuxed.contents().codec_id);
    whole
}

#[test]
fn matroska_reads_back_whole_and_in_pieces() {
    let frames = eac3_frames(80);
    let track = Track {
        language: "eng".to_owned(),
        ..Default::default()
    };
    assert_eq!(
        (track.codec, track.sample_rate, track.channels),
        (Codec::Eac3, 48_000, 2)
    );
    let file = mux(Container::Matroska, &track, None, &slices(&frames), None).unwrap();
    assert_eq!(
        read_both(Container::Matroska, &file, &DemuxOptions::default()),
        frames
    );
    let live = mux_piecewise(Container::Matroska, &track, None, &frames);
    let demuxed = demux(Container::Matroska, &live, &DemuxOptions::default()).unwrap();
    assert!(demuxed.frames().eq(slices(&frames)));
    let contents = demuxed.contents();
    assert_eq!(contents.codec, Codec::Eac3);
    assert_eq!(contents.codec_id, "A_EAC3");
    assert_eq!(contents.language, "eng");
    assert_eq!((contents.sample_rate, contents.channels), (48_000, 2));
    assert!(!contents.encrypted && contents.service.is_none() && contents.others.is_empty());

    // Another codec needs its own identifier, and is read by its track number.
    let other = Track {
        codec: Codec::Other,
        codec_id: Some("A_MINE".to_owned()),
        ..Default::default()
    };
    let options = MuxOptions {
        writing_app: Some("a test".to_owned()),
        ..MuxOptions::new(Container::Matroska)
    };
    let file = mux(
        Container::Matroska,
        &other,
        Some(&options),
        &slices(&frames),
        Some(&vec![true; frames.len()]),
    )
    .unwrap();
    assert!(file.windows(6).any(|bytes| bytes == b"a test"));
    let by_number = DemuxOptions {
        track: Some(1),
        ..Default::default()
    };
    let demuxed = demux(Container::Matroska, &file, &by_number).unwrap();
    assert_eq!(demuxed.contents().codec_id, "A_MINE");
}

#[test]
fn mp4_has_its_configuration_box_and_edit_list() {
    let frames = eac3_frames(100);
    let joined = frames.concat();
    let scanned = stream::scan(&joined).unwrap();
    let track = Track {
        codec_config: codec_config(&scanned).unwrap().to_vec(),
        ..Default::default()
    };
    let mut options = MuxOptions::new(Container::Mp4);
    options.edit = Some(MuxEdit {
        start: 256,
        duration: 1000,
    });
    let file = mux(
        Container::Mp4,
        &track,
        Some(&options),
        &slices(&frames),
        None,
    )
    .unwrap();
    let demuxed = demux(Container::Mp4, &file, &DemuxOptions::default()).unwrap();
    assert!(demuxed.frames().eq(slices(&frames)));
    let contents = demuxed.contents();
    assert_eq!(contents.codec_id, "ec-3");
    assert_eq!(contents.codec_config, track.codec_config);
    assert_eq!(contents.edits.len(), 1);
    assert_eq!(contents.edits[0].duration, 1000);
    assert_eq!(contents.edits[0].media_time, Some(256));

    let mut options = MuxOptions::new(Container::FragmentedMp4);
    options.brands = vec!["cmfs".to_owned(), "test".to_owned()];
    options.frames_per_fragment = 40;
    let whole = mux(
        Container::FragmentedMp4,
        &track,
        Some(&options),
        &slices(&frames),
        None,
    )
    .unwrap();
    assert!(whole.windows(8).any(|bytes| bytes == b"cmfstest"));
    let live = mux_piecewise(Container::FragmentedMp4, &track, Some(&options), &frames);
    for file in [&whole[..], &live[..]] {
        assert_eq!(
            read_both(Container::FragmentedMp4, file, &DemuxOptions::default()),
            frames
        );
    }

    // A whole MP4 needs all of its frames first, and every MP4 needs the box.
    assert_eq!(
        Muxer::new(Container::Mp4, &track, None).err(),
        Some(Error::Mux(MuxErrorKind::InvalidOptions))
    );
    assert_eq!(
        mux(
            Container::Mp4,
            &Track::default(),
            None,
            &slices(&frames),
            None
        )
        .err(),
        Some(Error::Mux(MuxErrorKind::InvalidTrack))
    );
}

#[test]
fn a_transport_stream_states_its_service() {
    let frames = ac3_frames(20);
    let joined = frames.concat();
    let scanned = stream::scan(&joined).unwrap();
    let service = TsService {
        mainid: Some(3),
        priority: 1,
        ..TsService::from_scan(&scanned).unwrap()
    };
    let track = Track {
        codec: Codec::Ac3,
        ..Default::default()
    };
    let mut options = MuxOptions::new(Container::MpegTs);
    options.ts_profile = TsProfile::Atsc;
    options.ts_service = service;
    let file = mux(
        Container::MpegTs,
        &track,
        Some(&options),
        &slices(&frames),
        None,
    )
    .unwrap();
    assert_eq!(
        read_both(Container::MpegTs, &file, &DemuxOptions::default()).concat(),
        joined
    );
    let demuxed = demux(Container::MpegTs, &file, &DemuxOptions::default()).unwrap();
    let contents = demuxed.contents();
    assert_eq!(contents.track, u64::from(options.ts_audio_pid));
    assert_eq!(contents.pmt_pid, options.ts_pmt_pid);
    assert_eq!(contents.packet_size, 188);
    let read = contents.service.unwrap();
    assert_eq!((read.mainid, read.priority), (Some(3), 1));
    assert_eq!(read.bit_rate_code, service.bit_rate_code);

    let only_eac3 = DemuxOptions {
        codecs: vec![Codec::Eac3],
        ..Default::default()
    };
    let error = demux(Container::MpegTs, &file, &only_eac3).err().unwrap();
    assert_eq!(error.error, Error::Demux(DemuxErrorKind::NoAudio));

    let blu_ray = mux(Container::M2ts, &track, None, &slices(&frames), None).unwrap();
    let demuxed = demux(Container::M2ts, &blu_ray, &DemuxOptions::default()).unwrap();
    assert_eq!(demuxed.contents().packet_size, 192);
}

#[test]
fn an_encrypted_track_needs_its_key() {
    let file = testdata("protected/shaka-cenc.mp4");
    let error = demux(Container::Mp4, &file, &DemuxOptions::default())
        .err()
        .unwrap();
    assert_eq!(error.error, Error::Demux(DemuxErrorKind::Encrypted));
    assert!(error.detail.contains("cenc"), "{}", error.detail);
    assert_eq!(error.to_string(), error.detail);

    let with = |keys: &str| DemuxOptions {
        keys: Some(keys.to_owned()),
        ..Default::default()
    };
    assert!(!format!("{:?}", with(KEY)).contains("0011"));
    let error = demux(Container::Mp4, &file, &with(WRONG_KEY))
        .err()
        .unwrap();
    assert_eq!(error.error, Error::Demux(DemuxErrorKind::WrongKey));
    assert_eq!(
        Demuxer::new(Container::Mp4, &with("not a key")).err(),
        Some(Error::Demux(DemuxErrorKind::BadKeys))
    );

    let demuxed = demux(Container::Mp4, &file, &with(KEY)).unwrap();
    assert!(demuxed.contents().encrypted);
    let frames: Vec<&[u8]> = demuxed.frames().collect();
    assert_eq!(frames.concat(), testdata("protected/clear-eac3.ec3"));
}

#[test]
fn errors_are_errors() {
    let frames = ac3_frames(2);
    let track = Track {
        codec: Codec::Ac3,
        ..Default::default()
    };
    assert_eq!(
        mux(Container::Matroska, &track, None, &[], None).err(),
        Some(Error::Mux(MuxErrorKind::NoFrames))
    );
    assert_eq!(
        mux(
            Container::Matroska,
            &track,
            None,
            &slices(&frames),
            Some(&[true])
        )
        .err(),
        Some(Error::InvalidArgument)
    );
    let nul = Track {
        language: "e\0g".to_owned(),
        ..track.clone()
    };
    assert_eq!(
        mux(Container::Matroska, &nul, None, &slices(&frames), None).err(),
        Some(Error::InvalidArgument)
    );
    let mut muxer = Muxer::new(Container::Matroska, &track, None).unwrap();
    assert_eq!(
        muxer.push_core(&frames[0]).err(),
        Some(Error::Mux(MuxErrorKind::NoCore))
    );
    let error = demux(Container::Mp4, &[0x55; 4096], &DemuxOptions::default())
        .err()
        .unwrap();
    assert_eq!(error.error, Error::Demux(DemuxErrorKind::WrongFormat));
}

#[test]
fn bursts_give_the_stream_back() {
    for (burst_type, frames) in [
        (BurstType::Ac3, ac3_frames(3)),
        (BurstType::Eac3, eac3_frames(3)),
    ] {
        let mut packer = BurstPacker::new(burst_type).unwrap();
        let mut carrier = Vec::new();
        for frame in &frames {
            carrier.extend_from_slice(&packer.push(frame).unwrap());
        }
        carrier.extend_from_slice(&packer.finish().unwrap());
        let (read, stream) = iec61937::unwrap(&carrier).unwrap();
        assert_eq!(read, burst_type);
        assert_eq!(stream[..], frames.concat());
    }
    let mut packer = BurstPacker::new(BurstType::Ac3).unwrap();
    assert_eq!(
        packer.push(&[0u8; 32]).err(),
        Some(Error::Burst(iec61937::ErrorKind::NotAFrame))
    );
    assert!(matches!(
        iec61937::unwrap(&[0u8; 6144]).err(),
        Some(Error::Burst(iec61937::ErrorKind::NoSync))
    ));
}

#[test]
fn truehd_goes_through_matroska_mp4_and_mat() {
    let data = testdata("truehd/truehd_m51_s24.thd");
    let units = truehd::scan(&data).unwrap().units;
    let info = truehd::probe(&data).unwrap();
    let track = Track {
        codec: Codec::TrueHd,
        sample_rate: info.sample_rate,
        channels: 6,
        samples_per_frame: info.samples_per_access_unit,
        codec_config: truehd_codec_config(&data).unwrap().to_vec(),
        ..Default::default()
    };
    for container in [Container::Matroska, Container::Mp4] {
        let file = mux(container, &track, None, &units, None).unwrap();
        let demuxed = demux(container, &file, &DemuxOptions::default()).unwrap();
        assert_eq!(demuxed.contents().codec, Codec::TrueHd);
        assert!(demuxed.frames().eq(units.iter().copied()));
    }
    let mut packer = BurstPacker::new(BurstType::TrueHd).unwrap();
    let mut carrier = Vec::new();
    for unit in &units {
        carrier.extend_from_slice(&packer.push(unit).unwrap());
    }
    carrier.extend_from_slice(&packer.finish().unwrap());
    let (burst_type, stream) = iec61937::unwrap(&carrier).unwrap();
    assert_eq!(burst_type, BurstType::TrueHd);
    assert_eq!(stream[..], units.concat());
}
