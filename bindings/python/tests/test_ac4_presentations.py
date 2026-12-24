"""The AC-4 encoder's metadata, substreams and presentations through ac3.ac4.

What the fields mean is libs/ac4's own tests' to hold. Here each is shown to reach the stream: a
decoder plays each presentation and only its substreams are in it, the values the decoder reports
are the ones configured, and a stream with a value set is not the stream without it.
"""

import iclforge as ac3
import numpy as np
import pytest

ac4 = ac3.ac4

FRAME = 2048
RATE = 48000
FRAMES = 8


def tone(hz: float, amplitude: float = 0.1) -> np.ndarray:
    n = np.arange(FRAMES * FRAME, dtype=np.float64)
    return (amplitude * np.sin(2 * np.pi * hz * n / RATE)).astype(np.float32)


def encode(config, channels, **kwargs) -> list[bytes]:
    assert ac4.Encoder.refusal_reason(config) == ""
    encoder = ac4.Encoder.create(config)
    frames = encoder.encode(channels, **kwargs) + encoder.flush()
    return [frame.data for frame in frames]


def decode(frames: list[bytes], presentation_id: int | None = None) -> np.ndarray:
    choice = ac4.PresentationChoice(presentation_id=presentation_id)
    decoder = ac4.Decoder(ac4.DecoderConfig(presentation=choice))
    decoded = [d for d in (decoder.decode(frame) for frame in frames) if d is not None]
    assert decoded
    return np.concatenate([np.stack(d.channels) for d in decoded], axis=1)


def level(channel: np.ndarray, hz: float) -> float:
    """The amplitude of the tone at `hz`, through a Hann window, past the stream's start."""
    samples = channel[3 * FRAME :].astype(np.float64)
    window = np.hanning(samples.size)
    phase = np.exp(-2j * np.pi * hz * np.arange(samples.size) / RATE)
    return float(2 * abs(np.sum(samples * window * phase)) / np.sum(window))


# Music and effects in stereo, mono dialogue in two languages and audio description.
MUSIC = (331.0, 457.0)
ENGLISH = 1117.0
GERMAN = 1373.0
DESCRIPTION = 1531.0


def broadcast_config():
    content = ac4.ContentClassifier
    return ac4.EncoderConfig(
        bitrate_kbps=448,
        dialnorm_db=-27.0,
        substreams=[
            ac4.SubstreamConfig(channels=2, bitrate_kbps=192, content=content.kMusicAndEffects),
            ac4.SubstreamConfig(
                channels=1,
                bitrate_kbps=96,
                content=content.kDialogue,
                language="en",
                dialogue_mix=ac4.DialogueMix(max_gain_db=6, pan_degrees=[0.0]),
                emdf=[ac4.EmdfPayload(id=3, data=b"\x09\x08", discard_unknown=False)],
            ),
            ac4.SubstreamConfig(
                channels=1, bitrate_kbps=96, content=content.kDialogue, language="de"
            ),
            ac4.SubstreamConfig(
                channels=1, bitrate_kbps=64, content=content.kVisuallyImpaired, language="en"
            ),
        ],
        presentations=[
            ac4.PresentationConfig(config=0, substreams=[0, 1], presentation_id=1),
            ac4.PresentationConfig(
                config=0, substreams=[0, 2], presentation_id=2, name="Deutsch", dialnorm_db=-20.0
            ),
            ac4.PresentationConfig(
                config=3,
                substreams=[0, 1, 3],
                presentation_id=3,
                gains_db=[-6.0, 0.0, 0.0],
                associated=ac4.AssociatedMix(main_db=-6.0, pan_degrees=0.0),
            ),
            ac4.PresentationConfig(substreams=[0], presentation_id=9),
            ac4.PresentationConfig(substreams=[3], presentation_id=10, enabled=False),
        ],
    )


def test_each_presentation_plays_its_own_substreams():
    channels = [tone(hz) for hz in (*MUSIC, ENGLISH, GERMAN, DESCRIPTION)]
    frames = encode(broadcast_config(), channels)

    decoder = ac4.Decoder()
    decoder.decode(frames[0])
    found = {p.presentation_id: p for p in decoder.presentations}
    assert sorted(found) == [1, 2, 3, 9, 10]
    assert found[2].name == "Deutsch" and found[2].alternative
    assert found[1].language == "en"
    assert found[9].enabled and not found[10].enabled

    silent = 1e-4
    english = decode(frames, 1)[0]
    german = decode(frames, 2)[0]
    described = decode(frames, 3)[0]
    alone = decode(frames, 9)[0]
    assert level(english, ENGLISH) > 0.03 and level(english, GERMAN) < silent
    assert level(german, GERMAN) > 0.03 and level(german, ENGLISH) < silent
    assert level(described, ENGLISH) > 0.01 and level(described, DESCRIPTION) > 0.03
    # Music and effects at -6 dB in its group and -6 dB under the associated audio.
    assert level(described, MUSIC[0]) == pytest.approx(level(alone, MUSIC[0]) / 4, rel=0.02)
    for hz in (ENGLISH, GERMAN, DESCRIPTION):
        assert level(alone, hz) < silent


def test_an_encoder_of_substreams_takes_every_substreams_channels():
    encoder = ac4.Encoder.create(broadcast_config())
    with pytest.raises(ac3.Ac4EncodeError) as excinfo:
        encoder.encode([tone(hz) for hz in MUSIC])
    assert excinfo.value.error == ac4.EncodeError.kInvalidInput


def test_several_substreams_need_presentations():
    config = broadcast_config()
    config.presentations = []
    assert ac4.Encoder.refusal_reason(config) != ""
    with pytest.raises(ac3.Ac4EncodeError) as excinfo:
        ac4.Encoder.create(config)
    assert excinfo.value.error == ac4.EncodeError.kInvalidConfig


def test_the_loudness_values_read_back():
    config = ac4.EncoderConfig(
        channels=2,
        dialnorm_db=-24.0,
        loudness=ac4.FurtherLoudness(
            practice=ac4.LoudnessPractice.kEbuR128,
            integrated_lkfs=-23.0,
            max_true_peak_dbtp=-1.2,
            loudness_range_lu=7.5,
        ),
    )
    decoder = ac4.Decoder()
    decoder.decode(encode(config, [tone(hz) for hz in MUSIC])[0])
    loudness = decoder.metadata_loudness
    assert loudness.dialnorm_dbfs == pytest.approx(-24.0)
    assert loudness.integrated_lkfs == pytest.approx(-23.0)
    assert loudness.loudness_range_lu == pytest.approx(7.5)


def surround_config(**kwargs):
    return ac4.EncoderConfig(channels=6, bitrate_kbps=384, **kwargs)


@pytest.mark.parametrize(
    "metadata",
    [
        {"drc": ac4.DrcConfig(profile=ac4.DrcProfile.kSpeech)},
        {
            "drc": ac4.DrcConfig(
                modes=[
                    ac4.DrcModeConfig(id=0),
                    ac4.DrcModeConfig(id=1, profile=ac4.DrcProfile.kMusicLight),
                    ac4.DrcModeConfig(id=2, repeat_of=1),
                    ac4.DrcModeConfig(id=5, output_level_from_db=-20, output_level_to_db=-12),
                ]
            )
        },
        {
            "drc": ac4.DrcConfig(modes=[ac4.DrcModeConfig(gains_config=1)]),
            "experimental": ac4.Experimental(drc_gains=True),
        },
        {
            "downmix": ac4.DownmixConfig(
                loro_centre_db=0.0,
                loro_surround_db=float("-inf"),
                lfe_db=-10.5,
                preferred=ac4.PreferredDownmix.kLtRt,
            )
        },
        {"dialogue": ac4.DialogueConfig(max_gain_db=12)},
        {"experimental": ac4.Experimental(noise_fill=True), "bitrate_kbps": 128},
    ],
    ids=["drc-profile", "drc-modes", "drc-gains", "downmix", "dialogue", "noise-fill"],
)
def test_each_group_reaches_the_stream(metadata):
    channels = [tone(200.0 * (c + 1) + 31) for c in range(6)]
    config = surround_config()
    for name, value in metadata.items():
        setattr(config, name, value)
    plain = surround_config()
    plain.bitrate_kbps = config.bitrate_kbps
    with_metadata = encode(config, channels)
    assert with_metadata != encode(plain, channels)
    assert decode(with_metadata).shape[0] == 6


def test_the_downmix_gains_are_the_ones_configured():
    # A tone in the centre alone, at two of Table 149's gains into Lo and Ro.
    channels = [np.zeros(FRAMES * FRAME, dtype=np.float32) for _ in range(6)]
    channels[2] = tone(997.0)
    levels = []
    for centre_db in (0.0, -6.0):
        config = surround_config(
            downmix=ac4.DownmixConfig(
                loro_centre_db=centre_db, preferred=ac4.PreferredDownmix.kLoRo
            )
        )
        output = ac4.OutputConfig(downmix=ac4.DownmixTarget.kLoRo)
        decoder = ac4.Decoder(ac4.DecoderConfig(output=output))
        decoded = [decoder.decode(frame) for frame in encode(config, channels)]
        left = np.concatenate([d.channels[0] for d in decoded if d is not None])
        levels.append(level(left, 997.0))
    assert 20 * np.log10(levels[0] / levels[1]) == pytest.approx(6.0, abs=0.1)


def test_a_dialogue_stem_goes_with_the_programme():
    config = ac4.EncoderConfig(
        channels=2,
        bitrate_kbps=192,
        codec_mode=ac4.CodecMode.kSimple,
        dialogue=ac4.DialogueConfig(
            source=ac4.DialogueSource.kStem, left=True, right=True, centre=False, max_gain_db=9
        ),
    )
    stem = np.stack([tone(1000.0), tone(1000.0)])
    music = np.stack([tone(90.0), tone(9000.0, 0.05)])
    frames = encode(config, music + stem, dialogue=stem)

    raised = ac4.Decoder(ac4.DecoderConfig(output=ac4.OutputConfig(dialogue_enhancement_db=9.0)))
    as_coded = ac4.Decoder()
    levels = []
    for decoder in (raised, as_coded):
        decoded = [d for d in (decoder.decode(frame) for frame in frames) if d is not None]
        left = np.concatenate([d.channels[0] for d in decoded])
        levels.append((level(left, 1000.0), level(left, 90.0)))
    assert 20 * np.log10(levels[0][0] / levels[1][0]) == pytest.approx(9.0, abs=0.5)
    assert 20 * np.log10(levels[0][1] / levels[1][1]) == pytest.approx(0.0, abs=0.5)

    # The stem is given where one is configured, and only there.
    for given, arguments in ((config, {}), (ac4.EncoderConfig(), {"dialogue": stem})):
        encoder = ac4.Encoder.create(given)
        with pytest.raises(ac3.Ac4EncodeError) as excinfo:
            encoder.encode(music, **arguments)
        assert excinfo.value.error == ac4.EncodeError.kInvalidInput
    with pytest.raises(ValueError, match="objects"):
        ac4.Encoder.create(config).encode(
            music, updates=[ac4.ObjectMetadataUpdate()], dialogue=stem
        )


def test_emdf_payloads_keep_their_bytes():
    payload = ac4.EmdfPayload(id=7, data=bytearray(b"\x00\xff\x10"), priority=5)
    assert payload.data == b"\x00\xff\x10"
    payload.data = b"\x01"
    assert payload.data == b"\x01"
    with pytest.raises(TypeError):
        ac4.EmdfPayload(dta=b"")
    with pytest.raises(ac3.Ac4EncodeError):
        config = broadcast_config()
        config.presentations = [
            *config.presentations[:-1],
            ac4.PresentationConfig(
                substreams=[3], presentation_id=10, emdf=[ac4.EmdfPayload(id=0)]
            ),
        ]
        ac4.Encoder.create(config)


def test_objects_and_substreams_do_not_go_together():
    config = broadcast_config()
    config.objects = ac4.ObjectsConfig(objects=[ac4.ObjectConfig(), ac4.ObjectConfig()])
    config.experimental = ac4.Experimental(objects=True)
    assert config.objects is not None and len(config.substreams) == 4
    assert ac4.Encoder.refusal_reason(config) != ""
