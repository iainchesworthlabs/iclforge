#!/usr/bin/env bash
#
# Exercises forge across the layout/tool/metadata matrix it documents in its
# own --help text, so a sanitizer build's "make it fail loudly" only works if
# something actually walks these code paths. ctest's 200+ cases cover a lot of
# encoder/decoder logic in isolation; this script covers the combinations a
# real user's command line would hit - every layout, every Annex E tool
# token, both Atmos container modes, and the metadata options - round-tripped
# through encode -> decode -> levels/loudness/spdif/mkv/mp4, and back out
# again through demux.
#
# Every stream this script produces also gets FFmpeg's independent strict
# decode (CONTRIBUTING.md's "Oracles" list, #2) alongside the in-repo
# decoder's `run decode`, per the verification-gap table in README.md:
#   - The in-repo decoder reads every Annex E tool combination now (standard
#     and enhanced coupling, spectral extension, AHT, transient pre-noise
#     processing, and any combination including 7.1.4 with several at once),
#     so every `run decode` below is a real, asserted round-trip - there is
#     nothing left to tolerate a known refusal against.
#   - FFmpeg still has no oracle at all for 7.1.4 (`714`): its
#     ff_ac3_parse_header rejects a second dependent substream's
#     `substreamid != 0` in every container tried, regardless of which Annex
#     E tools are in play. Those streams skip the FFmpeg check entirely
#     rather than being tolerated - there is nothing to tolerate a decode
#     failure against, and skipping (not tolerating) is what keeps this
#     script from silently claiming FFmpeg coverage it does not have. The
#     in-repo decoder is checked at 7.1.4 same as everywhere else.
#   - Same story, different reason, for enhanced coupling (`ecpl`) and
#     transient pre-noise processing (`tpn`): FFmpeg's own Annex E parser has
#     never read either tool's syntax at all, so there is no "known refusal"
#     to tolerate, just no oracle - see docs/verification.md's own note.
#     Those streams skip the FFmpeg check too; the in-repo decoder round trip
#     still covers them.
#   - Two whole COMMANDS, not just one FFmpeg check each, are conditional:
#     `atmos-adm` (ADM BWF reader) and `atmos-iab` (IAB reader phase 3) only run
#     for real when this build was configured with -DICLFORGE_BUILD_ADM=ON,
#     which neither of this script's two CI callers' presets turn on - see
#     each command's own block below for the detection and the reasoning.
#
# Usage: run_codec_matrix.sh <path-to-forge> [workdir]
# Exits non-zero on the first command that fails (a sanitizer violation exits
# non-zero on its own via -fno-sanitize-recover=all; this also catches a
# plain crash, a refused command that should have succeeded, or an FFmpeg
# decode that should have succeeded but didn't).
#
# ICLFORGE_CROSS_TIER_CHECK=1 switches this script into a different mode: run
# the entire matrix below TWICE from the SAME binary, once with
# ICLFORGE_SIMD_TIER=sse2 and once with =avx2 (see
# libs/base/include/iclforge/base/detail/cpu_features.hpp), then byte-diff the two output
# trees. This is the runtime-dispatch analogue of the -DICLFORGE_SIMD=generic
# cross-build check documented above: that one proves two different binaries
# (SIMD tier baked in at compile time) agree bit-for-bit; this one proves the
# SAME binary agrees with itself across the two runtime code paths
# cpu::has_avx2() switches between. A host that cannot execute AVX2 skips the
# second pass with an explicit message and still exits 0 - degrading to
# exactly today's guarantee, never silently claiming a check that did not
# run.
set -euo pipefail

CLI="${1:?usage: run_codec_matrix.sh <path-to-forge> [workdir]}"
# Resolve to an absolute path before the `cd "$WORKDIR"` below: CI passes a
# path relative to the repo root (e.g. "build/.../bin/forge"), which stops
# resolving the moment the working directory changes.
case "$CLI" in
    /*) ;;
    *) CLI="$PWD/$CLI" ;;
esac

if [[ "${ICLFORGE_CROSS_TIER_CHECK:-0}" = "1" ]]; then
    # This script's own path, resolved the same way FIXTURES below resolves
    # its own - so re-invoking it works regardless of where THIS invocation
    # was launched from.
    self="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
    sse2_dir="$(mktemp -d)"
    avx2_dir="$(mktemp -d)"

    echo "cross-tier: pass 1/2, ICLFORGE_SIMD_TIER=sse2"
    ICLFORGE_SIMD_TIER=sse2 ICLFORGE_CROSS_TIER_CHECK=0 bash "$self" "$CLI" "$sse2_dir"

    # forge does not itself expose cpu::has_avx2() (Phase 2 wires the
    # dispatch mechanism, not yet any real kernel - see the roadmap plan),
    # so there is no CLI invocation whose exit code would tell us whether
    # this host can run AVX2. /proc/cpuinfo is the direct answer instead;
    # both of this script's CI callers only ever run this mode on Linux
    # (grep this repo's workflows for ICLFORGE_CROSS_TIER_CHECK), so this
    # does not need a portable fallback. Anywhere else - including a
    # by-hand run on a platform without /proc/cpuinfo - this degrades to a
    # skip, exactly like genuinely lacking AVX2 hardware would.
    avx2_capable=0
    if [[ -r /proc/cpuinfo ]] && grep -qw avx2 /proc/cpuinfo; then
        avx2_capable=1
    fi

    if [[ "$avx2_capable" != "1" ]]; then
        echo "cross-tier: this host does not report AVX2 in /proc/cpuinfo (or it cannot be read) - skipping the avx2 pass; the sse2 pass above still ran and passed"
        rm -rf "$sse2_dir" "$avx2_dir"
        exit 0
    fi

    echo "cross-tier: pass 2/2, ICLFORGE_SIMD_TIER=avx2"
    ICLFORGE_SIMD_TIER=avx2 ICLFORGE_CROSS_TIER_CHECK=0 bash "$self" "$CLI" "$avx2_dir"

    echo "cross-tier: diffing $sse2_dir against $avx2_dir"
    if diff -rq "$sse2_dir" "$avx2_dir"; then
        echo "cross-tier: byte-identical across sse2/avx2 tiers"
        rm -rf "$sse2_dir" "$avx2_dir"
        exit 0
    fi
    echo "cross-tier: OUTPUT DIVERGED between the sse2 and avx2 tiers - see the diff above" >&2
    exit 1
fi

# The golden fixtures are read from the repo, but every path below is used
# after the `cd "$WORKDIR"` on the next lines. Resolve them now, from this
# script's own location rather than $PWD, so it does not matter where the
# script was invoked from.
FIXTURES="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../testdata/audio" && pwd)"
# The TrueHD and MLP streams FFmpeg's encoders wrote (tools/generators/gen_truehd_ffmpeg.py).
TRUEHD_FIXTURES="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../testdata/truehd" && pwd)"
# The karaoke example's project, for the `forge project` section at the end. Resolved here for the
# same reason: CI runs this script by a relative path, which names nothing after the `cd`.
PROJECT_EXAMPLE="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../examples/karaoke/auld-lang-syne" && pwd)"
# The checks directory, for the AC-4 content signing section: resolved here for the same reason.
CHECKS_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../checks" && pwd)"

WORKDIR="${2:-$(mktemp -d)}"
mkdir -p "$WORKDIR"
cd "$WORKDIR"

command -v ffmpeg >/dev/null 2>&1 || {
    echo "ffmpeg not found on PATH; it is required as the independent oracle this script checks against" >&2
    exit 1
}
# ffprobe ships alongside ffmpeg, but it is a separate binary and some distro
# packagings split it out - and run_atmos_profile_check below is the only
# oracle for the TS 103 420 object marker, so a missing ffprobe would silently
# drop that check rather than fail.
command -v ffprobe >/dev/null 2>&1 || {
    echo "ffprobe not found on PATH; it reports the Atmos object marker this script asserts on" >&2
    exit 1
}

count=0
run() {
    count=$((count + 1))
    echo "[$count] $*"
    "$CLI" "$@" >/dev/null
}

# FFmpeg as an independent oracle (CONTRIBUTING.md's "Oracles" list, #2),
# always the strict decode-to-null the oracles table documents - without
# -err_detect FFmpeg conceals errors rather than reporting them. -xerror is
# NOT optional belt-and-braces: -err_detect alone only controls what the
# decoder treats as an error internally (concealing a bad frame and moving
# on); it does not, by itself, change ffmpeg's own exit code, which stays 0
# even after a logged CRC mismatch. -xerror ("exit on error") is the flag
# that actually turns a detected error into a failing process - verified by
# hand against a deliberately corrupted stream while writing this function,
# per CONTRIBUTING.md's "prove the test can fail" rule. Every call site below
# is a stream the verification-gap table says FFmpeg CAN read, so a failure
# here always fails the script; there is no known, accepted FFmpeg gap to
# tolerate.
run_ffmpeg_check() {
    count=$((count + 1))
    echo "[$count] ffmpeg strict-decode $1"
    ffmpeg -v error -xerror -err_detect crccheck+bitstream+buffer+explode -i "$1" -f null -
}

# --- AC-3: every layout sine can address, with and without coupling --------
# (commit 8386c8f is the coupling reconstruction this exercises.)
for layout in mono stereo stereoc 51 51c 1+1; do
    run sine "ac3_${layout}.ac3" 2 192 1000 80 "$layout"
    run decode "ac3_${layout}.ac3" "ac3_${layout}.wav"
    run_ffmpeg_check "ac3_${layout}.ac3"
done
run silence ac3_silence.ac3 1 192
run decode ac3_silence.ac3 ac3_silence.wav
run_ffmpeg_check ac3_silence.ac3

# A real (non-silent, non-tone-generator) WAV to drive encode/eac3-encode/
# atmos-encode: bootstrap it from a decoded sine rather than depending on an
# external audio toolchain.
run sine bootstrap_51.ac3 3 448 440 70 51
run decode bootstrap_51.ac3 bootstrap_51.wav
run_ffmpeg_check bootstrap_51.ac3

for layout in mono stereo 51; do
    run encode bootstrap_51.wav "enc_${layout}.ac3" 256 "$layout"
    run decode "enc_${layout}.ac3" "enc_${layout}.wav"
    run_ffmpeg_check "enc_${layout}.ac3"
done

# --- The §7.8 output stage and §7.10 concealment (decoder output stage and concealment) ---------
# Every new decode token, over a real 5.1 stream rather than silence, because
# a fold of silence is silence whatever the matrix says. The unit suite
# (libs/ac3/tests/decoder/test_output_stage.cpp) is what checks the coefficients
# themselves; what these rows cover is the thing a unit test cannot - that the
# CLI plumbs each token through to a WAV that actually gets written, at the
# channel count and channel order the sink was opened for. A fold changes both
# of those, which is exactly the kind of wiring that breaks silently.
run decode bootstrap_51.ac3 dc1_loro.wav channels=2
run decode bootstrap_51.ac3 dc1_ltrt.wav downmix=ltrt
run decode bootstrap_51.ac3 dc1_ltrt_nophase.wav downmix=ltrt ltrt-phase=off
run decode bootstrap_51.ac3 dc1_mono.wav channels=1
run decode bootstrap_51.ac3 dc1_line.wav channels=2 drcmode=line
run decode bootstrap_51.ac3 dc1_rf.wav channels=2 drcmode=rf mix-lfe
run decode bootstrap_51.ac3 dc1_ascoded.wav channels=as-coded
# conceal= on an UNDAMAGED stream: the policy must be inert when nothing goes
# wrong, which is the property most likely to rot unnoticed (a concealment
# path that fired spuriously would still produce a plausible-looking WAV).
run decode bootstrap_51.ac3 dc2_repeat.wav conceal=repeat
run decode bootstrap_51.ac3 dc2_mute.wav conceal=mute

# --- AC-3: real programme material, across each layout's whole rate range --
# Everything above drives AC-3 from `sine`, `silence`, or bootstrap_51.wav -
# which is itself a decoded sine. Synthetic material cannot reach a whole
# class of encoder state, and not because of some missing option: a
# stationary tone puts near-identical exponents in every block, so
# needs_new_exponents never splits a frame into several exponent runs, and
# any defect that only appears at a mid-frame run boundary is structurally
# unreachable - at every layout, and at every bitrate.
#
# The deltbaie stale-delta defect was exactly that shape. A delta bit
# allocation that stopped part-way through a frame was never cleared, so the
# decoder went on applying it, its allocation diverged from the encoder's,
# and every field after that point was read at the wrong bit offset. It
# produced streams neither this project's decoder nor FFmpeg would accept,
# and it survived this matrix, the fidelity gate and the whole unit suite -
# because none of them ever fed the encoder real programme material. Sweeping
# the rate range on sine would not have caught it either; only the material
# axis does.
#
# So: the golden fixtures, swept rather than pinned to one comfortable rate,
# each stream decoded by BOTH the in-repo decoder and FFmpeg. The rate lists
# are each layout's real lower bound for this material - 5.1 needs 96 kbit/s
# before a frame can carry its own headers, stereo and 1+1 need 48, mono
# reaches the full range. E-AC-3 is not repeated here: quality_race.py's CI
# gate already round-trips these same fixtures through eac3-encode across its
# tool variants, so that path is not blind the way this one was.
for kbps in 48 64 96 128 160 192 256 384 448 640; do
    run encode "$FIXTURES/reference_stereo.wav" "real_stereo_${kbps}.ac3" "$kbps" stereo
    run decode "real_stereo_${kbps}.ac3" "real_stereo_${kbps}.wav"
    run_ffmpeg_check "real_stereo_${kbps}.ac3"
done
for kbps in 32 64 96 192 448 640; do
    run encode "$FIXTURES/reference_stereo.wav" "real_mono_${kbps}.ac3" "$kbps" mono
    run decode "real_mono_${kbps}.ac3" "real_mono_${kbps}.wav"
    run_ffmpeg_check "real_mono_${kbps}.ac3"
done
for kbps in 48 96 192 640; do
    run encode "$FIXTURES/reference_stereo.wav" "real_dualmono_${kbps}.ac3" "$kbps" 1+1
    run decode "real_dualmono_${kbps}.ac3" "real_dualmono_${kbps}.wav"
    run_ffmpeg_check "real_dualmono_${kbps}.ac3"
done
for kbps in 96 128 192 256 384 448 640; do
    run encode "$FIXTURES/reference_51.wav" "real_51_${kbps}.ac3" "$kbps" 51
    run decode "real_51_${kbps}.ac3" "real_51_${kbps}.wav"
    run_ffmpeg_check "real_51_${kbps}.ac3"
done
run encode bootstrap_51.wav enc_drc.ac3 256 51 drc=film-standard
run_ffmpeg_check enc_drc.ac3
run encode bootstrap_51.wav enc_heavy.ac3 192 mono heavy ceiling=-1.0 dialogue=-24
run_ffmpeg_check enc_heavy.ac3
run encode bootstrap_51.wav enc_dialnorm_auto.ac3 256 51 dialnorm=auto
run_ffmpeg_check enc_dialnorm_auto.ac3
run encode bootstrap_51.wav enc_cmix.ac3 224 stereo cmixlev=-4.5
run_ffmpeg_check enc_cmix.ac3
run encode bootstrap_51.wav enc_surmix.ac3 224 51 surmixlev=off
run_ffmpeg_check enc_surmix.ac3
# Annex D (bsid 6) and the informational bsi fields. Two rows because the two
# halves are mutually exclusive on the wire: xbsi1/xbsi2 occupy the same 28
# bits as timecod1/timecod2, so no single command can walk both writers.
# §D3.2 is the reason the bsid-6 row still gets an FFmpeg check - a decoder
# that does not know the alternate syntax reads those bits as a time code it
# already ignores, so a refusal here would mean the frame length went wrong,
# not that the syntax is exotic.
run encode bootstrap_51.wav enc_annexd.ac3 384 51 annexd dmixmod=ltrt \
    ltrtcmixlev=-1.5 ltrtsurmixlev=-3 lorocmixlev=-4.5 lorosurmixlev=off \
    dsurexmod=ex dheadphonmod=on adconvtyp=hdcd encinfo \
    bsmod=vi mixlevel=105 roomtyp=large copyright origbs=off langcod
run decode enc_annexd.ac3 enc_annexd.wav
run_ffmpeg_check enc_annexd.ac3
run encode bootstrap_51.wav enc_bsi_timecode.ac3 256 stereo \
    bsmod=commentary dsurmod=on mixlevel=82 roomtyp=small timecode=17:43:46:21.39
run decode enc_bsi_timecode.ac3 enc_bsi_timecode.wav
run_ffmpeg_check enc_bsi_timecode.ac3
# fast-mdct=off: every other encode in this matrix now runs the default
# §7.9.4 fast forward MDCT, so this is the leg that keeps the direct
# §8.2.3.2 reference form - the validation oracle - walked under the
# sanitizers too. (E-AC-3's spelling of the same choice is the nofastmdct
# tool token below.)
run encode bootstrap_51.wav enc_fastmdct_off.ac3 256 51 fast-mdct=off
run decode enc_fastmdct_off.ac3 enc_fastmdct_off.wav
run_ffmpeg_check enc_fastmdct_off.ac3
# fast-imdct=off: the decode-side half of the same choice, and until the
# reference-mode gate the only one of the two with no matrix row at all. Every other `run
# decode` in this script runs the default §7.9.4 fast inverse, so this is what
# keeps the direct step-3 evaluation - the form every fast-IMDCT test is
# validated against - walked under the sanitizers too. The E-AC-3 counterpart
# is beside the eac3-encode rows below; `mode=reference` (both halves at once)
# is what the second gold-reference run in .github/workflows/_build.yml
# exercises, on a real stream with a real SNR floor rather than only for
# crashes.
run decode enc_fastmdct_off.ac3 enc_fastimdct_off.wav fast-imdct=off
run decode real_51_448.ac3 real_51_448_fastimdct_off.wav fast-imdct=off

# The synthetic panning-orbit generator: same AC-3 encode path as 'sine', with
# object motion baked in rather than a fixed layout.
run orbit orbit.ac3 2 448 4
run decode orbit.ac3 orbit.wav
run_ffmpeg_check orbit.ac3

# --- E-AC-3: every layout, every Annex E tool token -------------------------
# eac3-sine takes no tools argument (it never turns coupling/spx/aht on), so
# every layout round-trips through decode cleanly. FFmpeg reads every one of
# these EXCEPT 714 (two dependent substreams) - see the header comment.
for layout in mono stereo 51 71 512 514 714 1+1; do
    run eac3-sine "eac3_${layout}.ec3" 2 192 1000 80 "$layout"
    run decode "eac3_${layout}.ec3" "eac3_${layout}.wav"
    if [[ "$layout" != "714" ]]; then
        run_ffmpeg_check "eac3_${layout}.ec3"
    fi
done
run eac3-silence eac3_silence.ec3 1 192 51
run decode eac3_silence.ec3 eac3_silence.wav
run_ffmpeg_check eac3_silence.ec3

# The §7.8 output stage over E-AC-3, where the fold has a Table E2.5 layout to
# reduce first rather than an acmod to read straight off. 714 is the row worth
# having: twelve rendered channels, no acmod that describes them, and the
# height layer is exactly what a fold that dropped everything §7.8 cannot name
# would lose silently.
run decode eac3_51.ec3 dc1_eac3_51_loro.wav channels=2
run decode eac3_714.ec3 dc1_eac3_714_loro.wav channels=2
run decode eac3_714.ec3 dc1_eac3_714_ltrt.wav downmix=ltrt drcmode=line
run decode eac3_714.ec3 dc1_eac3_714_mono.wav channels=1 mix-lfe
# 1+1 is two programmes rather than a soundfield, so the stage leaves it
# alone whatever the token says - a row here so that stays true.
run decode eac3_1+1.ec3 dc1_eac3_dualmono.wav channels=2
run decode eac3_51.ec3 dc2_eac3_repeat.wav conceal=repeat

# "atten:N" and "noatten" alone tune spectral extension's notch but do not,
# by themselves, turn spx on (see parse_tools in libs/ac3/src/encoder/plan.cpp)
# - so they round-trip like "none". "nofastmdct" and "nodither" are the same
# shape one step further: neither is a coding tool at all - nofastmdct only
# changes the forward transform's rounding, nodither only pins §7.3.4's
# dithflag at 0 instead of deciding it from content - so their streams differ
# from "none"'s at the coefficient/dither level, not the syntax level.
# "nodelta" only leaves out the delta bit allocation, which "none" can use.
# Anything that actually sets coupling/spx/aht does not round-trip like
# "none", per the note above.
for tools in none "atten:2" noatten nofastmdct nodither nodelta; do
    safe=$(echo "$tools" | tr ':+' '__')
    run eac3-encode bootstrap_51.wav "eac3enc_${safe}.ec3" 192 "$tools" 51
    run decode "eac3enc_${safe}.ec3" "eac3enc_${safe}.wav"
    run_ffmpeg_check "eac3enc_${safe}.ec3"
done
# The E-AC-3 side of the fast-imdct=off row added beside the AC-3 encodes
# above: Eac3Decoder's PCM reconstruction is its own code path, not a caller
# of the AC-3 one, so the direct §7.9.4 evaluation needs walking through both.
run decode eac3enc_none.ec3 eac3enc_none_fastimdct_off.wav fast-imdct=off
# Both the in-repo decoder and FFmpeg read every one of these now - two
# independent decoders agreeing is stronger proof these Annex-E-tool encodes
# are spec-correct than either checked alone.
#
# "auto" belongs in this group rather than the one above because of the rate
# this loop runs at: 192 kbit/s over 5.1 is 38 kbit/s per full-bandwidth
# channel, well below the extension ceiling, so it turns spectral extension
# and AHT on and its stream is nothing like "none"'s. It is also the tool set
# the landscape comparison reports, which makes it the one most worth holding
# an independent decoder against. "auto+spx:5" covers the other half of that
# decision - a caller pinning the band edge while leaving the on/off choice to
# the policy.
for tools in cpl spx aht all auto "auto+spx:5" "spx+aht" "cpl:4+spx:5" "aht:0" "all+atten:2" \
             "all+noatten" "all+nofastmdct"; do
    safe=$(echo "$tools" | tr ':+' '__')
    run eac3-encode bootstrap_51.wav "eac3enc_${safe}.ec3" 192 "$tools" 51
    run decode "eac3enc_${safe}.ec3" "eac3enc_${safe}.wav"
    run_ffmpeg_check "eac3enc_${safe}.ec3"
done

# `auto` again, at rates and layouts where the CONTENT half of the decision is
# what moves - the half a single 38 kbit/s-per-channel leg cannot show. The
# extension ceiling is no longer one number: it runs with how much of the
# frame's energy sits above the extension frequency, so 384 kbit/s over 5.1
# (77 per channel) and 192 over stereo (96 per channel) both sit in the range
# where the answer depends on the material rather than on the rate alone, and
# both used to be flat refusals. They are also the two points where coupling's
# minimum-region-width rule decides, since §E3.3.1 derives cplendf from
# spxbegf wherever synthesis is on. FFmpeg reads all of it - `auto` never
# reaches for enhanced coupling, precisely so that stays true.
for spec in 384:51 192:stereo 256:stereo; do
    kbps=${spec%%:*}
    layout=${spec##*:}
    run eac3-encode bootstrap_51.wav "eac3enc_auto_${kbps}_${layout}.ec3" "$kbps" auto "$layout"
    run decode "eac3enc_auto_${kbps}_${layout}.ec3" "eac3enc_auto_${kbps}_${layout}.wav"
    run_ffmpeg_check "eac3enc_auto_${kbps}_${layout}.ec3"
done

# Enhanced coupling (ecpl) and transient pre-noise processing (tpn): unlike
# every tool combination above, FFmpeg's own Annex E parser has never read
# either one's syntax at all - not a known, tolerated refusal the way 714 is
# below, just no model of the bits at all - so these skip the FFmpeg check
# entirely rather than being tolerated, same convention as 714. The in-repo
# decoder round trip (`run decode`) still covers every one of these.
for tools in "cpl+ecpl" tpn "cpl+ecpl+tpn"; do
    safe=$(echo "$tools" | tr ':+' '__')
    run eac3-encode bootstrap_51.wav "eac3enc_${safe}.ec3" 192 "$tools" 51
    run decode "eac3enc_${safe}.ec3" "eac3enc_${safe}.wav"
    echo "    [skip] eac3enc_${safe}.ec3: no FFmpeg oracle for ecpl/tpn (docs/verification.md) - the in-repo decoder is still checked above"
done

# Wider layouts: a genuine round trip with no tools, plus a tool-enabled
# encode (coupling + spx + AHT together via "all") so the wider chanmap/
# dependent-substream paths get exercised under the tools too, not just at
# 5.1. 714 is where FFmpeg's own, unrelated gap shows up: it can't read a
# second dependent substream at all regardless of which Annex E tools are in
# play, so eac3_714.ec3 and eac3_714_all.ec3 both skip the FFmpeg check same
# as the sine loop above - the in-repo decoder has no such limit and is
# checked at every layout including 714 either way.
for layout in 71 512 714; do
    run eac3-encode bootstrap_51.wav "eac3_${layout}.ec3" 256 none "$layout"
    run decode "eac3_${layout}.ec3" "eac3_${layout}_decoded.wav"
    if [[ "$layout" != "714" ]]; then
        run_ffmpeg_check "eac3_${layout}.ec3"
    fi
    run eac3-encode bootstrap_51.wav "eac3_${layout}_all.ec3" 256 all "$layout"
    run decode "eac3_${layout}_all.ec3" "eac3_${layout}_all.wav"
    if [[ "$layout" != "714" ]]; then
        run_ffmpeg_check "eac3_${layout}_all.ec3"
    else
        echo "    [skip] eac3_${layout}_all.ec3: no FFmpeg oracle for 7.1.4 (README.md Verification gaps) - the in-repo decoder is still checked above"
    fi
done

# --- E-AC-3 encoder/decoder mirror self-check (E-AC-3 mirror self-check) -----------------
# `verify` decodes every access unit as it is encoded and diffs the decoder's
# model against the encoder's own - per-substream, per-block bit offsets,
# exponents, bit allocation, delta, AHT gains and the coupling/spectral-
# extension coordinates - refusing the run at the first disagreement. It is
# the only check here that can see a defect BOTH sides share, which is the gap
# docs/verification.md names for ecpl, tpn, fscod2 and 7.1.4: those have no
# external oracle at all, so a round trip and an SNR gate agree with
# themselves however the spec was read.
#
# Real programme material, not bootstrap_51.wav: a stationary tone puts
# near-identical exponents in every block, and the whole reason the AC-3 half
# of this facility exists is a defect only real material reaches (see the
# "AC-3: real programme material" note above). One second of it is ~31 access
# units - well past the frame-0 false pass the same history records, and short
# enough to run the full tool matrix twice over under the sanitizers.
ffmpeg -v error -y -i "$FIXTURES/reference_51.wav" -t 1 mirror_51.wav
for tools in none cpl spx aht "spx+aht" "cpl:4+spx:5" "cpl+ecpl" tpn "cpl+ecpl+tpn" all auto "all+nofastmdct"; do
    safe=$(echo "$tools" | tr ':+' '__')
    run eac3-encode mirror_51.wav "mirror_${safe}.ec3" 192 "$tools" 51 verify
done
# Every layout, with the tools and without. 7.1.4 is the one FFmpeg cannot
# read at all, so its two dependent substreams' own traces are compared here
# and nowhere else.
for layout in mono stereo 51 71 512 514 714; do
    for tools in none all; do
        run eac3-encode mirror_51.wav "mirror_${layout}_${tools}.ec3" 256 "$tools" "$layout" verify
    done
done
# 1+1 needs its own source: its routing is a strict identity on exactly two
# source channels, never a fold-down, so a six-channel file is refused there
# rather than downmixed.
ffmpeg -v error -y -i "$FIXTURES/reference_stereo.wav" -t 1 mirror_stereo.wav
run eac3-encode mirror_stereo.wav mirror_11.ec3 192 none 1+1 verify dialnorm2=24
# fscod2, the one case Dolby's own Reference Player refuses alongside FFmpeg.
# Resampled rather than merely re-labelled, so the encoder sees material with
# the bandwidth the rate implies.
for rate in 24000 22050 16000; do
    ffmpeg -v error -y -i "$FIXTURES/reference_51.wav" -t 1 -ar "$rate" "mirror_${rate}.wav"
    for tools in none all; do
        run eac3-encode "mirror_${rate}.wav" "mirror_${rate}_${tools}.ec3" 96 "$tools" 51 verify
    done
done
# VBR sizes the frame from the content rather than the other way round, so the
# side-info measurement and the allocation the trace compares are reached by a
# different path than any CBR run above.
run eac3-encode mirror_51.wav mirror_vbr.ec3 192 all 51 "q:0.6,min:96,max:256" verify

run eac3-encode bootstrap_51.wav eac3_meta.ec3 192 none 51 \
    mixmeta lfemix=10 dmixmod=ltrt drc=music-light dialnorm=auto
run decode eac3_meta.ec3 eac3_meta.wav
run_ffmpeg_check eac3_meta.ec3

# The rest of Table E1.2: mixmdate past the five levels, and infomdat. Every
# optional sub-element of mixdef 0x3 is on here at once, which is the case
# whose LENGTH is easiest to get wrong - mixdeflen sizes the whole element,
# so an error there lands audfrm at the wrong offset and the decode below
# fails rather than merely reporting a wrong value. eac3_parse.py reads the
# same stream independently.
run eac3-encode bootstrap_51.wav eac3_mixdepth.ec3 448 none 51 \
    mixmeta lfemix=3 dmixmod=loro pgmscl=-6 extpgmscl=+3 \
    mixdef=ext premixcmp=compr:local:2 extmix=0,2,0,5,5,off,7 auxmix=1,off \
    speechmix=9,3:1,4:5 blkmixcfg=3,-,7,-,-,31 \
    infomdat bsmod=commentary dsurexmod=pliiz mixlevel=98 roomtyp=small \
    copyright sourcefscod
run decode eac3_mixdepth.ec3 eac3_mixdepth.wav
run_ffmpeg_check eac3_mixdepth.ec3
# The two shorter mixdef options, and 2/0's own infomdat pair (dsurmod and
# dheadphonmod exist at no other layout).
run eac3-encode bootstrap_51.wav eac3_mixdef_premix.ec3 192 none stereo \
    mixmeta mixdef=premix premixcmp=dynrng:external:0 \
    infomdat dsurmod=on dheadphonmod=on bsmod=me
run decode eac3_mixdef_premix.ec3 eac3_mixdef_premix.wav
run_ffmpeg_check eac3_mixdef_premix.ec3
run eac3-encode bootstrap_51.wav eac3_mixdef_reserved.ec3 192 none mono \
    mixmeta mixdef=reserved mixdata=2650 paninfo=200:41 pgmscl=mute
run decode eac3_mixdef_reserved.ec3 eac3_mixdef_reserved.wav
run_ffmpeg_check eac3_mixdef_reserved.ec3

# --- E-AC-3 short syncframes: numblkscod 0/1/2, each a real
# stream through both decoders for the first time - the decoder's own
# numblkscod != 3 path existed only because it is spec-derived, never because
# a real stream had driven it. "cpl+numblkscod:1" covers an explicit tool
# stacked on a short frame - AHT is the one tool a short syncframe cannot
# carry at all (Table E1.3 has no ahte bit below six blocks; validate()
# refuses aht/auto_tools together with numblkscod != 3, since auto may turn
# AHT on), which is why this row pins coupling explicitly rather than asking
# for "auto". numblkscod:0 also runs at 71 so a dependent substream (§E3.8.2's
# overwrite, and the multi-substream access-unit assembly) is exercised at the
# shortest frame too, not just the bed alone. ------------------------------
# Rates scale with 6/blocks so every leg carries the same real bytes per
# frame the six-block 192 kbit/s leg does. These used to say 192 across the
# board and only encoded because of the short-syncframe sizing defect this branch
# fixes (every short frame silently carried the full six-block byte budget):
# at an HONEST budget, 192 kbit/s in a one-block frame is 128 bytes, which
# 5.1's side information alone exceeds - the encoder now correctly refuses
# it, so the legs ask for what they were actually getting all along.
for spec in "numblkscod:0 1152" "numblkscod:1 576" "numblkscod:2 384" "cpl+numblkscod:1 576"; do
    tools=${spec% *}
    rate=${spec#* }
    safe=$(echo "$tools" | tr ':+' '__')
    run eac3-encode bootstrap_51.wav "eac3enc_${safe}.ec3" "$rate" "$tools" 51
    run decode "eac3enc_${safe}.ec3" "eac3enc_${safe}.wav"
    run_ffmpeg_check "eac3enc_${safe}.ec3"
done
run eac3-encode bootstrap_51.wav eac3_numblkscod0_71.ec3 1536 "numblkscod:0" 71
run decode eac3_numblkscod0_71.ec3 eac3_numblkscod0_71_decoded.wav
run_ffmpeg_check eac3_numblkscod0_71.ec3

# --- E-AC-3 VBR: quality-targeted rate control (eac3-encode's [vbr] arg,
# default "off" - everything above this point never touched it) -------------
# bitrate_kbps still matters in vbr mode - it feeds the coupling/spx
# frequency defaults, per the CLI's own vbr help text - so it stays a real
# value rather than a placeholder. A modest quality with no max bound stays
# well clear of the "refuses real programme material outright" warning; the
# bounded case exercises the min:/max: syntax the unbounded one does not.
# The avg: rows are the average-rate (ABR) control, which is a DIFFERENT
# leading token rather than another field on q: - it steers the SNR offset
# across frames instead of reading a fixed one, so it exercises a code path
# no q: row reaches (see eac3::AbrConfig). One plain average, one with an
# explicit window and per-frame bounds, since those compose with the average
# rather than replacing it.
for vbr in "q:0.3" "q:0.6,min:96,max:256" "avg:192" "avg:192,win:8,min:96,max:448"; do
    safe=$(echo "$vbr" | tr ':,' '__')
    run eac3-encode bootstrap_51.wav "eac3_vbr_${safe}.ec3" 192 none 51 "$vbr"
    run decode "eac3_vbr_${safe}.ec3" "eac3_vbr_${safe}.wav"
    run_ffmpeg_check "eac3_vbr_${safe}.ec3"
done

# --- 1+1 dual mono: two independent programmes, both input shapes ----------
# The sine loops above prove 1+1 round-trips through both codecs at all; this
# proves the real-audio CLI path both ways a user actually supplies Ch1/Ch2 -
# one two-channel file, or two mono ones - land the same two programmes.
# bootstrap_51.wav cannot stand in here the way it does for every layout
# above: 1+1's routing is a strict identity on exactly two source channels,
# never a fold-down, so a 6-channel source is refused rather than downmixed.
run sine bootstrap_11.ac3 3 448 440 70 1+1
run decode bootstrap_11.ac3 bootstrap_11.wav
run_ffmpeg_check bootstrap_11.ac3
# Two genuinely different mono sources, so this also proves the two files
# land as Ch1/Ch2 rather than one silently winning - not just that the
# command accepts two paths.
run sine mono_a.ac3 3 448 440 70 mono
run decode mono_a.ac3 mono_a.wav
run sine mono_b.ac3 3 448 660 70 mono
run decode mono_b.ac3 mono_b.wav

run encode bootstrap_11.wav enc_11.ac3 192 1+1 dialnorm=27 dialnorm2=18
run decode enc_11.ac3 enc_11.wav
run_ffmpeg_check enc_11.ac3
run encode mono_a.wav enc_11_twofile.ac3 192 1+1 mono_b.wav heavy
run decode enc_11_twofile.ac3 enc_11_twofile.wav
run_ffmpeg_check enc_11_twofile.ac3

run eac3-encode bootstrap_11.wav eac3enc_11.ec3 192 none 1+1 off dialnorm=27 dialnorm2=18
run decode eac3enc_11.ec3 eac3enc_11.wav
run_ffmpeg_check eac3enc_11.ec3
run eac3-encode mono_a.wav eac3enc_11_twofile.ec3 192 none 1+1 off mono_b.wav heavy
run decode eac3enc_11_twofile.ec3 eac3enc_11_twofile.wav
run_ffmpeg_check eac3enc_11_twofile.ec3

# --- Multiple independent substreams: two PROGRAMMES, not two layers -------
# §E2.3.1.2's I0/I1 - the multi-language / associated-service shape of
# broadcast DD+ (broadcast DD+ decode). Not the same thing as 1+1 above: 1+1 puts two
# programmes in ONE substream's two coded channels, this puts them in two
# substreams with independent layouts, rates and dialnorms.
#
# The two sources are genuinely different audio (bootstrap_51.wav's 440 Hz
# against mono_b.wav's 660 Hz), so a decode that spliced the programmes shows
# up as the wrong tone rather than as a level, and each programme is decoded,
# levelled and QC'd on its own.
run eac3-encode bootstrap_51.wav eac3enc_2pgm.ec3 256 none 51 off \
    programme2=mono_b.wav programme2-layout=mono programme2-bitrate=96 \
    programme2-dialnorm=20
for programme in 0 1; do
    run decode eac3enc_2pgm.ec3 "eac3enc_2pgm_p${programme}.wav" "programme=${programme}"
    run levels eac3enc_2pgm.ec3 "programme=${programme}"
    run qc eac3enc_2pgm.ec3 "programme=${programme}"
done
# Omitting programme= takes the first the stream carries, so this must agree
# with programme=0 above rather than fold both together.
run decode eac3enc_2pgm.ec3 eac3enc_2pgm_default.wav
cmp eac3enc_2pgm_p0.wav eac3enc_2pgm_default.wav
# No FFmpeg check on the RAW stream: ff_ac3_parse_header rejects
# substreamid != 0 for an INDEPENDENT substream exactly as it does for a
# dependent one, and the raw E-AC-3 demuxer hands it I0 and I1 as one packet -
# so the second programme's presence makes FFmpeg refuse every packet and emit
# nothing at all, main programme included. Measured against ffmpeg 8.0.1 and
# recorded in docs/verification.md's own note; skipped here rather than
# tolerated, the same way 7.1.4 is.
#
# Muxing IS checked against FFmpeg, and is the one place an oracle reaches
# this feature at all, but only for a container that holds ONE programme.
# A Matroska track carries one, so `mkv` writes the first programme's access
# units alone (with a warning), and `programme=N` on `mp4` does the same for
# programme N, renumbered as substream 0 - which means FFmpeg reads the result
# perfectly even though it refuses the raw stream the units came out of. That
# makes these rows a direct regression guard on the access-unit BOUNDARIES: a
# programme's unit has to end at the next independent substream of any
# programme, not at its own next frame, or each span swallows the other
# programme's frame and FFmpeg refuses the container too.
run mkv eac3enc_2pgm.ec3 eac3enc_2pgm.mkv
run_ffmpeg_check eac3enc_2pgm.mkv
for programme in 0 1; do
    run mp4 eac3enc_2pgm.ec3 "eac3enc_2pgm_p${programme}.mp4" "programme=${programme}"
    run_ffmpeg_check "eac3enc_2pgm_p${programme}.mp4"
done
# `mp4` without programme= carries EVERY programme: a sample is the syncframes
# of every independent substream present (ETSI TS 102 366 F.2). FFmpeg refuses
# that file for the reason it refuses the raw stream above (ff_ac3_parse_header
# rejects substreamid != 0 on an independent substream), so there is no FFmpeg
# check on it; measured against ffmpeg 8.0.1, error -84085770 on the first
# packet. What can be asserted without an oracle is that the container is a
# lossless wrapper, which is how demux is checked below: the stream that went
# in comes back out byte for byte, both programmes' units included.
run mp4 eac3enc_2pgm.ec3 eac3enc_2pgm.mp4
run demux eac3enc_2pgm.mp4 eac3enc_2pgm_demux.ec3
cmp -s eac3enc_2pgm.ec3 eac3enc_2pgm_demux.ec3 || {
    echo "demux eac3enc_2pgm.mp4 did not reproduce eac3enc_2pgm.ec3 byte for byte" >&2
    exit 1
}

# --- Four independent substreams: the range past two, each its own service -
# §E2.3.1.2 allows eight (I0-I7); the pair above proves the mechanism, this
# proves programmeN= generalizes past a hardcoded second one, with each
# extra programme carrying its own bsmod service label as well as its own
# layout/bitrate/dialnorm - not just authored, but round-tripped back out
# through decode/levels/qc independently per programme.
run sine mono_c.ac3 3 448 880 70 mono
run decode mono_c.ac3 mono_c.wav
run sine mono_d.ac3 3 448 1200 70 mono
run decode mono_d.ac3 mono_d.wav
run eac3-encode bootstrap_51.wav eac3enc_4pgm.ec3 256 none 51 off \
    programme2=mono_b.wav programme2-layout=mono programme2-bitrate=96 \
    programme2-bsmod=commentary programme2-dialnorm=20 \
    programme3=mono_c.wav programme3-layout=mono programme3-bitrate=96 \
    programme3-bsmod=vi programme3-dialnorm=15 \
    programme4=mono_d.wav programme4-layout=mono programme4-bitrate=96 \
    programme4-bsmod=hi programme4-dialnorm=10
for programme in 0 1 2 3; do
    run decode eac3enc_4pgm.ec3 "eac3enc_4pgm_p${programme}.wav" "programme=${programme}"
    run levels eac3enc_4pgm.ec3 "programme=${programme}"
    run qc eac3enc_4pgm.ec3 "programme=${programme}"
done
# No FFmpeg check on the raw stream - same refusal as the 2-programme case
# above, for the same reason (ff_ac3_parse_header rejects substreamid != 0).

# --- Atmos: object counts, orbit rates, both container modes ----------------
# Always a 5.1 bed (JOC/OAMD ride in the same independent substream's EMDF
# container, never a dependent one), so FFmpeg reads all of these - it is how
# README.md's "FFmpeg reports Dolby Digital Plus + Dolby Atmos" claim is
# checked at all.
#
# The two container modes need more than run_ffmpeg_check to tell apart. This
# is CBR and the bed is the same programme either way, so `objects` and
# `bed51` produce the same frame count at the same frame size and BOTH decode
# cleanly - a strict decode cannot distinguish them. What distinguishes them
# is TS 103 420 §8.3.1's addbsi object marker, which rides with the container
# and is the only thing any reader has to go on; FFmpeg reports it as the
# stream's profile, so ffprobe is the oracle for it. `objects` must show the
# Atmos profile (that is README.md's claim, now actually asserted rather than
# only implied by a successful decode); `bed51` must show no object layer at
# all, or it would be advertising objects it deliberately did not encode -
# the same empty promise an empty EMDF container would be.
run_atmos_profile_check() {
    count=$((count + 1))
    echo "[$count] ffprobe atmos profile $1 (expect: $2)"
    profile="$(ffprobe -v error -select_streams a:0 -show_entries stream=profile \
        -of default=nw=1:nk=1 "$1")"
    case "$2" in
        atmos)
            [[ "$profile" = "Dolby Digital Plus + Dolby Atmos" ]] || {
                echo "$1: expected the Dolby Atmos profile, got '$profile'" >&2
                exit 1
            }
            ;;
        none)
            case "$profile" in
                *Atmos*)
                    echo "$1: advertises an object layer it does not carry ('$profile')" >&2
                    exit 1
                    ;;
                *)
                    # No object layer advertised, as expected - nothing to do.
                    ;;
            esac
            ;;
        *)
            echo "run_atmos_profile_check: unknown expectation '$2' (want atmos or none)" >&2
            exit 1
            ;;
    esac
}

for objects in 1 2 4 8; do
    run atmos "atmos_${objects}.ec3" 2 256 "$objects" 4 objects
    run decode "atmos_${objects}.ec3" "atmos_${objects}.wav"
    run_ffmpeg_check "atmos_${objects}.ec3"
    run_atmos_profile_check "atmos_${objects}.ec3" atmos
done
run atmos atmos_bed51.ec3 2 256 4 4 bed51
run decode atmos_bed51.ec3 atmos_bed51.wav
run_ffmpeg_check atmos_bed51.ec3
run_atmos_profile_check atmos_bed51.ec3 none
run atmos-encode bootstrap_51.wav atmos_enc.ec3 256 6
run decode atmos_enc.ec3 atmos_enc.wav
run_ffmpeg_check atmos_enc.ec3

# atmos-path: a tiny hand-authored keyframe file, proving the file-driven
# object path round-trips too, not just the built-in synthetic orbit 'atmos'
# uses. Format is 'object time_s x y z gain lfe_send' per run_atmos_path's
# parser (apps/forge/cli/src/main.cpp).
cat > atmos_paths.txt <<'PATHSEOF'
0 0.0 0.1 0.5 0.0 0.7 0.0
0 2.0 0.9 0.5 1.0 0.7 0.0
1 0.0 0.5 0.1 0.0 0.7 0.0
1 2.0 0.5 0.9 1.0 0.7 0.0
PATHSEOF
run atmos-path atmos_path.ec3 atmos_paths.txt 3 256 2
run decode atmos_path.ec3 atmos_path.wav
run_ffmpeg_check atmos_path.ec3

# atmos-adm (ADM BWF reader): only exercised for real when THIS build actually has it.
# iclforge::adm are this project's one opt-in, non-default library
# (ICLFORGE_BUILD_ADM, default off - see the root CMakeLists.txt's own option()), and it needs
# Boost plus a dedicated vcpkg feature neither of this script's two CI callers (the ASan+UBSan
# leg, the FFmpeg-oracle leg this file's own header describes) pulls in - both build the plain
# default preset. Detected the same way forge's own usage listing already answers this
# (main.cpp's Needs::kAdm/unmet(): a build without the flag lists the row as "UNAVAILABLE HERE"
# rather than omitting it), not guessed from a preset name, so this stays correct automatically
# if that ever changes (e.g. ADM BWF reader's own adm-validate CI job, which DOES build with the flag
# on, were ever pointed at this same script). When available, examples/encode_adm's own
# --write-fixture mode reuses its existing BW64/ADM fixture-writing code (see that file's own
# header comment on why this exists rather than a fourth copy of the same chunk-writing helpers)
# to produce a real file on disk, so atmos-adm is driven through a real file the same way every
# other command in this matrix is - not a synthetic shortcut. `run atmos-adm ...` appears in this
# script's own text either way, which is what tools/checks/check_matrix_coverage.py's static presence
# check actually looks for - see that script's own module docstring.
#
# Same directory as $CLI itself, not an "examples/" subfolder under it: the root CMakeLists.txt
# sets one project-wide CMAKE_RUNTIME_OUTPUT_DIRECTORY ("${CMAKE_BINARY_DIR}/bin"), so every
# executable target - forge, iclforge-tests, and every examples/ program alike - lands in that same
# flat bin/ directory regardless of which source subdirectory built it.
ADM_FIXTURE_TOOL="$(dirname "$CLI")/encode_adm"
if grep -q 'UNAVAILABLE HERE' < <("$CLI" 2>&1 | grep -E '^  forge atmos-adm[[:space:]]'); then
    echo "    [skip] atmos-adm: this forge build has no -DICLFORGE_BUILD_ADM=ON (apps/forge/cli/src/adm/atmos_adm.hpp) - covered instead by the adm-validate CI job and apps/forge/cli/tests/test_cli_atmos_adm.cpp, which do build with it"
elif [[ ! -x "$ADM_FIXTURE_TOOL" ]]; then
    echo "    [skip] atmos-adm: examples/encode_adm was not built alongside this forge (ICLFORGE_BUILD_EXAMPLES=OFF?), so its --write-fixture mode is unavailable to generate a real ADM file"
else
    "$ADM_FIXTURE_TOOL" --write-fixture atmos_adm_fixture.wav
    run atmos-adm atmos_adm_fixture.wav atmos_adm.ec3 256
    run decode atmos_adm.ec3 atmos_adm.wav
    run_ffmpeg_check atmos_adm.ec3
    # codec=ac4: the same ADM master to an AC-4 A-JOC object substream
    # (coding=, default ajoc), then back out through decode's own objects_dir/adm_out - the round
    # trip the phase's exit criterion names. Neither ffprobe (no AC-4 decoder) nor
    # run_ac4_frames_check (defined later in this file, in the plain-AC-4 section below) is
    # available this early, so 'decode' reading the file back to PCM and to an ADM master without
    # error is this leg's own coverage; apps/forge/cli/tests/test_cli_atmos_adm.cpp pins the numbers
    # (positions, gains, timing) this smoke coverage does not.
    run atmos-adm atmos_adm_fixture.wav atmos_adm.ac4 256 "" codec=ac4
    run decode atmos_adm.ac4 atmos_adm_ac4.wav atmos_adm_ac4_objects atmos_adm_ac4_roundtrip.wav
fi

# atmos-iab (IAB reader phase 3): the identical conditional-command shape atmos-adm above uses,
# and for the same reason - it needs iclforge::adm's own IAB mapping, gated by the same
# ICLFORGE_BUILD_ADM flag (see apps/forge/cli/src/adm/atmos_iab.hpp's own header comment: iclforge::iab
# itself is on by default, but build_iab() only exists once iclforge::adm is). Detected the same
# "ask the real usage listing" way, not guessed from a preset name. examples/encode_iab's own
# --write-fixture mode produces a real elementary IAB file on disk, so this is driven through a
# real file the same way every other command in this matrix is. Same flat bin/ directory as $CLI
# itself - see ADM_FIXTURE_TOOL's own comment above for why.
IAB_FIXTURE_TOOL="$(dirname "$CLI")/encode_iab"
if grep -q 'UNAVAILABLE HERE' < <("$CLI" 2>&1 | grep -E '^  forge atmos-iab[[:space:]]'); then
    echo "    [skip] atmos-iab: this forge build has no -DICLFORGE_BUILD_ADM=ON (apps/forge/cli/src/adm/atmos_iab.hpp) - covered instead by apps/forge/cli/tests/test_cli_atmos_iab.cpp, which does build with it"
elif [[ ! -x "$IAB_FIXTURE_TOOL" ]]; then
    echo "    [skip] atmos-iab: examples/encode_iab was not built alongside this forge (ICLFORGE_BUILD_EXAMPLES=OFF?), so its --write-fixture mode is unavailable to generate a real IAB file"
else
    "$IAB_FIXTURE_TOOL" --write-fixture atmos_iab_fixture.iab
    run atmos-iab atmos_iab_fixture.iab atmos_iab.ec3 256
    run decode atmos_iab.ec3 atmos_iab.wav
    run_ffmpeg_check atmos_iab.ec3
    # codec=ac4, coding=direct: the direct-coded option atmos-adm's own AC-4
    # leg above does not take, over an IAB source instead of ADM - see that leg's own comment for
    # why there is no run_ac4_frames_check/run_ffmpeg_check this early in the file.
    run atmos-iab atmos_iab_fixture.iab atmos_iab.ac4 256 codec=ac4 coding=direct
    run decode atmos_iab.ac4 atmos_iab_ac4.wav atmos_iab_ac4_objects atmos_iab_ac4_roundtrip.wav
fi

# imf-package: the same IAB file in an IMF package. It needs iclforge::iab only, not ADM, so it has
# its own condition. apps/forge/cli/tests/test_cli_imf_package.cpp examines the package itself; here
# FFmpeg's MXF demuxer reads the track file.
if grep -q 'UNAVAILABLE HERE' < <("$CLI" 2>&1 | grep -E '^  forge imf-package[[:space:]]'); then
    echo "    [skip] imf-package: this forge build has no iclforge::iab (ICLFORGE_BUILD_IAB=OFF)"
elif [[ ! -x "$IAB_FIXTURE_TOOL" ]]; then
    echo "    [skip] imf-package: examples/encode_iab was not built alongside this forge"
else
    "$IAB_FIXTURE_TOOL" --write-fixture imf_fixture.iab
    run imf-package imf_fixture.iab imf_out imf-title="Matrix"
    count=$((count + 1))
    echo "[$count] ffprobe reads the IMF track file"
    grep -q '^format_name=mxf' < <(ffprobe -v error -show_format imf_out/imf_fixture.mxf)
fi

# atmos-cbi: a channel-based-immersive (CBI) bed already mixed into a fixed
# 5.1.4/7.1.4/9.1.6 layout - unlike atmos-encode's "every channel is its own
# object" reading of the same kind of file, this one is program.bed != 0,
# 0 dynamic objects (Dolby's own dee_ddpjoc_encoder --input-format cbi_wav
# shape). Reuses eac3_514.wav (the eac3-sine/decode loop's own "514" leg,
# above) as a real 10-channel source: its channel order follows the WAV/
# chanmap convention the decoder writes, not atmos-cbi's own DEE cbi_wav/
# Table 12 order, but a channel COUNT match is all this smoke-coverage script
# needs - the per-channel semantic labeling (which physical channel lands as
# which OAMD bed label) is what libs/ac3/tests/oba/test_atmos_cbi.cpp and
# apps/forge/cli/tests/test_cli_atmos_cbi.cpp prove, with a distinct tone per channel
# identified after JOC reconstruction, which this script does not repeat.
# Always a 5.1 bed physically (OAMD+JOC ride in the same independent
# substream, same as every other Atmos command above), so FFmpeg reads it and
# the profile check applies exactly as it does for 'atmos'/'atmos-encode'.
run atmos-cbi eac3_514.wav atmos_cbi.ec3 448 5.1.4
run decode atmos_cbi.ec3 atmos_cbi.wav
run_ffmpeg_check atmos_cbi.ec3
run_atmos_profile_check atmos_cbi.ec3 atmos

# --- Stream tools (stream tools): no re-encode except where one is the point -
# transcode is the DD+-to-DD path and is the only one of the five that
# re-encodes; metadata/normalize rewrite bsi in place and re-stamp the CRCs;
# cut/cat move whole access units. Every stream any of them produces goes
# through FFmpeg's strict decode like everything else here, which is what
# actually proves the CRC re-stamp: -err_detect crccheck makes a wrong crc1 or
# crc2 a failing exit code rather than a silently concealed frame.
#
# cut + cat is checked as a ROUND TRIP rather than by eyeballing a duration:
# splitting a stream on an access-unit boundary and joining the halves back
# must reproduce the input byte for byte, which is the strongest available
# statement that a frame-aligned cut neither dropped nor duplicated anything.
# 0.512 s is exactly 16 access units at 48 kHz, so the split needs no snapping.
run transcode eac3enc_none.ec3 transcoded.ac3 448
run decode transcoded.ac3 transcoded.wav
run_ffmpeg_check transcoded.ac3
run transcode enc_51.ac3 transcoded_up.ec3 448
run decode transcoded_up.ec3 transcoded_up.wav
run_ffmpeg_check transcoded_up.ec3
# 7.1.4 has no AC-3 coding mode at all, so this is the §7.8 fold-down to 5.1
# the command announces rather than performs quietly - the actual DD+-to-DD
# case an immersive delivery hits. The OUTPUT is plain 5.1 AC-3, so unlike
# eac3_714.ec3 itself (which FFmpeg refuses - see this file's header comment)
# it does get the strict-decode check.
run transcode eac3_714.ec3 transcoded_714.ac3 448
run decode transcoded_714.ac3 transcoded_714.wav
run_ffmpeg_check transcoded_714.ac3
# Atmos in, plain AC-3 out: the object layer cannot survive (AC-3 has no EMDF
# container), so this is the "what a legacy decoder gets" path.
run transcode atmos_4.ec3 transcoded_atmos.ac3 448
run decode transcoded_atmos.ac3 transcoded_atmos.wav
run_ffmpeg_check transcoded_atmos.ac3

run metadata enc_51.ac3 meta_rewritten.ac3 dialnorm=20 bsmod=2
run decode meta_rewritten.ac3 meta_rewritten.wav
run_ffmpeg_check meta_rewritten.ac3
# dsurmod is 2/0's alone (§5.4.2.7), so it needs a stereo stream - asking a
# 3/2 one for it is a refusal, by design.
run metadata ac3_stereo.ac3 meta_dsurmod.ac3 dsurmod=2
run_ffmpeg_check meta_dsurmod.ac3
run metadata eac3enc_none.ec3 meta_rewritten.ec3 dialnorm=18
run_ffmpeg_check meta_rewritten.ec3

run normalize enc_51.ac3 normalized.ac3
run decode normalized.ac3 normalized.wav
run_ffmpeg_check normalized.ac3
run qc normalized.ac3

run cut enc_51.ac3 cut_head.ac3 0 0.512
run cut enc_51.ac3 cut_tail.ac3 0.512
run cat cut_rejoined.ac3 cut_head.ac3 cut_tail.ac3
count=$((count + 1))
echo "[$count] cut+cat round trip reproduces enc_51.ac3 byte for byte"
cmp enc_51.ac3 cut_rejoined.ac3
run decode cut_rejoined.ac3 cut_rejoined.wav
run_ffmpeg_check cut_rejoined.ac3
run cut eac3enc_none.ec3 cut_eac3.ec3 0.1 0.5
run cat cat_eac3.ec3 cut_eac3.ec3 cut_eac3.ec3
run_ffmpeg_check cat_eac3.ec3

# --- Reporting / container passes over a representative subset -------------
# probe (probe command): the table form, the JSON contract, and both detail
# levels - over an AC-3 stream, a plain E-AC-3 one and an Atmos one so its
# object-layer/EMDF fields see a real OAMD+JOC container at least once. Its
# own exit code is non-zero on a CRC or parse failure (see the command's own
# doc comment), which every stream reaching this point in the script does not
# have, so a plain `run` (which trusts a clean 0) is the right check here -
# the same trust every other call in this section already places in a clean
# decode/measure.
run probe bootstrap_51.ac3
run probe bootstrap_51.ac3 json=1
run probe eac3enc_none.ec3
run probe eac3enc_none.ec3 json=1 detail=frames
run probe atmos_4.ec3 json=1 detail=blocks
run levels bootstrap_51.wav
run levels enc_stereo.ac3
run levels eac3enc_none.ec3
run loudness bootstrap_51.wav
# qc: bitstream-aware loudness QC over an already-encoded
# stream. Measure-only (no preset=) always exits 0 on a clean decode, same
# as every other `run` call in this script. preset=/preset=all additionally
# gate the measurement against a named delivery spec - a real PASS/FAIL
# verdict this synthetic 440 Hz test tone has no reason to hit (it was never
# mastered to -23/-24/-27 LKFS), so its exit code is captured rather than
# trusted the way `run` trusts a clean 0 everywhere else here; this still
# proves the option parses and the whole measure-then-gate path runs to
# completion on both AC-3 and E-AC-3, which is what this script checks.
run qc bootstrap_51.ac3
run qc eac3enc_none.ec3 report=qc_report.json report=qc_report.html
python3 -m json.tool qc_report.json >/dev/null
# The reports hold the time of the measurement. Take it out, because the cross-tier mode compares
# every file here and its two passes run minutes apart.
for report in qc_report.json qc_report.html; do
    sed -E 's/[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z/(time)/' "$report" >"$report.tmp"
    mv "$report.tmp" "$report"
done
count=$((count + 1))
echo "[$count] qc bootstrap_51.ac3 preset=all (verdict not asserted - see comment above)"
"$CLI" qc bootstrap_51.ac3 preset=all >/dev/null || true
run spdif ac3_stereo.ac3 spdif_out.wav
# unspdif closes the loop the wrap side never had, and does it against an
# oracle rather than only against ourselves. Three legs:
#
#   1. our own bursts back to our own stream, byte for byte
#   2. FFmpeg's spdif MUXER's bursts back to the same stream, byte for byte -
#      the independent half. If our Pd, our word order or our burst period
#      disagreed with FFmpeg's, this is where it would show, and no amount of
#      being self-consistent would hide it.
#   3. the same for E-AC-3, whose burst period (24576, the 4x carrier) and Pd
#      unit (bytes, not bits) are both different from AC-3's - one passing
#      says nothing about the other.
#
# `cmp -s` and not a decode check: a lossy round trip could pass a decode
# while dropping or reordering a frame, and the whole claim here is that
# nothing is re-encoded at all.
run unspdif spdif_out.wav unspdif_ours.ac3
count=$((count + 1))
echo "[$count] cmp unspdif_ours.ac3 == ac3_stereo.ac3 (our own wrap round-trips byte-exactly)"
cmp -s unspdif_ours.ac3 ac3_stereo.ac3

count=$((count + 1))
echo "[$count] ffmpeg -f spdif (AC-3): FFmpeg's own burst muxer as the unwrap oracle"
ffmpeg -hide_banner -loglevel error -y -f ac3 -i ac3_stereo.ac3 -c copy -f spdif ffmpeg_spdif.ac3.raw
run unspdif ffmpeg_spdif.ac3.raw unspdif_ffmpeg.ac3
count=$((count + 1))
echo "[$count] cmp unspdif_ffmpeg.ac3 == ac3_stereo.ac3 (FFmpeg's bursts, our unwrap)"
cmp -s unspdif_ffmpeg.ac3 ac3_stereo.ac3

count=$((count + 1))
echo "[$count] ffmpeg -f spdif (E-AC-3): 4x carrier, 24576-byte period, Pd in bytes"
ffmpeg -hide_banner -loglevel error -y -f eac3 -i eac3enc_none.ec3 -c copy -f spdif ffmpeg_spdif.ec3.raw
run unspdif ffmpeg_spdif.ec3.raw unspdif_ffmpeg.ec3
count=$((count + 1))
echo "[$count] cmp unspdif_ffmpeg.ec3 == eac3enc_none.ec3 (FFmpeg's E-AC-3 bursts, our unwrap)"
cmp -s unspdif_ffmpeg.ec3 eac3enc_none.ec3
run mkv enc_51.ac3 enc_51.mkv
run mkv eac3enc_none.ec3 eac3enc_none.mkv
run mkv atmos_4.ec3 atmos_4.mkv
run mp4 enc_51.ac3 enc_51.mp4
run mp4 eac3enc_none.ec3 eac3enc_none.mp4
run mp4 atmos_4.ec3 atmos_4.mp4
# fmp4 writes a directory (init segment + media segments + HLS/DASH
# manifests) rather than one file - atmos_4.ec3 in particular exercises the
# HLS CHANNELS="<N>/JOC" path (iclforge/containers/mp4/hls.hpp), since that stream carries Dolby
# Atmos objects. Concatenating the init segment with every media segment and
# strict-decoding the result, and strict-decoding the HLS media playlist
# directly, both through FFmpeg's own demuxers, is a stronger check than the
# plain exit-code one every other 'run' call gets here - exactly the
# fragment-boundary/manifest-signaling logic a single-fragment or synthetic
# test cannot exercise.
run fmp4 enc_51.ac3 fmp4_51 4
run fmp4 eac3enc_none.ec3 fmp4_eac3 4
run fmp4 atmos_4.ec3 fmp4_atmos 4
# Version sort matters here, not a plain glob: a plain 'segment*.m4s' glob
# sorts lexicographically ("segment10.m4s" before "segment2.m4s"), which would
# concatenate fragments out of sequence order - every moof's mfhd
# sequence_number/tfdt needs to stay monotonic for a real decoder to accept
# the result. `sort -V` over the glob rather than `ls -v`, so the file list
# reaches cat as a properly quoted array instead of an unquoted, word-split
# command substitution; the GNU-coreutils dependency is the same either way.
mapfile -t fmp4_segments < <(printf '%s\n' fmp4_atmos/segment*.m4s | sort -V)
cat fmp4_atmos/init.mp4 "${fmp4_segments[@]}" > fmp4_atmos_combined.mp4
run_ffmpeg_check fmp4_atmos_combined.mp4
run_ffmpeg_check fmp4_atmos/audio.m3u8
# --- Self-description: help, the generated man page, the generated shell
# completions (CLI shell completions). Cheap, but they are generated from main.cpp's
# command table at runtime, so a command or option row that cannot render at
# all fails right here rather than in whatever packaging step consumes the
# man page later. `help <command>` is run against a command with every topic
# section a row can carry.
run help
run help eac3-encode
run help exit-codes
run man
for shell in bash zsh fish powershell; do
    run completions "$shell"
done
# The documented exit-code scheme itself (CLI shell completions): a usage error, an
# unreadable input and a failed QC gate each come back with their own code
# now, not the undifferentiated 1 every failure used to return. Captured with
# `|| rc=$?` rather than run through `run`, which asserts a clean 0 - and
# because `set -e` would otherwise take a deliberate failure as the end of the
# script.
count=$((count + 1))
echo "[$count] exit-code scheme: usage (1), input (2), qc gate (0 or 6)"
rc=0
"$CLI" encode >/dev/null 2>&1 || rc=$?
[[ "$rc" -eq 1 ]] || { echo "a usage error should exit 1, got $rc" >&2; exit 1; }
: > not_a_stream.ac3
rc=0
"$CLI" decode not_a_stream.ac3 not_a_stream.wav >/dev/null 2>&1 || rc=$?
[[ "$rc" -eq 2 ]] || { echo "an unreadable input should exit 2, got $rc" >&2; exit 1; }
rc=0
"$CLI" qc bootstrap_51.ac3 preset=all >/dev/null 2>&1 || rc=$?
[[ "$rc" -eq 0 ]] || [[ "$rc" -eq 6 ]] || { echo "qc should exit 0 or 6, got $rc" >&2; exit 1; }
# quiet prints nothing at all on a clean run; the payload still lands.
"$CLI" sine quiet_probe.ac3 1 192 1000 50 stereo quiet > quiet_probe.log 2>&1
[[ ! -s quiet_probe.log ]] || { echo "quiet should print nothing, got:" >&2; cat quiet_probe.log >&2; exit 1; }
[[ -s quiet_probe.ac3 ]] || { echo "quiet should still write the stream" >&2; exit 1; }

run ts enc_51.ac3 enc_51.ts
run ts eac3enc_none.ec3 eac3enc_none.ts
run ts atmos_4.ec3 atmos_4.ts
# Both broadcast profiles (MPEG-TS broadcast profiles). ATSC and DVB identify the same
# elementary stream with different stream_type values AND different
# descriptors, so each combination of profile and codec is its own PMT layout
# - four in total, all of which a demuxer has to accept. mainid=/asvc= carry
# the two identification values no single elementary stream can supply, so
# they get a pass too.
run ts enc_51.ac3 enc_51_atsc.ts atsc
run ts eac3enc_none.ec3 eac3enc_none_atsc.ts atsc
run ts atmos_4.ec3 atmos_4_atsc.ts atsc mainid=0
run ts meta_rewritten.ac3 enc_51_dvb_assoc.ts dvb asvc=0,2  # bsmod=2 (VI) from line 794 above -
# asvc= is only valid on an associated service now (validate_service_association in
# containers.cpp), and this exercises the comma-list form alongside the raw mask
run_ffmpeg_check enc_51_atsc.ts
run_ffmpeg_check eac3enc_none_atsc.ts
run_ffmpeg_check atmos_4_atsc.ts

# --- Object-layer strip (object-layer strip) --------------------------------------
# The claim is that the bed audio does not change at all, so this checks it
# the only way that settles it: decode both streams and compare the PCM byte
# for byte. FFmpeg then decodes the stripped stream independently, and reports
# it as plain E-AC-3 rather than "Dolby Digital Plus + Dolby Atmos" - the same
# probe README.md's own Atmos claim rests on, read the other way round.
run strip-objects atmos_4.ec3 atmos_4_bed51.ec3
run decode atmos_4_bed51.ec3 atmos_4_bed51.wav
run_ffmpeg_check atmos_4_bed51.ec3
count=$((count + 1))
echo "[$count] bed audio is bit-identical after strip-objects"
cmp atmos_4.wav atmos_4_bed51.wav
count=$((count + 1))
echo "[$count] ffprobe no longer reports an object layer on the stripped stream"
probe_profile="$(ffprobe -v error -show_entries stream=profile \
    -of default=noprint_wrappers=1:nokey=1 -f eac3 atmos_4_bed51.ec3 2>/dev/null || true)"
if grep -qi atmos <<< "$probe_profile"; then
    echo "    FAIL: atmos_4_bed51.ec3 still probes as Dolby Atmos"
    exit 1
fi
# The paired HLS rendition Apple's authoring requirements ask for: the Atmos
# one where it always was, the stripped 5.1 companion under bed51/, both in
# one #EXT-X-MEDIA group.
run fmp4 atmos_4.ec3 fmp4_atmos_fallback 4 fallback-51
count=$((count + 1))
echo "[$count] fmp4 fallback-51 wrote both renditions into one group"
grep -q 'CHANNELS="6"' fmp4_atmos_fallback/master.m3u8
grep -q '/JOC"' fmp4_atmos_fallback/master.m3u8
grep -q 'URI="bed51/audio.m3u8"' fmp4_atmos_fallback/master.m3u8
mapfile -t fmp4_bed51_segments < <(printf '%s\n' fmp4_atmos_fallback/bed51/segment*.m4s | sort -V)
cat fmp4_atmos_fallback/bed51/init.mp4 "${fmp4_bed51_segments[@]}" > fmp4_bed51_combined.mp4
run_ffmpeg_check fmp4_bed51_combined.mp4
run_ffmpeg_check fmp4_atmos_fallback/bed51/audio.m3u8

# demux is the inverse of the wrapping commands above, so it is checked as an
# inverse rather than only for a clean exit: the elementary stream that went
# into the container has to be the one that comes back out, byte for byte. A
# reader that dropped a frame or trimmed a trailing byte would still produce
# something FFmpeg mostly decodes, which is why cmp is the assertion here and
# a decode is not.
run demux enc_51.mkv demux_51.ac3
cmp -s enc_51.ac3 demux_51.ac3 || {
    echo "demux enc_51.mkv did not reproduce enc_51.ac3 byte for byte" >&2
    exit 1
}
run demux eac3enc_none.mkv demux_eac3.ec3
cmp -s eac3enc_none.ec3 demux_eac3.ec3 || {
    echo "demux eac3enc_none.mkv did not reproduce eac3enc_none.ec3 byte for byte" >&2
    exit 1
}
# The Atmos stream matters on its own: its access units carry dependent
# substreams, so a reader that mistook a substream for an access-unit
# boundary would only show up here.
run demux atmos_4.mkv demux_atmos.ec3
cmp -s atmos_4.ec3 demux_atmos.ec3 || {
    echo "demux atmos_4.mkv did not reproduce atmos_4.ec3 byte for byte" >&2
    exit 1
}
# And the recovered stream still decodes, which is the end-to-end statement:
# container in, playable elementary stream out.
run_ffmpeg_check demux_atmos.ec3

# The same three through MP4 rather than Matroska. An MP4 is the harder case:
# its sample table is an index resolved against the file, so a chunk-offset or
# stsc misreading shows up as shifted bytes here and nowhere else.
run demux enc_51.mp4 demux_mp4_51.ac3
cmp -s enc_51.ac3 demux_mp4_51.ac3 || {
    echo "demux enc_51.mp4 did not reproduce enc_51.ac3 byte for byte" >&2
    exit 1
}
run demux atmos_4.mp4 demux_mp4_atmos.ec3
cmp -s atmos_4.ec3 demux_mp4_atmos.ec3 || {
    echo "demux atmos_4.mp4 did not reproduce atmos_4.ec3 byte for byte" >&2
    exit 1
}
run_ffmpeg_check demux_mp4_atmos.ec3
# A fragmented MP4 too: init segment plus every media segment concatenated,
# which is what a player is handed and a completely different code path from
# the plain sample table above (moof/traf/trun rather than stsc/stsz/stco).
run demux fmp4_atmos_combined.mp4 demux_fmp4_atmos.ec3
cmp -s atmos_4.ec3 demux_fmp4_atmos.ec3 || {
    echo "demux of the fragmented MP4 did not reproduce atmos_4.ec3 byte for byte" >&2
    exit 1
}

# And through MPEG-TS: the writer implements the DVB profile (stream_type
# 0x06 plus a descriptor), so this is the one leg above that also proves the
# reader's DVB path end to end, not just the ATSC/registration paths the
# reader-side unit tests cover on their own.
run demux enc_51.ts demux_ts_51.ac3
cmp -s enc_51.ac3 demux_ts_51.ac3 || {
    echo "demux enc_51.ts did not reproduce enc_51.ac3 byte for byte" >&2
    exit 1
}
run demux atmos_4.ts demux_ts_atmos.ec3
cmp -s atmos_4.ec3 demux_ts_atmos.ec3 || {
    echo "demux atmos_4.ts did not reproduce atmos_4.ec3 byte for byte" >&2
    exit 1
}
run_ffmpeg_check demux_ts_atmos.ec3

# remux (container readers (mkv/mp4/ts)) is mkv/mp4/ts themselves accepting a container as their
# own input, so it is checked the same way demux above is: byte-identical
# through a demux on the far side, not just a clean exit. Two container hops
# rather than one, since remux's whole point is skipping the raw elementary
# stream in between - Matroska in, MP4 out, with nothing this script wrote
# by hand at either end.
run remux enc_51.mkv remux_51.mp4
run demux remux_51.mp4 remux_51.ac3
cmp -s enc_51.ac3 remux_51.ac3 || {
    echo "remux enc_51.mkv -> .mp4 did not round-trip enc_51.ac3 byte for byte" >&2
    exit 1
}
# MP4 to MPEG-TS with the Atmos stream: the harder pair in both directions -
# an indexed sample table in, a PES-reassembled read out.
run remux atmos_4.mp4 remux_atmos.ts
run demux remux_atmos.ts remux_atmos.ec3
cmp -s atmos_4.ec3 remux_atmos.ec3 || {
    echo "remux atmos_4.mp4 -> .ts did not round-trip atmos_4.ec3 byte for byte" >&2
    exit 1
}
run_ffmpeg_check remux_atmos.ec3

# --- AC-4 ----------------------------------
# FFmpeg has no AC-4 decoder, so its part here is framing: its raw AC-4 and mov
# demuxers must find as many frames as forge's own decoder decodes from what
# ac4-encode wrote. The audio itself is scored by tools/checks/score_ac4_encode.py
# and read three ways by tools/ci/fuzz_ac4_encoder_space.py.
run_ac4_frames_check() {
    count=$((count + 1))
    echo "[$count] AC-4 frames: forge decode and ffprobe agree on $1"
    local decoded packets
    decoded=$("$CLI" decode "$1" "$1.wav" | sed -n 's/^decoded \([0-9]*\) AC-4 frames.*/\1/p')
    packets=$(ffprobe -v error "${@:2}" -count_packets -show_entries stream=nb_read_packets \
        -of csv=p=0 "$1")
    if [[ -z "$decoded" ]] || [[ "$decoded" != "$packets" ]]; then
        echo "forge decoded '$decoded' AC-4 frames from $1 and ffprobe read '$packets'" >&2
        exit 1
    fi
}
for kbps in 96 192 384; do
    run ac4-encode "$FIXTURES/reference_stereo.wav" "ac4_stereo_${kbps}.ac4" "$kbps"
    run_ac4_frames_check "ac4_stereo_${kbps}.ac4" -f ac4
done
run ac4-encode ac3_mono.wav ac4_mono_64.ac4 64 dialnorm=auto
run_ac4_frames_check ac4_mono_64.ac4 -f ac4
run ac4-encode "$FIXTURES/reference_stereo.wav" ac4_stereo_192.mp4 192 dialnorm=24
run_ac4_frames_check ac4_stereo_192.mp4
# 5.1, in the ASPX mode below 384 kbps and SIMPLE from there.
for kbps in 192 384; do
    run ac4-encode "$FIXTURES/reference_51.wav" "ac4_51_${kbps}.ac4" "$kbps"
    run_ac4_frames_check "ac4_51_${kbps}.ac4" -f ac4
done
run ac4-encode "$FIXTURES/reference_51.wav" ac4_51_256.mp4 256 dialnorm=auto
run_ac4_frames_check ac4_51_256.mp4
# 5.1.4: the immersive element, ASPX_ACPL_2 below 480 kbps as DEE's
# own streams are. eac3_514.wav (the eac3-sine/decode loop's own "514" leg) is reused as a real
# 10-channel source the same way atmos-cbi's own leg below does - a channel COUNT match is all
# this smoke-coverage script needs; tools/checks/score_ac4_encode.py scores the actual audio.
run ac4-encode eac3_514.wav ac4_514_256.ac4 256
run_ac4_frames_check ac4_514_256.ac4 -f ac4
run decode ac4_514_256.ac4 i5_ac4_514.wav
run probe ac4_514_256.ac4
# Objects: experimental=objects/objects=<scene>, E9's own CLI surface
# (apps/forge/cli/src/commands/ac4_encode_objects.cpp), A-JOC by default and direct-coded as the explicit
# second leg - then back through decode's objects_dir, unconditionally available (unlike adm_out,
# which needs -DICLFORGE_BUILD_ADM=ON and is covered by the atmos-adm/atmos-iab AC-4 legs above).
cat > ac4_objects_scene.txt <<'SCENE'
object 0 dynamic 0.2 0.3 0.0 -3
object 1 dynamic 0.8 0.3 0.0 -3
SCENE
run ac4-encode "$FIXTURES/reference_stereo.wav" ac4_objects_ajoc.ac4 128 experimental=objects \
    objects=ac4_objects_scene.txt
run_ac4_frames_check ac4_objects_ajoc.ac4 -f ac4
run decode ac4_objects_ajoc.ac4 ac4_objects_ajoc.wav ac4_objects_ajoc_dir
cat > ac4_objects_scene_direct.txt <<'SCENE'
coding direct
object 0 dynamic 0.2 0.3 0.0 -3
object 1 dynamic 0.8 0.3 0.0 -3
SCENE
run ac4-encode "$FIXTURES/reference_stereo.wav" ac4_objects_direct.ac4 128 experimental=objects \
    objects=ac4_objects_scene_direct.txt
run_ac4_frames_check ac4_objects_direct.ac4 -f ac4
run decode ac4_objects_direct.ac4 ac4_objects_direct.wav ac4_objects_direct_dir
# atmos-encode codec=ac4: a WAV file's channels as AC-4 objects, the
# command the Forge GUI's encoder page echoes. A-JOC in a raw stream and direct-coded in an MP4
# file (atmos-encode writes the MP4 itself), each read back by ffprobe's demuxer and by decode.
run atmos-encode bootstrap_51.wav atmos_enc_ajoc.ac4 256 6 codec=ac4
run_ac4_frames_check atmos_enc_ajoc.ac4 -f ac4
run decode atmos_enc_ajoc.ac4 atmos_enc_ajoc.wav atmos_enc_ajoc_dir
run atmos-encode bootstrap_51.wav atmos_enc_direct.mp4 256 6 codec=ac4 coding=direct dialnorm=27
run_ac4_frames_check atmos_enc_direct.mp4
run decode atmos_enc_direct.mp4 atmos_enc_direct.wav atmos_enc_direct_dir
# --- AC-4 content signing (libs/ac4/ERRATA.md) --------------------------------
# One signature over the whole stream, written after the last sync frame, with the operator's own
# key and chain. Nothing is built into forge, so this makes a throwaway root and signer with openssl
# (and skips with a message where there is none: the commands below are still named in this file).
# Each signature carries a random nonce, so the signed files are removed once they have been read:
# the cross-tier mode above diffs every file this script leaves behind. FFmpeg has no part in it -
# its raw AC-4 demuxer takes the trailer for five more packets - so the frame count that is compared
# is forge's own, signed against unsigned.
run_fails() {
    local want=$1
    shift
    count=$((count + 1))
    echo "[$count] (exit $want expected) $*"
    local got=0
    "$CLI" "$@" >/dev/null 2>&1 || got=$?
    if [[ "$got" != "$want" ]]; then
        echo "forge $* exited $got, not $want" >&2
        exit 1
    fi
}
if command -v openssl >/dev/null 2>&1; then
    mkdir -p cs
    openssl ecparam -name prime256v1 -genkey -noout -out cs/root.key
    openssl req -new -x509 -key cs/root.key -sha256 -days 30 -subj "/CN=Matrix Root CA" \
        -addext "basicConstraints=critical,CA:TRUE" -addext "keyUsage=critical,keyCertSign" \
        -out cs/root.pem
    openssl ecparam -name prime256v1 -genkey -noout -out cs/signer.key
    openssl req -new -key cs/signer.key -sha256 \
        -subj "/CN=Matrix Content Signer/title=Code\/Content Signer" -out cs/signer.csr
    printf 'basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\n' > cs/signer.ext
    openssl x509 -req -in cs/signer.csr -CA cs/root.pem -CAkey cs/root.key -CAcreateserial \
        -sha256 -days 30 -extfile cs/signer.ext -out cs/signer.pem
    cat cs/signer.pem cs/root.pem > cs/chain.pem
    run ac4-sign ac4_stereo_192.ac4 cs/signed.ac4 content-key=cs/signer.key content-chain=cs/chain.pem \
        publisher-uuid=3B9C1F52-7A4E-4D08-B6A1-2F0E9D7C5A84
    run ac4-sign ac4_stereo_192.ac4 cs/anonymous.ac4 content-key=cs/signer.key content-chain=cs/chain.pem
    run ac4-verify cs/signed.ac4 trust-anchor=cs/root.pem
    run ac4-verify cs/signed.ac4 unanchored-ok
    run ac4-verify cs/signed.ac4 check-content
    run decode cs/signed.ac4 cs/signed.wav verify-content trust-anchor=cs/root.pem
    run decode cs/signed.ac4 cs/signed_report.wav check-content
    run probe cs/signed.ac4
    run ac4-encode "$FIXTURES/reference_stereo.wav" cs/encoded.ac4 192 sign-content \
        content-key=cs/signer.key content-chain=cs/chain.pem
    run ac4-verify cs/encoded.ac4 trust-anchor=cs/root.pem
    run atmos-encode bootstrap_51.wav cs/atmos.ac4 256 6 codec=ac4 sign-content \
        content-key=cs/signer.key content-chain=cs/chain.pem
    run ac4-verify cs/atmos.ac4 trust-anchor=cs/root.pem
    # The remaining options of the family: the root pinned by its SHA-256 and by its SHA-1 instead of
    # named as an anchor, the three readings of when the chain must be valid, the title the leaf must
    # carry, and the date a new signature records (a day ahead, inside the chain's validity, which
    # verify-time=signed then judges it at: the output must say so).
    root_pin=$(openssl x509 -in cs/root.pem -noout -fingerprint -sha256 | sed 's/.*=//; s/://g')
    root_pin1=$(openssl x509 -in cs/root.pem -noout -fingerprint -sha1 | sed 's/.*=//; s/://g')
    run ac4-verify cs/signed.ac4 pin="$root_pin"
    run ac4-verify cs/signed.ac4 pin="$root_pin1"
    openssl pkey -in cs/signer.key -pubout -out cs/signer.pub
    run ac4-verify cs/signed.ac4 trust-key=cs/signer.pub
    run ac4-verify cs/signed.ac4 trust-anchor=cs/root.pem verify-time=signed
    run ac4-verify cs/signed.ac4 trust-anchor=cs/root.pem verify-time=ignore
    run ac4-verify cs/signed.ac4 trust-anchor=cs/root.pem leaf-title=any
    signed_when=$(python3 -c 'import datetime; print((datetime.datetime.now(datetime.timezone.utc) + datetime.timedelta(days=1)).strftime("%Y-%m-%dT%H:%M:%S"))')
    run ac4-sign ac4_stereo_192.ac4 cs/dated.ac4 content-key=cs/signer.key content-chain=cs/chain.pem \
        signed-date="$signed_when"
    dated_report=$("$CLI" ac4-verify cs/dated.ac4 trust-anchor=cs/root.pem verify-time=signed)
    if [[ "$dated_report" != *"signed      $signed_when (UTC)"* ]]; then
        echo "ac4-verify does not report the signed-date $signed_when" >&2
        exit 1
    fi
    # CS spec v2.6: the signer information of section 5.3 (who signed, with what product and on what
    # platform), reported by ac4-verify; verify-content, the strict reading, refuses a signature
    # without a publisher UUID and takes one with a well formed UUID; and check-content judges the
    # certificates at the signed date, which the report says.
    run ac4-sign ac4_stereo_192.ac4 cs/described.ac4 content-key=cs/signer.key content-chain=cs/chain.pem \
        publisher-uuid=3B9C1F52-7A4E-4D08-B6A1-2F0E9D7C5A84 publisher-name="Matrix Publisher" \
        product-id=7 product-name="Matrix Product" wrapper-name="Matrix Wrapper" \
        os-name="Matrix OS" os-version=1.0 os-description="Matrix OS 1.0 test host"
    described_report=$("$CLI" ac4-verify cs/described.ac4 trust-anchor=cs/root.pem)
    for expected in "publisher   Matrix Publisher (UUID 3B9C1F52-7A4E-4D08-B6A1-2F0E9D7C5A84)" \
        "product     Matrix Product (wrapper Matrix Wrapper)" \
        "platform    Matrix OS 1.0 (Matrix OS 1.0 test host)" "ok   signer nonce: 128 bytes"; do
        if [[ "$described_report" != *"$expected"* ]]; then
            echo "ac4-verify does not report '$expected'" >&2
            exit 1
        fi
    done
    run ac4-verify cs/described.ac4 trust-anchor=cs/root.pem verify-content
    # The publisher UUID is an account's, not in the certificate (v2.6): compared only with the accounts
    # expect-publisher-uuid= names, a finding in ac4-verify and a refusal with verify-content.
    run ac4-verify cs/signed.ac4 trust-anchor=cs/root.pem verify-content \
        expect-publisher-uuid=3b9c1f52-7a4e-4d08-b6a1-2f0e9d7c5a84
    run ac4-verify cs/signed.ac4 trust-anchor=cs/root.pem \
        expect-publisher-uuid=0F0E0D0C-0B0A-4908-8706-050403020100
    run_fails 6 ac4-verify cs/signed.ac4 trust-anchor=cs/root.pem verify-content \
        expect-publisher-uuid=0F0E0D0C-0B0A-4908-8706-050403020100
    run_fails 2 decode cs/signed.ac4 cs/refused_account.wav verify-content trust-anchor=cs/root.pem \
        expect-publisher-uuid=0F0E0D0C-0B0A-4908-8706-050403020100
    run_fails 1 ac4-verify cs/signed.ac4 expect-publisher-uuid=not-a-uuid
    run ac4-verify cs/anonymous.ac4 trust-anchor=cs/root.pem
    run_fails 6 ac4-verify cs/anonymous.ac4 trust-anchor=cs/root.pem verify-content
    run_fails 2 decode cs/anonymous.ac4 cs/refused_strict.wav verify-content trust-anchor=cs/root.pem
    check_report=$("$CLI" ac4-verify cs/signed.ac4 check-content)
    if [[ "$check_report" != *"(signed, the default of check-content)"* ]]; then
        echo "ac4-verify check-content does not say it judged the certificates at the signed date" >&2
        exit 1
    fi
    # Signing an MP4 is out of scope (section 8.3.2): both ways in are refused, naming the reason.
    run ac4-encode "$FIXTURES/reference_stereo.wav" cs/in.mp4 192
    run_fails 1 ac4-sign cs/in.mp4 cs/in_signed.mp4 content-key=cs/signer.key content-chain=cs/chain.pem
    run_fails 1 ac4-encode "$FIXTURES/reference_stereo.wav" cs/out.mp4 192 sign-content \
        content-key=cs/signer.key content-chain=cs/chain.pem
    run_fails 1 ac4-sign ac4_stereo_192.ac4 cs/bad_uuid.ac4 content-key=cs/signer.key \
        content-chain=cs/chain.pem publisher-uuid=not-a-uuid
    # What must be refused: no anchor, nothing signed, a changed byte, a key nobody asked for, a chain
    # judged at a time it has expired by, a leaf of another title, and a pin that matches nothing.
    run_fails 6 ac4-verify cs/signed.ac4 trust-anchor=cs/root.pem verify-time=2099-01-01T00:00:00
    run_fails 6 ac4-verify cs/signed.ac4 trust-anchor=cs/root.pem leaf-title=Nobody
    run_fails 6 ac4-verify cs/signed.ac4 pin=0000000000000000000000000000000000000000
    run_fails 6 ac4-verify cs/signed.ac4
    run_fails 6 ac4-verify ac4_stereo_192.ac4 trust-anchor=cs/root.pem
    run_fails 1 ac4-encode "$FIXTURES/reference_stereo.wav" cs/unasked.ac4 192 content-key=cs/signer.key
    run_fails 2 decode ac4_stereo_192.ac4 cs/refused.wav verify-content trust-anchor=cs/root.pem
    # Signed against unsigned: the same frames decode.
    decoded_plain=$("$CLI" decode ac4_stereo_192.ac4 cs/plain.wav | sed -n 's/^decoded \([0-9]*\) AC-4 frames.*/\1/p')
    decoded_signed=$("$CLI" decode cs/signed.ac4 cs/signed_again.wav | sed -n 's/^decoded \([0-9]*\) AC-4 frames.*/\1/p')
    if [[ -z "$decoded_plain" ]] || [[ "$decoded_plain" != "$decoded_signed" ]]; then
        echo "forge decoded '$decoded_plain' frames unsigned and '$decoded_signed' signed" >&2
        exit 1
    fi
    cmp cs/plain.wav cs/signed_again.wav
    # OpenSSL's reading of the same signature (tools/checks/check_content_signature_openssl.py).
    python3 "$CHECKS_DIR/check_content_signature_openssl.py" --forge "$CLI"
    rm -rf cs
elif [[ "${ICLFORGE_REQUIRE_OPENSSL:-0}" = "1" ]]; then
    # A job that is meant to run this section says so, so that a runner image without the openssl
    # program fails here and does not pass having checked nothing.
    echo "openssl not found, and ICLFORGE_REQUIRE_OPENSSL=1 asks for the AC-4 content signing section" >&2
    exit 1
else
    echo "openssl not found: skipping AC-4 content signing (ac4-sign, ac4-verify, sign-content, verify-content)"
fi
# Phase E5: frame rates other than the native one, the average and variable
# rates, I-frames at an interval, and the metadata options, raw and in MP4,
# where 29.97 fps counts at 240 000 Hz (TS 103 190-2 Table E.1) and the
# I-frames are the sync samples.
run ac4-encode "$FIXTURES/reference_stereo.wav" ac4_stereo_2997.mp4 128 frame-rate=29.97 \
    rate-mode=average iframe-interval=10 dialnorm=24.25
run_ac4_frames_check ac4_stereo_2997.mp4
run ac4-encode "$FIXTURES/reference_stereo.wav" ac4_stereo_120.ac4 192 frame-rate=120 \
    rate-mode=variable loudness=ebu-r128 drc=film-light dialogue-channels=l,r
run_ac4_frames_check ac4_stereo_120.ac4 -f ac4
run ac4-encode "$FIXTURES/reference_51.wav" ac4_51_25.mp4 256 frame-rate=25 lorocmixlev=-1.5 \
    lorosurmixlev=-4.5 lfemix=-4.5 dmixmod=pl2 loro-correction=-2 dialogue-channels=c \
    drc=music-standard drc-portable-headphones=speech
run_ac4_frames_check ac4_51_25.mp4

# --- AC-4 through the rest of forge ---------------
# Every other command that reads or writes AC-4, on the streams ac4-encode
# wrote above; tools/checks/check_matrix_coverage.py holds each one to a leg
# here. FFmpeg checks what it can read: the AC-3 and E-AC-3 a transcode writes
# decode strictly, and its demuxers count the frames of the AC-4 a transcode
# writes, of the MP4 and MPEG-TS that carry it, and of the fragments fmp4
# writes.
run_ac4_fmp4_check() {
    count=$((count + 1))
    echo "[$count] AC-4 fragments: ffprobe reads every frame of $2 from $1"
    local joined="$1.joined.mp4" frames packets n=1
    cat "$1/init.mp4" > "$joined"
    while [[ -f "$1/segment$n.m4s" ]]; do
        cat "$1/segment$n.m4s" >> "$joined"
        n=$((n + 1))
    done
    frames=$("$CLI" probe "$2" | sed -n 's/^access units *\([0-9]*\) .*/\1/p')
    packets=$(ffprobe -v error -count_packets -show_entries stream=nb_read_packets \
        -of csv=p=0 "$joined")
    if [[ -z "$frames" ]] || [[ "$frames" != "$packets" ]]; then
        echo "$2 holds '$frames' AC-4 frames and ffprobe read '$packets' from $1" >&2
        exit 1
    fi
}
run decode ac4_51_192.ac4 i1_ac4_51_stereo.wav channels=2 output-level=-24 drcmode=flat-panel-tv
run probe ac4_51_192.ac4
run probe ac4_stereo_192.mp4 json=1
run qc ac4_51_192.ac4
run qc ac4_51_25.mp4 layout=rendered
run levels ac4_51_192.ac4
run loudness ac4_51_192.ac4
# AC-4 to E-AC-3 and AC-3, the presentation's drc_eac3_profile compressing the
# re-encode, from a raw stream and from an MP4 at 25 fps.
run transcode ac4_51_192.ac4 i1_from_ac4.ec3
run_ffmpeg_check i1_from_ac4.ec3
run transcode ac4_51_192.ac4 i1_from_ac4.ac3 448
run_ffmpeg_check i1_from_ac4.ac3
run transcode ac4_51_25.mp4 i1_from_ac4_25.ec3 384 dialnorm=auto
run_ffmpeg_check i1_from_ac4_25.ec3
run transcode ac4_stereo_120.ac4 i1_from_ac4_stereo.ac3 192 mono
run_ffmpeg_check i1_from_ac4_stereo.ac3
# The stream tools on AC-4. None of them encodes again, so forge and FFmpeg's demuxer must read the
# same frames from each result. The tail starts at the first I-frame at or after its start time,
# which is 1.024 s in this stream, so the head and the tail together hold each frame once. cat marks
# the first frame of the second part as a splice, so the bytes differ there and the count does not.
run metadata ac4_51_192.ac4 i1_ac4_meta.ac4 dialnorm=20
run_ac4_frames_check i1_ac4_meta.ac4 -f ac4
run normalize ac4_51_192.ac4 i1_ac4_norm.ac4
run_ac4_frames_check i1_ac4_norm.ac4 -f ac4
run cut ac4_51_192.ac4 i1_ac4_head.ac4 0 1.024
run cut ac4_51_192.ac4 i1_ac4_tail.ac4 1.024
run cat i1_ac4_rejoined.ac4 i1_ac4_head.ac4 i1_ac4_tail.ac4
run_ac4_frames_check i1_ac4_rejoined.ac4 -f ac4
count=$((count + 1))
echo "[$count] AC-4 cut and cat: the joined stream has as many frames as ac4_51_192.ac4"
i1_frames() { ffprobe -v error -f ac4 -count_packets -show_entries stream=nb_read_packets -of csv=p=0 "$1"; }
if [[ "$(i1_frames ac4_51_192.ac4)" != "$(i1_frames i1_ac4_rejoined.ac4)" ]]; then
    echo "cut then cat lost or repeated AC-4 frames" >&2
    exit 1
fi
# AC-3 and E-AC-3 to AC-4: 5.1, and 7.1 folded to AC-4's 5.1.
run transcode real_51_448.ac3 i1_from_ac3.ac4 256 drc=film-light
run_ac4_frames_check i1_from_ac3.ac4 -f ac4
run transcode eac3enc_none.ec3 i1_from_ec3.ac4 192
run_ac4_frames_check i1_from_ec3.ac4 -f ac4
run transcode eac3_71.ec3 i1_from_ec3_71.ac4 256
run_ac4_frames_check i1_from_ec3_71.ac4 -f ac4
# The containers: IEC 61937-14 bursts and MPEG-TS read back unchanged, MP4,
# and CMAF fragments that start at I-frames.
run spdif ac4_51_192.ac4 i1_ac4_spdif.wav
run unspdif i1_ac4_spdif.wav i1_ac4_unspdif.ac4
cmp -s ac4_51_192.ac4 i1_ac4_unspdif.ac4 || {
    echo "spdif then unspdif did not return ac4_51_192.ac4 byte for byte" >&2
    exit 1
}
run ts ac4_51_192.ac4 i1_ac4.ts
run demux i1_ac4.ts i1_ac4_demux.ac4
cmp -s ac4_51_192.ac4 i1_ac4_demux.ac4 || {
    echo "demux i1_ac4.ts did not reproduce ac4_51_192.ac4 byte for byte" >&2
    exit 1
}
run mp4 ac4_51_192.ac4 i1_ac4.mp4
run_ac4_frames_check i1_ac4.mp4
run fmp4 ac4_51_192.ac4 i1_ac4_fmp4 24
run_ac4_fmp4_check i1_ac4_fmp4 ac4_51_192.ac4
run fmp4 ac4_stereo_2997.mp4 i1_ac4_fmp4_2997 20
run_ac4_fmp4_check i1_ac4_fmp4_2997 ac4_stereo_2997.mp4

# --- TrueHD and MLP (iclforge::truehd) -------------------------------------------------------------
# The lossless codec makes every check here exact: a decode is the source sample for sample or it
# is wrong, so these are comparisons of bytes, not SNR floors. FFmpeg's strict decode is the
# independent oracle (CONTRIBUTING.md's "Oracles", #2): the PCM forge writes must equal the PCM
# FFmpeg's decoder gives for the same stream, and every container the CLI writes must be read back
# by FFmpeg to the same PCM. What FFmpeg's encoders do not write (IIR filters, LSB bypass, noise,
# the 16-channel substream) has no leg here: tools/checks/verify_truehd_interop.py --handbuilt holds
# FFmpeg's decode of hand-built streams to their signals (the FFmpeg Validate job runs it), and
# libs/truehd's tests hold the library to them.
#
# The streams are testdata/truehd's, FFmpeg-made (tools/generators/gen_truehd_ffmpeg.py).

# FFmpeg's strict decode of $1 (a TrueHD stream or MLP stream, bare or in a container; $2 names its
# demuxer when the container is not self-describing) as 32-bit little-endian PCM on stdout.
truehd_ffmpeg_pcm() {
    ffmpeg -v error -xerror -err_detect crccheck+bitstream+buffer+explode "${@:2}" -i "$1" -f s32le -
}

# forge's decode of $1 must give the PCM FFmpeg gives for $2 (the stream, read as codec $3).
run_truehd_bitexact_check() {
    count=$((count + 1))
    echo "[$count] truehd bit-exact $1 against ffmpeg's strict decode of $2"
    truehd_ffmpeg_pcm "$1" >"$1.s32" # a WAV: ffmpeg widens its 24-bit samples to the 32-bit layout
    truehd_ffmpeg_pcm "$2" -f "$3" >"$2.ffmpeg.s32"
    cmp -s "$1.s32" "$2.ffmpeg.s32" || {
        echo "forge's decode of $2 differs from ffmpeg's strict decode" >&2
        exit 1
    }
}

# A container's file must give FFmpeg the PCM the bare stream gives it.
run_truehd_container_check() {
    count=$((count + 1))
    echo "[$count] truehd container $1 reads in ffmpeg as $2 does"
    truehd_ffmpeg_pcm "$1" >"$1.s32"
    truehd_ffmpeg_pcm "$2" -f "$3" >"$2.ffmpeg.s32"
    cmp -s "$1.s32" "$2.ffmpeg.s32" || {
        echo "ffmpeg's decode of $1 differs from its decode of $2" >&2
        exit 1
    }
}

# probe json=1 of $1 must parse: a TrueHD stream in a container once wrote the key "container" twice,
# and a run that only checked the exit status did not see it.
run_truehd_probe_json_check() {
    count=$((count + 1))
    echo "[$count] truehd probe json=1 of $1 is valid JSON"
    "$CLI" probe "$1" json=1 | python3 -c 'import json, sys; json.load(sys.stdin)'
}

# Every stream of the fixtures' manifest, so that a fixture added to testdata/truehd has these legs the
# day it lands. The manifest's `spliced` streams are not among them: the library's strict decode
# stops at the join by design (libs/truehd/ERRATA.md, question 20), and the interop script holds those.
mapfile -t truehd_streams < <(python3 -c '
import json, sys
for fixture in json.load(open(sys.argv[1]))["fixtures"]:
    print(fixture["file"])' "$TRUEHD_FIXTURES/manifest.json")
if [[ "${#truehd_streams[@]}" -lt 25 ]]; then
    echo "testdata/truehd/manifest.json lists ${#truehd_streams[@]} streams, fewer than the 25 it held" >&2
    exit 1
fi
for fixture in "${truehd_streams[@]}"; do
    name="${fixture%.*}"
    case "$fixture" in
        *.mlp) codec=mlp ;;
        *) codec=truehd ;;
    esac
    cp "$TRUEHD_FIXTURES/$fixture" "th_$fixture"
    run probe "th_$fixture"
    run probe "th_$fixture" json=1
    run_truehd_probe_json_check "th_$fixture"
    run probe - <"th_$fixture" # a pipe has no name to sniff by
    run decode "th_$fixture" "th_$name.wav"
    run_truehd_bitexact_check "th_$name.wav" "th_$fixture" "$codec"
    run levels "th_$fixture"
    run qc "th_$fixture" # the integrity gate: every FFmpeg-made stream passes it
    run decode "th_$fixture" "th_${name}_lenient.wav" truehd-check=lenient
    cmp -s "th_$name.wav" "th_${name}_lenient.wav" || {
        echo "a lenient decode of the undamaged th_$fixture differs from the strict one" >&2
        exit 1
    }
done

# Loudness needs more than the 400 ms of one gating block, which the 0.25 s fixtures do not have: a
# two-second stream from FFmpeg's own TrueHD encoder, decoded bit-exactly as above, is measured.
ffmpeg -v error -y -f lavfi -i "sine=frequency=440:duration=2:sample_rate=48000" -ac 2 \
    -c:a truehd -strict -2 -f truehd th_sine.thd
run decode th_sine.thd th_sine.wav
run_truehd_bitexact_check th_sine.wav th_sine.thd truehd
run loudness th_sine.thd
run levels th_sine.thd

# The presentations a stream with a 2-channel and a 6-channel substream gives (the 5.1 fixtures).
for presentation in 2ch 6ch best; do
    run decode th_truehd_m51_s24.thd "th_m51_${presentation}.wav" truehd-presentation=$presentation
done

# The containers: each is written by forge, read back by forge's demux byte for byte, and read by
# FFmpeg to the PCM the bare stream gives it. libs/containers/ERRATA.md says that every layout is
# FFmpeg's (a single oracle) and names what no document backs.
for fixture in truehd_st48_s24.thd truehd_st96_s24.thd truehd_st192_s24.thd truehd_m51_s24.thd \
    truehd_mono48_s24.thd truehd_st44_s24.thd; do
    name="${fixture%.*}"
    src="th_$fixture"
    run mkv "$src" "th_$name.mkv"
    run demux "th_$name.mkv" "th_$name.mkv.thd"
    cmp -s "$src" "th_$name.mkv.thd" || {
        echo "demux of th_$name.mkv did not reproduce $src byte for byte" >&2
        exit 1
    }
    run_truehd_container_check "th_$name.mkv" "$src" truehd
    run probe "th_$name.mkv"
    run_truehd_probe_json_check "th_$name.mkv"
    run mp4 "$src" "th_$name.mp4"
    run demux "th_$name.mp4" "th_$name.mp4.thd"
    cmp -s "$src" "th_$name.mp4.thd" || {
        echo "demux of th_$name.mp4 did not reproduce $src byte for byte" >&2
        exit 1
    }
    run_truehd_container_check "th_$name.mp4" "$src" truehd
    run probe "th_$name.mp4" json=1
    run_truehd_probe_json_check "th_$name.mp4"
    run ts "$src" "th_$name.ts"
    run ts "$src" "th_${name}_bluray.ts" bluray
    cmp -s "th_$name.ts" "th_${name}_bluray.ts" || {
        echo "ts with and without the bluray profile differ for $src" >&2
        exit 1
    }
    run demux "th_$name.ts" "th_$name.ts.thd"
    cmp -s "$src" "th_$name.ts.thd" || {
        echo "demux of th_$name.ts did not reproduce $src byte for byte" >&2
        exit 1
    }
    run_truehd_container_check "th_$name.ts" "$src" truehd
    run probe "th_$name.ts"
    run_truehd_probe_json_check "th_$name.ts"
    # Blu-ray's own file, with an AC-3 core beside the TrueHD at the rates that a core can have.
    if [[ "$name" != *st44* ]]; then
        run ts "$src" "th_$name.m2ts" truehd-core=448
        run_truehd_container_check "th_$name.m2ts" "$src" truehd
        run probe "th_$name.m2ts"
        run_truehd_probe_json_check "th_$name.m2ts"
    fi
    # Remuxing one container into another goes through the same readers and writers. A transport
    # stream without a profile is Blu-ray's for TrueHD (remux once passed dvb, which ts refuses).
    run mkv "th_$name.mp4" "th_${name}_remux.mkv"
    run mp4 "th_$name.mkv" "th_${name}_remux.mp4"
    run remux "th_$name.mkv" "th_${name}_remux.ts"
    run demux "th_${name}_remux.ts" "th_${name}_remux.ts.thd"
    cmp -s "$src" "th_${name}_remux.ts.thd" || {
        echo "remux of th_$name.mkv to a transport stream did not reproduce $src byte for byte" >&2
        exit 1
    }
    # MAT: a raw burst file and an eight-channel WAV carrier both read back to the units, and the
    # whole bursts are FFmpeg's `spdif` output byte for byte (a last partial burst is padded here
    # and dropped by FFmpeg, so the comparison stops at FFmpeg's length).
    run spdif "$src" "th_$name.mat"
    run unspdif "th_$name.mat" "th_$name.mat.thd"
    cmp -s "$src" "th_$name.mat.thd" || {
        echo "unspdif of th_$name.mat did not reproduce $src byte for byte" >&2
        exit 1
    }
    run spdif "$src" "th_$name.mat.wav"
    run unspdif "th_$name.mat.wav" "th_$name.matwav.thd"
    cmp -s "$src" "th_$name.matwav.thd" || {
        echo "unspdif of th_$name.mat.wav did not reproduce $src byte for byte" >&2
        exit 1
    }
    count=$((count + 1))
    echo "[$count] truehd MAT bursts of $src equal ffmpeg's spdif muxer's"
    ffmpeg -v error -y -f truehd -i "$src" -c copy -f spdif "th_$name.ffmpeg.mat"
    ff_bytes=$(wc -c <"th_$name.ffmpeg.mat")
    if [[ "$ff_bytes" -gt 0 ]]; then
        cmp -s -n "$ff_bytes" "th_$name.mat" "th_$name.ffmpeg.mat" || {
            echo "th_$name.mat differs from ffmpeg's spdif output" >&2
            exit 1
        }
    fi
done

# --- TrueHD: the tone, silence, cut and transcode -------------------------------------------------
# sine and silence write a lossless stream when the output is named .thd; cut takes whole access
# units from one; transcode decodes one and encodes AC-3, E-AC-3 or AC-4.
run sine th_tone.thd 1 0 440 50
run silence th_silence.thd 1
run cut th_tone.thd th_tone_cut.thd 0.25 0.5
for name in th_tone th_silence th_tone_cut; do
    run decode "$name.thd" "$name.wav"
    run_truehd_bitexact_check "$name.wav" "$name.thd" truehd
done
run transcode th_tone.thd th_transcoded.ac3 192
run_ffmpeg_check th_transcoded.ac3
run transcode th_tone.thd th_transcoded.ac4 192
run decode th_transcoded.ac4 th_transcoded.wav

# The bitrate limit and the major sync spacing of the encoder, and the evolution frames an Atmos
# stream carries. FFmpeg refuses a restart header without a major sync ("Invalid nonrestart_substr"),
# so a stream spaced wider than its restarts is read by forge alone, with verify beside it.
run truehd-encode th_sine.wav th_paced.thd verify truehd-restart=8 truehd-major-sync=32 \
    truehd-bitrate=4000
run decode th_paced.thd th_paced.wav
cmp -s th_paced.wav th_sine.wav || {
    echo "forge's decode of th_paced.thd differs from its source" >&2
    exit 1
}
run truehd-atmos th_sine.wav th_objects.thd truehd-evo-frames=every:2
run decode th_objects.thd th_objects.wav
run_truehd_bitexact_check th_objects.wav th_objects.thd truehd

# --- HLS packed audio -----------------------------------------------------------------------------
# RFC 8216 section 3.4: a segment is an ID3v2 tag with a PRIV frame, then the elementary stream. The
# tag here is 73 bytes, with the timestamp owner HLS names, and a second one stands where a second
# segment would begin. The decode is the untagged stream's.
python3 - <<'PYEOF'
import pathlib
owner = b"com.apple.streaming.transportStreamTimestamp\0" + bytes(8)
frame = b"PRIV" + len(owner).to_bytes(4, "big") + bytes(2) + owner
tag = b"ID3\x04\0\0" + bytes([0, 0, 0, len(frame)]) + frame
data = pathlib.Path("enc_51.ac3").read_bytes()
size = 768 * 448 // 192  # one 448 kbit/s syncframe at 48 kHz
pathlib.Path("hls_packed.ac3").write_bytes(tag + data[: 8 * size] + tag + data[8 * size :])
PYEOF
run decode enc_51.ac3 hls_untagged.wav
run decode hls_packed.ac3 hls_packed.wav
run probe hls_packed.ac3
cmp -s hls_untagged.wav hls_packed.wav || {
    echo "the decode of HLS packed audio differs from its stream's own" >&2
    exit 1
}

# Refusals. Every command that does not read TrueHD says so by name and exits 1 (kExitUsage); the other
# transports' profiles do not apply to it; and an option a TrueHD run does not apply is refused, not
# dropped (a verification flag above all, which must never exit 0 without verifying). Each line names the command and the exit status it gave.
count=$((count + 1))
echo "[$count] truehd is refused by fmp4, by the dvb and atsc ts profiles, and when an option is not applied (metadata, normalize and qc refuse E-AC-3's options; cut, cat and transcode read TrueHD now, and decode applies verify-objects and channels=2)"
th_in=th_truehd_st48_s24.thd
for refused in "metadata $th_in th_refused.thd dialnorm=27" \
    "normalize $th_in th_refused.thd dialnorm=27" \
    "qc $th_in layout=rendered" "fmp4 $th_in th_refused_fmp4 24" \
    "ts $th_in th_refused.ts dvb" "ts $th_in th_refused.ts atsc" \
    "remux th_truehd_st48_s24.mkv th_refused.ts dvb" \
    "decode $th_in th_refused.wav verify-content" "decode $th_in th_refused.wav check-content" \
    "decode $th_in th_refused.wav syntax-trace=th_refused.trace" \
    "decode $th_in th_refused.wav programme=3" \
    "levels $th_in programme=1" "loudness $th_in programme=1" \
    "mkv $th_in th_refused.mkv mainid=1" "mp4 $th_in th_refused.mp4 asvc=1" \
    "ts $th_in th_refused.ts programme=1" "spdif $th_in th_refused.wav mainid=1"; do
    set +e
    # shellcheck disable=SC2086
    "$CLI" $refused >/dev/null 2>&1
    refused_status=$?
    set -e
    echo "  forge $refused -> exit $refused_status"
    [[ "$refused_status" -eq 1 ]] || {
        echo "forge $refused should exit 1 (usage), exited $refused_status" >&2
        exit 1
    }
done

# --- decode strict --------------------------------------------------------
# A decode that loses frames exits 0 and warns; with `strict` it writes what it could decode and exits 2
# when a frame or unit was lost after the first one decoded. An AC-3 stream with a damaged frame
# (concealed under conceal=), and a TrueHD stream with bytes in the middle that are not a unit (a lenient
# decode skips them), against the same streams undamaged.
run sine strict_clean.ac3 2 192 440 70 stereo
python3 - <<'PYEOF'
import pathlib
data = bytearray(pathlib.Path("strict_clean.ac3").read_bytes())
data[3 * 768 + 384] ^= 0xFF  # the middle of the fourth 768-byte syncframe
pathlib.Path("strict_damaged.ac3").write_bytes(data)
stream = bytearray(pathlib.Path("th_truehd_st48_s24_gap8.thd").read_bytes())  # copied by the loop above
offset = 0
for _ in range(11):
    offset += ((stream[offset] & 0xF) << 8 | stream[offset + 1]) * 2
stream[offset:offset] = b"\x5a" * 9
pathlib.Path("strict_junk.thd").write_bytes(stream)
PYEOF
count=$((count + 1))
echo "[$count] decode strict: exit 0 for a stream that loses nothing, 2 for one that lost a frame, and the output is the same"
"$CLI" decode strict_clean.ac3 strict_clean.wav strict >/dev/null
"$CLI" decode strict_damaged.ac3 strict_damaged.wav conceal=repeat >/dev/null
"$CLI" decode "th_truehd_st48_s24_gap8.thd" strict_gap8.wav truehd-check=lenient strict >/dev/null
"$CLI" decode strict_junk.thd strict_junk.wav truehd-check=lenient >/dev/null
for lossy in "strict_damaged.ac3 strict_damaged_strict.wav conceal=repeat strict" \
    "strict_junk.thd strict_junk_strict.wav truehd-check=lenient strict"; do
    set +e
    # shellcheck disable=SC2086
    "$CLI" decode $lossy >/dev/null 2>&1
    strict_status=$?
    set -e
    echo "  forge decode $lossy -> exit $strict_status"
    [[ "$strict_status" -eq 2 ]] || {
        echo "forge decode $lossy should exit 2 (input: frames were lost), exited $strict_status" >&2
        exit 1
    }
done
cmp -s strict_damaged.wav strict_damaged_strict.wav || {
    echo "decode strict wrote a different WAV from the decode without it" >&2
    exit 1
}
cmp -s strict_junk.wav strict_junk_strict.wav || {
    echo "decode strict of the TrueHD stream wrote a different WAV from the decode without it" >&2
    exit 1
}

# --- TrueHD encoding (iclforge::truehd::Encoder) --------------------------------------------------
# FFmpeg makes the sources, a different sine in each channel, with the speaker mask of the layout
# (forge reads the channels' meaning from it: 7.1 is FL FR FC LFE BL BR SL SR, which forge codes as
# L R C LFE Ls Rs Lrs Rrs, and both decoders give back in the mask's order; ERRATA 33). Every stream is
# held to three readings of the same samples: FFmpeg's read of the source WAV, FFmpeg's strict
# decode of forge's stream, and forge's own decode of it. The codec is lossless, so each pair is
# equal byte for byte. `verify` makes the encoder decode every access unit as it writes it.
thd_sines() { # out.wav rate channels layout pcm_codec
    local out="$1" rate="$2" channels="$3" layout="$4" pcm="$5" c merge=""
    local -a inputs=()
    for ((c = 0; c < channels; c++)); do
        inputs+=(-f lavfi -i "sine=frequency=$((300 + 110 * c)):sample_rate=$rate:duration=2")
        merge+="[$c]"
    done
    if [[ "$channels" -eq 1 ]]; then
        ffmpeg -v error -y "${inputs[@]}" -af "aformat=sample_fmts=s32" -c:a "$pcm" "$out"
    else
        ffmpeg -v error -y "${inputs[@]}" -filter_complex \
            "${merge}amerge=inputs=${channels},aformat=sample_fmts=s32:channel_layouts=${layout}" \
            -c:a "$pcm" "$out"
    fi
}

run_truehd_encode_case() { # name rate channels layout pcm_codec [forge options...]
    local name="te_$1" rate="$2" channels="$3" layout="$4" pcm="$5"
    shift 5
    thd_sines "$name.wav" "$rate" "$channels" "$layout" "$pcm"
    run truehd-encode "$name.wav" "$name.thd" verify "$@"
    run probe "$name.thd"
    count=$((count + 1))
    echo "[$count] truehd encode $name: ffmpeg's strict decode and forge's decode equal the source"
    ffmpeg -v error -y -i "$name.wav" -f s32le "$name.src.s32"
    truehd_ffmpeg_pcm "$name.thd" -f truehd >"$name.ffmpeg.s32"
    cmp -s "$name.src.s32" "$name.ffmpeg.s32" || {
        echo "ffmpeg's strict decode of $name.thd differs from the source samples" >&2
        exit 1
    }
    run decode "$name.thd" "$name.dec.wav"
    ffmpeg -v error -y -i "$name.dec.wav" -f s32le "$name.dec.s32"
    cmp -s "$name.dec.s32" "$name.ffmpeg.s32" || {
        echo "forge's decode of $name.thd differs from ffmpeg's strict decode" >&2
        exit 1
    }
}

run_truehd_encode_case st44_s24 44100 2 stereo pcm_s24le
run_truehd_encode_case st48_s24 48000 2 stereo pcm_s24le
run_truehd_encode_case st48_s16 48000 2 stereo pcm_s16le
run_truehd_encode_case st96_s24 96000 2 stereo pcm_s24le
run_truehd_encode_case st192_s24 192000 2 stereo pcm_s24le
run_truehd_encode_case mono48_s24 48000 1 mono pcm_s24le
run_truehd_encode_case m51_48_s24 48000 6 5.1 pcm_s24le
run_truehd_encode_case m51_48_s16 48000 6 5.1 pcm_s16le
run_truehd_encode_case m51_96_s24 96000 6 5.1 pcm_s24le
run_truehd_encode_case m71_48_s24 48000 8 7.1 pcm_s24le
run_truehd_encode_case m71_96_s16 96000 8 7.1 pcm_s16le

# Every encoder option once, on a stream each of which is read back as above: the restart interval,
# the prediction order, the matrix search, the 2-channel mode, the downmix presentations and their
# gains, and a peak rate the stream is allowed to break.
run_truehd_encode_case opt_restart 48000 2 stereo pcm_s24le truehd-restart=8 truehd-fir-order=0 \
    truehd-matrix=off truehd-stereo-mode=ltrt
run_truehd_encode_case opt_headphone 48000 2 stereo pcm_s24le truehd-restart=1 truehd-stereo-mode=headphone
run_truehd_encode_case opt_downmix 48000 6 5.1 pcm_s24le truehd-downmix=standard \
    truehd-downmix-gains=-6,-6,off,-6
run_truehd_encode_case opt_downmix71 48000 8 7.1 pcm_s24le truehd-downmix=standard
run_truehd_encode_case opt_rate 48000 6 5.1 pcm_s24le truehd-peak-rate=18000 truehd-rate-check=lenient \
    truehd-downmix=none

# The channel meaning of TH spec section 14.1, every field of every presentation set (provisional, no
# oracle until the DEE set: FFmpeg's encoder writes zeros). FFmpeg's strict decode must still give the
# samples, which holds its reader to the major sync's CRC over the new bytes, and forge's probe must
# give the values back.
thd_meaning_options=(truehd-dialnorm-2ch=40 truehd-dialnorm-6ch=27 truehd-dialnorm-8ch=24
    truehd-mix-level-2ch=33 truehd-mix-level-6ch=17 truehd-mix-level-8ch=49
    truehd-source-format-6ch=5 truehd-source-format-8ch=38 truehd-control-2ch=on truehd-control-6ch=off
    truehd-control-8ch=on truehd-heavy-drc-start-up-gain=-9 truehd-drc-start-up-gain=21)
run_truehd_encode_case opt_meaning51 48000 6 5.1 pcm_s24le truehd-restart=8 "${thd_meaning_options[@]}"
run_truehd_encode_case opt_meaning71 48000 8 7.1 pcm_s24le truehd-restart=8 \
    "${thd_meaning_options[@]}"
for case in opt_meaning51 opt_meaning71; do
    count=$((count + 1))
    echo "[$count] truehd probe of te_$case.thd gives the channel meaning back"
    "$CLI" probe "te_$case.thd" json=1 | python3 -c '
import json, sys
meaning = json.load(sys.stdin)["truehd"]["channel_meaning"]
sys.exit(0 if meaning["heavy_drc_start_up_gain"] == -9 and meaning["drc_start_up_gain"] == 21
         and meaning["distinct_in_stream"] == 1
         and [meaning["presentations"][name]["dialogue_norm"] for name in ("2ch", "6ch", "8ch")] == [40, 27, 24]
         and [meaning["presentations"][name]["mix_level"] for name in ("2ch", "6ch", "8ch")] == [33, 17, 49]
         and meaning["presentations"]["6ch"]["source_format"] == 5
         and meaning["presentations"]["8ch"]["source_format"] == 38
         and [meaning["presentations"][name]["control_enabled"] for name in ("2ch", "6ch", "8ch")] == [True, False, True]
         else 1)'
done

# `metadata` sets the same fields in a finished stream without re-encoding it: every major sync is
# rewritten under its CRC and nothing else changes. FFmpeg's strict decode of the patched stream must
# give what it gave for the original, forge's decode must equal its decode of the original, the probe
# must give the values, and a second pass with the same values must change no byte. FFmpeg's own
# streams and forge's.
for stream in th_truehd_m51_s24.thd th_truehd_st48_s24.thd th_truehd_st192_s24.thd \
    th_truehd_mono48_s24.thd th_truehd_st48_s16.thd te_m51_48_s24.thd te_m71_48_s24.thd; do
    patched="${stream%.thd}_meta.thd"
    again="${stream%.thd}_meta2.thd"
    run metadata "$stream" "${stream%.thd}_meta.thd" "${thd_meaning_options[@]}"
    count=$((count + 1))
    echo "[$count] truehd metadata $stream: ffmpeg's strict decode of the patched stream equals the original's"
    truehd_ffmpeg_pcm "$stream" -f truehd >"$stream.orig.s32"
    truehd_ffmpeg_pcm "$patched" -f truehd >"$patched.s32"
    cmp -s "$stream.orig.s32" "$patched.s32" || {
        echo "ffmpeg's strict decode of $patched differs from its decode of $stream" >&2
        exit 1
    }
    run decode "$stream" "$stream.orig.wav"
    run decode "$patched" "$patched.wav"
    cmp -s "$stream.orig.wav" "$patched.wav" || {
        echo "forge's decode of $patched differs from its decode of $stream" >&2
        exit 1
    }
    "$CLI" probe "$patched" json=1 | python3 -c '
import json, sys
meaning = json.load(sys.stdin)["truehd"]["channel_meaning"]
sys.exit(0 if meaning["distinct_in_stream"] == 1 and meaning["drc_start_up_gain"] == 21
         and meaning["presentations"]["6ch"]["dialogue_norm"] == 27
         and meaning["presentations"]["8ch"]["source_format"] == 38 else 1)'
    run metadata "${stream%.thd}_meta.thd" "${stream%.thd}_meta2.thd" "${thd_meaning_options[@]}"
    cmp -s "$patched" "$again" || {
        echo "a second metadata pass with the same values changed $patched" >&2
        exit 1
    }
done

# `normalize` measures each presentation of a finished stream and writes its dialogue norm, changing
# nothing else: FFmpeg's strict decode of the result must equal its decode of the original, and the
# probe must show a dialogue norm of 1 to 31 where the stream had 0. forge's own streams, which are
# long enough for the 400 ms blocks of a loudness measurement (the fixtures are 0.25 s).
for stream in te_st48_s24.thd te_m51_48_s24.thd te_m71_48_s24.thd; do
    normalized="${stream%.thd}_norm.thd"
    run normalize "$stream" "${stream%.thd}_norm.thd"
    count=$((count + 1))
    echo "[$count] truehd normalize $stream: ffmpeg's strict decode of the result equals the original's"
    truehd_ffmpeg_pcm "$stream" -f truehd >"$stream.orig2.s32"
    truehd_ffmpeg_pcm "$normalized" -f truehd >"$normalized.s32"
    cmp -s "$stream.orig2.s32" "$normalized.s32" || {
        echo "ffmpeg's strict decode of $normalized differs from its decode of $stream" >&2
        exit 1
    }
    "$CLI" probe "$normalized" json=1 | python3 -c '
import json, sys
presentations = json.load(sys.stdin)["truehd"]["channel_meaning"]["presentations"]
present = [p for p in ("2ch", "6ch", "8ch") if presentations[p]["in_stream"]]
sys.exit(0 if present and all(1 <= presentations[p]["dialogue_norm"] <= 31 for p in present) else 1)'
done

# `qc` of a TrueHD stream: the integrity gate passes forge's own streams (the FFmpeg-made ones pass it
# above), a preset gate it cannot meet is exit 6, and so is a flipped bit, which the lenient decode
# counts and the CRC and parity checks name. The spliced fixture fails the lossless check at its join
# by design (libs/truehd/ERRATA.md, question 20), which the gate reports.
for stream in te_st48_s24.thd te_m51_48_s24.thd te_m71_48_s24.thd; do
    run qc "$stream"
done
python3 - <<'PYEOF'
import pathlib
data = bytearray(pathlib.Path("te_m51_48_s24.thd").read_bytes())
offset = 0
for _ in range(10):
    offset += ((data[offset] & 0xF) << 8 | data[offset + 1]) * 2
data[offset + 60] ^= 0x04
pathlib.Path("te_m51_48_s24_damaged.thd").write_bytes(data)
PYEOF
cp "$TRUEHD_FIXTURES/truehd_cat_st48_s24.thd" th_truehd_cat_st48_s24.thd
count=$((count + 1))
echo "[$count] truehd qc exits 6 for a preset the stream misses, a flipped bit and a join, and not for forge's own stream"
for failing in "te_m51_48_s24.thd preset=ebu-r128-s2" "te_m51_48_s24_damaged.thd" "th_truehd_cat_st48_s24.thd"; do
    set +e
    # shellcheck disable=SC2086
    "$CLI" qc $failing >/dev/null 2>&1
    qc_status=$?
    set -e
    echo "  forge qc $failing -> exit $qc_status"
    [[ "$qc_status" -eq 6 ]] || {
        echo "forge qc $failing should exit 6 (a gate failed), exited $qc_status" >&2
        exit 1
    }
done

# The streams forge wrote, in the containers forge writes: encode straight into each, read it back
# with demux byte for byte, and by FFmpeg to the PCM the bare stream gives. The bare stream on
# stdout is the file's bytes.
for case in st48_s24 m51_48_s24 m71_48_s24; do
    bare="te_$case.thd"
    for container in mkv mp4 ts; do
        run truehd-encode "te_$case.wav" "te_$case.$container"
        run demux "te_$case.$container" "te_$case.$container.thd"
        cmp -s "$bare" "te_$case.$container.thd" || {
            echo "forge's truehd-encode into te_$case.$container did not carry the bare stream's units" >&2
            exit 1
        }
        run_truehd_container_check "te_$case.$container" "$bare" truehd
    done
    run spdif "$bare" "te_$case.mat"
    run unspdif "te_$case.mat" "te_$case.mat.thd"
    cmp -s "$bare" "te_$case.mat.thd" || {
        echo "unspdif of te_$case.mat did not reproduce $bare byte for byte" >&2
        exit 1
    }
done
count=$((count + 1))
echo "[$count] truehd-encode to stdout is the file's bytes"
"$CLI" truehd-encode te_st48_s24.wav - quiet >te_stdout.thd
cmp -s te_st48_s24.thd te_stdout.thd || {
    echo "forge truehd-encode to stdout differs from the file it writes" >&2
    exit 1
}

# A .mlp name gives an MLP stream. FFmpeg's strict decode and forge's decode must both give the source
# samples. The sources are whole access units long, so the last unit has no fill samples after them.
for name in te_st48_s24 te_st48_s16 te_m51_48_s24; do
    run truehd-encode "$name.wav" "$name.mlp" verify
    run probe "$name.mlp"
    count=$((count + 1))
    echo "[$count] mlp encode $name: ffmpeg's strict decode and forge's decode equal the source"
    truehd_ffmpeg_pcm "$name.mlp" -f mlp >"$name.mlp.ffmpeg.s32"
    cmp -s "$name.src.s32" "$name.mlp.ffmpeg.s32" || {
        echo "ffmpeg's strict decode of $name.mlp differs from the source samples" >&2
        exit 1
    }
    run decode "$name.mlp" "$name.mlp.wav"
    ffmpeg -v error -y -i "$name.mlp.wav" -f s32le "$name.mlp.dec.s32"
    cmp -s "$name.mlp.dec.s32" "$name.mlp.ffmpeg.s32" || {
        echo "forge's decode of $name.mlp differs from ffmpeg's strict decode" >&2
        exit 1
    }
done

# What the encoder does not write, and an output it has no name for, are usage errors (exit 1).
count=$((count + 1))
echo "[$count] truehd-encode refuses MLP with a downmix, an unknown output, an unsupported rate and options it does not apply"
ffmpeg -v error -y -f lavfi -i "sine=frequency=440:sample_rate=32000:duration=1" -c:a pcm_s24le te_32k.wav
for refused in "truehd-encode te_st48_s24.wav te_refused.mlp truehd-downmix=standard" "truehd-encode te_st48_s24.wav te_refused.wav" \
    "truehd-encode te_32k.wav te_refused.thd" \
    "truehd-encode te_st48_s24.wav te_refused.thd src=te_st48_s24.wav" \
    "truehd-encode te_st48_s24.wav te_refused.thd dialnorm=27" "truehd-encode te_st48_s24.wav te_refused.thd map=0:0"; do
    set +e
    # shellcheck disable=SC2086
    "$CLI" $refused >/dev/null 2>&1
    refused_status=$?
    set -e
    [[ "$refused_status" -eq 1 ]] || {
        echo "forge $refused should exit 1 (usage), exited $refused_status" >&2
        exit 1
    }
done

# --- TrueHD Atmos (forge truehd-atmos, libs/truehd/ERRATA.md entries 61 to 64) --------------------
# 12 object channels (the LFE first) and a 7.1 bed, coded as substream 3 and substreams 0 to 2. FFmpeg
# reads substreams 0 to 2 and leaves substream 3 alone, so its strict decode is the bed forge decodes
# (best presentation), in the WAV order; forge's decode of all four substreams is the objects
# it was given, byte for byte. CI has no other decoder that reads substream 3.
thd_sines ta_objects.wav 48000 12 7.1.4 pcm_s24le
thd_sines ta_bed.wav 48000 8 7.1 pcm_s24le
printf '0 0.0  0.9 0.5 0.0  1.0 0.0\n0 1.0  0.1 0.5 0.0  1.0 0.0\n' >ta_paths.txt
run_truehd_atmos_case() { # name [forge options...]
    local name="ta_$1"
    shift
    run truehd-atmos ta_objects.wav "$name.thd" verify "$@"
    run probe "$name.thd"
    count=$((count + 1))
    echo "[$count] truehd atmos $name: ffmpeg reads the 7.1 bed, forge reads the bed and the objects"
    truehd_ffmpeg_pcm "$name.thd" -f truehd >"$name.ffmpeg.s32"
    run decode "$name.thd" "$name.bed.wav"
    ffmpeg -v error -y -i "$name.bed.wav" -f s32le "$name.bed.s32"
    cmp -s "$name.bed.s32" "$name.ffmpeg.s32" || {
        echo "forge's decode of $name.thd's bed differs from ffmpeg's strict decode" >&2
        exit 1
    }
    run decode "$name.thd" "$name.all.wav" truehd-presentation=all
    ffmpeg -v error -y -i ta_objects.wav -f s32le "$name.objects.src.s32"
    ffmpeg -v error -y -i "$name.all.wav" -f s32le "$name.objects.dec.s32"
    cmp -s "$name.objects.src.s32" "$name.objects.dec.s32" || {
        echo "forge's decode of $name.thd's objects differs from the WAV they came from" >&2
        exit 1
    }
}
run_truehd_atmos_case fan
run_truehd_atmos_case path ta_paths.txt
run_truehd_atmos_case bed truehd-bed=ta_bed.wav
run_truehd_atmos_case all_objects truehd-objects-lfe=off truehd-restart=8

# The objects of a stream: the channels as WAVs, placed on a layout, and the bed alone as an ADM master
# where ADM is built.
count=$((count + 1))
echo "[$count] truehd atmos objects_dir and truehd-render= read substream 3's object layer"
rm -rf ta_objects_dir
run decode ta_fan.thd ta_fan.objects.wav ta_objects_dir truehd-presentation=all
[[ -f ta_objects_dir/object_11.wav ]] || {
    echo "decode did not write the object channels of ta_fan.thd" >&2
    exit 1
}
run decode ta_fan.thd ta_fan.rendered.wav truehd-presentation=all truehd-render=L,R,C,LFE,Lrs,Rrs,Ls,Rs
# Past the headers: the render states no channel mask, since its order is the one asked for.
cmp -s -i 68 ta_fan.bed.wav ta_fan.rendered.wav || {
    echo "the render of ta_fan.thd's objects is not its bed" >&2
    exit 1
}

# What substream 3 cannot carry is a usage or input error.
count=$((count + 1))
echo "[$count] truehd-atmos refuses one channel, another rate, a bed of the wrong shape and objects without substream 3"
ffmpeg -v error -y -f lavfi -i "sine=frequency=440:sample_rate=48000:duration=1" -c:a pcm_s24le ta_mono.wav
for refused in "truehd-atmos ta_mono.wav ta_refused.thd" "truehd-atmos te_st48_s24.wav ta_refused.wav" \
    "truehd-atmos ta_objects.wav ta_refused.thd truehd-bed=te_st48_s24.wav" \
    "decode te_st48_s24.thd ta_refused.wav ta_refused_dir" \
    "decode te_m71_48_s24.thd ta_refused.wav ta_refused_dir truehd-presentation=all"; do
    set +e
    # shellcheck disable=SC2086
    "$CLI" $refused >/dev/null 2>&1
    refused_status=$?
    set -e
    [[ "$refused_status" -eq 1 || "$refused_status" -eq 2 ]] || {
        echo "forge $refused should exit 1 or 2, exited $refused_status" >&2
        exit 1
    }
done

# --- A Forge project file, run as the commands it stands for (apps/shared/project) --------------
# `forge project` reads a .forgeproj and runs the line the Forge GUI's command bar shows for it, so
# its own code is the file's reader and the translation, and everything after is the encoder this
# matrix has already run. The one project in the repository is the karaoke example's (its four parts
# beside it, and the stream it makes committed next to it): the matrix asks for that stream again,
# holds it to the committed bytes, and to FFmpeg's strict decode. `print` shows the commands and
# runs none of them. PROJECT_EXAMPLE is resolved at the top, before the `cd` to the work directory.
run project "$PROJECT_EXAMPLE/auld-lang-syne.forgeproj" project_karaoke.ac3
cmp -s "$PROJECT_EXAMPLE/auld-lang-syne.ac3" project_karaoke.ac3 || {
    echo "forge project did not reproduce examples/karaoke/auld-lang-syne/auld-lang-syne.ac3 byte for byte" >&2
    exit 1
}
run_ffmpeg_check project_karaoke.ac3
run project "$PROJECT_EXAMPLE/auld-lang-syne.forgeproj" print

# --- A lyrics file written as UTF-8 LRC (forge lyrics-to-lrc) -----------------------------------
# The command is libs/lyrics' reader and its LRC writer, with no stream in it. The karaoke
# example's word-timed file goes through once, and what that wrote goes through again: a file the
# writer made must read back to the same file, or a player given the converted lyrics and one
# given the original would not show the same words at the same times. A second write to a name
# that is there is refused without overwrite=1 (exit 3), so the second pass has a name of its own.
run lyrics-to-lrc "$PROJECT_EXAMPLE/auld-lang-syne.lrc" lyrics_once.lrc
run lyrics-to-lrc lyrics_once.lrc lyrics_twice.lrc
cmp -s lyrics_once.lrc lyrics_twice.lrc || {
    echo "forge lyrics-to-lrc did not write the file it had written back as the same file" >&2
    exit 1
}

echo "codec matrix: $count commands completed cleanly in $WORKDIR"
