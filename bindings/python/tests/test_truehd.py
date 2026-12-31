"""iclforge.truehd - the TrueHD and MLP codec through the Python binding.

The committed FFmpeg fixtures (testdata/truehd, tools/generators/gen_truehd_ffmpeg.py) are the
oracle: the codec is lossless, so a decode returns the integers the stream was made from and the
SHA-256 of what FFmpeg's strict decode of the same file gives is the SHA-256 of ours. The same
equality is held to `forge decode` when a forge executable is named (ICLFORGE_FORGE, or one on
PATH), so the binding, the command line and FFmpeg all give the same samples.
"""

import hashlib
import json
import os
import shutil
import struct
import subprocess
from pathlib import Path

import iclforge as ac3
import numpy as np
import pytest

if not hasattr(ac3, "truehd"):
    pytest.skip("this build has no iclforge.truehd", allow_module_level=True)

truehd = ac3.truehd
FIXTURES = Path(__file__).resolve().parents[3] / "testdata" / "truehd"
MANIFEST = json.loads((FIXTURES / "manifest.json").read_text(encoding="utf-8"))["fixtures"]
IDS = [fixture["name"] for fixture in MANIFEST]


def stream_of(fixture: dict) -> bytes:
    return (FIXTURES / fixture["file"]).read_bytes()


def ffmpeg_s32le(pcm: np.ndarray) -> bytes:
    """What FFmpeg's `-f s32le` writes for 24-bit samples: each shifted left by 8, little-endian."""
    return (pcm.astype("<i4") << 8).astype("<i4").tobytes()


@pytest.fixture(params=MANIFEST, ids=IDS)
def fixture(request) -> dict:
    return request.param


def test_decode_gives_ffmpegs_samples(fixture: dict) -> None:
    decoded = truehd.decode(stream_of(fixture))
    assert decoded.pcm.dtype == np.int32
    assert decoded.sample_rate == fixture["sample_rate"]
    assert decoded.pcm.shape == (fixture["pcm_samples"], fixture["channels"])
    assert decoded.channels == fixture["channels"]
    assert hashlib.sha256(ffmpeg_s32le(decoded.pcm)).hexdigest() == fixture["pcm_sha256"]
    assert decoded.skipped_bytes == 0
    assert decoded.leading_bytes == 0
    # 24 bits, sign-extended.
    assert int(decoded.pcm.min()) >= -(1 << 23)
    assert int(decoded.pcm.max()) < (1 << 23)


def test_probe_and_scan_state_what_the_manifest_states(fixture: dict) -> None:
    stream = stream_of(fixture)
    info = truehd.probe(stream)
    assert info.kind == fixture["codec"]
    assert info.sample_rate == fixture["sample_rate"]
    assert info.access_units == fixture["access_units"]
    assert info.channels[info.substreams - 1] == fixture["channels"]
    assert info.first_unit_offset == 0

    scan = truehd.scan(stream)
    assert scan.kind == fixture["codec"]
    assert scan.units == fixture["access_units"]
    assert scan.samples == fixture["pcm_samples"]
    assert scan.unit_bytes == fixture["stream_bytes"] == len(stream)
    assert scan.skipped_bytes == 0
    assert scan.duration_seconds == pytest.approx(fixture["pcm_samples"] / fixture["sample_rate"])
    assert scan.restarts[0].unit == 0 and scan.restarts[0].offset == 0
    assert scan.samples + scan.padding_samples == scan.units * scan.samples_per_unit


def test_a_decode_from_the_restart_for_a_sample_gives_that_sample(fixture: dict) -> None:
    stream = stream_of(fixture)
    scan = truehd.scan(stream, restart_spacing=1)
    whole = truehd.decode(stream).pcm
    for sample in (0, 1, scan.samples // 3, scan.samples // 2 + 7, scan.samples - 1):
        restart = scan.restart_for_sample(sample)
        assert restart is not None
        first = scan.unit_start_sample(restart.unit)
        assert first <= sample
        joined = truehd.decode(stream[restart.offset :]).pcm
        assert np.array_equal(joined[sample - first], whole[sample])


def test_the_scan_places_time_and_samples() -> None:
    fixture = next(f for f in MANIFEST if f["name"] == "truehd_st48_s24")
    scan = truehd.scan(stream_of(fixture), restart_spacing=64)
    assert [r.unit for r in scan.restarts] == [0, 64, 128, 192, 256]
    assert scan.samples_per_unit == 40
    assert scan.unit_at_sample(39) == 0
    assert scan.unit_at_sample(40) == 1
    assert scan.unit_at_sample(scan.samples) is None
    assert scan.restart_for_sample(scan.samples) is None
    assert scan.restart_for_sample(64 * 40).unit == 64
    assert scan.sample_at_seconds(0.125) == 6000
    assert scan.sample_at_seconds(-2.0) == 0
    # A spacing of 0 keeps every unit with a major sync, as 1 does.
    assert len(truehd.scan(stream_of(fixture), restart_spacing=0).restarts) == 19


def test_units_one_at_a_time_give_the_whole_decode(fixture: dict) -> None:
    stream = stream_of(fixture)
    units, skipped = truehd.access_units(stream)
    assert skipped == 0
    assert len(units) == fixture["access_units"]
    assert b"".join(units) == stream

    decoder = truehd.Decoder()
    frames = []
    for unit in units:
        decoded = decoder.decode(unit)
        assert decoded is not None  # every fixture starts at a major sync
        assert decoded.pcm.shape == (decoded.samples, decoded.channels)
        frames.append(decoded.pcm)
    assert np.array_equal(np.concatenate(frames), truehd.decode(stream).pcm)
    assert decoder.units == len(units) == decoder.units_decoded
    assert decoder.check_failures == 0


def test_a_decoder_that_joins_late_waits_for_a_restart_and_a_lost_unit_makes_it_wait() -> None:
    fixture = next(f for f in MANIFEST if f["name"] == "truehd_st48_s24")
    units, _ = truehd.access_units(stream_of(fixture))
    scan = truehd.scan(stream_of(fixture), restart_spacing=1)
    restart_units = [r.unit for r in scan.restarts]
    assert restart_units[:3] == [0, 16, 32]

    decoder = truehd.Decoder()
    # Joined at unit 5, between restarts: nothing to give until the major sync at 16.
    assert all(decoder.decode(units[n]) is None for n in range(5, 16))
    assert decoder.decode(units[16]) is not None
    assert decoder.decode(units[17]) is not None

    decoder.lost_data()
    assert decoder.decode(units[18]) is None
    assert decoder.decode(units[32]) is not None
    decoder.reset()
    assert decoder.decode(units[33]) is None


def test_presentation_picks_the_substreams_read() -> None:
    fixture = next(f for f in MANIFEST if f["name"] == "truehd_m51_s24")
    stream = stream_of(fixture)
    best = truehd.decode(stream, presentation=truehd.Presentation.kBest)
    assert best.channels == fixture["channels"]
    assert len(best.speakers) in (0, best.channels)
    two = truehd.decode(stream, presentation=truehd.Presentation.k2ch)
    assert two.channels == 2
    assert two.pcm.shape[0] == best.pcm.shape[0]


def test_bytes_ahead_of_the_stream_are_counted_not_decoded() -> None:
    fixture = next(f for f in MANIFEST if f["name"] == "truehd_st48_s24")
    stream = stream_of(fixture)
    clean = truehd.decode(stream)
    shifted = truehd.decode(b"\x55" * 37 + stream)
    assert shifted.leading_bytes == 37 and shifted.skipped_bytes == 37
    assert np.array_equal(shifted.pcm, clean.pcm)
    assert truehd.scan(b"\x55" * 37 + stream).restarts[0].offset == 37
    assert truehd.probe(b"\x55" * 37 + stream).first_unit_offset == 37


def test_what_is_not_a_stream_raises_truehd_error() -> None:
    junk = b"\x5a" * 4096
    for call in (truehd.probe, truehd.scan, truehd.decode, truehd.access_units):
        with pytest.raises(truehd.TruehdError) as raised:
            call(junk)
        assert raised.value.kind == truehd.ErrorKind.kBadSync
        assert isinstance(raised.value, ValueError)
        assert raised.type is ac3.TruehdError
    with pytest.raises(truehd.TruehdError):
        truehd.Decoder().decode(junk[:64])


def test_a_corrupt_unit_stops_a_strict_decode_and_is_counted_by_a_lenient_one() -> None:
    fixture = next(f for f in MANIFEST if f["name"] == "truehd_st48_s24")
    units, _ = truehd.access_units(stream_of(fixture))
    damaged = bytearray(units[3])
    damaged[0] ^= 0xF0  # the check nibble of the unit's header (TH spec 3.2)
    strict = truehd.Decoder()
    for unit in units[:3]:
        assert strict.decode(unit) is not None
    with pytest.raises(truehd.TruehdError) as raised:
        strict.decode(bytes(damaged))
    assert raised.value.kind == truehd.ErrorKind.kBadCheckNibble
    assert strict.decode(units[4]) is None  # waiting for the next restart header

    lenient = truehd.Decoder(lenient=True)
    for unit in units[:3]:
        lenient.decode(unit)
    assert lenient.decode(bytes(damaged)) is not None
    assert lenient.check_failures >= 1


def test_the_buffer_protocol_is_accepted() -> None:
    fixture = MANIFEST[0]
    stream = stream_of(fixture)
    reference = truehd.decode(stream).pcm
    assert np.array_equal(truehd.decode(bytearray(stream)).pcm, reference)
    assert np.array_equal(truehd.decode(memoryview(stream)).pcm, reference)
    assert np.array_equal(truehd.decode(np.frombuffer(stream, dtype=np.uint8)).pcm, reference)


# --- the same samples as `forge decode` -------------------------------------------------------


def _forge() -> str | None:
    named = os.environ.get("ICLFORGE_FORGE")
    if named:
        return named if Path(named).is_file() else None
    return shutil.which("forge")


def _wav_samples(path: Path) -> tuple[int, int, np.ndarray]:
    """(sample_rate, bits, signed integers shaped (frames, channels)) of a PCM WAV file."""
    data = path.read_bytes()
    assert data[:4] == b"RIFF" and data[8:12] == b"WAVE"
    position, fmt, pcm = 12, None, None
    while position + 8 <= len(data):
        tag, size = data[position : position + 4], struct.unpack_from("<I", data, position + 4)[0]
        body = data[position + 8 : position + 8 + size]
        if tag == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", body)
        elif tag == b"data":
            pcm = body
        position += 8 + size + (size & 1)
    assert fmt is not None and pcm is not None
    _, channels, rate, _, _, bits = fmt
    width = bits // 8
    raw = np.frombuffer(pcm, dtype=np.uint8)[: len(pcm) // width * width].reshape(-1, width)
    padded = np.zeros((raw.shape[0], 4), dtype=np.uint8)
    padded[:, :width] = raw
    values = padded.view("<u4")[:, 0].astype(np.int64)
    values = np.where(values >= 1 << (bits - 1), values - (1 << bits), values)
    return rate, bits, values.reshape(-1, channels).astype(np.int32)


@pytest.mark.skipif(_forge() is None, reason="set ICLFORGE_FORGE to a forge executable to run")
@pytest.mark.parametrize(
    "name", ["truehd_st48_s24", "truehd_m51_s24", "truehd_st48_s16", "mlp_st48_s24"]
)
def test_decode_equals_forge_decode(name: str, tmp_path: Path) -> None:
    fixture = next(f for f in MANIFEST if f["name"] == name)
    out = tmp_path / "forge.wav"
    run = subprocess.run(
        [_forge(), "decode", str(FIXTURES / fixture["file"]), str(out)],
        capture_output=True,
        text=True,
        check=False,
    )
    assert run.returncode == 0, run.stderr
    rate, bits, forge_pcm = _wav_samples(out)
    ours = truehd.decode(stream_of(fixture))
    assert rate == ours.sample_rate
    # The WAV holds the stream's own width; ours is 24 bits with a narrower stream's values scaled.
    assert forge_pcm.shape == ours.pcm.shape
    assert np.array_equal(forge_pcm.astype(np.int64) << (24 - bits), ours.pcm.astype(np.int64))


def encode(config, pcm: np.ndarray, piece: int = 1000) -> tuple[bytes, "truehd.EncoderStats"]:
    encoder = truehd.Encoder.create(config)
    units = []
    for at in range(0, len(pcm), piece):
        units += encoder.encode(pcm[at : at + piece])
    units += encoder.flush()
    assert units[0].has_major_sync
    assert sum(u.samples - u.padding_samples for u in units) == len(pcm)
    return b"".join(u.data for u in units), encoder.stats


def test_a_fixture_encoded_again_gives_its_pcm(fixture: dict) -> None:
    pcm = truehd.decode(stream_of(fixture)).pcm
    config = truehd.EncoderConfig(
        sample_rate=fixture["sample_rate"], channels=fixture["channels"], verify=True
    )
    stream, stats = encode(config, pcm)
    again = truehd.decode(stream)
    assert again.sample_rate == fixture["sample_rate"]
    np.testing.assert_array_equal(again.pcm, pcm)
    assert stats.input_samples == len(pcm)
    assert stats.bytes == len(stream)
    assert stats.verified_units == stats.access_units == again.units


def surround_pcm(channels: int, bits: int, samples: int = 9000) -> np.ndarray:
    rng = np.random.default_rng(channels * bits)
    t = np.arange(samples)[:, None] * (np.arange(channels) + 3) * 0.01
    tones = np.sin(t) * (1 << (bits - 3))
    return (tones + rng.integers(-9, 9, (samples, channels))).astype(np.int32)


@pytest.mark.parametrize(
    ("channels", "bits", "rate"), [(1, 16, 44100), (6, 20, 96000), (8, 24, 48000)]
)
def test_the_encoder_is_lossless_at_each_width(channels: int, bits: int, rate: int) -> None:
    pcm = surround_pcm(channels, bits)
    stream, _ = encode(truehd.EncoderConfig(sample_rate=rate, channels=channels, bits=bits), pcm)
    # The decoder gives 24-bit values, a narrower source in the high bits.
    np.testing.assert_array_equal(truehd.decode(stream).pcm, pcm << (24 - bits))


def test_the_standard_downmix_makes_the_lower_presentations() -> None:
    pcm = surround_pcm(6, 24) // 4
    pcm[:, 2] = 0  # the centre, whose gain into L and R is then the only difference below
    plain, _ = encode(truehd.EncoderConfig(channels=6), pcm)
    gains = truehd.DownmixGains(surround=0.0)
    config = truehd.EncoderConfig(
        channels=6, downmix=truehd.DownmixMode.kStandard, downmix_gains=gains, stereo_mode=1
    )
    assert config.downmix_gains.surround == 0.0
    folded, _ = encode(truehd.EncoderConfig(channels=6, downmix=truehd.DownmixMode.kStandard), pcm)
    for stream in (plain, folded, encode(config, pcm)[0]):
        np.testing.assert_array_equal(truehd.decode(stream).pcm, pcm)
    stereo = truehd.decode(folded, presentation=truehd.Presentation.k2ch).pcm
    assert stereo.shape == (len(pcm), 2)
    assert not np.array_equal(stereo, pcm[:, :2])  # the surrounds are folded in
    np.testing.assert_array_equal(
        truehd.decode(plain, presentation=truehd.Presentation.k2ch).pcm, pcm[:, :2]
    )


def test_the_encoder_says_what_it_refuses() -> None:
    assert truehd.Encoder.refusal_reason(truehd.EncoderConfig()) == ""
    bad = truehd.EncoderConfig(sample_rate=32000)
    assert truehd.Encoder.refusal_reason(bad) != ""
    with pytest.raises(ac3.TruehdEncodeError) as excinfo:
        truehd.Encoder.create(bad)
    assert excinfo.value.kind == truehd.EncodeErrorKind.kInvalidConfig
    assert isinstance(excinfo.value, ac3.TruehdError)

    encoder = truehd.Encoder.create(truehd.EncoderConfig(bits=16))
    assert encoder.samples_per_access_unit == 40
    assert encoder.substreams == 1
    with pytest.raises(ac3.TruehdEncodeError) as excinfo:
        encoder.encode(np.full((40, 2), 40000, dtype=np.int32))  # past 16 bits
    assert excinfo.value.kind == truehd.EncodeErrorKind.kBadInput
    # Nothing is converted that could lose a bit, and the shape is the encoder's.
    for wrong in (np.zeros((40, 2), dtype=np.float32), np.zeros((40, 2), dtype=np.int64)):
        with pytest.raises(TypeError):
            encoder.encode(wrong)
    for shape in ((2, 40), (80,)):
        with pytest.raises(ValueError):
            encoder.encode(np.zeros(shape, dtype=np.int32))
    # The encoder is as it was: int16 PCM goes in and comes back.
    pcm = surround_pcm(2, 16).astype(np.int16)
    units = encoder.encode(pcm) + encoder.flush()
    decoded = truehd.decode(b"".join(u.data for u in units)).pcm
    np.testing.assert_array_equal(decoded, pcm.astype(np.int32) << 8)


def test_a_stream_the_rate_cannot_hold_is_refused_or_counted() -> None:
    rng = np.random.default_rng(1)
    noise = rng.integers(-(1 << 23), 1 << 23, (20000, 8), dtype=np.int32)
    config = truehd.EncoderConfig(channels=8, peak_data_rate_bps=2_000_000)
    encoder = truehd.Encoder.create(config)
    with pytest.raises(ac3.TruehdEncodeError) as excinfo:
        encoder.encode(noise)
        encoder.flush()
    assert excinfo.value.kind == truehd.EncodeErrorKind.kRateExceeded
    config.allow_rate_violations = True
    stream, stats = encode(config, noise)
    assert stats.rate_violations > 0
    np.testing.assert_array_equal(truehd.decode(stream).pcm, noise)


def test_the_default_channel_assignment_names_the_speakers() -> None:
    assert truehd.default_channel_assignment(9) == 0
    assignment = truehd.default_channel_assignment(6)
    pcm = surround_pcm(6, 24)
    stream, _ = encode(truehd.EncoderConfig(channels=6, channel_assignment=assignment), pcm)
    assert len(truehd.decode(stream).speakers) == 6


# --- MLP and the rate -----------------------------------------------------------


@pytest.mark.parametrize(("channels", "bits"), [(2, 16), (6, 24)])
def test_the_encoder_writes_mlp(channels: int, bits: int) -> None:
    pcm = surround_pcm(channels, bits)
    config = truehd.EncoderConfig(kind="mlp", channels=channels, bits=bits)
    assert config.kind == "mlp"
    stream, _ = encode(config, pcm)
    info = truehd.probe(stream)
    assert info.kind == "mlp"
    assert info.channel_meaning is None
    decoded = truehd.decode(stream).pcm
    # MLP has no end-of-stream marker, so the zeros that fill the last unit stay.
    np.testing.assert_array_equal(decoded[: len(pcm)], pcm << (24 - bits))
    assert not decoded[len(pcm) :].any()


def test_the_kind_is_one_of_two_names() -> None:
    assert truehd.EncoderConfig().kind == "truehd"
    with pytest.raises(ValueError, match="'flac'"):
        truehd.EncoderConfig(kind="flac")
    eight = truehd.EncoderConfig(kind="mlp", channels=8)
    assert truehd.Encoder.refusal_reason(eight) != ""


def test_rate_and_major_sync_settings() -> None:
    pcm = surround_pcm(2, 16, 48000)
    config = truehd.EncoderConfig(
        bits=16,
        restart_interval_units=8,
        major_sync_interval_units=64,
        target_bitrate_bps=4_000_000,
    )
    assert config.target_bitrate_bps == 4_000_000
    stream, stats = encode(config, pcm)
    np.testing.assert_array_equal(truehd.decode(stream).pcm, pcm << 8)
    assert stats.min_headroom_us >= 0
    assert truehd.scan(stream, restart_spacing=0).major_syncs < stats.restart_intervals
    config.target_bitrate_bps = 1_000_000
    noise = np.random.default_rng(5).integers(-32768, 32768, (48000, 2)).astype(np.int32)
    with pytest.raises(ac3.TruehdEncodeError) as error:
        encode(config, noise)
    assert error.value.kind == truehd.EncodeErrorKind.kRateExceeded


# --- the channel meaning ----------------------------------------------------------


def test_the_encoder_writes_the_channel_meaning() -> None:
    meaning = truehd.ChannelMeaningEdit(twoch_dialogue_norm=27, drc_start_up_gain=-3)
    stream, _ = encode(truehd.EncoderConfig(channel_meaning=meaning), surround_pcm(2, 24))
    read = truehd.probe(stream).channel_meaning
    assert (read.twoch_dialogue_norm, read.drc_start_up_gain) == (27, -3)

    wide = truehd.EncoderConfig(channel_meaning=truehd.ChannelMeaningEdit(twoch_dialogue_norm=300))
    assert truehd.Encoder.refusal_reason(wide) != ""
    with pytest.raises(ac3.TruehdEncodeError) as error:
        truehd.Encoder.create(wide)
    assert error.value.kind == truehd.EncodeErrorKind.kInvalidConfig


def test_an_edit_changes_the_metadata_and_not_the_audio() -> None:
    stream = (FIXTURES / "truehd_m51_s24.thd").read_bytes()
    edit = truehd.ChannelMeaningEdit(sixch_dialogue_norm=24, sixch_control_enabled=True)
    edited, summary = truehd.edit_channel_meaning(stream, edit)
    assert len(edited) == len(stream)
    assert summary.changed == summary.major_syncs > 0
    assert summary.after.sixch_dialogue_norm == 24
    assert summary.before.sixch_dialogue_norm != 24
    assert truehd.probe(edited).channel_meaning.sixch_control_enabled is True
    np.testing.assert_array_equal(truehd.decode(edited).pcm, truehd.decode(stream).pcm)


def test_an_edit_refuses_a_wide_value_and_mlp() -> None:
    stream = (FIXTURES / "truehd_m51_s24.thd").read_bytes()
    with pytest.raises(ac3.TruehdError):
        truehd.edit_channel_meaning(stream, truehd.ChannelMeaningEdit(sixch_mix_level=64))
    mlp = (FIXTURES / "mlp_m51_s24.mlp").read_bytes()
    with pytest.raises(ac3.TruehdError):
        truehd.edit_channel_meaning(mlp, truehd.ChannelMeaningEdit(sixch_mix_level=1))


# --- Atmos ------------------------------------------------------------------------


@pytest.mark.parametrize("rate", [48000, 96000])
def test_atmos_objects_come_back_with_their_audio_and_positions(rate: int) -> None:
    atmos = truehd.AtmosConfig(channels=4, lfe=True, dialogue_norm=27)
    config = truehd.EncoderConfig(sample_rate=rate, channels=8, atmos=atmos)
    encoder = truehd.Encoder.create(config)
    assert encoder.input_channels == 12
    assert encoder.dynamic_objects == 3
    assert encoder.substreams == 4

    def place(x: float) -> None:
        encoder.place_objects(
            [ac3.ObjectPlacement(position=ac3.Position(x=x, y=0.5, z=0.0), gain=g)
             for g in (1.0, 0.5, 1.0)]
        )

    pcm = surround_pcm(12, 24, 24000)
    place(0.0)
    units = encoder.encode(pcm[:12000])
    place(1.0)
    units += encoder.encode(pcm[12000:]) + encoder.flush()
    stream = b"".join(unit.data for unit in units)

    bed = truehd.decode(stream)
    np.testing.assert_array_equal(bed.pcm, pcm[:, :8])
    everything = truehd.decode(stream, presentation=truehd.Presentation.kAll)
    np.testing.assert_array_equal(everything.pcm, pcm[:, 8:])

    metadata = everything.object_metadata
    assert metadata.bed_channels == 1
    assert metadata.bed_labels == ["LFE"]
    assert metadata.dynamic_objects == 3
    samples = [update.sample for update in metadata.updates]
    assert samples == sorted(set(samples))
    before = [u for u in metadata.updates if u.sample < 12000]
    after = [u for u in metadata.updates if u.sample >= 12000]
    assert before
    assert after
    assert {round(u.objects[0].position.x, 2) for u in before} == {0.0}
    assert {round(u.objects[0].position.x, 2) for u in after} == {1.0}
    assert after[-1].objects[1].gain_db == pytest.approx(-6.0, abs=0.6)

    first = truehd.Decoder(presentation=truehd.Presentation.kAll).decode(units[0].data)
    assert first.object_metadata.dynamic_objects == 3
    assert len(first.extra_data) > 0
    assert truehd.probe(stream).has_object_substream


def test_atmos_presentations_can_be_mixes_of_the_objects() -> None:
    atmos = truehd.AtmosConfig(channels=12, layout=truehd.ObjectLayout.kBedMatrices)
    encoder = truehd.Encoder.create(truehd.EncoderConfig(channels=8, atmos=atmos, verify=True))
    assert encoder.input_channels == 12
    pcm = surround_pcm(12, 24) // 8
    units = encoder.encode(pcm) + encoder.flush()
    stream = b"".join(unit.data for unit in units)
    decoded = truehd.decode(stream, presentation=truehd.Presentation.kAll).pcm
    np.testing.assert_array_equal(decoded, pcm)
    assert encoder.stats.verified_units == len(units)
    assert encoder.stats.shaped_intervals == 0


def test_atmos_placements_and_settings_are_checked() -> None:
    plain = truehd.Encoder.create(truehd.EncoderConfig())
    assert plain.dynamic_objects == 0
    with pytest.raises(ValueError, match="no object metadata"):
        plain.place_objects([])

    silent = truehd.AtmosConfig(channels=2, emit_object_metadata=False)
    without = truehd.Encoder.create(truehd.EncoderConfig(channels=8, atmos=silent))
    assert without.input_channels == 10
    assert without.dynamic_objects == 0

    encoder = truehd.Encoder.create(
        truehd.EncoderConfig(channels=8, atmos=truehd.AtmosConfig(channels=3))
    )
    with pytest.raises(ValueError, match="expected 2 placements"):
        encoder.place_objects([ac3.ObjectPlacement()])
    with pytest.raises(ValueError, match="lfe_send"):
        encoder.place_objects([ac3.ObjectPlacement(lfe_send=1.0)] * 2)
    with pytest.raises(ValueError, match="shape"):
        encoder.encode(np.zeros((40, 8), dtype=np.int32))

    for bad in (
        truehd.AtmosConfig(channels=17),
        truehd.AtmosConfig(channels=1),
        truehd.AtmosConfig(dialogue_norm=32),
        truehd.AtmosConfig(mix_level=-1),
    ):
        config = truehd.EncoderConfig(channels=8, atmos=bad)
        assert truehd.Encoder.refusal_reason(config) != ""
        with pytest.raises(ac3.TruehdEncodeError):
            truehd.Encoder.create(config)
