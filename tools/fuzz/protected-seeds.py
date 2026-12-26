#!/usr/bin/env python3
"""Protected seeds for the container harnesses, which read them with the keys in
libs/containers/fuzz/protected_keys.hpp.

  protected-seeds.py OUT_DIR --forge PATH

OUT_DIR gets one directory for each harness:

  fuzz_mp4_demux     TrueHD and MLP ('mlpa'), E-AC-3 and AC-4 in the layouts a packager writes that
                     the committed seeds do not already cover, made by
                     tools/generators/cenc_make_protected.py from a short clear MP4 (the same ones
                     tools/generators/gen_cenc_reader_fixtures.py makes for E-AC-3 and AC-4, and a
                     cut of a TrueHD fixture for 'mlpa')
  fuzz_mpegts_demux  AC-3 scrambled with DVB-CISSA in the transport packets (ETSI TS 103 127), and
                     the HLS SAMPLE-AES files of testdata/protected
  fuzz_matroska_demux, fuzz_iamf_parse
                     the encrypted WebM and the protected IAMF files of testdata/protected

The keys are fixed test values, which unlock nothing but these files. The MP4s carry the boxes of
Common Encryption: `sinf` with `frma`, `schm` and `schi`/`tenc`, `senc`, `saiz`, `saio`, `pssh` in
`moov`, and for the leader and rotate variants a `sgpd`/`sbgp` pair with `seig` entries. The schemes
and variants are the generator's: `cenc` and `cens` (AES-CTR), `cbc1` and `cbcs` (AES-CBC); a clear
lead-in entry in either order of `stsd`, a clear first fragment marked by a `seig` group, and a
second key rotated in by a `seig` group.
"""

import argparse
import importlib.util
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "testdata" / "truehd"
GENERATORS = ROOT / "tools" / "generators"
PROTECTED = ROOT / "testdata" / "protected"
SAMPLES = 6
MLPA_UNITS = 8

# (file name, codec, arguments after the scheme's position: scheme first)
SEEDS = (
    ("protected-mlpa-cenc.mp4", "mlpa", ("cenc",)),
    ("protected-mlpa-cbcs.mp4", "mlpa", ("cbcs",)),
    ("protected-mlpa-cbc1-leader-seig.mp4", "mlpa", ("cbc1", "--variant", "leader_seig")),
    ("protected-mlpa-cens-rotate.mp4", "mlpa", ("cens", "--variant", "rotate")),
    ("protected-ec3-cenc-leader-seig.mp4", "eac3", ("cenc", "--variant", "leader_seig")),
    ("protected-ec3-cens-rotate.mp4", "eac3", ("cens", "--variant", "rotate")),
    ("protected-ec3-cbc1-iv16.mp4", "eac3", ("cbc1", "--variant", "core")),
    (
        "protected-ec3-cenc-leader-entry-reversed.mp4",
        "eac3",
        ("cenc", "--variant", "leader_entry_rev"),
    ),
    ("protected-ac4-cenc-leader-seig.mp4", "ac4", ("cenc", "--variant", "leader_seig")),
    ("protected-ac4-cbcs-rotate.mp4", "ac4", ("cbcs", "--variant", "rotate")),
    ("protected-ac4-cens-iv16.mp4", "ac4", ("cens", "--iv-size", "16")),
)

# harness: (the file in testdata/protected, the name of the seed). libs/containers/tests/iamf reads
# the IAMF seeds too, and does not decode those that start with coded-.
COPIES = {
    "fuzz_mpegts_demux": (
        ("shaka-sample-aes-ac3.ts", "shaka-sample-aes-ac3.ts"),
        ("shaka-sample-aes-eac3.ts", "shaka-sample-aes-eac3.ts"),
    ),
    "fuzz_matroska_demux": (("shaka-opus.webm", "shaka-opus.webm"),),
    "fuzz_iamf_parse": (
        ("gpac-iamf-cenc.mp4", "coded-opus-gpac-cenc.mp4"),
        ("iamf-cbc1.mp4", "coded-opus-cbc1.mp4"),
        ("iamf-cbcs.mp4", "coded-opus-cbcs.mp4"),
    ),
}
CISSA_KEY = bytes.fromhex("00112233445566778899aabbccddeeff")
CISSA_IV = b"DVBTMCPTAESCISSA"


def load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def clear_mlpa_mp4(forge, work, seeds):
    """A clear MP4 of MLPA_UNITS access units of a 5.1 TrueHD fixture."""
    data = (FIXTURES / "truehd_m51_s16.thd").read_bytes()
    units = seeds.access_units(data)[:MLPA_UNITS]
    stream = work / "stream.thd"
    stream.write_bytes(data[: units[-1][0] + units[-1][1]])
    mp4 = work / "clear-mlpa.mp4"
    subprocess.run([forge, "mp4", stream, mp4], check=True, capture_output=True)
    return mp4


def cissa_ts(forge, work, protect):
    """testdata's AC-3 in a transport stream, scrambled with the even control word (TS 103 127
    section 6.3: AES-128-CBC over the whole blocks of a packet's payload, and the rest clear)."""
    clear = work / "clear.ts"
    subprocess.run(
        [forge, "ts", PROTECTED / "clear-ac3.ac3", clear], check=True, capture_output=True
    )
    data = bytearray(clear.read_bytes())
    audio = None
    for at in range(0, len(data), 188):
        packet = data[at : at + 188]
        pid = (packet[1] & 0x1F) << 8 | packet[2]
        payload = 5 + packet[4] if packet[3] & 0x20 else 4
        if packet[1] & 0x40 and packet[payload : payload + 4] == b"\x00\x00\x01\xbd":
            audio = pid
        if pid == audio:
            data[at + 3] |= 0x80
            data[at + payload : at + 188] = protect.crypt_sample(
                "cbc1", CISSA_KEY, bytes(packet[payload:]), CISSA_IV
            )
    return bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("out", type=pathlib.Path)
    parser.add_argument("--forge", required=True)
    args = parser.parse_args()
    fixtures = load(GENERATORS / "gen_cenc_reader_fixtures.py", "gen_cenc_reader_fixtures")
    seeds = load(pathlib.Path(__file__).with_name("truehd-seeds.py"), "truehd_seeds")
    protect = load(GENERATORS / "cenc_make_protected.py", "cenc_make_protected")
    mp4s = args.out / "fuzz_mp4_demux"
    mp4s.mkdir(parents=True, exist_ok=True)
    for harness, names in COPIES.items():
        (args.out / harness).mkdir(exist_ok=True)
        for name, seed in names:
            shutil.copyfile(PROTECTED / name, args.out / harness / seed)
    with tempfile.TemporaryDirectory() as scratch:
        work = pathlib.Path(scratch)
        clear = {
            "eac3": fixtures.clear_eac3_mp4(pathlib.Path(args.forge), work),
            "ac4": fixtures.clear_ac4_mp4(pathlib.Path(args.forge), work),
            "mlpa": clear_mlpa_mp4(args.forge, work, seeds),
        }
        for name, codec, arguments in SEEDS:
            command = [
                sys.executable,
                str(GENERATORS / "cenc_make_protected.py"),
                str(clear[codec]),
                str(mp4s / name),
                arguments[0],
                *arguments[1:],
                "--fragment",
                "2",
                "--max-samples",
                str(SAMPLES),
            ]
            subprocess.run(command, check=True, capture_output=True)
        scrambled = cissa_ts(args.forge, work, protect)
        (args.out / "fuzz_mpegts_demux" / "cissa-ac3.ts").write_bytes(scrambled)
    print(f"{sum(1 for path in args.out.glob('*/*'))} files in {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
