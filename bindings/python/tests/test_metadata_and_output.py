"""The bitstream metadata, the variable bit rate, the output stage, concealment, the programme
choice and the metadata edits: metadata.cpp's types, through the encoders and the decoders.
"""

import iclforge as ac3
import numpy as np
import pytest

SPF = ac3.SAMPLES_PER_FRAME
meta = ac3.meta
eac3 = ac3.eac3


def _tones(channels, index, samples=SPF, amplitude=0.2):
    n = np.arange(index * samples, (index + 1) * samples, dtype=np.float64)
    return np.stack(
        [
            (amplitude * np.sin(2 * np.pi * (400.0 + 150.0 * ch) * n / 48000.0)).astype(np.float32)
            for ch in range(channels)
        ]
    )


def _eac3_frames(config, count=6):
    encoder = eac3.FrameEncoder(config)
    return [
        encoder.encode_frame(_tones(encoder.channel_count, i, encoder.samples_per_frame))
        for i in range(count)
    ]


def _ac3_frames(count=4, **fields):
    encoder = ac3.FrameEncoder(ac3.EncoderConfig(**fields))
    return [encoder.encode_frame(_tones(encoder.channel_count, i)) for i in range(count)]


def _rms(channel):
    return float(np.sqrt(np.mean(np.asarray(channel, dtype=np.float64) ** 2)))


# --- E-AC-3 metadata ---------------------------------------------------------


def test_eac3_mixing_and_info_reach_the_decoder():
    mixing = meta.MixMetadata(
        dmixmod=meta.DownmixMode.kLoRo,
        lorocmixlev=meta.MixLevel.kMinus4_5dB,
        lorosurmixlev=meta.MixLevel.kMinus6dB,
        lfemixlevcod=5,
        pgmscl=48,
    )
    info = meta.BsiInfo(
        bsmod=meta.BitstreamMode.kCompleteMain,
        dsurexmod=meta.SurroundExMode.kSurroundEx,
        copyrightb=True,
        origbs=False,
        audprod=meta.AudioProduction(mixlevel=25, roomtyp=meta.RoomType.kSmallRoomFlat),
    )
    assert meta.valid_mix_metadata(mixing)
    assert meta.valid_bsi_info(info)
    config = eac3.FrameConfig(
        bitrate_kbps=384, acmod=ac3.Acmod.k3_2, lfe=True, mixing=mixing, info=info
    )
    unit = ac3.Eac3Decoder().decode_access_unit(_eac3_frames(config, 1)[0])

    assert unit.mixing.dmixmod == meta.DownmixMode.kLoRo
    assert unit.mixing.lorocmixlev == meta.MixLevel.kMinus4_5dB
    assert unit.mixing.lorosurmixlev == meta.MixLevel.kMinus6dB
    assert unit.mixing.lfemixlevcod == 5
    assert unit.mixing.pgmscl == 48
    assert unit.info.dsurexmod == meta.SurroundExMode.kSurroundEx
    assert unit.info.copyrightb is True
    assert unit.info.origbs is False
    assert unit.info.audprod.mixlevel == 25
    assert unit.info.audprod.roomtyp == meta.RoomType.kSmallRoomFlat
    assert unit.bsid == 16


def test_eac3_full_mixing_parameters_round_trip():
    speech = meta.SpeechEnhancement(
        spchdat=3,
        additional=meta.SpeechAdditional(
            spchdat1=4, spchan1att=2, more=meta.SpeechMore(spchdat2=5, spchan2att=6)
        ),
    )
    external = meta.ExternalScales(
        premix=meta.PremixCompression(
            premixcmpsel=meta.PremixCompressionSource.kCompr,
            drcsrc=meta.DrcSource.kThisSubstream,
            premixcmpscl=7,
        ),
        left=1,
        centre=2,
        lfe=3,
        auxiliary=[4, None],
    )
    mixing = meta.MixMetadata(
        extpgmscl=40,
        mixing=meta.MixingParameters(
            mixdef=meta.MixDefinition.kExtended, external=external, speech=speech
        ),
        blkmixcfginfo=[1, None, None, 2, None, None],
    )
    config = eac3.FrameConfig(bitrate_kbps=384, acmod=ac3.Acmod.k3_2, lfe=True, mixing=mixing)
    read = ac3.Eac3Decoder().decode_access_unit(_eac3_frames(config, 1)[0]).mixing

    assert read.extpgmscl == 40
    assert read.mixing.mixdef == meta.MixDefinition.kExtended
    assert read.mixing.external.premix.premixcmpscl == 7
    assert read.mixing.external.premix.drcsrc == meta.DrcSource.kThisSubstream
    assert [read.mixing.external.left, read.mixing.external.right] == [1, None]
    assert read.mixing.external.auxiliary == [4, None]
    assert read.mixing.speech.additional.more.spchan2att == 6
    assert read.blkmixcfginfo[0] == 1
    assert read.blkmixcfginfo[3] == 2


def test_nested_metadata_can_be_changed_in_place():
    config = eac3.FrameConfig(mixing=meta.MixMetadata())
    config.mixing.pgmscl = 30
    config.mixing.mixing.mixdef = meta.MixDefinition.kPremix
    assert config.mixing.pgmscl == 30
    assert config.mixing.mixing.mixdef == meta.MixDefinition.kPremix


def test_metadata_out_of_range_is_refused():
    assert not meta.valid_mix_metadata(meta.MixMetadata(pgmscl=64))
    encoder = eac3.FrameEncoder(eac3.FrameConfig(mixing=meta.MixMetadata(pgmscl=64)))
    with pytest.raises(ac3.Ac3EncodeError):
        encoder.encode_frame(_tones(2, 0))
    with pytest.raises(TypeError, match="pgmscale"):
        meta.MixMetadata(pgmscale=1)


# --- AC-3 metadata -----------------------------------------------------------


def test_ac3_bsi_and_alternate_syntax_reach_the_decoder():
    alternate = meta.AlternateBsi(
        mix=meta.MixMetadata(dmixmod=meta.DownmixMode.kLtRt, ltrtcmixlev=meta.MixLevel.kUnity),
        extended=meta.ExtendedBsi(adconvtyp=meta.AdConverterType.kHdcd),
    )
    assert meta.valid_alternate_bsi(alternate)
    frames = _ac3_frames(
        1,
        bitrate_kbps=448,
        acmod=ac3.Acmod.k3_2,
        info=meta.BsiInfo(copyrightb=True),
        alternate_bsi=alternate,
    )
    frame = ac3.FrameDecoder().decode_frame(frames[0])
    assert frame.bsid == 6
    assert frame.info.copyrightb is True
    assert frame.alternate_bsi.mix.dmixmod == meta.DownmixMode.kLtRt
    assert frame.alternate_bsi.mix.ltrtcmixlev == meta.MixLevel.kUnity
    assert frame.alternate_bsi.extended.adconvtyp == meta.AdConverterType.kHdcd


def test_ac3_time_code_and_mix_levels():
    info = meta.BsiInfo(
        timecod1=meta.TimeCodeCoarse(hours=1, minutes=2, eight_seconds=3),
        timecod2=meta.TimeCodeFine(seconds=4, frames=5, sixty_fourths=6),
    )
    frames = _ac3_frames(
        1,
        bitrate_kbps=448,
        acmod=ac3.Acmod.k3_2,
        info=info,
        cmixlev=ac3.CentreMixLevel.kMinus3dB,
        surmixlev=ac3.SurroundMixLevel.kSilent,
    )
    frame = ac3.FrameDecoder().decode_frame(frames[0])
    assert (frame.info.timecod1.hours, frame.info.timecod1.eight_seconds) == (1, 3)
    assert (frame.info.timecod2.frames, frame.info.timecod2.sixty_fourths) == (5, 6)
    assert frame.cmixlev == ac3.CentreMixLevel.kMinus3dB
    assert frame.surmixlev == ac3.SurroundMixLevel.kSilent


def test_encoder_search_and_allocation_options():
    plain = b"".join(_ac3_frames(3))
    searched = b"".join(_ac3_frames(3, search=ac3.SearchCriterion.kDistortion))
    fixed = b"".join(_ac3_frames(3, fgaincod=2, dither=False, delta_allocation=False))
    assert len(plain) == len(searched) == len(fixed)
    assert fixed != plain


# --- rate --------------------------------------------------------------------


def test_vbr_uses_fewer_bits_for_silence():
    config = eac3.FrameConfig(vbr=eac3.VbrConfig(quality=0.5, max_kbps=640))
    encoder = eac3.FrameEncoder(config)
    rng = np.random.default_rng(1)
    loud = encoder.encode_frame(rng.uniform(-0.5, 0.5, (2, SPF)).astype(np.float32))
    for _ in range(2):
        quiet = encoder.encode_frame(np.zeros((2, SPF), dtype=np.float32))
    assert len(quiet) < len(loud)


def test_abr_holds_a_mean_rate():
    vbr = eac3.VbrConfig(abr=eac3.AbrConfig(target_kbps=192, window_frames=8))
    encoder = eac3.FrameEncoder(eac3.FrameConfig(vbr=vbr))
    rng = np.random.default_rng(2)
    count = 40
    total = 0
    for i in range(count):
        level = 0.5 if i % 2 else 0.05
        total += len(encoder.encode_frame(rng.uniform(-level, level, (2, SPF)).astype(np.float32)))
    kbps = total * 8 / (count * SPF / 48000) / 1000
    assert kbps == pytest.approx(192, rel=0.1)


@pytest.mark.parametrize(("numblkscod", "samples"), [(0, 256), (1, 512), (2, 768), (3, 1536)])
def test_access_unit_encoder_takes_short_frames(numblkscod, samples):
    config = eac3.access_unit_config_for_layout(eac3.LayoutId.k71, bitrate_kbps=1024)
    config.independent.numblkscod = numblkscod
    dependents = config.dependents
    for dependent in dependents:
        dependent.numblkscod = numblkscod
    config.dependents = dependents
    encoder = eac3.AccessUnitEncoder(config)
    assert encoder.samples_per_frame == samples
    decoder = ac3.Eac3Decoder()
    for i in range(6):
        unit = encoder.encode_access_unit(_tones(encoder.channel_count, i, samples))
        decoded = decoder.decode_access_unit(unit.bytes)
    assert len(decoded.channels) == 8
    assert all(len(channel) == samples for channel in decoded.channels)


def test_atmos_encoder_takes_short_frames():
    config = ac3.AtmosConfig(bitrate_kbps=1024, numblkscod=2, joc_domain=ac3.JocDomain.kMdctBand)
    encoder = ac3.AtmosEncoder(config, 1)
    assert encoder.samples_per_frame == 768
    decoder = ac3.Eac3Decoder(ac3.DecoderConfig(joc_domain=ac3.JocDomain.kMdctBand))
    placement = [ac3.ObjectPlacement(position=ac3.Position(x=0.5, y=0.0, z=0.0))]
    for i in range(3):
        decoded = decoder.decode_access_unit(encoder.encode_frame(_tones(1, i, 768), placement))
    assert len(decoded.object_audio[0]) == 768
    # Index 0 is the bed channel of the programme, the LFE. It has no reconstructed audio.
    assert decoded.object_indices == [1]


# --- output stage ------------------------------------------------------------


@pytest.mark.parametrize(
    ("target", "labels"),
    [
        (ac3.DownmixTarget.kAsCoded, ["L", "C", "R", "Ls", "Rs", "LFE"]),
        (ac3.DownmixTarget.kLoRo, ["L", "R"]),
        (ac3.DownmixTarget.kLtRt, ["L", "R"]),
        (ac3.DownmixTarget.kMono, ["C"]),
    ],
)
def test_downmix_channels_and_labels(target, labels):
    output = ac3.OutputConfig(target=target, mix_lfe=True)
    config = ac3.DecoderConfig(output=output)
    frame = ac3.FrameDecoder(config).decode_frame(
        _ac3_frames(1, bitrate_kbps=448, acmod=ac3.Acmod.k3_2, lfe=True)[0]
    )
    assert frame.channel_labels == labels
    assert len(frame.channels) == len(labels)

    fields = eac3.FrameConfig(bitrate_kbps=384, acmod=ac3.Acmod.k3_2, lfe=True)
    unit = ac3.Eac3Decoder(config).decode_access_unit(_eac3_frames(fields, 1)[0])
    assert unit.channel_labels == labels
    assert len(unit.channels) == len(labels)


def test_downmix_of_a_wide_layout():
    encoder = eac3.AccessUnitEncoder(
        eac3.access_unit_config_for_layout(eac3.LayoutId.k71, bitrate_kbps=448)
    )
    unit = encoder.encode_access_unit(_tones(encoder.channel_count, 0))
    decoder = ac3.Eac3Decoder(
        ac3.DecoderConfig(output=ac3.OutputConfig(target=ac3.DownmixTarget.kLoRo))
    )
    decoded = decoder.decode_access_unit(unit.bytes)
    assert decoded.channel_labels == ["L", "R"]
    assert len(decoded.channels) == 2


def test_flush_describes_the_downmixed_channels():
    config = eac3.FrameConfig(
        bitrate_kbps=384, acmod=ac3.Acmod.k3_2, lfe=True, transient_prenoise=True
    )
    encoder = eac3.FrameEncoder(config)
    decoder = ac3.Eac3Decoder(
        ac3.DecoderConfig(output=ac3.OutputConfig(target=ac3.DownmixTarget.kMono))
    )
    for i in range(6):
        pcm = _tones(6, i, amplitude=0.01)
        pcm[:, 700:760] = 0.8
        decoder.decode_access_unit(encoder.encode_frame(pcm))
    held = decoder.flush()
    assert held, "transient pre-noise processing holds the last frame"
    for substream in held:
        assert substream.channel_labels == ["C"]
        assert len(substream.channels) == 1


def test_mix_levels_can_be_replaced():
    frames = _ac3_frames(3, bitrate_kbps=448, acmod=ac3.Acmod.k3_0)

    def left(**override):
        output = ac3.OutputConfig(
            target=ac3.DownmixTarget.kLoRo, mix_override=ac3.MixLevelOverride(**override)
        )
        decoder = ac3.FrameDecoder(ac3.DecoderConfig(output=output))
        for frame in frames:
            decoded = decoder.decode_frame(frame)
        return np.array(decoded.channels[0])

    tone = 550.0  # the centre channel of _tones()
    n = np.arange(SPF) / 48000.0

    def level(pcm):
        return abs(np.sum(pcm * np.exp(-2j * np.pi * tone * n)))

    assert level(left(loro_clev=0.0)) < 0.1 * level(left(loro_clev=1.0))


def test_dialnorm_and_operating_modes_change_the_level():
    frames = _ac3_frames(3, dialnorm=21, heavy=ac3.HeavyConfig())

    def rms(**output):
        decoder = ac3.FrameDecoder(ac3.DecoderConfig(output=ac3.OutputConfig(**output)))
        for frame in frames:
            decoded = decoder.decode_frame(frame)
        return _rms(decoded.channels[0])

    plain = rms()
    assert 20 * np.log10(rms(apply_dialnorm=True) / plain) == pytest.approx(-10.0, abs=0.1)
    assert rms(mode=ac3.OperatingMode.kRf) > rms(mode=ac3.OperatingMode.kLine)


def test_karaoke_fields_compose_with_output():
    config = ac3.DecoderConfig(
        output=ac3.OutputConfig(target=ac3.DownmixTarget.kLoRo),
        karaoke=ac3.KaraokeReproduction.kAware,
    )
    assert config.output.target == ac3.DownmixTarget.kLoRo
    assert config.karaoke == ac3.KaraokeReproduction.kAware


def test_automatic_stereo_target():
    acmod = ac3.Acmod.k3_2
    assert (
        ac3.automatic_stereo_target(acmod, meta.DownmixMode.kLoRo) == ac3.DownmixTarget.kLoRo
    )
    assert (
        ac3.automatic_stereo_target(acmod, meta.DownmixMode.kLtRt) == ac3.DownmixTarget.kLtRt
    )


def test_output_latency():
    lt_rt = ac3.DecoderConfig(output=ac3.OutputConfig(target=ac3.DownmixTarget.kLtRt))
    for decoder in (ac3.FrameDecoder, ac3.Eac3Decoder):
        assert decoder().output_latency_samples == 0
        assert decoder(lt_rt).output_latency_samples > 0


def test_skip_reconstruction_keeps_the_metadata():
    decoder = ac3.FrameDecoder(ac3.DecoderConfig(skip_reconstruction=True))
    frame = decoder.decode_frame(_ac3_frames(1, dialnorm=24)[0])
    assert frame.dialnorm == 24
    assert frame.channels == []


# --- concealment and programmes ----------------------------------------------


def _damaged(frame):
    bad = bytearray(frame)
    bad[len(bad) // 2] ^= 0xFF
    return bytes(bad)


@pytest.mark.parametrize("codec", ["ac3", "eac3"])
def test_concealment(codec):
    if codec == "ac3":
        frames = _ac3_frames(3)

        def make(config):
            return ac3.FrameDecoder(config).decode_frame
    else:
        frames = _eac3_frames(eac3.FrameConfig(), 3)

        def make(config):
            return ac3.Eac3Decoder(config).decode_access_unit

    decode = make(ac3.DecoderConfig())
    decode(frames[0])
    with pytest.raises(ac3.Ac3DecodeError):
        decode(_damaged(frames[1]))

    for policy, action in (
        (ac3.ConcealmentPolicy.kRepeatFade, ac3.ConcealmentAction.kRepeatFade),
        (ac3.ConcealmentPolicy.kMute, ac3.ConcealmentAction.kMute),
    ):
        decode = make(ac3.DecoderConfig(concealment=policy))
        assert decode(frames[0]).concealed is None
        replaced = decode(_damaged(frames[1]))
        assert replaced.concealed.action == action
        assert isinstance(replaced.concealed.error, ac3.DecodeError)
        assert len(replaced.channels) == 2
        assert decode(frames[2]).concealed is None


def test_programme_choice():
    config = eac3.AccessUnitConfig(
        independent=eac3.FrameConfig(bitrate_kbps=192, dialnorm=20),
        additional=[
            eac3.ProgrammeConfig(
                independent=eac3.FrameConfig(
                    bitrate_kbps=96, acmod=ac3.Acmod.k1_0, dialnorm=25, substreamid=1
                )
            )
        ],
    )
    encoder = eac3.AccessUnitEncoder(config)
    stream = b"".join(
        encoder.encode_access_unit(_tones(encoder.channel_count, i)).bytes for i in range(4)
    )
    for programme, dialnorm, channels in ((0, 20, 2), (1, 25, 1)):
        decoder = ac3.Eac3Decoder(ac3.DecoderConfig(programme=programme))
        decoded = [decoder.decode_access_unit(unit) for unit in ac3.split_access_units(stream)]
        played = [unit for unit in decoded if unit is not None]
        assert len(played) == 4
        assert {unit.programme for unit in played} == {programme}
        assert {unit.dialnorm for unit in played} == {dialnorm}
        assert {len(unit.channels) for unit in played} == {channels}


# --- metadata edits ----------------------------------------------------------


def test_edit_changes_a_field_and_keeps_the_audio():
    frames = _ac3_frames(4, dialnorm=27)
    stream = b"".join(frames)
    edited, summary = ac3.edit_stream_metadata(stream, ac3.MetadataEdit(dialnorm=20, bsmod=1))
    assert (summary.syncframes, summary.changed) == (4, 4)
    assert len(edited) == len(stream)
    before, after = ac3.FrameDecoder(), ac3.FrameDecoder()
    for old, new in zip(frames, ac3.split_frames(edited), strict=True):
        read = ac3.read_frame_metadata(new)
        assert (read.dialnorm, read.bsmod) == (20, 1)
        assert read.kind == ac3.StreamKind.kAc3
        assert read.bytes == len(new)
        a, b = before.decode_frame(old), after.decode_frame(new)
        assert b.dialnorm == 20
        assert np.array_equal(a.channels[0], b.channels[0])


def test_read_mix_fields_without_a_decode():
    mixing = meta.MixMetadata(dmixmod=meta.DownmixMode.kLtRt, lfemixlevcod=7)
    config = eac3.FrameConfig(bitrate_kbps=384, acmod=ac3.Acmod.k3_2, lfe=True, mixing=mixing)
    read = ac3.read_frame_metadata(_eac3_frames(config, 1)[0])
    assert read.kind == ac3.StreamKind.kEac3
    assert read.mix.dmixmod == meta.DownmixMode.kLtRt
    assert read.mix.lfemixlevcod == 7


def test_insert_adds_a_missing_field():
    stream = b"".join(_eac3_frames(eac3.FrameConfig(), 3))
    edit = ac3.MetadataEdit(compr=0x20)
    with pytest.raises(ac3.Ac3EditError) as error:
        ac3.edit_stream_metadata(stream, edit)
    assert error.value.error == ac3.EditError.kFieldAbsent
    assert isinstance(error.value, ac3.Ac3Error)

    inserted = ac3.insert_stream_metadata(stream, edit)
    assert inserted.summary.changed == 3
    assert len(inserted.bytes) == len(stream) + inserted.added_bytes
    for frame in ac3.split_frames(inserted.bytes):
        assert ac3.read_frame_metadata(frame).compr == 0x20


def test_insert_can_raise_the_ac3_bit_rate():
    stream = b"".join(_ac3_frames(3, bitrate_kbps=192))
    inserted = ac3.insert_stream_metadata(
        stream, ac3.MetadataEdit(compr=0x20), ac3.Ac3InsertSize.kNextBitRate
    )
    assert inserted.grown == 3
    frame = ac3.FrameDecoder().decode_frame(ac3.split_frames(inserted.bytes)[0])
    assert frame.bitrate_kbps == 224
    assert frame.compr == 0x20


def test_edit_refuses_bad_values_and_bad_data():
    stream = _ac3_frames(1)[0]
    with pytest.raises(ac3.Ac3EditError) as error:
        ac3.edit_stream_metadata(stream, ac3.MetadataEdit(dialnorm=32))
    assert error.value.error == ac3.EditError.kOutOfRange
    with pytest.raises(ac3.Ac3EditError) as error:
        ac3.read_frame_metadata(b"\x00" * 64)
    assert error.value.error == ac3.EditError.kBadSyncWord
