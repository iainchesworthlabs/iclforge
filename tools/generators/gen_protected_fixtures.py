#!/usr/bin/env python3
"""Writes testdata/protected: small files that other programs encrypted, for the tests.

The readers decrypt with the operator's keys (iclforge/base/crypto/decryption_keys.hpp). A test that
encrypts with the same code that decrypts would agree with itself, so these files come from other
implementations of the standards:

  Shaka Packager 3   shaka-<scheme>.mp4        E-AC-3 in fragmented MP4, `cenc`, `cbc1`, `cens` and
                                               `cbcs`, with a clear lead in a sample entry of its
                                               own
                     shaka-cbcs-rotate.mp4     two keys, named by a `seig` group in each fragment
                     shaka-opus.webm           WebM, whole frames, with a clear lead
                     shaka-sample-aes-<c>.ts   HLS SAMPLE-AES: AC-3, 7.1 E-AC-3, which has a
                                               dependent substream in each access unit, and E-AC-3
                                               with two programmes
  GPAC (MP4Box)      gpac-cenc.mp4             a file that is not fragmented, `senc` in the `trak`
                     gpac-iamf-cenc.mp4        the same for IAMF (Opus)
  this project       subsample-<scheme>.mp4    cenc_make_protected.py, with more than one clear and
                                               protected range in each sample.
                                               libs/containers/ERRATA.md has the programs that
                                               read each of them.
                     iamf-<scheme>.mp4         IAMF (Opus) in fragments; two keys in the `cbc1` file

clear-*.{ec3,ac3} and clear-opus.webm are the streams before encryption. clear-ac4.bin is the same
for the AC-4 files of gen_cenc_reader_fixtures.py: their samples end to end, without sync frames.
The IAMF files are made from the fuzz seed coded-opus-stereo.mp4.

The audio is tones that `forge` makes. The keys are the fixed test values below, and they unlock
nothing but these files.

    python3 tools/generators/gen_protected_fixtures.py --forge build/bin/forge --packager PATH

--packager is Shaka Packager's program (`packager`; PyPI's shaka-streamer-binaries has it). MP4Box
and FFmpeg come from PATH. Needs the `cryptography` package, for cenc_make_protected.py. Shaka
Packager and GPAC write the time and their version in a file, so a second run does not give the same
bytes. Before it writes a file of AC-3 or E-AC-3, the script reads it with `forge demux` and
compares the result with the clear stream (--no-verify turns that off).
"""

import argparse
import importlib.util
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "testdata" / "protected"
TWO_PROGRAMMES = ROOT / "apps" / "forge" / "gui" / "tests" / "fixtures" / "two-programmes.ec3"
IAMF_SEEDS = ROOT / "libs" / "containers" / "fuzz" / "seeds" / "fuzz_iamf_parse"
MAKE_PROTECTED = Path(__file__).resolve().with_name("cenc_make_protected.py")

KID = "a1b2c3d4e5f60718293a4b5c6d7e8f90"
KEY = "00112233445566778899aabbccddeeff"
IV = "0102030405060708090a0b0c0d0e0f10"
SCHEMES = ("cenc", "cbc1", "cens", "cbcs")
# Three ranges: a clear part and a protected part that do not end on a block, a clear part with no
# protected bytes after it, and the rest.
SUBSAMPLES = "10:37,3:0,5:0"
SUBSAMPLE_FILES = (
    ("cenc", ()),
    ("cbc1", ()),
    ("cens", ("--pattern", "1:9")),
    ("cbcs", ("--pattern", "1:9")),
)


def run(*args: str | Path, cwd: Path | None = None) -> None:
    result = subprocess.run(
        [str(a) for a in args], capture_output=True, text=True, check=False, cwd=cwd
    )
    if result.returncode != 0:
        sys.exit(f"{' '.join(str(a) for a in args)} failed:\n{result.stdout}{result.stderr}")


def load(path: Path):
    spec = importlib.util.spec_from_file_location(path.stem, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[path.stem] = module
    spec.loader.exec_module(module)
    return module


def rotated(value: str, count: int) -> str:
    """The key ID or key of crypto period `count`, as Shaka Packager makes it from a raw key."""
    return value[2 * count :] + value[: 2 * count]


class Maker:
    def __init__(self, args: argparse.Namespace, work: Path) -> None:
        self.forge = args.forge.resolve()
        self.packager = args.packager.resolve()
        self.verify = not args.no_verify
        self.work = work
        self.keys = work / "keys.txt"
        self.keys.write_text(
            f"{KID}:{KEY}\n{rotated(KID, 1)}:{rotated(KEY, 1)}\nsample-aes:{KEY}:{IV}\n"
        )

    def tone(self, name: str, command: str, kbps: int, layout: str, keep: int) -> Path:
        """The first `keep` bytes of a tone that forge encodes."""
        path = self.work / name
        run(self.forge, command, path, "2", str(kbps), "440", "50", layout, "quiet")
        path.write_bytes(path.read_bytes()[:keep])
        shutil.copy(path, OUT / name)
        run(self.forge, "mp4", path, path.with_suffix(".mp4"), "quiet")
        return path

    def shaka(self, stream: str, *options: str) -> None:
        run(
            self.packager,
            stream,
            "--enable_raw_key_encryption",
            "--keys",
            f"label=:key_id={KID}:key={KEY}",
            *options,
            cwd=self.work,
        )

    def gpac(self, clear: Path, made: Path) -> None:
        recipe = self.work / "crypt.xml"
        recipe.write_text(
            '<?xml version="1.0"?><GPACDRM type="CENC AES-CTR"><CrypTrack trackID="1" '
            'IsEncrypted="1" IV_size="8" first_IV="0x0a610676cb88f302">'
            f'<key KID="0x{KID}" value="0x{KEY}"/></CrypTrack></GPACDRM>'
        )
        run("MP4Box", "-crypt", recipe, clear, "-out", made)

    def keep(self, made: Path, clear: Path, name: str) -> None:
        """Checks `made` against the clear stream and copies it to testdata."""
        if self.verify and clear.suffix != ".webm":
            out = self.work / ("read" + clear.suffix)
            run(self.forge, "demux", made, out, f"decryption-keys={self.keys}", "quiet")
            if out.read_bytes() != clear.read_bytes():
                sys.exit(f"{name}: what forge reads is not the clear stream")
        shutil.copy(made, OUT / name)
        print(f"wrote {name}, {made.stat().st_size} bytes")


def make_mp4(m: Maker) -> None:
    clear = m.tone("clear-eac3.ec3", "eac3-sine", 96, "stereo", 6 * 384)
    fragments = ("--fragment_duration", "0.064", "--segment_duration", "0.064")
    for scheme in SCHEMES:
        made = m.work / f"shaka-{scheme}.mp4"
        m.shaka(
            f"in={clear.with_suffix('.mp4')},stream=audio,output={made}",
            "--protection_scheme",
            scheme,
            "--clear_lead",
            "0.06",
            *fragments,
        )
        m.keep(made, clear, made.name)

    # A crypto period is a whole number of seconds: 40 frames of 32 ms pass into the second one.
    long = m.tone("clear-eac3-mono.ec3", "eac3-sine", 32, "mono", 40 * 128)
    made = m.work / "shaka-cbcs-rotate.mp4"
    m.shaka(
        f"in={long.with_suffix('.mp4')},stream=audio,output={made}",
        "--protection_scheme",
        "cbcs",
        "--clear_lead",
        "0",
        "--crypto_period_duration",
        "1",
        "--fragment_duration",
        "0.5",
        "--segment_duration",
        "0.5",
    )
    m.keep(made, long, made.name)

    made = m.work / "gpac-cenc.mp4"
    m.gpac(clear.with_suffix(".mp4"), made)
    m.keep(made, clear, made.name)

    for scheme, extra in SUBSAMPLE_FILES:
        made = m.work / f"subsample-{scheme}.mp4"
        run(
            sys.executable,
            MAKE_PROTECTED,
            clear.with_suffix(".mp4"),
            made,
            scheme,
            "--fragment",
            "3",
            "--subsamples",
            SUBSAMPLES,
            *extra,
        )
        m.keep(made, clear, made.name)


def make_clear_ac4(m: Maker) -> None:
    fixtures = load(MAKE_PROTECTED.with_name("gen_cenc_reader_fixtures.py"))
    samples = load(MAKE_PROTECTED).read_samples(
        fixtures.clear_ac4_mp4(m.forge, m.work).read_bytes()
    )
    (OUT / "clear-ac4.bin").write_bytes(b"".join(samples[: fixtures.FRAMES]))


def make_iamf(m: Maker) -> None:
    clear = IAMF_SEEDS / "coded-opus-stereo.mp4"
    m.gpac(clear, OUT / "gpac-iamf-cenc.mp4")
    for scheme, extra in (("cbcs", ()), ("cbc1", ("--variant", "rotate"))):
        made = OUT / f"iamf-{scheme}.mp4"
        run(sys.executable, MAKE_PROTECTED, clear, made, scheme, "--fragment", "2", *extra)


def make_ts(m: Maker) -> None:
    # Two access units, each of a 5.1 programme and a mono one.
    programmes = m.work / "clear-eac3-programmes.ec3"
    programmes.write_bytes(TWO_PROGRAMMES.read_bytes()[: 2 * (1792 + 384)])
    shutil.copy(programmes, OUT / programmes.name)
    run(m.forge, "mp4", programmes, programmes.with_suffix(".mp4"), "quiet")
    for codec, clear in (
        ("ac3", m.tone("clear-ac3.ac3", "sine", 96, "stereo", 6 * 384)),
        ("eac3", m.tone("clear-eac3-71.ec3", "eac3-sine", 512, "71", 4 * 3072)),
        ("eac3-programmes", programmes),
    ):
        template = f"{codec}-$Number$.ts"
        m.shaka(
            f"in={clear.with_suffix('.mp4')},stream=audio,segment_template={template}",
            "--protection_scheme",
            "cbcs",
            "--iv",
            IV,
            "--clear_lead",
            "0",
            "--hls_master_playlist_output",
            f"{codec}.m3u8",
        )
        m.keep(m.work / f"{codec}-1.ts", clear, f"shaka-sample-aes-{codec}.ts")


def make_webm(m: Maker) -> None:
    clear = m.work / "clear-opus.webm"
    tone = "sine=frequency=440:duration=0.4:sample_rate=48000"
    options = ("-c:a", "libopus", "-b:a", "24k", "-ac", "1", "-bitexact")
    run("ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", tone, *options, clear)
    shutil.copy(clear, OUT / clear.name)
    made = m.work / "shaka-opus.webm"
    m.shaka(
        f"in={clear},stream=audio,output={made}",
        "--clear_lead",
        "0.1",
        "--segment_duration",
        "0.1",
    )
    m.keep(made, clear, made.name)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.split("\n", maxsplit=1)[0])
    parser.add_argument("--forge", type=Path, required=True)
    parser.add_argument("--packager", type=Path, required=True)
    parser.add_argument("--no-verify", action="store_true")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as scratch:
        maker = Maker(args, Path(scratch))
        make_mp4(maker)
        make_clear_ac4(maker)
        make_iamf(maker)
        make_ts(maker)
        make_webm(maker)


if __name__ == "__main__":
    main()
