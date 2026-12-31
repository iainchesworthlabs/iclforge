# iclforge::truehd: where the specification and the streams disagree

"TH spec" is the owner's *Dolby TrueHD (MLP) Reference Specification*, v3.5, except §15, which is v3.6's (section numbers are v3.3's, except §16.3.3 (v3.4), §17 (v3.5) and §15 (v3.6)). Every entry below is a place where the specification is silent, contradicts itself or disagrees
with the streams FFmpeg 6.1.1's `truehd` and `mlp` encoders write (and its decoder reads). The streams decide:
FFmpeg's decoder decodes them, and the codec is lossless, so a reading that decodes all of them sample for sample
is the reading in use. Where a reading is forced by the streams and the specification is silent, it is marked
**provisional, owner to confirm**. Where no stream has the feature the library implements the specification as
written and says so (**no oracle**).

The scripts quoted as evidence (`explore27.py`, `dumpms.py`, `endmark.py`, `dump_struct.py`, `tail.py` and the like) are the
exploration scripts of the T1 work and are not in the tree; the checks that stay are
`tools/references/truehd_syntax.py` (the independent Python transcription) and
`tools/checks/verify_truehd_interop.py` (FFmpeg's strict decode against this library's, on the FFmpeg-made fixtures and,
with `--handbuilt`, on the hand-built streams, whose manifest says what FFmpeg does with each).

## Open questions for the owner

1. **The evolution payload (TH spec §16.3, §16.6).** Since v3.4 the payload is an outer Thrift container that carries
   the typed payload entries (the object audio metadata, §16.3.2) and a nested `ContentSignature` (`pace-ccjf1`).
   §16.3.3 then lists as **not yet confirmed**: the outer container's field IDs ("are the payload entries a list
   field alongside the ContentSignature, or a field within it using higher field IDs?"), the digest scope ("it
   likely covers the serialized payload entries only ... The exact scope needs confirmation"), and whether each
   frame carries its own full ContentSignature or the certificate chain is sent once. The specification's owner
   does not know these either, so the answer has to come from a stream or from the encoder. What is on the wire? Until this is answered
   the library carries the extra data as bytes (`DecodedAccessUnit::extra_data`) and phase T2b writes nothing.

   ETSI TS 103 420 (V1.2.1, public) is the document the owner names for the object data. Its scope is E-AC-3 only: it
   specifies the object audio metadata (OAMD) syntax (§5, EMDF payload id 11) and the JOC tool (§6, payload id 14), and the
   text does not mention TrueHD or MLP. The owner's v3.5 §15 and §16.3.2 list OAMD as typed payload entry 0x0B (11) with
   field names that overlap §5's (`multiple_bed_instances_present`, the intermediate spatial format, the object info block
   count), which fits the entry being the same OAMD payload that `libs/ac3` already reads and writes for E-AC-3. The owner
   said on 2026-10-29 that the object data follows TS 103 420. That settles the syntax of the entry, if it was meant that
   way; it does not settle what this question asks (the outer container's field IDs, the digest scope, one signature per
   frame or per stream), and TS 103 420 does not either. Nothing is written until the owner confirms the reading.

   v3.6 (2026-10-29) adds a second description of the same bytes: §15.4 gives the evolution frame as a bit-level container (the EMDF
   container of ETSI TS 102 366 with renamed fields), and §16.3 still says Thrift. v3.6 does not relate the two. The comparison is in
   "Atmos, spec v3.6" below; the container question is now question 22, and this question's digest scope and signing granularity stay open.
2. **The 16-channel extension of the channel meaning (§14.2).** TH spec v3.9 §14.2 answers the unit (TH-2): `extra_channel_meaning_length`
   is 4 bits and the body is (value + 1) 16-bit words, 2 to 32 bytes, read from DEE's channel meaning reader. The library still finds
   the size by the CRC, now trying the two sizes the length gives first (the nibble inside the first word of the body, or the
   body after the nibble, which takes one more word) and then the old search, and reports `body_words()`, whether the confirmed size
   is one of those two (`size_from_length`) and which (`nibble_in_body`). Not said, and no stream has one (**no oracle**): where the
   4-bit length sits against the first word of the body, whether the CRC follows on a 16-bit boundary as the library assumes, and what
   "extended_substream" is in the field list (the library takes `extended_substream_info != 0`). `forge probe DISC detail=structure`
   prints the length and the size the CRC confirmed (section H); `test_access_unit.cpp` builds both placements. **Length confirmed by
   TH spec v3.9 §14.2; the placement is question 44.**
3. **Terminators (§3.5, §16.5).** TH spec v3.9 §3.5 and §16.5.4 answer it (TH-3): DEE writes terminatorA (`0xD234E` or `0x348D3`)
   after the segments of substreams 0 to 2 and terminatorB (`0x1234`) after substream 3 in a pass that can be switched off, so a stream
   has them or has none and a decoder accepts either; the 12-bit count after terminatorA is a real field, `zero_samples`, gated by
   `zero_samples_indicated` in DEE (its width not isolated: the library keeps 12 bits, which FFmpeg's end-of-stream marker shows,
   ERRATA 14); the end-of-stream marker `0xD234D234` is another thing. The decoder takes either pattern of terminatorA with its count
   as the last 32 bits of a segment, and terminatorB at once after the last block or as the last 16 bits of the segment of substream 3
   (entry 46). Open: where in the segment DEE puts terminatorA relative to the padding (the library takes the end of the segment and
   FFmpeg-made streams agree; a terminator right after the last block is counted and refused in strict mode), and the width of
   `zero_samples`. A disc's stream settles it: `forge probe DISC detail=structure` counts what follows the last block of every
   substream's segments (section H).
   **The player's rules for the ending (2026-11-06).** The DEE findings report spec-answers-2026-11-04 D10 holds, verified against a licensed player,
   that the word is legal only as `0xD234E000 | zero_samples` or `0xD234D234`, may be absent, may not be in an access unit that is not the last (status
   0xE5), and that anything else after the last block of the last unit is refused (0xBF) and so is a count of 4096 or more (0x98). `forge qc` and the
   Forge window's QC fail a stream on these three and the decoder is unchanged (`forge probe detail=checks` prints the counts). All 147 streams of the
   gold set pass. Not looked at: terminatorB (`0x1234`, substream 3), and `0xD234D234` in a unit that is not the last. The report does not list the
   shifted pattern `0x348D3` that the decoder takes as terminatorA, and `qc` counts it as the decoder does.
4. **Which presentation `forge decode` gives for a stream with the sixteen-channel substream.** The library's
   default (`Presentation::kBest`) is the highest of substreams 0 to 2, the 7.1 bed; `kAll` reads substream 3.
5. **Noise generator 1 (§17.3, §17.4).** Answered by TH spec v3.7 §17.4 (2026-10-29), which supplies the 256-entry table. The decoder
   now decodes restart sync 0x31EB, matrix noise shifts included, and LSB bypass under it (entry 44 says how, and which details v3.7
   leaves open: question 43). Generator 0 (`noise_type` 0, sync 0x31EA) is decoded from §17.2 (entry 23). Also asked, for generator 0:
   is `seed_shr7` in §17.2 a 32-bit or a 16-bit value? The recurrence gives different sequences (bits 16 and up of the new state).
   FFmpeg's decoder reads it as 16 bits: on the hand-built `hb_noise_generator_0` its strict decode equals the library's over the whole
   stream (3200 values, the first restart interval's 1280 among them) with `shr7 = (seed >> 7) & 0xFFFF`, while the 32-bit reading
   diverged at the third noise sample. The library reads 16 bits. TH spec v3.7 §17.2 says the same (`seed_shr7` is 16 bits, TH-5):
   confirmed by TH spec v3.7 §17.2. **Not scored by DEE:** with `truehd-reading=seed-shr7-32` not one of the 142 legs and 3 long legs changes status or figures, so no DEE stream draws on generator 0's noise channels and the mark stays (it needs a stream that does: a disc or a hand-built one). Evidence: `python3 tools/checks/verify_truehd_interop.py
   --handbuilt` (`hb_noise_generator_0`).
6. **The lossless check's channel shift (§7.3).** Entry 12: the fold shifts a sample by its channel. The FFmpeg-made
   streams cannot say whether that is the output position or the matrix channel `ch_assign` names, because their
   `ch_assign` is the identity. FFmpeg's decoder shifts by the matrix channel an output channel takes (entry 42 says which way `ch_assign` reads): its strict decode of a stream
   built with a permuted `ch_assign` and the position shift says `Lossless check failed - expected 23, calculated ec`
   (the first `hb_matrices.thd`, its major sync patched to a channel assignment FFmpeg accepts), and 0xEC is the fold
   shifted by the matrix channel. The committed `hb_matrices` carries 0xEC and FFmpeg decodes it to the stream's signal
   (`python3 tools/checks/verify_truehd_interop.py --handbuilt`). The library follows FFmpeg, in decoder and encoder through
   one helper (`lossless_fold_step`). TH spec v3.9 §7.3 answers it: the shift is by the matrix channel, `mat_ch = ch_assign[out_ch]`,
   the sample masked to 24 bits after `output_shift`, the fold since the previous restart header, the first header after a start or
   seek checking nothing (TH-6). **Confirmed by TH spec v3.9 §7.3, by four Blu-ray discs (six streams: every lossless-check interval of substreams 0 to 2 passes) and by the DEE set.** With the output shift indexed by output position (`truehd-reading=shift-by-position`) 32 of the 87 PASS legs of 2026-10-31 (every one with a 6 or 8 channel substream) stop being the source, 44 legs FAIL and 4,961 of 34,600 lossless-check intervals fail; with the fold by position (`fold-by-position`) the samples are unchanged and 13,320 intervals in 77 legs fail the stream's own check; with the library's reading none of the 34,600 fails. A Blu-ray stream with a permuted `ch_assign` fits the matrix channel for both this fold and `output_shift`
   (entry 43); entry 45 has the rest.
7. **Negative `output_shift` (§8.2).** The field is signed; the streams FFmpeg writes have none. TH spec v3.9 §8.2.1 answers it
   (TH-7): the field is a signed 4-bit value in [-8, +7] and a negative one is an arithmetic right shift, which DEE writes to gain
   headroom (FFmpeg's decoder does not apply it: it forces the shift to zero). The library shifts right (arithmetically) for a negative
   value; `hb_output_shift_negative` holds it (FFmpeg's decode of that stream differs from the signal, and the manifest says so).
   **Confirmed by TH spec v3.9 §8.2.1.**
8. **IIR state (§9.2, §9.5).** The streams FFmpeg writes never send `new_states`. TH spec v3.9 §9.2 answers it (TH-8): each value is
   loaded as `sbits(state_bits) << state_shift` and becomes the IIR history at lag i + 1. The library loads it so (`read_filter`
   scales when it reads; the history takes the scaled value), which an earlier version of this entry described wrongly as unscaled.
   `hb_iir_state` holds it with a non-zero `state_shift` and FFmpeg's strict decode of it equals the signal. **Confirmed by TH spec
   v3.9 §9.2.**
9. **The block data CRC (§8.1, App. B).** Polynomial 0x63; the initial value and the bytes covered are not given and
   no stream FFmpeg writes sets `data_check_present`. The library checks `block_data_bits` (the length, entry 21) and does
   not check the CRC; FFmpeg's strict decode of `hb_data_check`, whose CRC byte is zero, does not object either.

10. **Heavy DRC (§7.1, §12.2).** The restart header is listed with `heavy_drc_present` and, when set, a 9-bit gain and a
    3-bit time. The streams' header has no room for them where the specification puts them (entry 7: its fields after
    `lossless_check` replace reserved bits the streams have), so where they sit cannot be told, and a header that
    sets the bit may be longer than any stream here. The library reads the 16 bits as `tail` and writes nothing for
    heavy DRC; the directory's standard DRC word (§12.1) is read and carried (entry 18). Please give the layout, or
    a DEE stream that sets `heavy_drc_present`. A disc's stream shows whether the 16 bits that end the fixed part are ever non-zero:
    `forge probe DISC detail=structure` (section H).
11. **Where a bypassed LSB comes from (§10.2, §17.1, §17.5).** Answered by TH spec v3.7 §10.2.1 and §17.5 (2026-10-29): with
    `lsb_bypass` set the block data carries one explicit LSB per sample for that matrix, read in sample order, and it has nothing to do
    with the noise generators or `noise_type`. That is the reading the library had (one bit a sample, for each matrix with the flag, from
    the sample data before the channels' residuals, added to the matrix output after the quantiser mask), now confirmed by TH spec
    v3.7 §10.2.1 and also decoded under restart sync 0x31EB, which it used to refuse (`hb_noise_type1_lsb_bypass`). The twelve FFmpeg
    streams whose matrix sets the flag (every 24 bit stereo stream; `python3 tools/checks/check_truehd_coverage.py --list`) decode
    exactly as FFmpeg's decoder does.
12. **The scale of `peak_data_rate` (§4.4, ERRATA 30).** The specification said raw x 200 x a rate multiplier; FFmpeg's
    streams hold raw values that make raw x rate / 16 equal 9.6 Mbps at every rate. TH spec v3.9 §4.4 answers it (TH-12): the unit is
    bits per second, `(raw x group 1 sample rate + 8) >> 4`, with no x 200 factor (raw 6000 at 48 kHz is Blu-ray's 18 Mbit/s); the
    field feeds a player's buffer model and changes no decoding. The encoder writes raw = peak_data_rate_bps x 16 / rate rounded down
    (18 Mbps by default, Blu-ray's), the largest value whose rate does not exceed the declared one, and keeps the stream within it;
    `MajorSync::peak_data_rate_bps()` and `forge probe` (text and the JSON member `peak_data_rate_bps`) give the rate.
    **Confirmed by TH spec v3.9 §4.4.**
13. **The lower presentations of a 6 or 8 channel stream (§2.2, §10.5, ERRATA 31).** FFmpeg's encoder writes no downmix:
    substream 0 holds L and R as they are. The encoder does the same by default (`DownmixMode::kNone`) and can write
    the 2, 6 and 8 channel presentations as downmixes that the later substreams' matrices undo
    (`DownmixMode::kStandard`). Which does a Blu-ray authoring flow expect, and with which gains and limiter?
14. **FIR order at 176.4 and 192 kHz (§9.6, ERRATA 35).** The specification limits substream 0 to order 4 there; FFmpeg's
    encoder writes order 7. The encoder follows the specification and writes streams about 5 % larger than FFmpeg's.
15. **`substream_info` and `extended_substream_info` for three substreams (§4.5, §6.4, ERRATA 17).** The encoder writes 0x3C
    and 0 for a stream of three substreams because that is what FFmpeg's streams have for two. FFmpeg's decoder
    accepts them; nothing shows what a Blu-ray player expects.
16. **A WAV's channel mask as TrueHD channels (§13.1; `forge truehd-encode`).** The specification names the channels (L, R,
    C, LFE, Ls, Rs, Lvh, Rvh, Lc, Rc, Lrs, Rrs, Cs, Ts, ...) and gives no positions, and a WAV names speakers by position.
    The command reads the mask this way: FL FR FC LFE are L R C LFE, SIDE_LEFT and SIDE_RIGHT are Ls Rs, BACK_LEFT and
    BACK_RIGHT are Lrs Rrs when the file also has side speakers (the usual 7.1 mask) and Ls Rs when it has none (the usual 5.1
    mask is front, LFE and back), FRONT_LEFT_OF_CENTER and its right are Lc Rc, BACK_CENTER is Cs, TOP_CENTER is Ts, and
    TOP_FRONT_LEFT, TOP_FRONT_CENTER and TOP_FRONT_RIGHT are Lvh, Cvh and Rvh. The top back speakers have no TrueHD channel
    and are refused. A file with no mask is taken in the order of the default layout for its count (L R C LFE Ls Rs Lrs Rrs). Is that
    the reading a disc authoring flow expects, in particular Ls Rs for a 5.1 whose WAV says back, and Lvh Rvh for the front
    heights? **Provisional, owner to confirm.**
17. **The speakers of the loudness measurement (§13.1; `forge loudness`).** The BS.1770-5 Annex 3 weights are keyed on
    speakers, so each TrueHD channel is given one: L, R, C, LFE, Ls, Rs, Lrs, Rrs, Cs, Lw, Rw and LFE2 the speakers of the same
    name, Lvh and Rvh the top front pair, Cvh the top front centre, Ts the top centre, Lc and Rc the screen pair, Lsd and Rsd
    the side surrounds. The last six are the nearest speaker and nothing in the specification supports them (**provisional,
    owner to confirm**). A stream whose major sync does not name the channels for its count (the assignment has fewer
    speakers than the channels) is refused by `loudness` and measured by `levels`, which needs no weights.

18. **Filter histories across a restart (§7.1, §9.4, §9.5; entry 13).** §7.1 says a restart "resets all codec state". FFmpeg's
    decoder keeps the FIR and IIR filters' histories across a restart, and the library follows it. The evidence is a
    stream that filters from the first sample after a restart: the hand-built `hb_filters`, `hb_extra_data`,
    `hb_drc_word` and `hb_lsb_bypass` (and `hb_marker_last`, `hb_noise_type1`, `hb_data_check`, which share the coding)
    decode to the same samples in FFmpeg's strict decode and in the library when the histories run on; a library that
    zeroed them differed from the first sample of the second interval, by the contribution of the previous interval's
    last samples. Streams from FFmpeg's encoder are not affected, because their first block after a restart is not
    filtered and fills the history before the first filtered sample. Does the specification mean the history to
    survive, or does a restart zero it and FFmpeg differ from the reference decoder? **Provisional, owner to confirm.** TH spec v3.9 §9.6 says the histories survive (TH-18). **Not scored by DEE:** with `truehd-reading=zero-histories` not one of the 142 legs, nor one of the three 300 s legs (about 2,800 restart intervals in each), changes status or figures, so no DEE stream filters from the first sample after a restart; the mark stays until a stream does (the hand-built ones, in FFmpeg's decode).
    Evidence: `python3 tools/checks/verify_truehd_interop.py --handbuilt` (the FFmpeg leg for the hand-built set).

19. **The length of the extra data (§16.1, §16.2, §16.8).** `extra_data_length` is "in 16-bit words" (§16.1, §16.2). §16.8's
    capacity rule, `(extra_data_length + 1) x 16 >= evo_frame_byte_length x 8 + 40`, reads as the words of the whole extra data
    less one (a frame of 3 words carries 2), and the encoder and the hand-built writer write that; the writer first wrote the
    whole count. FFmpeg ignores the field: its strict decode of `hb_extra_data` returns the same samples with the length changed
    by -1 and +5 and with a wrong check nibble (`python3 tools/checks/probe_truehd_extra_length.py`), so no oracle decides it.
    TH spec v3.9 §16.2 answers it (TH-19): the field counts the 16-bit words after the header word, so the region is `length + 1`
    words, and the four nibbles of the header word (the check nibble and the three of the length) XOR to 0xF; the library's check
    nibble used to be the XOR of the length's three nibbles without the 0xF, which only agreed with itself. It is now
    `nibble_2 ^ nibble_1 ^ nibble_0 ^ 0xF`, in the library, the encoder, the fuzz mutator, the Python references and the 135 vectors of
    `testdata/truehd/evolution`. A header word of zero (nibble and length both zero) is the padding-only form: exempt from the rule
    and reported as `ExtraData::padding_only`. **Confirmed by TH spec v3.9 §16.2 and by the owner's discs.** DEE has no option for the extra data and the owner has no Atmos master that scores a leg of it, so the owner decided (2026-10-31) that the discs are the evidence: `forge probe detail=format` of 60 s of each of six Atmos streams from four discs (*Blade Runner 2049*, *Dune: Part Two* three times, *The Lord of the Rings: The Two Towers*, a Hans Zimmer concert disc) reads 11,376 extra-data regions, and in every one the check nibble, the framing, the parity byte and `evo_reserved` are right and the §16.8 capacity rule holds with the length as the words after the header word.

20. **The lossless check across a join (§7.3; entry 12).** Two streams of one format joined end to end
    (`testdata/truehd/truehd_cat_st48_s24.thd`): the second stream's first restart header
    carries a lossless check that checks nothing (entry 12). The library reads it as the check of the first stream's last
    interval, finds it wrong and, strict, stops at the join; lenient, it counts the failure and decodes on, to the samples
    FFmpeg's strict decode returns (FFmpeg logs "Lossless check failed - expected 00, calculated e7" as a warning and goes
    on: `-xerror` does not make it fatal). Should a decoder skip the check at a major sync that starts a new stream, and how
    is that told? Recommendation: keep the strict stop, since one file holding two streams is not a disc's stream, and
    document `truehd-check=lenient` for it. Evidence: `python3 tools/checks/verify_truehd_interop.py --forge forge`.

21. **An option that a TrueHD run does not apply (`forge`).** `forge` has one
    option vocabulary for every command, and a run on TrueHD or MLP applies few of the options in it. The rest were accepted
    and dropped with exit 0: on `decode` `channels=2`, `drc=0.5`, `programme=3`, `verify-content` and the objects directory,
    on `truehd-encode` `src=`, `dialnorm=` and `map=`, on `ts`, `mkv`, `mp4` and `spdif` `mainid=`, `asvc=` and
    `programme=`. A verification flag that is dropped passes without verifying anything, and a second source that is dropped
    is a stream that is not what was asked for. E-AC-3 refuses `verify-content` and `syntax-trace=` by name instead. The rule
    now applied, **provisionally**: a TrueHD or MLP run refuses by name, with a usage error (exit 1), every option it does
    not apply, and says which it does (`decode`, `levels` and `loudness` apply `truehd-presentation=` and `truehd-check=`;
    `truehd-encode` its `truehd-*` options and `verify`; `probe` `json=` and `detail=evolution`, `structure` and `format` (`detail=frames` and `blocks` have no TrueHD form yet); `mkv`,
    `mp4`, `ts`, `spdif` and `remux` none; `quiet` and `verbose` always). `decode` also refuses an objects directory and an ADM
    path, which would never be written. The only options warned about are the choices between ways of computing a transform
    (`fast-mdct`, `fast-imdct`, `mode=`), which cannot change the output or any verdict of a codec that has no transform, and
    the two `truehd-` options on a stream that is not TrueHD, as before. **Update:** `decode` now also applies `verify-objects`, `gate-objects` and `signing-key=`, and `metadata` applies `sign-objects` and `signing-key=` (the per-frame evolution tag of `iclforge::truehd::signing`, docs/concepts/object-signing.md); `sign-objects` on any other TrueHD command and `verify-objects` on `probe` stay refused by name. Not covered: `demux`, `unspdif` and the positional
    arguments a command does not read, which `forge` ignores for every codec. Refuse, warn, or refuse only some? Recommendation:
    refuse, and warn only where the option cannot change the output or any verdict, so that a verification flag or a second
    source is never dropped. **Provisional, owner to confirm.**

22. to 39. The questions v3.6's Atmos section raises (the container, the coding of variable-length numbers, the program assignment, the
    element framing, timing, channel accounting and the rest) are numbered in "Atmos, spec v3.6" below, with what the public standard says
    and a recommendation for each. Section H there says which fields of `forge probe DISC detail=format` answer questions 2, 3, 10 and 11
    above and the Atmos ones, for the owner to run on a disc's stream.

40. **The word length of an MLP stream (§1.4, §5.2; FFmpeg's decoder).** An MLP major sync declares the word length of
    its output (group 1: code 0 is 16 bits, 1 is 20, 2 is 24); a TrueHD stream has no such field. FFmpeg's decoder writes
    a 16-bit MLP stream as 16-bit samples (`ffprobe`: `s16`, 16 bits per raw sample) and every other stream as 24. The
    library returns the 24-bit value a stream decodes to. A stream that is what it declares never shows the difference,
    since the samples of a 16-bit stream have eight zero bits below them, but a stream whose coded samples have a bit set
    below its declared width does: the differential fuzzer's first finding was `mlp_st44_s16.mlp` with two bytes of audio
    changed (the checks put right), whose right channel decoded to 80256 in the library and 80128 in FFmpeg. TH spec v3.9 §7.4
    answers it (TH-21): the declared word width is informational, not a mask; a decoder SHALL NOT clear the bits below bit 8 of a
    stream that declares 16-bit words, since the codec is lossless and the only mask in the codec is the quantiser's. That is what
    the library does; `hb_mlp_word16` holds it (FFmpeg's decode of that stream differs, as the manifest says) and
    `libs/truehd/fuzz/differential_oracle.hpp` still clears the bits on the library's side before it compares with FFmpeg, which it
    could stop doing for a different reason: FFmpeg is then the one that differs. Evidence:
    `libs/truehd/fuzz/regressions/fuzz_differential_truehd_decode/` (replay it with `ICLFORGE_DIFF_MEASURE_ONLY=1` to see the
    outcome). **Confirmed by TH spec v3.9 §7.4.**

41. **A `ch_assign` that is not a permutation (§7.4, entry 42).** §7.4 said only that each value is at most `max_matrix_chan`. A
    stream whose values repeat leaves an output channel with no matrix channel. The decoder refuses it (`kBadParameter`). FFmpeg's
    decoder does not: an output channel nobody was assigned takes matrix channel 0, and of two matrix channels with one output the
    later wins (the differential fuzzer's second finding, entry 42). TH spec v3.9 §7.4 answers it (TH-22): `ch_assign` SHALL be a
    permutation of 0..`max_matrix_chan`, DEE validates exactly that, and a decoder SHOULD refuse a repeat rather than follow a lenient
    reading. **Confirmed by TH spec v3.9 §7.4**; the decoder refuses, as it did. Evidence:
    `libs/truehd/fuzz/regressions/fuzz_differential_truehd_decode/ch-assign-repeats-an-output-channel`, which FFmpeg decodes and the
    library refuses. Which way the permutation reads is a different matter: question 45.

42. **A changed major sync and the filter histories (§7.1, §7.5; entry 13, question 18).** The library carries the filter
    histories across a restart (question 18). It used to forget all codec state when a major sync changed the stream's `kind`,
    `format_info` or substream count, and so also on a change of the channel assignment words alone, which FFmpeg's decoder does not
    do: the differential fuzzer's third finding, `hb_marker_last.thd` with the channel assignment word of its second major sync
    changed, decoded from that unit on to other samples than in FFmpeg's strict decode and in `tools/references/truehd_syntax.py`.
    TH spec v3.9 §9.6 (TH-18, TH-23) answers it: a restart does not clear the histories, and a decoder SHOULD reset them only on a
    change of stream kind, sample rate, or substream or matrix-channel count, never on a bare `ch_assign` or channel assignment
    relabelling, since the histories belong to the matrix channels. The decoder now resets for a change of kind, sample rate (both
    group rates of an MLP stream) or substream count and not for the rest of `format_info`; `test_handbuilt.cpp` rewrites the
    channel assignment word of every later major sync of `hb_filters` and holds the decode to the unchanged one. A restart header
    that changes `max_matrix_chan` inside a stream keeps the histories (FFmpeg does too; v3.9 permits a reset there, and no stream
    does it). A restart header that changes `ch_assign` keeps them too, which the owner's second disc needs (its restart headers change
    `ch_assign` between `(4, 5, 1, 0, 2, 3)` and `(4, 5, 2, 1, 0, 3)` inside the stream): `hb_ch_assign_changes` cycles those two
    assignments at every restart of a six-channel stream whose channels all have a FIR filter, FFmpeg 6.1.1's strict decode returns its
    signal, and `test_handbuilt.cpp` holds the decode to it (the test fails when the decoder drops the histories at such a restart).
    **Confirmed by TH spec v3.9 §9.6; not scored by DEE** (question 18). The differential harness
    (`libs/truehd/fuzz/differential_oracle.hpp`) still skips a stream whose major syncs differ; it could stop. Evidence:
    `libs/truehd/fuzz/regressions/fuzz_differential_truehd_decode/major-sync-format-info-changes-mid-stream`.

43. **The details of noise generator 1 that §17.3 leaves out (entry 44).** `access_unit_size_pow2`, the starting index (`index_orig`) and
    the unit the buffer is filled for are not defined in v3.7. The library takes 64 << the rate factor entries, one buffer for every access
    unit of the substream (a unit with no noise draw too), and for matrix `k` of `N` the start index `N - k` with stride `2 (N - k) + 1`,
    which is what FFmpeg 6.1.1 does on hand-built streams. Does DEE do the same? **Answered by the DEE set (2026-10-31):** the 76 legs that this decoder stopped on in the scoring of 2026-10-29 (forge's own message: a non-zero
    matrix noise shift under restart sync 0x31EB) now decode with all 26,236 of their lossless-check intervals ok and none failed; 49 are the source bit for bit, 4 are altered by
    their DEE option and 23 are the 96 kHz and stepped-tone legs, whose decode is what the encoder coded. A buffer, index or stride other than these would fail the check at the
    first noise draw. **Recommendation:** keep it.

44. **Where the length nibble of the extension of the channel meaning sits (§14.2, question 2).** v3.9 says the body is
    `extra_channel_meaning_length + 1` words and gives the field as 4 bits at the start of the extension. Is the nibble inside the first
    word of the body (the extension is `length + 1` words in all) or in front of it (the extension is `length + 1` words after the
    nibble, padded to a word)? The library confirms whichever size the CRC confirms and says which. **Recommendation:** nothing until
    a stream with the extension shows the CRC position; `forge probe DISC detail=structure` prints `extra_channel_meaning_length` and
    the confirmed size.
45. **Which way `ch_assign` reads (§7.3, §7.4, entry 42).** v3.9 §7.4 reads "The 6-bit `ch_assign` field maps output positions to matrix
    channels" and §7.3's pseudo-code takes `mat_ch = ch_assign[out_ch]`; v3.5 to v3.6 had "maps matrix channels to output channels". The
    stream's `ch_assign[m]` as read from the bits is, in FFmpeg's decoder and in this library (entry 42, `hb_output_shift_permuted`,
    `hb_ch_assign_cycle` and the three-cycle stream of `test_channel_assignment.cpp`), the output position of matrix channel `m`; the array that maps an output
    position to its matrix channel is its inverse, which FFmpeg holds in memory and the pseudo-code is written from. The two readings
    decode a permutation that is not its own inverse differently, and the new wording, taken for the bits of the stream, is the other one.
    The owner's Blu-ray decides the stream: its second and third substreams carry `ch_assign` (0, 5, 1, 4, 2, 3) and (0, 6, 1, 4, 2, 3,
    7, 5), neither its own inverse, and with the library's reading every lossless-check interval of the 2, 6 and 8 channel presentations
    passes and the 8 channel output equals FFmpeg's. So the library's reading is
    what Dolby's encoder writes, and what is left is the wording. **Recommendation:** word §7.4 as "the field, read in order, gives the
    output position of each matrix channel; the inverse maps output positions to matrix channels", and keep the pseudo-code's
    `ch_assign[out_ch]` as that inverse.

46. **What `extended_substream_info` 3 means (§4.5).** The table has 0 (none), 1 (8-channel extension) and 2 (16-channel extension, Atmos); the
    owner's Blu-ray, an Atmos 7.1 stream of four substreams of 2, 6, 8 and 12 channels, has 3 in a major sync that carries the 16-channel
    fields. The library takes any non-zero value as "the 16-channel fields are present" and ignores the rest. Is 3 "both extensions", the
    value of an Atmos stream, or a bit field (bit 0 the 8-channel extension, bit 1 the 16-channel)? **Recommendation:** treat it as a bit
    field, which fits 0, 1, 2 and 3, and keep the library's reading until the owner says.

47. **The restart syncs of §2.3, §20.1 and Appendix A (§7.2).** v3.9 §7.2 says 0x31EC marks the 16-channel Atmos substream only and a
    non-Atmos substream carries 0x31EA or 0x31EB whatever its index. §2.3 and §20.1 still say all substreams share one 13-bit restart sync
    (0x18F5, with `noise_type` as the 14th bit, which cannot tell 0x31EC apart), and Appendix A lists 0x31EB for "substreams 0/1" and
    0x31EC for "substreams 2/3". **Recommendation:** follow §7.2 (the library does) and bring the three places in line.
48. **Downmix gains beyond 2 (§10.5, entry 49).** DEE takes any coefficient of magnitude below 16 (32 for Atmos), with the output shift
    for headroom; the encoder takes 0 to 1.99. Should it take more, and negative ones? **Recommendation:** not until a mix needs it.

49. **What the packet ahead of the first access unit is (entry 50).** DEE's timecode streams start with 16 bytes before the first access
    unit. The library skips them (a bounded search for a major sync that reads and is followed by an access unit that reads) and
    says how many; it does not read them. Is the packet something a decoder should carry (a timecode to report), and is the limit of 64 KiB
    right? **Recommendation:** skip and warn, as now; carry it only when something needs the timecode.
50. **The 96 kHz legs of the DEE gold set.** `thd-fx-2ch-music-96k24` and `thd-fx-8ch-tones-96k24` decode in forge with every
    lossless-check interval ok, to the samples FFmpeg 6.1.1's strict decode gives, and not to their sources (about -47 dB on music and
    tones, -10 dB on noise and a sweep for the whole set). The decoder is therefore giving what the encoder coded. The FFmpeg-made
    fixtures at 88.2, 96, 176.4 and 192 kHz (`truehd_st88_s24`, `truehd_st96_s24`, `mlp_st96_s24`, `truehd_st176_s24`, `truehd_st192_s24`)
    decode to FFmpeg's strict decode bit for bit with every check ok, the encoder's 44.1 to 192 kHz streams decode to their inputs here and
    in FFmpeg (`verify_truehd_encode_interop.py`), and `hb_noise_generator_1_96k` and `_192k` hold the hand-built path at those rates. So
    the codec is lossless at every rate here, and what differs is upstream of the stream. v3.9 §19.1 makes the apodising filters a
    configuration option, so it is not offered as the reason. **Open; the scorer reports the legs as UNEXPLAINED.** **Recommendation:** ask what DEE
    does to a 96 kHz input before coding (a resampler or a filter that its options name) rather than look in the decoder.
    **Diagnostic legs (2026-10-31, `thd-last-*`).** The impulse at 48 kHz is the source bit for bit; the same impulse at 96 kHz, at 96 kHz and 16 bits, and at 96 kHz with `--optimize-data-rate 0`,
    and tones at 5 and 15 kHz and at 25 and 40 kHz, are UNEXPLAINED (37 intervals ok each), as are all 20 96 kHz legs of the set. It is **not a delay or a filter**: the 96 kHz impulse source
    holds eight non-zero samples (four of +0.5 in L, four of -0.25 in R), and its decode holds 96,548 non-zero samples in L (only +4,194,304 and -4,194,304, the source's own amplitude) and 95,620 in R (only
    +/-2,097,152), spread over every 80-sample block of the stream, with no silence anywhere. FFmpeg 8.0.1's strict decode of this stream equals forge's, sample for sample. The lossless check is
    a fold of the samples that does not tell a misplaced sample from a right one, so two readers that agree do not exclude a reading they share. **Recommendation:** put the stream to a third
    reader (Dolby's decoder or player) before calling it DEE's behaviour; nothing in forge changes. The 48 kHz stepped-tone legs (18 of the UNEXPLAINED) differ by 1 in 52,022 (2.0), 130,055
    (5.1) and 182,077 (7.1) values whatever the DRC profile; `thd-last-2ch-steps-48k24` with no option, with `--optimize-data-rate 0` and with the loudness measurement skipped each differ in the
    same 52,022 values, so it is not the profile, the data-rate option or the loudness path. `thd-chn-70-8ch-48k24-wavlist` had no sound in its seventh source channel because its slot list
    omitted it (six of seven channels equal the source to -472 dB); the slot list is corrected in `gen_dee_gold.py`.
    **Third reader and later measurements (2026-11-06).** *The receiver.* The Raspberry Pi test session played the two impulse streams to an Onkyo TX-RZ740 on 2026-11-04 (MAT over HDMI).
    The 48 kHz stream was named TrueHD 48 kHz 2.0 and the owner heard 20 clicks (24 less the seconds the receiver takes to lock). The 96 kHz stream was named TrueHD 96 kHz 2.0 and the
    owner heard static, not clicks. A 96 kHz stereo sine encoded by forge and sent the same way was clean, so the Pi path, the 96 kHz MAT carrier and the receiver's 96 kHz decode work. The
    receiver therefore agrees with forge and FFmpeg 8.0.1 in kind: the stream decodes to something dense, not to eight samples. Not shown: that its output equals the dense pattern sample
    for sample (it was heard, for the first seconds, at a low volume). No DRP decode of these streams is recorded. *The other 96 kHz legs.* DEE's job files for them set `<apodise>true` (reported by the
    investigator, spec-answers-2026-11-04 D9), and the decode of `thd-2ch-noise-96k24` is its source low-passed: decode over source is 0.0 dB to 24 kHz, then -1.0, -2.6, -5.1, -8.6, -15.3,
    -29.7, -54.3 and -94.7 dB in the bands 24-26, 26-28, 28-30, 30-32, 32-36, 36-40, 40-44 and 44-47 kHz (measured here with forge's decode; the investigator's table agrees to within
    0.2 dB up to 32 kHz and reads 1 to 11 dB lower above it, the stop band of another leg and method). That accounts for the music, noise, sweep and tone legs at 96 kHz. A low-pass does not give an impulse stream a decode of full-amplitude samples at 44 per cent density,
    so the impulse streams stay **open**. *The stepped tones.* There are 21 such legs (6 + 6 + 6 + the 3 `thd-last-2ch-steps` legs), not 18. The investigator decoded all 21 with FFmpeg 6.1.1 and 8.0.1
    and found no differing sample; forge equals both. Every difference from the source is one least-significant bit (equal numbers of +1 and -1) and all of them lie in the last twelfth of each
    file (samples 1,656,010 to 1,727,629 of 1,728,000), where the source is near full scale; none is earlier, and none is in the LFE channel. DRP cannot resolve it: it applies its own gain
    (-24.0 dB on `thd-last-2ch-steps-48k24`, -4.0 dB on its `-skip` leg) and writes 16 bits. The mechanism is still unknown (requantisation, noise shaping or the core limiter are the candidates).
    *Open: the 192 kHz latency window.* The per-unit rate law's lead window is 40 to 3,600 samples at 48 kHz and 80 to 7,200 at 96 kHz (spec-answers-2026-11-04 D10); that report gives no
    window for 192 kHz. `forge qc` applies the same rule there, from one access unit's nominal length to 75 ms (14,400 samples), and no 192 kHz figure is measured or invented. A measured window is owed.
51. **Dialogue normalisation (TH spec §12.5, §14.1; `forge truehd-encode`, `metadata`, `normalize`, `probe`).** The channel meaning has one
    dialogue-norm field for each presentation: 6 bits for the 2 channel presentation (§12.5 gives the range 0 to 63 and no unit) and 5
    bits for the 6 and 8 channel ones ("0 to 31 -> 0 to -31 dBFS"). Open: (a) is the 2 channel field -n dBFS as well, and what do 32 to 63
    mean; (b) is 0 a level (0 dBFS) or "not indicated", as A/52 §5.4.2.8 reserves 0 in E-AC-3; (c) which presentation's value applies when,
    that of the presentation a decoder reads (substream 0, 1 or 2, which is how the library names them: `Presentation::k2ch`, `k6ch`,
    `k8ch`) or that of the largest presentation the stream has, for a decoder that folds a larger one down itself; (d) the 6 and 8 channel
    fields exist in a stream with fewer substreams, and the library takes the presentation names for substream indexes (a stream with one
    substream has a 2 channel presentation whatever its channel count). **Built, provisional, no oracle until the DEE set:** the library
    writes and reads the raw numbers, widths and ranges as §12.5 and §14.1 give them, rejecting a value outside its range by field name;
    `probe` shows each as n and as -n dBFS; `normalize` writes round(-LKFS) clamped to 1..31 for every presentation the stream has (the
    mapping of ATSC A/85 §8 that E-AC-3's `normalize` uses, and the range the 5 bit fields hold, none is 0), and 6 more in the 2 channel
    field, as DEE writes it (confirmed 2026-10-31, below); `qc` takes the 6 off before it compares. **Recommendation:** as built; the DEE set is two encodes of one programme, one with dialnorm 0 and one with another value for each
    presentation, and a read of the field, which settles (a) and (b); (c) and (d) need a statement from the owner or a decode of a stream
    with a known dialogue norm by a decoder that applies it.
    **Measured (2026-10-31; the owner allowed it for known inputs, question 100)** on the DEE legs given a dialogue norm N (`skip:dialnorm=-N`: N = 1, 5, 10, 17, 20,
    24, 27, 31) and read back with `forge probe`: (a) the 6 and 8 channel fields hold N, so the unit is -n dBFS in 5 bits; the 2 channel field of a stream that also has the 6
    or 8 channel presentation holds **N + 6** (7, 11, 16, 23, 26, 30, 33, 37 for those N), so it uses its 6 bits and 32 to 63 are values, not errors; in a stream of the 2 channel
    presentation alone it holds N and the other two fields repeat it. The same holds on the legs that measure the dialogue norm (a 7.1 programme measured 17: 17, 17 and 23), and on
    all six Atmos discs probed (2 channel 37, 6 and 8 channel 31: N = 31 and +6). (b) DEE writes 1 to 31 only, so whether 0 is a level is not answered. (c) The values of the 2
    channel presentation are 6 above the multichannel ones in every stream that has both, DEE's and the discs'. (d) A stream without the 8 channel presentation repeats the 6 channel
    field in the 8 channel one, and a stream of the 2 channel presentation alone repeats it in the other two: the fields of an absent presentation are copies. **Recommendation:** `normalize`
    writes the 6 and 8 channel fields as it does and the 2 channel field 6 higher (at most 63) when the stream has a larger presentation, which is what both encoders write;
    not changed until the owner confirms.
52. **Mix level (§12.5, §14.1).** 6 bits for each presentation, no unit, no table, no statement of the range in use. Whether it is a level in
    dB (an offset such as the 80 + n dB SPL of A/52's `mixlevel` in the audio production information, which is an analogy and not evidence),
    a code, or something else is not known. **Built, provisional:** written, read and shown as the raw number, never converted; `normalize`
    leaves it alone, as E-AC-3's `normalize` leaves its mixing metadata. **Recommendation:** raw until the DEE set shows what DEE writes for
    a known mixing level.
    **Measured (2026-10-31):** 35 in the 6 and 8 channel fields of every DEE stream and in all three fields of a stream of the 2 channel presentation alone, 29 in the 2 channel field
    of a stream with a larger presentation, whatever the input (tones, music, film, every dialogue norm); the six disc streams carry 29 and 35 in the same places. It is a default,
    not a measurement, and its unit is not told by this: raw stays.
53. **Source format (§12.5, §14.1).** 5 bits for the 6 channel presentation and 6 bits for the 8 channel one, none for the 2 channel one; no
    table of values and no reason for the extra bit. Whether it names the layout the stream was authored in (and so duplicates the channel
    assignment of §13), the programme's original format, or something else is not known. **Built, provisional:** raw, as the mix level.
    **Recommendation:** raw; the DEE set is a 5.1, a 7.1 and a stereo programme encoded as such and their fields read.
    **Measured (2026-10-31):** 0 in every DEE stream (stereo, 5.1 and 7.1 programmes) and on the six disc streams: the field is not a function of the layout encoded, in either encoder.
54. **What the `*_control_enabled` bits gate (§14.1).** `twoch_control_enabled`, `sixch_control_enabled` and `eightch_control_enabled` are one bit each,
    undescribed. If a bit says that a decoder applies the presentation's dialogue norm and mix level only when it is set, a dialogue norm
    written with the bit clear is ignored; if it only says that the fields are present, a decoder reads them either way. **Built,
    provisional:** the bits are written as the line names them (off by default, as in FFmpeg's streams) and are never set on their
    own; `normalize` writes only the dialogue norm and says, for each presentation whose bit is off, that a decoder may ignore the field;
    `metadata` sets a bit with `truehd-control-6ch=on` and the like. The owner's two discs show that the bit is not constant in streams
    that exist: `twoch_control_enabled` is set in the Atmos streams of *Dune: Part Two* and clear in *Blade Runner 2049*,
    so a decoder meets both and the library's default of clear is one of the two. **Recommendation:** leave `normalize` as it is until the DEE set
    shows whether a stream with the bit clear carries a dialogue norm at all; if DEE sets the bit whenever it writes one, `normalize`
    should set it too.
    **Measured (2026-10-31):** DEE sets `twoch_control_enabled` in every stream and `sixch_` and `eightch_control_enabled` only in a stream of the 2 channel presentation alone; it writes the
    6 and 8 channel dialogue norms of a multichannel stream with their bit clear, so the bit does not say that a dialogue norm is present. The discs: the 2 channel bit is set in *Dune: Part
    Two* (three streams) and the Zimmer disc and clear in *Blade Runner 2049* and *The Two Towers*; the 6 and 8 channel bits are clear. **Done on the owner's word of 2026-10-31:** `normalize` sets the 2 channel bit
    (DEE always does), writes that field as the norm plus 6, and leaves the other two bits; tests pin both and fail when either is removed.
55. **The DRC start-up gains (§12.3, §14.1).** `heavy_drc_start_up_gain` is signed, 6 bits, and `drc_start_up_gain` signed, 7 bits; no unit, and
    "start-up" is not explained: the gain a decoder applies before the first DRC word of the directory (§12.1) or the restart header (§12.2)
    arrives, or the gain at the start of each restart interval, or the reference level. Whether the most negative value means "off" is not
    given. **Built, provisional:** raw, in the stated ranges (-32 to 31 and -64 to 63); nothing applies them (the decoder does not apply
    the directory's DRC word either, entry 18). **Recommendation:** raw until the DEE set; then decide with the owner whether `decode`
    should apply them, which is a separate decision.
    **Measured (2026-10-31):** `heavy_drc_start_up_gain` is 0 in every DEE stream and on all six disc streams; `drc_start_up_gain` is 0 in nearly every DEE stream (-1 in three legs, of dialnorm 31 and
    27) and -6 to -64 on the discs, where it counts up from one major sync to the next. Raw stays.
56. **What `forge qc` of a TrueHD stream fails (TH spec §7.3, §12.5, §18).** Built: an integrity gate and the existing loudness presets, exit 6 when either fails. The integrity gate fails on
    a byte the reader does not take for an access unit, a failed check (nibble, major sync CRC, restart header CRC, parity, segment CRC),
    a restart interval whose lossless check fails, and a unit that starts before the unit ahead of it has arrived at the declared peak rate (entry 99; the old
    queue model, the encoder's, failed Dolby's own streams; the declared rate is `MajorSync::peak_data_rate_bps()`, the unit TH spec v3.9 §4.4 gives and question 12 records; the law is
    per unit, so the gate is as provisional as that reading is). Left, because each needs a decision: (a) whether a dialogue
    norm that differs from the measurement by more than some tolerance fails a stream: E-AC-3's `qc` reports the difference and does not
    gate it, and for TrueHD the field is all zero in every stream FFmpeg writes with its control bit clear, so a gate would fail them all;
    (b) the rate check's tolerance (question 12 settled the scale: the field is in bits per second), and whether `input_timing` (§3.4) should be held to its three
    constraints (FFmpeg's streams were not checked against them); (c) a minimum count of lossless checks, since a stream shorter than
    one restart interval has none to make; (d) whether a join of two streams (question 20) should be a failure, as it is now, or a note.
    **Recommendation:** none of (a) to (d) until the DEE set shows what a stream that sets the control bit carries; then gate (a) only for a
    presentation whose control bit is set.

60. **How the object substream's block header reads (§8.2, §9.2, §10.2, §15.3; entry 60).** Reported for the owner's discs: the 12 channel
    substream (restart sync 0x31EC) has matrices with `frac_bits` from 0 to 15, and the block parse then fails at a filter order. A spread of
    `frac_bits` over its whole range is also what a header read at the wrong offset looks like, so the first reading to settle is not the
    arithmetic (entry 60) but where the fields sit: the number of coefficient presence bits of a matrix (`max_matrix_chan + 1` and the two
    noise channels, `max_chan + 1`, ...), the matrix noise shift, the FIR state flag, the count of output shifts and quantiser steps, bits
    between the restart header and the first block header. `tools/checks/truehd_substream3_search.py` tries every combination on the
    owner's excerpt and prints parameters and counts only. **Recommendation:** the owner runs it on one disc excerpt per disc; the reading
    that decodes the first restart intervals with every lossless check passing is built into the decoder and the Python reference,
    and this question closes. Status: the first disc excerpt shows (c) of entry 65 (the parse is off after the matrices); the script's first
    run stopped on an empty segment, which it now skips, and it tries the output shifts and quantiser steps of the channels `min_chan` to
    `max_chan` only and 16 coefficient presence bits as well.
    Entry 68 is the latest state: the layout reads the first matrices and not the rest.

61. **Which channel is which object (TH spec §15.6, §15.16, §15.17; entry 61).** Entry 61 reads channel i of substream 3 as object i of the
    payload (beds, then ISF objects, then dynamic objects, TS 103 420 §5.6.4.8; a dynamic-object-only programme with an LFE has the LFE first).
    §15.17 lists 12, 14 and 16 as "Max Channel Count" and §14.2 has `sixteench_channel_count` (5 bits); whether a programme with fewer objects
    is padded with silent channels up to 12, 14 or 16 (so `object_count` is smaller than the channel count) is not said, and the decode
    refuses to name channels when the two differ. How the 7.1 bed of substreams 0 to 2 relates to the channels of substream 3 (the same
    mix, a downmix of it, or independent) is not said either. **Recommendation:** the owner runs `forge decode DISC.thd out.wav objects/ truehd-presentation=all`
    on one disc excerpt and pastes the "object audio metadata" line and the warning, if any, and, where an object sits at a bed position, the
    rendered feed (`truehd-render=`, when built) against the 8 channel decode.
62. **The cadence of the object audio metadata (TH spec §15.5.3; entry 61).** §15.5.3 says one OAMD evolution frame per access unit, with
    timing re-based to the 40 sample unit. The owner's two discs carry one extra-data frame of 64 bytes for every 1536 samples (gaps of 38 and
    39 units), which is E-AC-3's frame length, and the standard's block offset factor runs in
    32 sample steps to 2016. The reader takes whatever cadence it finds: a payload applies from the first sample of its access unit plus the
    payload's `smploffst`, its update blocks from there plus their offsets, and an object keeps its last position until the next block.
    **Recommendation:** read the 1536 sample cadence as it is on the discs, and the writer (WP1 step 4) write frames at that cadence; the owner
    confirms with `forge probe DISC detail=format` (`evolution.cadence`).

63. **What an Atmos stream this encoder writes is (TH spec §4.5, §7.2, §14.2, §15; entry 63).** The encoder codes the 7.1 bed in substreams 0 to
    2 as for any 7.1 stream and the object channels in a fourth substream of their own, with restart sync 0x31EC, no matrix and a prediction filter
    per channel. The owner's discs most likely express the bed and the objects in terms of each other (the matrices of substream 3 read the rows
    of substreams 0 to 2, entry 34), which codes the channels the two share once; this does not, so its streams are larger than Dolby's for the
    same programme. Whether the larger stream fits the 18 Mbps of a disc is the material's: the 12 channel real-audio test stream in
    `test_encoder_atmos.cpp` peaks at 15.2 Mbps over a unit. Also open: the value of `extended_substream_info` (the discs have 3, §4.5 lists 0 to 2;
    question 46), whether `sixteench_channel_count` counts the LFE (the discs read as 11 for 12 channels with an LFE; the encoder writes the channels
    less an LFE of a dynamic-object-only programme), what `sixteench_dialogue_norm` and `sixteench_mix_level` mean (questions 51 and 52), and the
    12, 14 and 16 channel presentations (question 61). **Recommendation:** write what is written, label the streams as not accepted by every licensed
    decoder, and let the owner's first play of one settle the rest.

64. **What `forge truehd-atmos` writes (entries 61 to 64).** One OAMD payload per 1536 samples (question 62), the first of the update blocks at the
    frame's first sample, the objects' positions at the frame's end and their ramp the frame's length, as `atmos-encode` places an E-AC-3 frame; the
    LFE is channel 0 (a dynamic-object-only programme with an LFE); the evolution frame is the EMDF reading with protection codes 32 and 8 bits of
    zeros, as `iclforge::objects` writes E-AC-3's container. Whether a licensed decoder accepts frames at that cadence, with zero protection bytes
    and no signature (question 37), is not known. **Recommendation:** none until the owner has played one; then the cadence follows what the discs
    show and the protection follows the owner's decision on signing.
90. **Substreams at 176.4 and 192 kHz with more than 2 channels (TH spec §9.6; entry 91).** *Answered in the encoder, owner to confirm
    (entry 91).* The encoder wrote one substream at these
    rates, as §9.6 says, and FFmpeg 8.0.1's strict decode (the version `.github/workflows/_ci-core.yml` pins) refuses every such stream of
    3 to 6 channels: `Assignment of matrix channel 0 to invalid output channel -22 is not implemented`, then `No restart header present in
    substream 0`. The same decode takes the stereo streams, and takes the encoder's streams at 44.1, 48, 88.2 and 96 kHz. FFmpeg's own
    encoder writes 192 kHz 3 and 6 channel streams as two substreams (2 and the rest, as it does at 48 kHz), which its decoder reads, and
    forge written that way (a temporary one-line change to the layout, not kept) decodes in FFmpeg too: 3 channels 266,956 bytes against
    FFmpeg's 270,482, 6 channels 648,754 against 565,828. The `fuzz_truehd_encoder_space.py` cases at 176.4 and 192 kHz with 3 or more
    channels fail on this (10 of 110 in a 4 s run), as do `synth-6ch-192` of `verify_truehd_encode_interop.py --full` and the 192 kHz
    5.1 row of `compare_truehd_encoders.py --programme`. DEE has no option for these rates, so no oracle but FFmpeg answers it. Does §9.6
    forbid a second substream at 176.4 and 192 kHz, or does it only limit the filter order there? **Recommendation:** if §9.6 limits the
    order only, write 2 + the rest as FFmpeg's encoder does, since the one reader that exists refuses the other; if it forbids a second
    substream, keep one and have `truehd-encode` refuse 3 or more channels at these rates with a sentence, since the stream it writes
    today plays nowhere the owner can test. The reference text read from the specification answers the first half and the evidence the
    second (entry 91), and the encoder now writes 2 + the rest; the owner is asked to confirm that a Blu-ray or Dolby player accepts it.

91. **IIR, and a filter order above 8, for material that was resampled up (TH spec §9.5; `libs/truehd/ERRATA.md` question 8, entry 13).**
    The encoder writes no IIR filter. Measured with `tools/checks/compare_truehd_encoders.py`: on the 96 kHz music source
    (`thd-fx-2ch-music-96k24`, a 48 kHz recording resampled up, so a band-limited signal) a least-squares FIR of order 32 needs about 11 per cent
    fewer bits than order 8 by an estimate with exact coefficients (38,408 against 43,251 bytes of residual), while at 48 kHz the same
    estimate gains under 3 per cent beyond order 8 (36,412 against 37,051 for the stereo music, 92,831 against 94,962 for the 5.1). forge is
    0.932 of FFmpeg's size on that 96 kHz source and DEE's stream of it is not the source (entry 50), so no stream says how much of the 11 per
    cent the format's FIR 8 plus IIR 4 reaches. A prototype fit of the two (FIR 8 and IIR 4 by regression on the residuals of a long fit) was
    unstable once the coefficients were quantised and run in the decoder's recursion, which is the work an IIR writer has to do. Windowed and
    least-squares FIR coefficients make the same stream within 0.04 per cent. **Recommendation:** do not write the IIR filter now: the gain is
    on one kind of source, no external decoder but FFmpeg's exercises the tool, and the encoder is already smaller than FFmpeg's wherever
    the comparison is valid except at 192 kHz, where the limit is the specification's (entry 35). Revisit if the owner's material is mostly
    resampled up. *Read from the reference specification (§9.2, §9.3, §9.5, §9.6):* an IIR needs order 0 to 4 with order A + order B <= 8,
    `coeff_q` 8 to 15 and the same for both filters of a channel, `coeff_bits` 1 to 16 with `coeff_bits + coeff_shift <= 16`, coefficients
    within +-32767, `state_bits` 1 to 15 with the loaded state within +-2^23, and an output within +-2^23 (substreams 0 and 1) or +-2^31
    (2 and 3); a restart never clears the IIR state (only the order and shift go to 0), so decoding from a restart on its own needs
    `new_states` or a zero history. **The specification gives no stability criterion** for the quantised recursion, only these ranges and
    "a conformant encoder SHALL detect filter overload", so the instability of my prototype is the case it leaves to the encoder. It says
    nothing that ties IIR to resampled or band-limited material, and no decoder but FFmpeg's is known to exercise it (whether DEE writes
    one is not looked at). The recommendation stands. **Measured on real material (2026-10-31, `tools/checks/estimate_truehd_iir_gain.py`):**
    over 13 files of two channels, 24 segments of 5,120 samples each, with the coefficients quantised as the format asks, the recursion run in
    integers, filter B's roots checked and the bits of each 80-sample block estimated from its mean absolute value, FIR order 8 plus IIR
    order 4 is 99.9 to 100.4 per cent of order 8's bits on every real recording (a concert at 48, 96 and 192 kHz, film at 48 and 96 kHz
    including the 96 kHz track that is band-limited, a 192 kHz film 5.1) and 99.7 to 100.0 per cent choosing the better of the two for each
    segment: nothing. It reaches 96.3 per cent (best of the two) on the repository's music resampled up to 96 kHz by FFmpeg and 88.9 per
    cent at 192 kHz, where substream 0 may not carry an IIR (§9.7) and so a stereo stream could not use it. In 1 to 3 of 24 segments of the
    film material the fit was unstable or out of range and had to be dropped. FIR order 4 against 8 costs 0.3 to 8 per cent of the residual
    bits (4.9 on the concert at 192 kHz), which is what the order-4 limit costs (question 96). The earlier estimate of about 11 per cent
    belonged to the resampled test signal. **Recommendation: do not write the IIR filter**, now with a measurement behind it.
92. **The corpus for the encoder comparison.** The repository has no 24-bit programme material: `testdata/audio` is 16 bit (a Mendelssohn
    recording, a spoken-word recording, a 2.5 s 5.1 reference), so the 24-bit rows of `compare_truehd_encoders.py --programme` are 16-bit samples
    in a 24-bit container (they cost the same as the 16-bit rows) and the 7.1 rows repeat two 5.1 channels. The reference session holds no source material of
    this kind (only the DEE-encoded set, which is not source) and knows of no licensed 24-bit, film or 7.1 recording; forge can synthesise
    signals but that is not programme material. *The owner's answer (2026-10-31): drive F: is 7.1 film and G: is 5.1 film.* Both are Blu-ray discs with clear streams: F: has a 24-bit DTS-HD MA 5.1
    track and a TrueHD plus Atmos 7.1 track, G: a TrueHD plus Atmos 7.1 track. Six 45 s excerpts (two 5.1 from the DTS-HD MA track, four 7.1)
    are in `D:/ac3bld/thd-corpus` (local, not committed) and measured on [the comparison page](https://github.com/iainchesworthlabs/iclforge/blob/main/docs/truehd-comparison.md): 0.948
    and 0.953 of FFmpeg's size on the 5.1, every forge stream exact in both decoders. Drive H: (a third disc, 2026-10-31) has a 96 kHz 24-bit 7.1 TrueHD track in its main feature and in a 98 s clip, and 16-bit stereo
    LPCM clips (no use for 24 bit); eight 40 s excerpts of it (7.1, and the same audio as 5.1 and stereo by picking channels) are
    in `D:/ac3bld/thd-corpus` too: forge is 0.84 to 0.94 of FFmpeg's size on the stereo and 5.1, and every stream is exact in both
    decoders. That audio is band-limited (74 to 82 dB below the total above 24 kHz), the kind of source question 91's IIR estimate
    was about, so the estimate could be run on it. A concert release the owner pointed to (a Blu-ray rip on the server: TrueHD plus Atmos 7.1 at 48 kHz, FLAC stereo at 96 and 192
    kHz, all 24 bit, real full-band music) gave ten more 40 s excerpts, the 24-bit music asked for: forge is 0.93 to 0.95 of FFmpeg's size at
    48 kHz, 0.97 at 96 and 1.02 to 1.04 at 192 kHz, every stream exact in both decoders. A film of a 1980s concert-driven drama (the owner's UHD Blu-ray remux) added four 40 s music excerpts at 48 kHz, 24 bit (its DTS-HD MA
    5.1 and its FLAC stereo, from two loud passages: 0.94 to 0.95 of FFmpeg's size) and two of speech from its commentary track, which is a lossy
    AC-3 decode (0.84 to 0.86); all exact in both decoders. **Question 92 is answered** for 24-bit music at 48, 96 and 192 kHz, film at 5.1 and
    7.1, and speech as a signal; a 24-bit speech recording is the one thing the corpus lacks. **Recommendation:** 5 to 10
    excerpts of 30 to 60 s that the owner is free to commit or to keep local (`--corpus DIR` reads a directory of WAV files), in three groups:
    music (24 bit, 48 and 96 kHz, 2.0 and 5.1), film (5.1 and 7.1) and speech, plus the 13 committed sources.
93. **DEE's 20-bit tones stream is larger than forge's and than the 24-bit one (WP5 question 3).** `thd-fx-2ch-tones-48k20` is 16,298 bytes from DEE,
    9,954 from forge and 19,598 from FFmpeg's encoder, while the 16-bit stream of the same tones is 9,140 (DEE) and 9,116 (forge). Is there a DEE
    option or behaviour that explains DEE's larger 20-bit stream? *From the specification only:* the one documented reason is the count of significant bits. `output_shift` and the
    block's `huff_lsbs` capture trailing zeros, so 16 bit material in a 24 bit container has 8 and a 20 bit one 4, about 4 more significant
    bits to code per sample; forge's 20 bit stream is 0.8 KB larger than its 16 bit one, DEE's 7 KB, FFmpeg's 5.7 KB. The specification has no
    20-bit rule that forces extra size (dither and noise belong to `noise_type`, LSB bypass is optional, `mlp_quants` is only 0 = 16, 1 = 20,
    2 = 24 bits), so forge's smaller stream is missing nothing it requires. Why DEE's is larger is an encoder strategy and not in the
    specification. *Answered from the gold set's manifest (options and sizes only, 2026-10-31):* the DEE commands of the 16, 20 and 24 bit tones legs are the
    same (`--presentation 2ch --input-format wav ... --overwrite 1`) and only the input differs; the 20 bit source is the 24 bit tones with
    the low four bits clear and the 16 bit one is rounded to 16, and this DEE build lists no dither, noise, word-size or filter option, so
    none was passed. The 7 KB is DEE's coding of a 20 bit signal, not an option and not a rule. **Closed; nothing for the owner.**
94. **What "better than DEE" means for the encoder (WP5 question 1).** The comparison reports size at equal losslessness, the only measure two
    lossless streams of one source have, and not speed: DEE is a licensed binary on another machine, so its speed is not comparable.
    **Recommendation:** size first (bytes for the same bit-exact decode), then forge's own speed against the real-time budget (`iclforge-perf`).
    On the 11 committed legs where DEE's stream is the source forge is 0.734 of its size in all and not larger on any (0.553 to 0.997); on the
    5.1 music, the row that decided it, 0.966. *The specification adds two budgets an authoring flow keeps, beyond size:* a peak data rate of
    at most 18 Mbit/s (§4.4, raw 6000 at 48 kHz, Blu-ray's default and ceiling) and the 75 ms decoder latency (§18, `input_timing` steps of
    at most `samples_per_75ms`, with `block_data_bits` at most 16,000 and at most 2 blocks per segment for 2 substreams). The encoder
    declares and keeps the peak rate and the 75 ms already (entry 12; `encoder.cpp` refuses a stream it cannot send within both);
    "real-time headroom" is that and the speed. **Not checked:** it has no test of its own for `block_data_bits` at most 16,000 or the
    blocks per segment (a 192 kHz 6 channel stream of white noise has more than 16,000 bits in a block of 160 samples if sent raw), which
    is a gap to measure with the stream probe and close in a later change. No tighter ceiling is known.
100. **May the metadata fields of a DEE stream be read to settle questions 51 to 55?** Question 51's recommendation is to encode a programme with two
    dialogue norms and read the field back; the rule for DEE's streams (the decision of 2026-09-26) is that they
    are decoded and compared with their sources and not read for format facts. `gen_dee_gold.py` also stores `forge probe`'s output for every leg in the
    manifest, so the fields are recorded whether or not anyone reads them. DEE writes a dialnorm of -31 to -1 only (`--loudness-management
    skip:dialnorm=N`; the default measures it), so "dialnorm 0 against another value" cannot be made. Nothing reads the fields until this is answered.
    **Recommendation:** allow it for the dialogue norm, mix level, source format and control bits, on the legs whose input value is known
    (`thd-last-8ch-music-48k24-dmx6-dmx2-dialnorm-27` and `-5`, `thd-dialnorm-*`): a value set and read back is a check of a unit, not a look at how DEE
    writes a stream; use the `measure_only` leg of the same programme as the "unset" case.
    **Answered by the owner on 2026-10-31: yes.** Read for those four fields on known-input legs only; the results are under questions 51 to 55.
101. **A way to score a reading without reading a stream.** The scorer says a decode is the source, not that the leg depends on the reading under test
    (the 16-bit `seed_shr7`, question 5; the filter histories across a restart, question 18; the shift by matrix channel, question 6). Decoding the leg with the other
    reading and finding it differs from the source is a decode-and-compare that removes a mark with a number. It needs a switch in the decoder for each
    alternative. **Recommendation:** three test-only switches that `forge decode` refuses by name unless given, and a scored set for each; without them the
    marks of questions 5, 6 and 18 stay until the owner says what the rescore alone is to count as.
    **Answered by the owner on 2026-10-31: yes. Built:** `AlternativeReadings` in `DecoderConfig::diagnostics`, `forge decode truehd-reading=` (`seed-shr7-32`, `zero-histories`, `shift-by-position`,
    `fold-by-position`; only `decode` takes it), five library test cases and one CLI test, each switch held by a test that fails when the switch is made a no-op. The results are under
    questions 5, 6 and 18.

## Entries

Each is numbered; code and documentation cite them as "ERRATA n".

**1. The signature.** TH spec §4.3 (v3.3): 0xB752 for both stream types; v3.0 said 0xB753 for TrueHD. The streams
have 0xB752 (`dumpms.py`: `f8 72 6f ba ... b7 52` for TrueHD, `f8 72 6f bb ... b7 52` for MLP). The library requires
0xB752 (`ErrorKind::kBadSignature`).

**2. Samples per access unit.** §3.3: 40 at every rate. The streams: 40 at 44.1 and 48 kHz, 80 at 88.2 and 96,
160 at 176.4 and 192 (`nominal_samples_per_access_unit`; the blocks of a segment add up to the unit and the decoder
does not depend on the nominal figure). Evidence: `endmark2.py programme_music_stereo.flac 96000 7` encodes 1,607
samples into 21 units (`samples_in_AUs=1680`, one block of 80 in each); at 192 kHz 3,211 samples take 21 units of 160.

**3. The check nibble (§3.2).** The nibbles of the four header bytes and of the substream directory XOR to 0xF; the
major sync is not covered. `nib.py` over five streams (48 and 96 kHz, mono, 5.1, MLP): `{15: 2400}` for every
stream, 2,400 access units each, whether or not the unit carries a major sync.

**4. The major sync CRC (§4.1, App. B).** CRC-16, polynomial 0x002D, initial value 0, over the bytes from the sync
word up to the last two before the CRC; those two are XORed into the register as a big-endian word, not fed to it.
`msync_crc.py set/m51_48.thd mlp/st48.mlp`: the stored CRC equals `crc(bytes[0:24]) ^ be16(bytes[24:26])` in both
(0xE4D1 and 0x2F92); the little-endian reading of the last two bytes gives 0xE4D1 and 0x3489, so it matches the first
by chance and not the second.

**5. The restart header CRC (§7.1).** CRC-8, polynomial 0x1D, initial value 0, over the bits from the first bit of
the sync to the CRC field, the last eight of which are XORed into the register instead of fed to it. Found by
running the candidate polynomials and initial values over the restart headers of the 5.1 stream (300 of them); this is
the only combination of the search that matches all of them.

**6. The substream parity and CRC (§6.2, App. B).** Parity: the XOR of the payload bytes XORed with 0xA9 (as
written). CRC: polynomial 0x63, initial value **0x3C**, over the payload without its last byte, that byte XORed in
(v3.1's note); the parity byte is not covered. Same search as entry 5, over the segments of the 5.1 stream; the
library's strict decode then passes the parity and CRC of every segment of every FFmpeg stream tried (19 exploration streams and the 12 fixtures).

**7. The restart header's tail.** §7.1 lists 19 reserved bits after `noisegen_seed` and `max_shift`, `max_lsbs`,
`max_bits`, `max_bits_repeat` after the lossless check. The header is 113 bits to `ch_assign` in the streams
(confirmed by the CRC), so the four fields take the place of the 19 reserved bits, and the 16 bits after
`lossless_check` are zero in every stream. The `hires_output_timing` and `heavy_drc_present` bits (and the DRC word
`heavy_drc_present` would add) are not in this header: the library reads the 16 bits as `tail` and carries them.
Whether `heavy_drc_present` makes the header longer cannot be seen in streams that never set it (**no oracle**).

**8. The matrix coefficients (§10.2).** The specification sends a coefficient for each channel up to `max_chan`.
The streams send one for each of the `max_matrix_chan + 1` matrix channels and then two more, the noise channels
(the walk of entry 9 stays aligned with the block data only with `max_matrix_chan + 1 + 2` presence bits). Each coefficient is `frac_bits + 2` bits, signed. The value is scaled by
`2^(14 - frac_bits)`; the matrix output is `(sum >> 14)` masked to the output channel's quantiser step, plus the
bypassed LSB when `lsb_bypass` is set (Q11). The noise channel coefficients are zero in every stream; entry 23 is what a
non-zero one does.

**9. The FIR filter's state flag (§9.2).** The specification sends `new_states` for the IIR filter only. The streams
send the bit for the FIR filter as well, always clear (a FIR filter that sets it is refused). Evidence: with the bit
read for the IIR filter alone the two-channel chunk of a FIR filter is 36 bits where the data needs 51; with it read
for both, `check_struct.py set/m51_48.thd 400` prints `AUs 400 segments 800 bad 0` and `set/st192.thd 400` prints
`AUs 400 segments 400 bad 0` (each segment parses to within 16 bits of its end).

**10. The per-channel parameters (§8.3).** `huff_type` (2 bits) and `huff_lsbs` (5 bits) are sent for every channel
whose `params_for_this_chan` bit is set, not under their own presence bits. Same evidence as entry 9.

**11. Sample reconstruction (§11.3).** The residual is `(symbol << lsb_bits) + raw`, then a centring term, then
`huff_offset`, then `<< quant_step`. The centring term is `-(1 << (lsb_bits + 2 - huff_type))` for a Huffman channel
(when the exponent is not negative) and `-(1 << (lsb_bits - 1))` for `huff_type` 0, with
`lsb_bits = huff_lsbs - quant_step`; §11.3 has only the second. The Huffman symbol is signed (-7 upward, App. C). Every
FFmpeg stream tried (19 exploration streams and the 12 fixtures, TrueHD and MLP) decodes exactly with these.

**12. The lossless check (§7.3).** The specification XORs the three low bytes of each sample. The streams: for every
sample of every output channel of the substream, `acc ^= (sample & 0xFFFFFF) << channel` (32-bit), and the check is
`acc ^ acc>>8 ^ acc>>16 ^ acc>>24` in its low byte, where "channel" is the matrix channel the output channel takes
(the channel `ch_assign` assigns to the output channel, entry 42; the output position until the FFmpeg evidence of open question 6 corrected it). It covers the output of the substream after the output shift, from
the restart header before to the one after (the header carries the check of the interval that *ends* at it; the first
header's value checks nothing). `explore27.py set/m51_48.thd 1000 1`: stored 129, 8, 13, 125, 180, 146 and the
channel-shifted fold gives 129, 8, 13, 125, 180, 146; the plain byte fold gives 17, 41, 214, 201, 40, 103. The library's
decode checks every interval of every FFmpeg stream tried (19 exploration streams and the 12 fixtures) (`m51_48.thd`: 298 intervals, 149 for each of its two
substreams, none failing). Those streams have an identity `ch_assign`. The shift by `ch_assign` (Q6) is FFmpeg's, found with a stream that permutes it (`python3 tools/checks/verify_truehd_interop.py --handbuilt`, `hb_matrices`), and is
confirmed by two discs and by the DEE set (Q6).

**13. The FIR and IIR histories (§9.4, §9.5).** The FIR filter predicts from the channel's previous *outputs*. The
"IIR" filter predicts from its previous *residuals* (`output - prediction`), not from previous outputs. The
prediction is `sum >> coeff_q` with one shift for both filters (§9.3 says they are equal); the output is
`(prediction + residual) & ~((1 << quant_step) - 1)`. Histories are kept across blocks and, as FFmpeg's decoder does it, across a restart; they start at zero at the
first one (open question 18, **provisional**; the specification says a restart resets all state).

**14. The end-of-stream marker (§3.5, §16.5).** The last access unit of a stream whose length is not a multiple of
the unit size ends every segment with 32 bits: `0xD234E` (20 bits, `terminatorA`) and a 12-bit count of the samples of
the unit that are padding, after zero bits that fill the segment to the marker. FFmpeg's decoder returns the unit
without them. Evidence, `endmark.py` (FFmpeg encodes n samples; the last unit's bits after its last block):

    n=4001 ffmpeg=4001 last: 00000 11010010001101001110 000000100111   (0xD234E, count 39 = 4040 - 4001)
    n=4025 ffmpeg=4025 last: 00 11010010001101001110 000000001111      (count 15)
    n=4039 ffmpeg=4039 last: 00000 11010010001101001110 000000000001   (count 1)
    n=803 (5.1) both substreams: ...11010010001101001110 000000100101  (count 37 = 840 - 803)
    n=1607 (96 kHz): ...000001001001 (73 = 1680 - 1607); n=3211 (192 kHz): ...000010010101 (149 = 3360 - 3211)

The second value in §16.5, 0x348D3, is `0xD234E` read two bits late (when the zero padding before it ends in "00"):
it is not a second pattern. The decoder takes the last 32 bits of a segment that has at least 32 bits after its last
block as the marker, and removes the counted samples from the unit (`DecodedAccessUnit::padding_samples`). The MLP
encoder writes no marker. **Provisional, owner to confirm** (Q3): the meaning of the 12 bits, from these streams.

**15. Substreams share the sample rows (§2.3, §20.2).** Substream 1's matrices take the channels substream 0 produced
(after its matrices) as inputs, and its restart header's `min_chan` is where substream 0's `max_chan` ends. A decode
of substream 1 therefore decodes substream 0 first. The samples of the units must agree in count. The 5.1 streams
have a stereo downmix in substream 0 and the six channels in substream 1; `Presentation::kBest` gives the six.

**16. The channel meaning (§14.1).** The widths in the specification add up to 64 bits (6+1+1+1+1+7+6+6+5+6+5+5+6+6+1+1);
all of them are zero in the streams FFmpeg writes (**no oracle**). The library now writes them (`EncoderConfig::channel_meaning`,
`forge truehd-encode`), rewrites them in a finished stream (`edit_channel_meaning`, `forge metadata`), shows them (`forge probe`) and
sets the dialogue norm from a measurement (`forge normalize`) and compares it with one (`forge qc`), all provisional and all as raw numbers in the widths given here;
the open points are questions 51 to 56. The field order and widths are from the specification alone, so a mistake in reading them
would be in the encoder and in every decoder of this library alike. The extension that follows when `extra_present` is set (§14.2) is read
as question 44 describes; the encoder does not write it and `forge metadata` keeps it, byte for byte, under the new CRC. The 8 bytes after `substream_info` of an MLP major
sync are not described: FFmpeg writes `56 3f 00 00 80 80 00 00` (5.1) and `56 03 00 00 80 80 00 1b` (stereo) and
the library carries them as bytes. FFmpeg's MLP stream also has `flags` 0x4000 (§4.1 says bit 14 shall be clear) and
`format_info` 0x2F0F0001 for stereo (group 1 word length code 2, 24 bits; group 2 code 0xF, absent).

**17. The substream info byte (§6.4).** The bit table does not fit the streams: 0x3C (TrueHD 5.1, two substreams),
0x14 (TrueHD stereo and mono), 0x04 and 0x05 (MLP 5.1 and stereo); the library carries the byte and uses
`num_substreams` alone.

**18. The directory entry (§6.1).** `restart_nonexistent` clear means the segment's first block carries a restart
header, and every segment of a unit with a major sync has one. The first-unit flags are 0x2, the others 0x6
(`tail.py`: `{(0,2): 150, (0,6): 2250}` per 2,400 units). An entry with `extra_substream_word` is followed by a
16-bit word (DRC gain 9 bits signed, time 3 bits, 4 bits padding), counted by the check nibble. FFmpeg's strict decode of
`hb_drc_word` returns the samples and no gain, so the word's values have no oracle.

**19. Block parameters carried over.** After a restart header the presence flags are 0xFF, the block size is 8 until a
header sends one (the specification does not give the initial value), matrices and shifts are empty and zero, and
every channel is `huff_type` 0 with `huff_lsbs` 24. The bit that gives each presence flag its group is the order of
§8.2 from bit 7 down; every stream sends 0xFF, so the assignment is **provisional, owner to confirm**.

**20. The Huffman codebooks (App. C).** The three codebooks decode every residual of every stream. Their codes use
255/256 of the code space (the codes are prefix-free: checked at compile time), so an unused 9-bit prefix is an error
(`ErrorKind::kBadBlockData`).

**21. Block data length (§8.1).** With `data_check_present`, `block_data_bits` counts the block's data from the start of
its own 16-bit field to the end of the sample data, where the block data CRC byte follows: a block whose samples take
n bits carries n + 16. The first `hb_data_check` counted from the end of the field, and FFmpeg's strict decode of it said
`block data length mismatch`; counting from the start of the field it decodes without a message
(`python3 tools/checks/verify_truehd_interop.py --handbuilt`). **Provisional, owner to confirm.** No stream FFmpeg writes sets
the flag. FFmpeg accepts a zero CRC byte (question 9), so the CRC has no oracle.

**22. Extra data (§16.1) and the terminators written by `tools/references/truehd_writer.py`.** Read and written as
the specification lays them out: a header word (`header_check_nibble`, `extra_data_length`), a word with
`evo_reserved` and `evo_frame_byte_length`, the payload, zero padding, and the parity byte; the length is taken as the
words of the whole extra data less one (question 19), and the decoder does not depend on it. The payload
is carried as opaque bytes (read, provisionally, as an evolution frame: "Atmos, spec v3.6", F). `terminatorB` (0x1234) is read right after the last block's flag of substream 3. No stream
FFmpeg writes has either. FFmpeg's strict decode of `hb_extra_data` returns the samples and no payload, so the extra data's
layout has no oracle; `terminatorB` is in `hb_sixteen_channels`, whose restart sync 0x31EC FFmpeg refuses
(`testdata/truehd/handbuilt/`).

**23. Noise generator 0 (§17.2, v3.5).** The two noise channels sit after the matrix channels in the coefficient order
(coefficient indices `max_matrix_chan + 1` and `+ 2`, which entry 8 found in the streams). Each sample, in order:
`shr7 = seed >> 7`; channel 1 is `int8(seed >> 15) << noise_shift`; channel 2 is `int8(shr7) << noise_shift`; then
`seed = (seed << 16) ^ shr7 ^ (shr7 << 5)` in 32 bits, where `shr7` is the 16 bits `(seed >> 7) & 0xFFFF` (Q5: FFmpeg's
decoder reads it so; the 32-bit `seed >> 7` of the text gives another sequence). The seed is loaded from `noisegen_seed` at each restart and
runs on across blocks and units; it takes one step for every sample, whether or not a matrix draws on the noise.
`matrix_noise_shift` is not sent for sync 0x31EA (the reader sends it for 0x31EB, §10.2). No stream FFmpeg writes has a
non-zero noise coefficient, so the generator is checked on the hand-built `hb_noise_generator_0`, whose every sample
FFmpeg's strict decode reproduces (1600 samples, three restart intervals; Q5).

## Encoder (phase T2a)

Entries 30 and up come from writing a stream and reading it back in FFmpeg's strict decode
(`tools/checks/verify_truehd_encode_interop.py`). That is a stronger check of a reading than decoding FFmpeg's own
streams: the encoder writes things FFmpeg's encoder never does, and FFmpeg's decoder says whether they are right.

**30. `peak_data_rate` (§4.4).** FFmpeg's streams hold 3199 at 48 kHz, 3482 at 44.1, 1599 at 96 and 799 at 192 (the bytes
after the signature: `8c 7f`, `8d 9a`, `86 3f`, `83 1f`; the top bit is `is_vbr`). raw x rate / 16 is 9.597, 9.597, 9.594
and 9.588 Mbps; raw x 200 is 640, 696, 320 and 160 kbps for streams of 1 to 4 Mbps. The encoder reads the field as
raw x rate / 16 and writes `peak_data_rate_bps x 16 / rate`. Nothing decodes differently. **Provisional, owner to
confirm** (Q10).

**31. How the channels are spread over substreams.** FFmpeg's TrueHD 5.1 streams have two substreams: substream 0 codes
rows 0 and 1 (L, R), substream 1 rows 2 to 5, `ch_assign` is the identity and there are no matrices
(`dump_struct.py truehd_m51_s24.thd`); a 2 channel decode therefore gives L and R unchanged. The encoder spreads
channels the same way, and puts rows 6 and 7 of an 8 channel stream in a third substream. At 176.4 and 192 kHz a stream
has one substream if it has 1 or 2 channels and two (2 and the rest, at most 6 channels) otherwise (entry 91). FFmpeg writes no 7.1 stream, so the three substream form has FFmpeg's decoder as its only
check: it decodes it (entries 32 to 34).

**32. A substream above 6 channels (§7.2, §10.2).** A stream whose third substream (rows 6 and 7) has restart sync 0x31EA
is refused by FFmpeg's decoder: `9 channels (more than the maximum supported by the decoder) is not implemented`, then
`No restart header present in substream 2` for every unit. The same stream with that substream's sync 0x31EB
(`noise_type` 1) decodes. A matrix in a `noise_type` substream sends one coefficient flag for each matrix channel and a
4 bit noise shift after them; the two flags for the noise channels that entry 8 found in the streams without noise are
absent. With them FFmpeg reports `Invalid channel 15 specified as output from matrix` and `substream 2 length
mismatch`; without them the 29 intervals of a 3 s 7.1 stream decode bit-exactly. The encoder writes 0x31EB for a
substream whose last row is above 5, with a zero seed, zero shifts and no matrix drawing on a noise channel. The decoder
accepts a `noise_type` restart and refuses only the matrices that need generator 1's table (below; the table is still
not available, Q5). **Provisional, owner to confirm.**

As a decoder, then: a matrix under noise_type 1 whose `matrix_noise_shift` (TH spec §17.3) is non-zero injects noise from
generator 1's table. Until TH spec v3.7 supplied the table (§17.4) the decoder refused such a matrix, and LSB bypass under that sync
(`ErrorKind::kUnsupported`); entry 44 is the decoding now. `hb_noise_type1` (every shift zero) and `hb_noise_type1_shift` (a shift of 3)
both decode, in the decoder, in `tools/references/truehd_syntax.py` and in FFmpeg's strict decode (`verify_truehd_interop.py
--handbuilt`).

**33. FFmpeg's channel order and the six channel field.** For 7 and 8 channel streams FFmpeg's decode returns the channels
in the order of its own layout bits: a stream in the order L R C LFE Ls Rs Lrs Rrs comes back as L R C LFE Lrs Rrs Ls Rs
(columns 0 1 2 3 6 7 4 5), and L R C Ls Rs Lrs Rrs as columns 0 1 2 5 6 3 4. A 7 channel stream whose substream 1 held
6 rows while `sixch_decoder_channel_assignment` named 5 channels (0x0B) was refused with `channel count mismatch`; with
substream 1 holding the 5 rows the field names (Lrs and Rrs in substream 2) it decodes. The rule used: substream 1
holds as many rows as the assignment's low four bits name. **Provisional, owner to confirm.** FFmpeg also refuses a major sync
whose six channel assignment is zero (the first hand-built streams had one), so the hand-built writer now writes the
assignment as the encoder does: in the eight channel field and, as far as six channels fit, in the six channel field.

**34. A substream's matrices (§2.3, §20.2; corrects entry 15).** Entry 15 had substream 1 take the rows substream 0
produced after its matrices. FFmpeg's decoder gives it the rows before them: a 3 channel stream with a matrix in
substream 0 alone decodes with the matrix's output channel equal to its pre-matrix value (`L - R` where `L` was
expected) in every restart interval that has one, and the same stream with the matrix also in substream 1 decodes
bit-exactly. So a substream's matrices shape that substream's own output and nothing a later substream reads. The
decoder now works on a copy of the rows for the matrices and the output. The encoder puts a pair's matrix in every
substream that decodes both rows. **Provisional, owner to confirm.**

**35. FIR order at 176.4 and 192 kHz (§9.6).** `dump_struct.py truehd_st192_s24.thd` shows FFmpeg's 192 kHz stereo stream
with order 7 filters, where §9.6 allows 4 in substream 0. The encoder obeys the specification: its 192 kHz stereo stream
is 5.5 % larger than FFmpeg's (`verify_truehd_encode_interop.py`, `music-st192-s24`). Q12.

**36. The restart header's `max_*` fields (§7.1, entry 7).** FFmpeg writes `max_shift` 0 and `max_lsbs` 18 and 19 (24 bit
sources, first interval) and 10 with `max_shift` 7 (a 16 bit source), `max_bits` and `max_bits_repeat` 21 for stereo and
mono and 24 for 5.1, always equal to each other. `max_shift` is the output shift and `max_lsbs` the largest `huff_lsbs`
the interval sends; the other two vary in a way no simple rule explains. The encoder writes the output shift, the
largest `huff_lsbs` it uses in the interval, and 24 for both others. FFmpeg's decoder does not use them.
**Provisional.**

**37. `input_timing` and the rate model (§3.4, §18).** FFmpeg's units carry `(n - 1) x samples_per_unit` mod 65536, and its
restart headers `output_timing` = the first sample of the unit mod 65536. The encoder writes the same unless the unit
could not arrive at the declared peak rate in time: the unit may start to arrive when the previous one has finished and
no sooner than one unit duration after the previous start (§3.4), and the stream fails (or counts a `rate_violation`) if
a unit would finish arriving later than 75 ms after its slot (§18).

**38. Downmix presentations (§2.2, §10.5).** The specification describes substreams 0 and 1 as the 2 and 6 channel
presentations of an 8 channel stream, and §10.5 says the matrices of a later substream take the folded-in channels out
again; it gives no gains and no limiter. `DownmixMode::kStandard` writes one reading: substream 0 holds
`L + gC*C + gLFE*LFE + gS*Ls` and the same for R (defaults 1/sqrt(2), 0 and 1/sqrt(2)); in an 8 channel stream
substream 1 holds a 5.1 whose surrounds are `Ls + gR*Lrs` (gR 1/sqrt(2)) and substream 2 undoes that. Each later
substream's matrices carry every earlier step, because a substream reads the rows its predecessor decoded before that
predecessor's matrices (entry 34): the stereo steps first (coefficient -gain on each source, 1.0 on the row itself,
`frac_bits` 14, so the sent coefficient is 16 bits), then the rear steps. When a fold would leave a downmix row outside
24 bits in a restart interval, the gains of that fold are multiplied by 0.75, 0.5 and 0.25 in turn and finally dropped,
and the interval is counted in `EncoderStats::downmix_reduced_intervals`. FFmpeg's decoder returns the last
substream only, so its strict decode of these streams checks that the full presentation comes back exactly and nothing
about the downmix; the library's tests read the 2 and 6 channel presentations back and compare them with the formula
(**provisional, owner to confirm the gains and the limiter**; open question 13).

**39. Channel assignment codes (§13.1, §13.2).** §13.2 listed 0x0B as 5.1 and 0x0F as 7.1. §13.1's bit table, which the
streams follow, makes 0x0F L R, C, LFE, Ls Rs (bits 0 to 3: 5.1), 7.1 0x4F (with Lrs Rrs, bit 6) and 0x0B L R C Ls Rs
(5.0). FFmpeg's 5.1 streams carry 0xF, and its strict decode of this library's 7.1 streams (0x4F) is exact. The library
follows §13.1. 0x13 ("additional heights") and 0x17 ("full Atmos configuration") name no layout the bit table can say and are
not used. TH spec v3.9 §13.2 now says the same: the field is a bitmask, 0x0B is 5.0, 0x0F 5.1, 0x4F 7.1, and the "Atmos codes" do
not exist (TH-16). Every mapping of an assignment to channels, to a WAV mask or to a count goes through
`channels_of_assignment` and `channel_count_of_assignment`, which read the bits; nothing in the tree used the old table
(`test_checks.cpp` holds the four codes and shows 0x13 and 0x17 as plain bit sets). **Confirmed by TH spec v3.9 §13.2.**

**40. Blocks per access unit (§3.3, §8.1, §8.4).** The specification says an access unit holds 40 samples and 8 blocks (§3.3,
§8.1), and §8.4 a block of 40 samples and "8 blocks per access unit = 320 samples": the three cannot all hold. FFmpeg's streams
have one block of the whole unit in an access unit without a restart header and two (8 samples, then the rest) in one with it
(entry 19). The encoder writes the same, and the decoder reads any sequence of blocks of 8 to 160 samples that adds up to at
most 255 in a unit.

**41. What the library does not check or model.** Rules the specification states that the decoder does not enforce: §11.4's detection of positive and negative saturation, its
29-bit limit for a Huffman sample and its ninth bit; §9.2 and §9.3's coeff_q of at least 8, `coeff_bits + coeff_shift` of at
most 16, the ban on a coefficient of -32768, the range of `state_bits` and of the state, and the range of a filter's output;
`output_shift` above `max_shift`; §16.8's `extra_data_length` within the unit, its capacity rule and `evo_reserved` zero; §8.4's
two blocks per restart interval and at most two blocks per segment with two substreams; §7.5's restart-gap rules, and §3.3's
minimum of 16 samples per unit. The decoder does refuse more than 4 substreams, a FIR and IIR order above 8 together,
FIR and IIR filters with different coeff_q, and more than 255 samples in a unit. The encoder keeps §9.2 and §9.3's filter limits
(`libs/truehd/tests/encoder/test_coding.cpp`) and writes extra data that fits §16.8; the hand-built writer keeps coeff_q at 8 or more. Two
rules the encoder does not keep: it writes a restart interval of 1 unit throughout when asked (`restart_interval_units` 1),
which §7.5's non-splice rule forbids (a gap under 8 must be followed by one of 8 or more), and FFmpeg's strict decode reads
such a stream exactly (the quick matrix of `verify_truehd_encode_interop.py` has the case); and neither the encoder nor the
decoder models §18.1's 30,000-byte FIFO, the encoder keeping the peak rate unit by unit (entry 37), a weaker rule than the
buffer.

**42. Which way `ch_assign` reads (§7.1, §7.4).** §7.4: "The 6-bit `ch_assign` field maps matrix channels to output
channels." The library first read `ch_assign[output channel]` as the matrix channel that output channel takes. The two
readings are one permutation and its inverse, and they are the same whenever the permutation is its own inverse: the
identity, which is every stream FFmpeg's encoder writes, and a swap, which is the permutation `hb_matrices` carries
(`[1, 0, 2, 3, 5, 4]`). No fixture told them apart. The differential fuzzer found a stream that does: `truehd_c40_s16.thd`
with the third substream's `ch_assign` changed to `[0, 1, 2, 2]` (and the checks put right). FFmpeg's strict decode gave
the outputs 0 to 3 the matrix channels 0, 1, 3 and 0: for each matrix channel `m` in order, output `ch_assign[m]` takes
matrix channel `m` (so the later of two assignments to output 2 wins), and the output nobody was assigned (3) keeps its
initial matrix channel 0. That is the reading of §7.4's sentence taken literally, `ch_assign[matrix channel]` being the
output channel. The library now reads it so: output channel `p` takes the matrix channel `m` with `ch_assign[m] == p`, and
the lossless check shifts by that `m`. For a permutation that is not its own inverse (`[1, 2, 0]`) the two readings
decode differently. Evidence: a clean three-cycle, `ch_assign` `[1, 2, 0]`, in a three-channel stream made with
`tools/references/truehd_writer.py` (two or more restart intervals, three FIR channels): FFmpeg's strict decode of it
gives the samples the new reading gives, the lossless check included (no warning), and not those of the first reading;
the committed `tools/references/truehd_syntax.py` agrees. `libs/truehd/tests/decoder/test_channel_assignment.cpp` builds
the same kind of stream and holds the output and the lossless check to the new reading. Is this the way the owner's
specification means §7.4? **Provisional, owner to confirm** (open question 41 is the related one). A `ch_assign` with a
repeated value is refused. Not added to `testdata/truehd/handbuilt`: that set is the fixtures' (a stream with a cyclic
`ch_assign` should join it).

**43. `output_shift` is indexed by the matrix channel (§8.2, §7.3; with entries 12 and 42).** The library shifted the
output channel in position `p` by `output_shift[p]`. On the owner's Blu-ray (a TrueHD Atmos stream)
the second and third substreams carry a permuted `ch_assign` and a different shift for each channel, and the lossless check of every
restart interval failed in both of them, with the 6 and 8 channel presentations stopping at the second restart. The shift is the one of
the matrix channel the output takes (`output_shift[m]` with `m` the channel `output_source[p]` names), the same index the lossless
check's fold shifts by (entries 12 and 42). With that change the 2, 6 and 8 channel presentations of the whole 60 s excerpt (72,753
access units) decode with every lossless-check interval ok (568, 1,136 and 1,704), and the 8 channel output equals FFmpeg's strict decode
sample for sample (2.9 million samples a channel, FFmpeg's channel order of entry 33). With the shift by position, or with the fold by
position, the second and third substreams fail every interval. The streams that carry the same shift for every channel (FFmpeg's, the
encoder's, the hand-built ones) cannot tell the two apart, which is why no fixture caught it. `test_channel_assignment.cpp` and
`test_kernels.cpp` hold both; `tools/references/truehd_syntax.py` reads it the same way. The encoder writes one shift for all channels
and is unchanged. **Confirmed (2026-10-31):** TH spec v3.9 §7.3 writes `output_shift[mat_ch]`, the discs agree, and so does the DEE set (question 6 has the numbers: 32 PASS legs fail
with the shift by position).
**44. Noise generator 1 (§17.3, §17.4; TH spec v3.7 and v3.9).** Restart sync 0x31EB is `noise_type` 1. Under it a substream fills a buffer of
int8 values for every access unit from the table of §17.4, indexed by `seed >> 15` (low 8 bits), with `seed = (seed << 8) ^ index ^ (index
<< 5)` in 32 bits, and a matrix with a non-zero `matrix_noise_shift` adds `buffer[index] * 2^(shift + 7)` to its sum before the sum is
shifted down by 14 (the quantiser mask and the explicit LSB of `lsb_bypass`, entry 11, come after). The table, the recurrence and the
scale are v3.7's. Three details v3.7 does not give (it names `access_unit_size_pow2` and `index_orig` and defines neither; question 43):

- The buffer has 64 entries at 44.1 and 48 kHz, 128 at 88.2 and 96, 256 at 176.4 and 192 (64 << the rate factor).
- One buffer is filled for each access unit of each substream under `noise_type` 1, whether or not a matrix of it draws noise: the seed
  the restart header loads runs on by that many steps for every unit, so the unit after a unit with no noise shift still starts where
  the buffer fill left it. A restart header loads the seed again. The restart header's own `noise_shift` is generator 0's alone.
- Matrix `k` of `N` (counting from 0 in the order the block header lists them) starts each access unit at buffer index `N - k` and takes
  `2 * (N - k) + 1` as its stride, one stride for every sample of the unit, wrapping at the buffer size; the index runs on across the
  blocks of a unit and starts again at the next unit. A matrix whose shift is zero draws nothing but still counts in `N`.

All three were measured, not read: FFmpeg 6.1.1's strict decode of hand-built streams (`hb_noise_generator_1`, `_96k`, `_192k`,
`hb_noise_type1_shift`, `hb_noise_type1_lsb_bypass`), whose expected samples `tools/references/truehd_writer.py` computes from the table
and the three rules above independently of the decoders, equals those samples in FFmpeg, in `tools/references/truehd_syntax.py` and in the
library, at 48, 96 and 192 kHz, with 1 to 3 matrices, shifts from 1 to 15, a quantised output channel and a restart interval that loads the
seed three times. **Scored by the DEE set (2026-10-31),** question 43 has the numbers. Held by `libs/truehd/tests/decoder/test_handbuilt.cpp`, `test_kernels.cpp`
and `tools/checks/test_truehd_noise_table.py` (the table typed twice).

**45. The output shift is listed by matrix channel: what the other oracles say (§7.3, §8.2; TH spec v3.9; with entry 43).** Entry 43 is
the owner's Blu-ray; the same fault was found a second way. `output_shift[ch]` for `ch` = 0 to `max_matrix_chan` is the shift of *matrix
channel* `ch`, not of output position `ch`: the output position `p` takes the matrix channel `m` with `ch_assign[m] == p` (entry 42) and
is shifted by `output_shift[m]`; the lossless fold takes the shifted sample (entry 12). TH spec v3.9 §7.3 writes `output_shift[mat_ch]`,
and FFmpeg 6.1.1's strict decode of `hb_output_shift_permuted` (`ch_assign` [1, 2, 0], shifts 1, 2, 3) shifts by matrix channel, which the
FFmpeg-made streams and `hb_matrices` (whose one shifted channel is a fixed point of its `ch_assign`) could not show. The DEE gold set
showed it too: the 6 and 8 channel legs of `testdata/truehd-dee` stopped at access unit 128 with a failing lossless check in the second
substream (`thd-fx-6ch-music-48k24`, `thd-fx-8ch-tones-48k24-dmx6-dmx2`) and decode to their sources, with every substream's check
passing, since this was changed; in the whole set the 6 and 8 channel legs that PASS are 57 of the 87 PASS legs of 2026-10-31. Held by `hb_output_shift_permuted`, `hb_output_shift_negative` and `test_kernels.cpp`.

**46. What follows the last block of a segment (§3.5, §16.5; TH spec v3.9).** Zero padding to the end of the segment, or a terminator:
terminatorA, `0xD234E` or `0x348D3`, followed by the 12-bit `zero_samples` count, as the last 32 bits of the segment of substream 0
to 2; terminatorB, `0x1234`, as the 16 bits after the last block or the last 16 bits of the segment of substream 3. The decoder accepts all
of them and a segment with none. A terminatorA right after the last block, before the padding, is counted by the probe and refused by the
strict decode (more than 15 bits after the last block), since no stream shows it and the spec's own placement is the end of the
segment. FFmpeg reads the end-of-stream marker as `0xD234E` only: `hb_marker_shifted` (0x348D3 in every unit) and
`hb_sixteen_channels_b_end` are refused by it (the manifest says so), and decode in the library and the Python reference. Held by
`test_handbuilt.cpp` and `test_substream3.cpp`.

**47. `extended_substream_info` is the low pair of the four bits (§4.1, §4.5; TH spec v3.9; the owner's Blu-ray).** §4.1 lists "2+2 bits (low 2 bits
used, upper 2 reserved)" after the substream count. The library read the upper pair as `extended_substream_info` and the lower as
reserved, which the FFmpeg-made streams cannot show (both are zero). The Atmos stream on the owner's Blu-ray has 0x43 there: four substreams, the upper pair 0, the low pair 3, and its major sync carries the 16-channel extension of
§14.2, which the old reading never looked for. The pair is now read and written the other way round and any non-zero value of the low
pair means an extended substream; §4.5 lists 0, 1 and 2 and the disc has 3, which the table does not say. `test_access_unit.cpp` holds
the byte. **Confirmed by the Blu-ray; the meaning of 3 is open (question 46).**

**48. The restart sync of substream 1 (§7.2; TH spec v3.9).** v3.9 §7.2: a non-Atmos substream uses 0x31EA or 0x31EB whatever its index,
0x31EC marks the 16-channel Atmos substream only, and substream 1 SHALL carry 0x31EB unless it is the last substream of a 6 channel
presentation (the third, 8 channel substream of a non-Atmos 7.1 stream carries 0x31EB too). The owner's Blu-ray agrees: 0x31EA in
substream 0, 0x31EB in 1 and 2, 0x31EC in 3. The encoder wrote 0x31EB only for a substream with a channel above 5 (entry 32); it now
writes it for substream 1 of every stream that has a third substream (7 and 8 channels, with or without the downmix presentations) and
0x31EA for the last substream of a 5.1 stream (**changed by entry 97: now 0x31EB in substream 1 of every stream of several substreams**). The matrices of such a substream carry the 4-bit noise shift, zero, and no noise
channel coefficients (entry 32); FFmpeg's strict decode of those streams is exact (`verify_truehd_encode_interop.py`, the 7 and 8 channel
cases), and `test_encoder.cpp` reads the syncs. The decoder takes 0x31EA, 0x31EB and 0x31EC in any substream and ties nothing but the
`huff_lsbs` limit (31) to 0x31EC; v3.9 says only that 0x31EC marks the Atmos substream, so it does not refuse it elsewhere. §2.3, §20.1
and Appendix A still show the earlier reading (one shared 13-bit sync 0x18F5; 0x31EB for substreams 0 and 1; 0x31EC for substreams 2 and
3): question 47. **Confirmed by TH spec v3.9 §7.2** (its stated confidence is medium-high).

**49. Downmix coefficients (§10.5; TH spec v3.9).** DEE range-checks the downmix coefficients it is given by magnitude: it rejects
`|c| >= 16`, or `>= 32` for an Atmos substream. The encoder's `DownmixGains` (centre, surround, LFE, rear to surround) are refused
outside 0 to 1.99, which keeps them inside DEE's bound and below the 2 the 16 bit matrix coefficient (`frac_bits` 14) can carry; a gain
between 2 and 16, or a negative one, would need a coarser `frac_bits` and the output shift DEE uses for headroom (question 48). Nothing
changed. `test_downmix.cpp` holds the refusal.

**50. Bytes ahead of the first access unit (§3.1; the DEE gold set's timecode streams).** A raw TrueHD file may start with something that is not
an access unit: DEE's streams made with an embedded timecode (`thd-fx-2ch-music-48k24-timecode` and four more) have a packet of 16 bytes
ahead of the first access unit, which `forge` took for an AC-3 file ("no 0x0B77 sync word where a frame should begin") because detection
wanted a major sync at byte 4. What the packet holds was not looked at and is not decided here. The library's `ElementaryReader` already
passed bytes to find a major sync; `find_stream_start` now gives the rule for the start, which the reader, `probe_stream` and `forge`'s
detection share: the first access unit has to read (its check nibble, its major sync with a good CRC-16, its directory), and when it is
not at byte 0 the unit after it has to read too (or the data ends inside it with a header that reads), the search stopping at
`kMaxLeadingBytes` (64 KiB) so that bytes which only look like a major sync are not a stream. The bytes passed are
`ElementaryReader::leading_bytes()`, a part of `skipped_bytes()` that is a warning ("N byte(s) ahead of the first access unit are not
part of the stream and are skipped"), not an error: `forge decode` exits 0 and its strict decode goes on, `probe` exits 0 and its JSON
has `leading_bytes` beside `skipped_bytes` (which stays the loss after the first unit). `probe` looks at the first 80 KiB of a file or
pipe to tell what it is, where it looked at 4 KiB. A stream with an AC-3 core in front or between its units is not changed: the unit after
the first has to read, and an AC-3 frame is not one. Held by `test_elementary.cpp` (the rule, with decoys, a single unit, the limit and
noise) and `test_cli_truehd.cpp` (a fixture with 1, 28 and 4096 bytes of three fills in front: same PCM, a warning, exit 0). The
timecode fixture scores PASS. **Provisional, owner to confirm** (question 49).

**60. Matrix coefficients to `frac_bits` 15 (§10.2; entry 8).** §10.2 gives `frac_bits` as 4 bits and a coefficient of `frac_bits + 2`
bits, so 15 is a legal value and a 17 bit coefficient, finer than the 2^-14 the decoder scaled every coefficient to (the decoder refused
`frac_bits` above 14, and `1 << (14 - 15)` has no value). The decoder now scales the coefficients to 2^-15 and shifts the sum by 15; for any
`frac_bits` up to 14 that is the same output sample for sample (the sum is twice as large and shifted one more), the matrix noise of
§17.3 is scaled to match, and the limit is gone. The encoder still writes `frac_bits` 14 or less and is unchanged. The owner's discs are
reported to carry `frac_bits` from 0 to 15 in the 12 channel substream (restart sync 0x31EC); whether those values are real or the sign of
a block header read at the wrong width is not settled (question 60). Held by `test_kernels.cpp` (a coefficient with the last bit), `test_syntax.cpp`
(17 bit coefficients round-trip), the hand-built `hb_substream3_fine_matrices` (twelve channels, `frac_bits` 15, 14, 13 and 0, decoded
sample for sample and by the Python reference). **Correct for streams that use it (the arithmetic is exact); provisional for the disc
until step 1 of WP1 passes every lossless-check interval.**

**61. Substream 3 as objects (§15.6, §15.16; TS 103 420 §5.5, §5.6.4.8).** `forge decode truehd-presentation=all` gives the channels of
substream 3 (12 to 16) in the order the stream carries them, and `objects_dir=` and `adm_out=` read them as objects: channel i is object i
of the object audio metadata in the stream's evolution frames (payload id 11, the EMDF reading), a dynamic-object-only programme with an
LFE having the LFE as object 0, and a bed programme the Table 12 labels in payload order. Channel i's audio is `object_NN.wav`; the ADM master
has the beds as DirectSpeakers and the dynamic objects as Objects, each update block timed from the first sample of the access unit whose
extra data held it, plus the payload's `smploffst`, plus the update's sample offset, plus 32 samples a unit of the block's offset factor
(TS 103 420 §5.5.7). Nothing is written when the programme and the channel count disagree, or the programme uses intermediate spatial
format, several bed instances or a non-standard bed assignment (the warning says which). `forge decode ... adm_out` without `all` is the
presentation's bed alone (§15.20), each channel a DirectSpeakers channel at the room position of its label. The first programme in the
stream decides the plan; a later payload that describes another programme is counted and not followed. Held by `test_cli_truehd_objects.cpp`
(channel for channel against the multichannel decode, over `hb_atmos_objects`, whose payloads `build_payload` made). **Provisional, owner
to confirm** (questions 61 and 62): only E-AC-3's reader (`libs/objects`) and the stream's own channel count check the metadata.

**63. The Atmos stream the encoder writes (§4.5, §6.4, §7.2, §14.2, §15.3; entries 17, 46, 47, 60 and 61).** `AtmosConfig::object_channels`
(1 to 16, with `channels` 8 and 48 kHz) adds a fourth substream: restart sync 0x31EC, `min_chan` 0, `max_chan` and `max_matrix_chan` the
channel count less one, the identity `ch_assign`, no matrix, a FIR filter per channel as for the others, no terminatorB (the discs have none,
entry 3). The major sync has four substreams, `substream_info` 0xFC, `extended_substream_info` 3, `extra_present` and the 16-channel extension
(`object_meaning`): the 4 bit length is the number of 16-bit words the fields take less one, so a dynamic-object-only programme is the 32 byte
major sync of the discs. `encode()` takes `channels` + `object_channels` values a frame, the bed first. The bed's substreams are the stream a
7.1 encode of the bed alone writes, byte for byte (`test_encoder_atmos.cpp`), so a decoder that reads three substreams finds it. The decode of
the stream by this library and by `tools/references/truehd_syntax.py` (which reads the longer major sync by its CRC, as the library does) is
the bed and the object channels, sample for sample, for the real-audio programme of the test. `verify` decodes each unit with both presentations.
**Provisional, owner to confirm** (question 63); entry 104 has the decoder outside this repository that reads it.

**64. The metadata `truehd-atmos` writes (§15.4, §15.5.3, §16.1; entries 61 to 63).** Frame k of the object audio metadata starts at sample
1536 k. It is carried in the extra data of the access unit that holds that sample (40 samples a unit at 48 kHz), the update's own sample offset
(0 to 31) and the block's offset factor (32 samples a unit) adding up to the sample's place in the unit, which is how the reader adds them back
(`forge decode` and `ObjectScene` positions evaluated at the frame's end). The evolution frame is `iclforge::objects::emdf::build_container`
without the 32 bits of sync and length that introduce it in E-AC-3's skip field; the payload configuration is Table 56's, the protection codes
are 32 and 8 bits of zeros. The 7.1 bed is the objects placed on 7.1 speakers by `iclforge::render`'s layout renderer from the positions as the
payload codes them (so it equals `forge decode truehd-render=`'s output exactly). An ADM master (BW64, or a RIFF file with an `axml` chunk) is
read as `atmos-adm` reads one: its LFE channels summed into channel 0 and every other channel, bed or object, a dynamic object on the path the
master gives it (a bed channel pinned at its speaker's position; the stream's own beds, §15.6, are not written); the master's 24 bit samples
survive. **Provisional, owner to confirm** (question 64).

**65. What the owner's first disc shows of substream 3 (§7.2, §10.2, §15.3; entries 60 and 61).** One excerpt of one disc, 12 channels (the
probe's and the search script's own output; nothing of the audio). (a) The restart header reads cleanly: sync 0x31EC (noise type 0),
`min_chan` 8, `max_chan` 11, `max_matrix_chan` 11, a 12 entry `ch_assign` that is a permutation of 0 to 11, a restart header check. So
substream 3 codes the channels 8 to 11 and its matrices read the 7.1 bed's rows 0 to 7 from substreams 0 to 2; it is not 12 independent
channels, and the `ch_assign` order is the row order of the 12 outputs. (b) The first block header sends 13 primitive matrices with
`frac_bits` 15, 11, 7, 13, 0, 12 and others, every coefficient the width `frac_bits + 2`, and a presence bit for each of the 12 matrix
channels and the two noise channels; several matrices have output channel 15, above `max_matrix_chan`. The decoder refused that
("matrix output channel above max_matrix_chan"); the field is 4 bits and a row buffer has 16 rows, so the limit is gone. (c) The fields after
the matrices do not read: the output shifts and quantiser steps come out as 13, 14, 9, ... and the next filter has a 19 bit coefficient, so
the parse is off by then, at a field before it or in the matrices past what was printed. (d) The evolution frames read as the EMDF container
in 229 of 229 access units that carry extra data (payload id 11, 50 or 51 bytes), 227 of them a dynamic-object-only programme with an LFE,
11 dynamic objects and one update block: the 12 channels are the LFE and 11 objects, as entry 61 reads them. The check nibble, framing and
parity of all 229 pass. **Provisional**: (a), (b) and (d) are what the disc shows; (c) is the open part of question 60.

**66. AC-3 core frames between the access units of a Blu-ray track (§3.3, §21.2).** A TrueHD track of a
Blu-ray transport stream carries the programme's AC-3 core (here 448 kbit/s, 1792 bytes, one every 38 or 39 access units) between its
access units. `forge decode` and `probe` set the frames aside when they read the transport stream itself, or a bare stream that begins with
one, but not for the bare stream `forge demux` writes from it, which begins with a TrueHD unit. `ElementaryReader` then took the first frame
for a unit that does not read and went on to the next major sync: of the owner's first 9 MB excerpt it read 5,476 units and skipped 7.4 MB,
and `truehd_substream3_search.py` read the frames as units, so its search, its `--directory` table and its restart at unit 5 were of
bytes that are not TrueHD. `ElementaryReader`, `probe_stream`, `find_stream_start` and `tools/references/truehd_syntax.py` now pass over a
frame (the A/52 sync word, 48 kHz, a frame size code of the table, a bit stream id of 8 or less, and the frame inside the data) and count it in
`core_frames()` and `core_bytes()`, not in `skipped_bytes()`. Held by `test_elementary.cpp` and a hand-built stream with a frame every five
units, which decodes to the same samples as without. **Correct.** Not changed: the Hearth player's own index (`truehd_index.cpp`) still walks
units by length alone. Of entry 65, only the restart header, the first block header (a unit with a major sync) and the object audio metadata
stand; the rest of what it says of later units has to be read again on the full stream.

**67. The first block of a restart of substream 3, from the owner's excerpt (§8.2, §10.2; entries 60 and 65).** On the full stream (28,993
units, 33 restarts of substream 3): units 0 and 1 are start-up restarts whose first blocks differ from each other and from the rest; from unit 79
on the 31 restarts, 128 units apart, agree bit for bit on the 1,714 bits after the restart header (the first bit sent is 0, so no new
presence flags and no block size, then a matrix group with a count of 14), after which the sample data differs. The continuation blocks of the
substream read as §8.2 has them for channels 8 to 11 (units 2 and 3: new block size 40; a channel with only `huff_type` 0 and `huff_lsbs` 8). So
what is not read is inside the first block's matrices, or between them and the sample data. Not the layout: no combination of 0 to 63 bits ahead of
the block, 8 to 23 presence bits a matrix, 0 or 4 bits of noise shift, a 1 to 4 bit coefficient width over `frac_bits`, a 4 or 5 bit count, a 4 or 5
bit output channel, the output shift and quantiser step counts of 4, 8, 12, 14 or 16, 4, 12 or 16 channels, and with or without the FIR state flag,
gives matrices whose coefficients stay near the unit range and a tail that is two zero flags and valid filters (coefficient shift 8 or more, widths
to 16, orders to 8 and 4). **Open (question 60).** What would settle it is a controlled input: an Atmos stream from the owner's encoder whose objects
are silent but for one, and a second with that object moved, so that the bits that change are the matrix and filter fields that the one change
touches. Held by `tools/checks/truehd_substream3_search.py` (`--common-prefix`, `--dump-header`).

**68. What DEE's own encodes show of substream 3 (entries 65, 66, 67; question 60; TH spec v3.15 §15.17).** DEE 6.5.4 encodes TrueHD Atmos from the
Dolby Sollevante master at 12, 14 and 16 elements (and with a 6 s silence pad): substream 3 has `min_chan` 8, `max_chan` and `max_matrix_chan` of
elements - 1, restart sync 0x31EC, `extended_substream_info` 3, `substream_info` 0xFC. DEE's own log says the 8 channel bed is a dynamic downmix of the
objects (its matrices come from a file it builds and deletes), the 6 channel and 2 channel presentations folds of that, so the matrices of substream 3
are the inverse of an object-to-bed rendering and differ from restart to restart: the restarts of a DEE encode share 5 to 55 bits after the restart
header, even over silence, where the disc's steady restarts shared 1,714. **Reads:** the matrix layout of entry 10.2 (4 bit output channel, 4 bit
`frac_bits`, 1 bit bypass, 14 presence bits, `frac_bits` + 2 bit coefficients) reads the first matrices of a restart identically in restarts of the same
state 1,100 units apart (a noise-only matrix, an integer matrix with `frac_bits` 0, and a matrix of nine equal coefficients at `frac_bits` 11, whose
14 bit period is one flag and one coefficient). **Does not read:** the rest. No layout of 10 to 18 presence bits, with or without a 4 bit noise shift, and
a coefficient width of `frac_bits` + 1 to 3, fits the count of 12 matrices into the two complete silent restarts (656 and 672 bits), so the matrices are
coded more compactly than the standard form. **Corrections:** entry 65 (c) and entry 67 took repeated stretches for sample data; they are runs of equal
coefficients, and the 1,714 bit steady header on the disc is probably the whole matrix and channel-parameter section of 14 matrices (the standard-form parse reaches
bit 1,133 and then fails), so its length is not evidence of anything about the sample data. No reference exists in the repository: DEE deletes its matrix file, and its debug
log has no per-restart counts. **Open (question 60), parked as WP1b.** What would settle it: a licensed decoder's parse log for one restart interval, or the matrix file.

**69. The matrix section of substream 3 (TH spec v3.20 §10.2.1a; entries 8, 10, 60, 65, 67, 68).** Restart sync 0x31EC has its own matrix section, and
the decoder, the Python reference, the encoder and the hand-built streams now read and write it. The section is: two present bits (both 1), the count
less one (4 bits), then the header of every matrix (output channel 4 bits, `frac_bits` 4, `f_shift` + 1 in 3, two reserved bits, `field_m4` 4, and a
presence mask of `max_matrix_chan` + 1 bits, channel 0 first), then the coefficients of every matrix (`frac_bits` + 2 bits signed, by ascending channel
in each mask), then one bit for a second precision term. The coefficient is `raw / 2^(frac_bits - f_shift)`; `f_shift` of -1 to 6 is how a coefficient past
2 (2.3167, 6.2) is sent. There are no noise columns and no bypass bit in this section. A set extension bit is refused (nothing the owner has shows it).
**Checked on the owner's streams:** the section reads to the bit, with the extension bit 0, in nine restarts of DEE's silent encodes (matrices of
`frac_bits` 5, 12 and 13 whose coefficients are 1, -0.3015 = -1/√11 on ten channels, and 2.3167) and in the steady restart of the disc, where it is ten
matrices ending at bit 1,658 of the 1,714 shared, each with a coefficient of exactly 1.0 on its own output channel (a primitive matrix). This corrects
entries 65 (b) and (c), 67 and 68: the "13 matrices", the 29 bit stretch and the 14 bit period were this layout read as the standard one. Held by
`test_syntax.cpp` (a section written bit by bit; a set extension bit refused) and `hb_substream3_fine_matrices` (a matrix with `f_shift` 1; the decode is
sample for sample, and fails when the shift is left out). **First run on the owner's streams (2026-10-31):** every unit of the second excerpt and of `z_short.mlp` parsed to closure, so the section, the filter, channel-parameter and block-data
sections after it read as the standard ones, and the lossless check passed in substreams 0 to 2 and failed in every interval of substream 3 (243 of 243; 18 of 18). In the DEE encodes
the section failed at the first non-restart matrix update (unit 4,072 in `soll_e12` to `soll_e16`, 11,291 in `soll_sil6`): the second precision term, set there, and a section
with no headers of its own. The reader now reuses the last headers when the second present bit is 0 (and sends only coefficients), keeps the last matrices when the first is 0, and
reads the second term as A2, B2, C2 with a width and a reserved field a matrix (C2 clear reuses the last widths) and one value for each present channel; what it does to the samples
is not applied. The grammar of the term and the cause of the substream 3 check are open, so `iclforge-truehd-ss3-lab STREAM` decodes a stream under each setting of `DecoderLab`
(the lower substreams' rows read after their matrices; no quantiser mask; matrices last to first; the other sign of `f_shift`; and 96 grammars of the term) and prints one line each, with the first run's per-channel ranges of the object substream before and after its matrices. The four grammars first tried (every present channel or every channel, one width or one a matrix) all failed at the first update (unit 4,072 in `soll_e12`, 4,175 in `EX_00002a`), and the lossless check of substream 3 failed in every variant of the arithmetic. **Provisional until the owner's streams decode with every lossless check passing**
(`forge decode DISC.thd out.wav truehd-presentation=all truehd-check=lenient`): the filter, channel-parameter and block-data sections after the matrices are
the standard ones by TH spec v3.20, which this repository has not yet run on a real stream. Not changed by this entry: the encoder wrote an independent substream 3
with `min_chan` 0 (question 63); the discs and DEE code channels 8 to 11 and let the matrices rebuild 0 to 7. Entry 70 writes that structure.
**Second run (2026-10-31; lab builds d3bbef5, 34f2b6c, df9305c, 81544d7).** The second term read as one bit per matrix channel (variant 12) changes nothing. Two of the
owner's files parse to the end (`EX_00002b.thd`, `z_short.mlp`; the DEE encodes stop at the first update) and substream 3's check still fails in both (243 of 244 and 18 of 18),
while substreams 0 to 2 pass (732, 54, 927, 1,077 intervals over the files), so the fold formula is right for them. The fold scope is not the cause: the output of the coded channels alone, of the
channels below them, of the coded samples before the matrices, and of the matrix channels from 1 to 8 up, each by two shift conventions, score at chance (0 to 3 in 244), and a search
over every subset of the 24 per-channel folds (after and before the matrices) finds none above 3 of 12 intervals on `EX_00002b.thd` and 2 of 12 on `soll_sil6.mlp`. One result is not
chance: on `z_short.mlp` (channels 2 to 10 silent) the stored byte of all 12 intervals equals the fold of the *pre-matrix* row 1 alone, with no contribution from rows 0 and 11, which
carry small values (-1..1, -2..1). Read provisionally: what substream 3's check folds is not the output this decoder builds from the matrices, and in a stream with moving objects
the difference is the whole check. Open: whether the objects' matrices add dither (`field_m4` as a noise shift is untried), and what the check covers. The controlled DEE encodes that
would settle it are digital silence and a constant on one object with all others silent (DEE's licence ends 2026-11-06).
**The noise (2026-10-31, confirmed).** `field_m4` of an object matrix is its noise shift, and restart sync 0x31EC draws generator 1's noise exactly as 0x31EB does (the buffer from the
restart header's seed, the matrix's start index and stride from its place in the list, the draw scaled by `2^(shift + 8)` in the matrices' 2^-15 domain, a shift of 0 drawing none). With it
`z_short.mlp` passes every substream 3 check (18 of 18, from 0), `EX_00002b.thd` rises from 1 to 28 of 244 and `soll_sil6.mlp` from 0 to 15 of 118; a shift of `field_m4` plus or minus one passes none.
The sums say what the matrices are for: in `z_short.mlp` the original rows 0 and 11 are silent, and the small values coded there are the encoder's dither, which the three matrices
(0.293 x row 0 less row 11; row 0 less 1/√11 of rows 2 to 11; 2.3167 x row 0 plus row 11) cancel by adding it back. The decoder, the Python reference and a hand-built stream with noise shifts
(`hb_substream3_object_noise`; it fails without the rule) hold it. Open: the intervals of `EX_00002b.thd` and `soll_sil6.mlp` that still fail.
**What does not explain the rest (2026-10-31, lab builds a54d216 to 128592c).** With the noise on, `EX_00002b.thd` passes 28 of 244 intervals, `EX_00002a.thd` 17 of 206 and `soll_e12.mlp` 8 of 60,
the passes scattered (soll_e12's early intervals, with only the out 0 / out 11 pair that `z_short.mlp` passes on every interval, pass 8 of 32). None of these changes lifts a count, each by the
owner's runs: any of the 15 combinations of reading the lower substreams' rows after their matrices, no quantiser mask, matrices last to first and the other sign of `f_shift`; the object
matrices reading the bed as substream 2 outputs it (substreams 0 to 2 keep their counts, substream 3 falls); a quantiser mask on the coded rows only or the bed rows only (the block header sends one
step for all twelve rows, 4 to 6 in the three files, and an output shift of 1 on every row of `EX_00002b.thd`); a noise index counted from the block, or matrices numbered from the first; clearing
the filter histories at an object restart (no difference at all); every fold of other samples into the check, and every subset of the 24 per-channel folds. Sections do not explain it either:
`EX_00002a.thd` and `EX_00002b.thd` carry one matrix section in every interval. One block per access unit in all the owner's files, so a block-position effect is out too. In soll_e12 and EX_00002a the
passes stop where the matrix count and the sample sizes jump (intervals 32 and 34), at the parse breaks of units 4072 and 4175, where the structure after the coefficients is not read. Open, and
probably needing a controlled encode (DEE's licence ends 2026-11-06): one object with a tone and every other silent; two objects; silence; a constant on one object.
**The controlled encodes (2026-10-31, the owner's DEE synthetic masters `ctl_a` to `ctl_d`; one master of 92 channels clustered to 12 elements).** Silence (`ctl_a`, 93 of 93 intervals, every stored byte 00) and one 1 kHz
object (`ctl_b`, 93 of 93) pass. A constant on one object (`ctl_d`) passes 27 of 93, each failure off by a few low bits (XOR 03 to 07), with an output shift of 4 on every row. Two objects
(`ctl_c`) fail at unit 0: "substreams differ in their sample counts". Its first restart parses to the end of the header (ten matrices, output shift 4, no quantiser step, four coded channels), and
one matrix (output 2) has `field_2b` 1 and a coefficient of 2.0 on its own output, where every other matrix has 1.0. **Reading, provisional:** bit 0 of `field_2b` is the matrix's LSB bypass,
one bit a sample in the block data, as in the standard matrix section (the doubled coefficient loses the low bit the bypass restores). The decoder, the Python reference and the writer apply it;
`hb_substream3_object_bypass` holds it (it fails without it). To confirm: `ctl_c` decodes and its checks pass.
**The extension (2026-10-31, from `ctl_c` unit 256, a restart with A2 set).** After the coefficients: A2, B2, C2 (each one bit, B2 inside A2, C2 inside B2); with C2 set, for each matrix a width (4 bits) and
2 bits that nothing reads yet (the last widths stand when C2 is clear); then for each matrix whose width is not 0, a delta of width + 1 bits, signed, for each coefficient in its mask. Checked on the 1,184 bits
that follow the coefficients of that block: read this way the extension ends where `1` and twelve nibbles of `0100` (the output shift of 4 that every other restart of the stream has) begin. This is
the layout an earlier message from the other session proposed; it failed on unit 4072 of `soll_e12` only because that block's start was misplaced, and its lab sweep (variant 16) predated the bypass. The deltas are read and not applied:
what they do to the coefficients (a ramp over the block is the obvious candidate) is open, and so is why the first matrix of that restart (output 8, 9 coefficients) is missing from the matrix list.
The 2b = 1 matrix has a coefficient of 2.0 on its own output if the divisor is left as it is, or 1.0 if the divisor takes `field_2b` as well; the second reading is untested.
**Follow-up (2026-10-31, owner's runs).** (1) A block that sends new matrix headers keeps the extension widths of the matrix at the same place in the last set: soll_e12's first error moves from unit 4076 to 11319, soll_sil6 has 2 errors left (from 5);
the decoder does it. (2) `field_2b` does not enter the coefficient divisor: with it ctl_c passes 1 of 93 intervals, not 43. (3) The deltas refine the coefficients: coefficient = base + delta / 2^(width + 1), in units of the base's last place
(a delta is therefore half a place at most); the decoder applies them, and the finer part stands with the matrices until they are replaced. With the finer parts soll_e12 passes 11 of 296 checks (from 9) and soll_sil6 18 of 357 (from 15); a scale of
2^-width gives 10 and 15. Provisional: `hb_substream3_object_extension` (below) holds the scale in a hand-built stream, besides `test_kernels.cpp`. The failing intervals of ctl_c and EX_00002a are not helped (their objects hardly move; the deltas are near 0).
Still open: the next parse break of soll_e12 (unit 11319, "block header") and of soll_sil6 (unit 19277), and the bulk of the failing checks in files without any extension (ctl_d, EX_00002b).
**Correction to the bypass (2026-10-31).** Not bit 0 of `field_2b` but any non-zero value gives the matrix an LSB bypass. soll_e12 unit 11319 has a matrix with `field_2b` = 2: with one bypass bit a sample (40 bits in a block of 40) the block data
ends at bit 4,427 of the 4,448-bit payload, then the last-block flag, a 16-bit terminator and the padding to a byte end the segment at exactly 4,448; without it the decoder stopped 61 bits short, took the leftover bits for another block and failed in its header.
**The lossless check of a substream with 8 or more matrix channels (2026-11-01).** The fold shifts a sample by its matrix channel number **modulo 8** (the same byte as a rotation of the 32-bit word by the channel). A plain shift
loses the top bits of the 24-bit sample from channel 8 up, and that was the whole of the unexplained failures on the owner's synthetic encodes: `e8` (a sine in matrix channel 11 only; the failing bytes were always 07 or 00, the
parity of the number of negative samples), `e12`, `e2`, `d3` and `ctl_d` pass 93 of 93 with it, `ctl_b` stays at 93 of 93, and our decoded samples had been right all along (the decoded sine of `e8` is the same as the one
of `ctl_b`, deviations of -16, 0 and +16 only). Everything tried before the modulo (noise numbering and scaling, rounding, the quantiser mask, filter histories, the rows the matrices read, the length of the chain) came to
nothing because the samples were not at fault. Substreams 0 to 2 have at most 8 matrix channels and are not changed. The decoder, the encoder and the Python reference share the rule. Real music files (`soll_opt`
58 to 60 of 309) still fail most intervals; what else they need is open.
**Second correction (2026-11-01): `field_2b` is the number of bypass bits a sample.** A matrix with `field_2b` n reads n bits per sample, before the first channel's residual, and adds them (first bit most significant) to its output, whose row has a quantiser step of n. The block data of `soll_e12` unit 11319 (one matrix with n = 2) and `soll_sil6` unit 19277 (matrices with n = 1 and n = 2) then parse to 40 samples, followed by the last-block flag 1 and zero padding to the end of the segment (4,451 of 4,464 bits; 4,530 of 4,544 bits), which no other count or place gives. The earlier 'one bit' fitted `ctl_c` (n = 1) and was a coincidence for unit 11319. The object matrix section may also hold 16 matrices (the count is 4 bits plus one); soll_e16 stopped at unit 9216 on the old limit of 15.
**Limits of the finer part (robustness).** A delta is held at 2^-15 of the coefficient's place and in 32 bits: a matrix whose delta (16 bits at most) times its place (2^(15 - frac_bits + f_shift), up to 2^21) needs more is refused with `kBadParameter`
(a delta of 1024 or more at `frac_bits` 0 and `f_shift` +6 is one). The sums of rows times deltas wrap at 64 bits and do not overflow. Held by `test_object_robustness.cpp` and `test_kernels.cpp`.

**The extension in a hand-built stream (2026-10-31).** `hb_substream3_object_extension` holds the rules above in 16 access units of four matrices (outputs 8 to 11, `frac_bits` 12, 13 with `f_shift` 1, 0 and 15, noise shifts 2, 0, 5 and 3) and
seven matrix sections: new headers with C2 (widths 3, 5, 2 and 0) and deltas; new headers with different masks and C2 clear (the widths of the matrices at the same place stand); A clear (the matrices and their deltas stand);
A set and B clear (the headers stand, new coefficients, the widths stand, new deltas); a restart with B2 clear; A clear with C2 and deltas; A clear again. Two present coefficients of base 0 carry a non-zero delta. The coded channels
come from running the matrices backwards in integers, the Python reference decodes the stream with its own reading of the rules (coefficient = base + delta / 2^(width + 1) in units of the base's last place), and the C++ decode
agrees sample for sample. **The decoder had a defect this stream found:** a present coefficient whose base is 0 was dropped from the matrix, and its delta with it; it is now kept when the delta is not 0. Left out one at a time, each of the deltas, the
scale (2^-width in place of 2^-(width + 1)), the inherited widths, the deltas standing under A = 0 and the zero base fails the decode of this stream. The Python reference now reads A = 0 (the last set stands) and B = 0 (the last headers stand) as the
decoder does, and clears the set at a restart. Still provisional: the rules rest on the owner's streams and this repository's reading, and no outside decoder confirms them. The reserved 2 bits after each width stay unread.

**70. The object substream the encoder writes with matrices (`AtmosConfig::object_layout` `kBedMatrices`; entries 60, 63, 65, 68 and 69).** The structure the owner's discs and DEE's
encodes have, as far as entries 65 to 69 establish it: substream 3 has `min_chan` 8 and `max_chan` = `max_matrix_chan` = objects - 1, codes only the channels 8 and up, and its matrices
rebuild the output channels 0 to objects - 1 from the rows 0 to 7 of substreams 0 to 2 (as those substreams decode them, before their own matrices) and the coded channels. Because the 7.1
bed carries 8 channels of information and substream 3 only objects - 8, the bed cannot be an independent input: it is a function of the objects. So with `kBedMatrices` the PCM given to `encode()`
is the objects alone (9 to 16 channels, 48 kHz, `channels` 8, `DownmixMode::kNone`), and the encoder derives the bed and the coded channels. **The chain** (in the order the decoder applies
it; every matrix primitive, the coefficient on its own output exactly +1.0, -1.0 or 2.0 with the LSB bypass): (1) out 8, `frac_bits` 0, `f_shift` -1, -1.0 on itself, the sparse matrix of the
owner's streams; (2) with `object_lsb_bypass`, out objects - 1, `frac_bits` 12, `f_shift` 1, 2.0 on itself, `field_2b` 1 (bit 0 the bypass); (3) for each object k above the bed (8 and up) a matrix
on one bed row, 1.0 on itself and -g on the object (`frac_bits` 12, g = 1/√2 = 2896/4096; the rows are 0 1 2 4 5 6 7 3, so object 8 goes to L, 9 to R, 10 to C and so on, the LFE last). Every matrix of (2)
and (3) has the noise shift `object_noise_shift` in `field_m4` (0 draws none; the restart header's seed is 0x2A5F31 and is reloaded at every restart). The bed row j is then the object j plus the
objects mixed into it, rounded as the decoder rounds (a floor), and the coded channels are the objects from 8 up (the first one negated; the last one halved with its low bit in the bypass bit). This
render is a placeholder, not Dolby's (their bed is a dynamic downmix whose matrices differ from restart to restart, entry 68). **The arithmetic.** The encoder runs the chain backwards over the objects in
integers: for a matrix with own coefficient +1, `before = after - ((F >> 15) & keep)`; with -1, `before = ((F >> 15) & keep) - after`; with 2.0 and the bypass, `after - (F >> 15)` is `2 * before` plus the bit,
which is sent. F is the sum of the other rows times their coefficients (at 2^-15) plus the matrix's noise, `buffer[(left + (2 * left + 1) * position) & 63] * 2^(shift + 8)` with `left` the matrices
from this one to the end and `position` the sample in the access unit, the buffer of each access unit filled from the seed the unit before left. Then it applies the chain forwards the way the decoder does and
requires the objects back (kInternal otherwise). The output shift and the quantiser step are those of the objects (the common trailing zeros, the shift at most 7), the same for every row and
for the bed; the bypass needs a quantiser step of 0. The mix is tried at full gain, half, a quarter and none, and the first whose bed stays within 24 bits is written for the interval
(`EncoderStats::object_mix_reduced_intervals` counts the intervals that needed less). The bed's substreams carry the rows as they are: no pair matrices and no downmix, which would change what the object
matrices read. **Held by** `test_encoder_object_bed.cpp` (12, 14, 16 and 9 objects; noise shifts 0 to 7; the bypass; 16 bit sources; loud objects; the chain read back from the stream; chunking), which decodes
with the strict decoder, so the lossless check of every restart interval passes, and by `tools/checks/verify_truehd_object_bed.py`, which has `tools/references/truehd_syntax.py` decode the streams
of the encoder tool (5 configurations) to the objects, and the bed to the render computed from this entry. Each part fails when it is removed (the noise term, the bypass bits, the seed, the
24 bit fit, the layout, the sign of the first matrix). **Not done:** the objects are static within a restart interval (the matrices are sent with the restart header and the extension A2 is 0, so no
moving object and no per-block update; the matrices change only between intervals, by the gain step); no rendering matrices of Dolby's, no 12 matrix chain with the coarse matrix (`frac_bits` 5, `f_shift` 2) or
the 2.3167 coefficient; no downmix presentations with it; no rate control for the larger stream; `forge truehd-atmos` still writes `kIndependent`, with the bed its renderer makes, because the new
layout replaces that bed with the fixed render. **Provisional:** the bypass reading (entry 69) and everything else about 0x31EC that no decoder outside this repository reads.

## Atmos, spec v3.6

TH spec v3.6 (released 2026-10-29) rewrites §15 and leaves every other section as v3.5 has it. It now gives the bit-level syntax of the
object audio metadata (OAMD, §15.5 to §15.15), the program assignment (§15.6), constants (§15.8 to §15.14), a bit-level `evo_frame()`
container (§15.4) and constraints (§15.16, §15.17). The owner said the object data follows ETSI TS 103 420 and §15.1 says the OAMD bitstream
is the one that standard defines. This section sets §15.4 to §15.15 (and the constants of §15.16 and §15.17) against the public text of
ETSI TS 103 420 V1.2.1, statement by statement, and collects what is left for the owner as questions 22 to 39.

**The owner's answer of 2026-10-29 (third round).** Real streams carry both layouts, nested: the bit-level EMDF-style `evo_frame()` of §15.4 is
the outer container, and the Thrift `ContentSignature` of §16.3 sits inside one of its payloads. The answer cites two third-party projects as its
basis (not fetched or read here) and says an HMAC-SHA-256 signs the OAMD and JOC structures, which does not agree with §16.6 (ECDSA P-256) unless
the HMAC is the bits of `evo_protection()` and the ECDSA signature is the nested `ContentSignature`. Only the nesting is taken as the owner's
reading; which payload id carries the Thrift blob, where in the payload it starts, what its digest covers, what the protection bytes cover and
whether a signature comes with every frame or once per stream are **unconfirmed** and are questions 22 and 37. The library follows the nesting
(it reads the §15.4 container, carries any payload that is not id 11 as bytes with its id and size, and does not parse Thrift: `libs/truehd` has
no Thrift reader). `forge probe detail=evolution` walks a Thrift payload with the repository's reader in `libs/base` and prints field ids, types
and lengths only (section H).

**What the comparison rests on.** The standard is E-AC-3's: its scope is E-AC-3 only, and it never mentions TrueHD or MLP. What it can confirm
is therefore the syntax and semantics of the OAMD payload itself (its §5 and Annex A) and the constraints it puts on the EMDF container
the payload travels in (§8.2, Tables 55 and 56). It cannot confirm anything about TrueHD: that the payload is carried in the extra data, which
access unit carries it, how often, what substream 3 holds. Those statements rest on the owner's word alone. Two limits of the method: the
EMDF container's own syntax is ETSI TS 102 366 Annex H, which was not available as text here, so the container rows compare §15.4 with
`libs/objects/src/emdf.cpp` (which cites Annex H's clauses and reads real E-AC-3 streams) and with what TS 103 420 itself says; and the
extracted text of TS 103 420 lost some formula glyphs, so a formula is taken from the text where it survived and from
`libs/objects/src/oamd.cpp` (written from the full document and checked on E-AC-3 streams) where it did not.

**Verdicts.** *agree*: the two say the same. *disagree*: they differ; the standard's reading is stated. *v3.6 silent*: the standard specifies
something v3.6 leaves out. *standard silent*: the public text says nothing (a TrueHD matter, or an identifier the standard reserves). Rows
marked **Q** are in the numbered questions below.

**Headline.** §15.5 to §15.15 do not describe the syntax of TS 103 420 §5.5. Their field widths for the version, object count and element
count extensions, the tables of sample offsets, ramp durations, divergence, extended position precision and trim levels, the ISF object counts
and the bed channel groups agree with the standard. Their structure does not: the program assignment, the element framing, the timing block,
the object info block (status indices), the basic and render info, the trim element, the extended object element and the way variable-length
numbers are coded all differ, and a parser written from §15.5 to §15.15 as printed could not read a payload that `iclforge::objects`' parser
reads. The questions recommend taking the standard's syntax and treating §15.5 to §15.15 as a summary of it.

### A. `evo_frame()` (§15.4) against the EMDF container

The repository reads the EMDF container for E-AC-3 (`libs/objects/src/emdf.cpp`; `libs/ac3/src/emdf/frame_layout.cpp` walks the same shape).
"EMDF" below means that reader and the Annex H clauses it cites.

| # | TH spec v3.6 | The standard / the EMDF reader | Verdict |
|---|---|---|---|
| A1 | `evo_frame()` has no sync word and no length field; the length is `evo_frame_byte_length` in §16.1 | EMDF: `emdf_sync` 0x5838 and a 16-bit `emdf_container_length` in bytes precede the body; TS 103 420 §8.2 requires the payloads "in the EMDF container" | v3.6 differs by design: §16.1's framing stands in for sync and length. Not a conflict if §15.4 is the container body |
| A2 | `evo_version` 2 bits, `+= variable_bits(2, max_ext=16)` when 3 | `emdf_version` 2 bits, `variable_bits(2)` when 3. Annex H defines the container's fields for version 0 only (the reader refuses any other) | agree on width; v3.6 silent on what versions 1 and up change. **Q24** |
| A3 | `key_id` 3 bits, `+= variable_bits(3, max_ext=10)` when 7 | `key_id` 3 bits, `variable_bits(3)` when 7; 0 is "no authentication key" | agree on width; v3.6 silent on what a key id selects. **Q37** |
| A4 | the payload list ends at `evo_payload_id == 0` | the same | agree |
| A5 | `evo_payload_id` is 5 bits, no escape | 0x1F is an escape: the id is 0x1F plus `variable_bits(5)` (the reader implements it) | disagree (v3.6 silent on the escape). **Q24** |
| A6 | OAMD is `evo_payload_id` 11 | TS 103 420 Table 55: OAMD is payload id 11 (JOC 14), "frequency: 1 frame" | agree on the id; v3.6 silent on "once per frame". **Q33** |
| A7 | `smploffst` is `variable_bits(11, max_ext=2)` | `smploffst` is 11 bits followed by one reserved bit | disagree. **Q24** |
| A8 | `duration` `variable_bits(11, max_ext=2)`, `groupid` `variable_bits(2, max_ext=16)` | `duration` `variable_bits(11)`, `groupid` `variable_bits(2)`; Table 56: `duratione` 0, `groupide` 1, `groupid` equal for the OAMD and JOC payloads | agree on the fields; v3.6 silent on Table 56's values and on what `groupid` ties together when there is no JOC payload. **Q24** |
| A9 | `b_codedcdata_present`, then `codedcdata` 8 bits | `codecdatae`, then 8 reserved bits. Table 56 says `codecdatae` 1; Annex H (as the reader quotes it) says 0 for a conforming configuration, and Dolby's E-AC-3 streams send 0 | agree on width; v3.6 calls the byte data (and misspells the name); the standard calls it reserved and contradicts itself on the flag. **Q24** |
| A10 | `discard_unknown_payload`; when 0: `payload_frame_aligned` only without a sample offset, `create_duplicate` and `remove_duplicate` when aligned, `priority` (5) and `proc_allowed` (2) when a sample offset or alignment | the same, bit for bit; Table 56: `discard_unknown_payload`, `create_duplicate`, `remove_duplicate`, `priority`, `proc_allowed` all 0 | agree |
| A11 | `evo_payload_size` is `variable_bits(8, max_ext=4)`, in bytes | `emdf_payload_size` `variable_bits(8)`, in bytes | agree on width and unit |
| A12 | "`variable_bits(n, max_ext)`: read n bits; if the value is 2^n - 1, add it and read n more; repeat up to max_ext times" | TS 103 420 §5.5.1 (`variable_bits_max`), TS 102 366 Annex H and TS 103 190-1 clause 4.2.2: n bits, then a 1-bit read-more flag after every group; each further group adds 2^n to the shifted value. `max_num_groups` in §5.5.1 plays the part of `max_ext` | **disagree**. Under the standard's coding even a small size costs one flag bit, so every field after the first `variable_bits` sits one bit later than under v3.6's text. **Q23** |
| A13 | `evo_payload_byte[size]`: size x 8 bits, not aligned to a byte boundary of the frame | the same: the payload's bits are not byte-aligned in the container | agree |
| A14 | `evo_protection()`: two 2-bit length codes, then the primary and the secondary bytes; `SIZE_TABLE` 0, 1, 4, 16 bytes | `protection_length_primary`, `protection_length_secondary`, then the two protection fields: 0, 8, 32, 128 bits for the codes 0 to 3 (Tables H.2.5 and H.2.6) | agree on the structure and the sizes |
| A15 | primary code 0 means no primary bytes | the primary code 0b00 is reserved (the reader refuses it); only the secondary code 0b00 means none | disagree. **Q24** |
| A16 | the protection is an "HMAC" | the content is "implementation dependent and not defined" (Annex H); TS 103 420 says nothing | standard silent. **Q37** |
| A17 | what follows the protection up to `evo_frame_byte_length` | EMDF: zero bits to the byte boundary implied by the container length | v3.6 silent. The library reports whether the bits after the protection are all zero |
| A18 | the container sits in the extra data region and is `evolution_payload` of §16.1 | TS 103 420 §8.2: the container is carried in the last dependent substream of an E-AC-3 stream; nothing about TrueHD | standard silent: rests on the owner's word |
| A19 | §16.3 says the same bytes are a Thrift Binary Protocol container holding the typed entries and a nested ContentSignature | -- | **internal contradiction** with §15.4 in v3.6; the owner's answer (above) reads them as nested, §15.4 outside and the Thrift blob inside one payload. Which payload, where, and what it covers: **Q22** |

**Field for field.** §15.4's `evo_frame()` is the EMDF container body with `evo_` for `emdf_`: every field of v3.6 has a counterpart in Annex H,
in the same order, and the repository's reader holds it.

| TH spec v3.6 | Annex H (EMDF) | `iclforge::objects::emdf::parse_container` | Differs from v3.6 |
|---|---|---|---|
| (none: §16.1 frames it) | `emdf_sync` 0x5838, `emdf_container_length` | found by scanning for the sync word; the length bounds the container | v3.6 has neither (A1) |
| `evo_version` (+ `variable_bits(2)`) | `emdf_version` | read; any value but 0 is refused (`kUnsupportedConfig`) | refuses 1 to 3 (A2) |
| `key_id` (+ `variable_bits(3)`) | `key_id` | read, the value discarded | -- |
| `evo_payload_id` | `emdf_payload_id` (0x1F escapes) | `DecodedPayload::id`; the escape is read | no escape in v3.6 (A5) |
| `b_smploffst_present`, `smploffst` | `smploffste`, `smploffst` (11 bits) + 1 reserved bit | `PayloadConfig::sample_offset`, -1 when absent | `variable_bits` in v3.6 (A7) |
| `b_duration_present`, `duration` | `duratione`, `duration` | `duration`, -1 when absent | -- |
| `b_groupid_present`, `groupid` | `groupide`, `groupid` | `group_id`, -1 when absent | -- |
| `b_codedcdata_present`, `codedcdata` (8) | `codecdatae`, 8 reserved bits | `codec_data`; the 8 bits skipped | v3.6 calls them data (A9) |
| `discard_unknown_payload` | `discard_unknown_payload` | `discard_unknown` | -- |
| `payload_frame_aligned`, `create_duplicate`, `remove_duplicate` | the same | `frame_aligned`, `create_duplicate`, `remove_duplicate` | -- |
| `priority`, `proc_allowed` | the same | `priority`, `proc_allowed` (0 when absent) | -- |
| `evo_payload_size`, `evo_payload_byte[]` | `emdf_payload_size`, `emdf_payload_byte[]` | `DecodedPayload::bytes`, copied (not byte-aligned in the frame) | -- |
| payload id 0 | `emdf_payload_id` 0 | ends the list | -- |
| `protection_length_primary`, `protection_length_secondary` | the same | read; a primary code of 0 is refused (`kUnsupportedConfig`) | v3.6 allows it (A15) |
| `protection_bits_primary`, `protection_bits_secondary` | the same, implementation defined | skipped, not verified, not returned | -- |
| (none) | zero bits to the container's byte boundary | ignored | -- |

Three further differences between the repository's readers. `parse_container` reads the whole configuration clause and reports it;
`libs/ac3/src/emdf/frame_layout.cpp`, which only needs to know where a container ends, reads the clause in the one shape Table 56 allows
(it reads `smploffste` and `duratione` as flags and does not read the values they gate, so a configuration with either set desyncs it),
and so it is narrower than v3.6's syntax. Neither returns the protection bytes. And the repository's writer (`build_container`) follows
Table 56 except `codecdatae`, which it writes as 0 (question 25).

**What TS 103 420 §8.2 constrains.** The payloads "shall be carried in the EMDF container" (so the container of ETSI TS 102 366
Annex H, which §5.1 names as the one that carries the OAMD bitstream); OAMD is payload id 11 and JOC 14, each once per frame (Table 55);
and the configuration data of Table 56 (`duratione` 0, `groupide` 1 with the same `groupid` for the OAMD and JOC payloads, `codecdatae` 1,
`discard_unknown_payload`, `create_duplicate`, `remove_duplicate`, `priority` and `proc_allowed` 0), "as specified in ETSI TS 102 366
clause H.2.2.3". The names v3.6 gives `evo_payload_config()` are Annex H's with `evo_` for `emdf_` and the flag fields renamed
`b_..._present`. So the standard confirms the claim that §15.4's container is the EMDF container, for E-AC-3. It does not confirm that
TrueHD carries it, in what bit layout around it, or that its configuration follows Table 56 (v3.6's syntax allows every configuration).

### B. The OAMD payload (§15.5 to §15.15) against TS 103 420 §5

| # | TH spec v3.6 | TS 103 420 | Verdict |
|---|---|---|---|
| B1 | `oamd_version` 2 bits, `+3` bits when 3 (0 to 10) | `oa_md_version_bits` 2, `+3` when 0x3 (§5.5.2); the semantics say only "the syntax version" | agree on the coding. The standard defines syntax for no version but 0 (the reader refuses others) |
| B2 | `object_count_code` 5 bits, `+7` bits when 31; count = code + 1 (1 to 159) | `object_count_bits` 5, `+7` when 0x1F; `object_count = bits + 1` (§5.5.2, §5.6.0.2) | agree. The standard caps nothing at 159; 159 is the most the coding can say. Its own cap is 16 objects for E-AC-3 (§8.3.2.2; §6.1: up to 16 essences). **Q34** |
| B3 | `b_dyn_object_only_program` 1 bit | the same (§5.5.3) | agree |
| B4 | the dynamic-only branch reads `content_description` (4 bits) and nothing else | the dynamic-only branch reads `b_lfe_present` (1 bit) and no `content_description` | disagree. **Q26** |
| B5 | the other branch reads `content_description` (4 bits, never used) and then every bed, ISF and dynamic field | `content_description[]` is four flags (3 bed, 2 ISF, 1 dynamic objects, 0 reserved), and each group of fields is present only if its flag is set (§5.5.3, Table 11a) | disagree: v3.6 reads the ISF index and the dynamic count even for a program without them. **Q26** |
| B6 | order: `b_multiple_bed_instance`; per instance `b_standard_bed`, the assignment, `b_lfe_only`, `b_chan_distribute` | order: `b_bed_chan_distribute` once, `b_multiple_bed_instances_present`, `num_bed_instances_bits` (3 bits, count = bits + 2) when set; then per instance `b_lfe_only`, and when it is clear `b_standard_chan_assign` and the assignment (absent when `b_lfe_only` is set) | disagree in order, in where the two flags sit and in the missing instance count. **Q26** |
| B7 | `b_multiple_bed_instance` SHALL be 0 | the standard allows 2 to 9 instances | standard silent on the constraint (a TrueHD matter); the syntax disagrees (B6). **Q26** |
| B8 | `bed_assign`, 10 bits; bit k of the mask selects a group: stereo, centre, LFE, side surround, rear surround, front height, top surround, rear height, wide, LFE2 | Table 12: ten flags L/R, C, LFE, Ls/Rs, Lb/Rb, Tfl/Tfr, Tsl/Tsr, Tbl/Tbr, Lw/Rw, LFE2, numbered 9 down to 0 and sent index 0 first, so v3.6's bit k is the standard's index 9 - k | agree on the groups, their order and counts, given that reading (the standard's text, taken literally, orders the labels from index 0 up; `libs/objects/src/oamd.cpp` records why the other reading is right) |
| B9 | the examples: 7.1.4 is `0x07F`, 7.1.2 `0x05F`, "9.1.6" `0x0FF` | -- | v3.6 inconsistent with itself: groups 0 to 7 are 14 channels (7.1.6); 9.1.6 needs the wide group too (`0x1FF`, 16 channels). The 7.1.4 example takes the top-side pair where E-AC-3's reference streams take the top-back pair. **Q34** |
| B10 | not standard: `custom_speaker_count` and one `speaker_label_idx` per channel, "variable" | `nonstd_bed_channel_assignment[]`: 17 flags, Table 13 (L, R, C, LFE, Ls, Rs, Lb, Rb, Tfl, Tfr, Tsl, Tsr, Tbl, Tbr, Lw, Rw, LFE2), no count, no indices | disagree; the 17 labels and their order (§15.11.3) agree. **Q27** |
| B11 | `isf_config` 3 bits, always present; 0 none, 1 to 6 give 4, 8, 10, 14, 15, 30 | `intermediate_spatial_format_idx` 3 bits, present only if `content_description[2]`; 0 to 5 give 4, 8, 10, 14, 15, 30 (Table 11b); 6 and 7 reserved | counts agree; the coding differs by one and by the condition. **Q26** |
| B12 | `num_dynamic_objects` 5 bits, `+7` when 31 | `num_dynamic_objects_bits` 5, `+7` when 0x1F, present only if `content_description[1]`; count = bits + 1 (§5.6.0.12) | extension agrees; v3.6 silent on "+ 1" and the condition. **Q26** |
| B13 | -- | `content_description[0]` set: `reserved_data_size_bits` (4), `reserved_data`, padding | v3.6 silent. **Q26** |
| B14 | `b_alternate_object_data_present` 1 bit | the same; when set, each element carries `alternate_object_data_id_idx` (§5.6.0.3) | agree on the bit; v3.6 silent on its effect. **Q28** |
| B15 | `oa_element_count` 4 bits, `+5` when 15 (0 to 46) | the same (§5.5.2) | agree |
| B16 | an element is a 4-bit id followed by its body | `oa_element_md()`: `oa_element_id_idx` (4), `oa_element_size_bits` = `variable_bits_max(4,4)` (size in bytes = bits + 1), `alternate_object_data_id_idx` (4, if flagged), `b_discard_unknown_element` (1), the element, padding to the size (§5.5.4, §5.6.4.3) | disagree: v3.6 omits the size, which is what lets a reader skip an element it does not know. **Q28** |
| B17 | ids: 1 object, 2 trim, 3 headphone, 4 object description (reserved, "not parsed"), 5 extended object, 6 bed object | Table 26: 1 object, 2 trim, 5 extended object; 0, 3, 4 and 6 to 15 are reserved | agree for 1, 2, 5; 3 and 6 are reserved in the standard, so it is silent on them. **Q28** |
| B18 | the object element loops block by block, then object by object | `object_element()`: `md_update_info()`, `b_reserved_data_not_present` (1) and, if clear, 5 reserved bits, then for each object `object_data()` = all its blocks (object-major) | disagree in order; v3.6 omits the reserved-data flag. **Q29** |
| B19 | `sample_offset_code` 2 bits: 0 is 0, 1 is a 2-bit table index, 2 is 5 bits, 3 reserved | Table 22: the same; Table 23 offsets 8, 16, 18, 24; `sample_offset_bits` 0 to 31 | agree |
| B20 | `num_obj_info_blocks_code` 3 bits, count = code + 1 (1 to 8) | the same (§5.6.2.4) | agree |
| B21 | `block_offset_factor` (6) and `ramp_duration_code` (2) for blocks 1 and up only | `block_update_info()` for every block including block 0 | disagree. **Q29** |
| B22 | `ramp_duration_code` 0 to 2 are the first table entries; 3 adds 2 more bits (code 0 to 6) | codes 0, 1, 2 are 0, 512, 1536 samples (Table 24); code 3 reads `b_use_ramp_duration_idx`, then a 4-bit index into Table 25 or an 11-bit `ramp_duration_bits` (0 to 2047) | disagree. The 16 table entries agree (32, 64, 128, 256, 320, 480, 1000, 1001, 1024, 1600, 1601, 1602, 1920, 2000, 2002, 2048). **Q29** |
| B23 | `object_info_block`: `b_object_not_active`; block 0 has `b_default_basic_info` and `b_default_render_info`; later blocks have `basic_info_status_idx` and `render_info_status_idx` ("variable") | `b_object_not_active`; `object_basic_info_status_idx` (2 bits; forced 0 when inactive, forced 1 in block 0, so no bit); basic info present for status 1 and 3; `object_render_info_status_idx` (2 bits; forced 0 when inactive or when the object is in a bed or is an ISF object; forced 1 in block 0); render info present for 1 and 3; `b_additional_table_data_exists` and its data (§5.5.9, Tables 28 and 29) | disagree: the default flags do not exist, the status indices are 2 bits, bed and ISF objects carry no render info, and the additional data is missing. **Q29** |
| B24 | `b_default_basic_info` set: gain 0 dB, no priority | status 0 ("default", an inactive object): gain -inf dB, priority 0 (Table 28) | disagree |
| B25 | `gain_code` 2 bits: 0 is 0 dB, 1 a 6-bit value giving -0.5 x (v + 1) dB (-0.5 to -32), 2 is -inf, 3 reserved | `object_gain_idx` 2 bits: 0 is 0 dB, 1 is -inf, 2 is followed by `object_gain_bits` (6) giving 15 - bits dB for 0 to 14 and 14 - bits dB for 15 to 63 (+15 to -49 dB in 1 dB steps), 3 is "the previous object's gain in this block" (Tables 18 and 19) | disagree: codes 1 and 2 swapped, a different gain law and range, code 3 not reserved. **Q30** |
| B26 | `b_priority_present`, then a 5-bit priority (0 to 31) | `b_default_object_priority` (set means 1.0), else `object_priority_bits` (5), priority = bits / 32 | disagree: the flag has the opposite sense and the scale is not given. **Q30** |
| B27 | `render_info_mask` 4 bits, bit 3 position, 2 zone, 1 size, 0 screen reference | `obj_render_info[]` 4 flags (all four implied by status 1): Table 31 numbers position 3, zone 2, size 1, screen 0; the §5.5.11 pseudocode numbers them 0 to 3 in the same syntax order. Sent index 0 first, Table 31 puts the screen flag first, the pseudocode the position flag first | standard inconsistent with itself, v3.6 follows the pseudocode; no stream decides (the E-AC-3 reference streams the repository reads send status 1, which implies all four). **Q30** |
| B28 | `b_absolute_position`: set means x, y, z follow, clear means three 3-bit signed differences; read in every block | `b_differential_position_specified`, read only in blocks after the first (block 0 is absolute): set means differences. Differences are signed, in 1/62, 1/62, 1/15 steps added to the previous standard-precision value | disagree: the flag has the opposite sense and block 0 has none. **Q30** |
| B29 | `x` 6 bits (/ 62), `y` 6 bits (/ 62), `z` 1 sign bit + 4 bits (/ 15); sign bit 0 is positive | the same widths and divisors, with `min(1, ...)`; `pos3D_Z_sign_bits` 0 means -1 (§5.6.1.1.10) | agree on widths and scale; **disagree on the sign**: v3.6 has it inverted. **Q30** |
| B30 | `b_distance_specified`, `b_at_infinity`, `distance_factor_idx` 4 bits | the same widths (§5.5.11); Table 15 gives the 16 factors (1.1 to 50.1) | agree; v3.6 silent on the table |
| B31 | `zone_constraints_idx` (3) and `b_enable_elevation` (1) follow the position group, and are read again under mask bit 2 | the pair belongs to the zone flag only (Table 31), with Tables 20 and 21 for the meaning | disagree: v3.6 puts them in two places. **Q30** |
| B32 | `size_code` 0: one 5-bit size; 1: width, depth, height 5 bits each; 2 and 3 reserved | `object_size_idx` 0: zero size, nothing follows; 1: one 5-bit size; 2: width, depth, height (5 bits each); 3 reserved; each value is bits / 31 (Table 17) | disagree (shifted by one). **Q30** |
| B33 | `b_use_screen_ref`, `screen_factor` 3 bits, `depth_factor` 2 bits; `b_object_snap` 1 bit | the same widths; `screen_factor = (bits + 1) / 8`, Table 16 depth factors 0.25, 0.5, 1, 2; `b_object_snap` ends every render info | agree on widths; v3.6 silent on the scale and the table |
| B34 | the trim element: `warp_mode` 2, 2 reserved, `global_trim_mode` 2, then 9 x `trim_value_idx` (4 bits) into a 16-entry level table | `warp_mode` 2, 2 reserved, `global_trim_mode` 2; only for mode 0b10 (custom) a loop over `NUM_TRIM_CONFIGS` of `b_default_trim`, `b_disable_trim`, a 5-flag `trim_balance_presence`, then centre, surround and height levels (4 bits each) and two balance values (sign + 4 bits); then `b_disable_trim_per_obj` and one flag per object (§5.5.12). `NUM_TRIM_CONFIGS` has no value in the standard | disagree. The 16 levels agree with Table 35 (`trim_centre`: +6, +3, +1.5, +0.75, -0.75, -1.5, -3, -4.5, -6, -7.5, -9, -10.5, -12, -13.5, -16, -36 dB) but surround and height use Tables 36 and 37, whose first four codes are reserved. **Q31** |
| B35 | the headphone element (id 3): "exact field layout to be confirmed from ETSI TS 103 420" | id 3 is reserved in Table 26: there is nothing to confirm it from | standard silent. **Q28** |
| B36 | the extended object element: per object `b_divergence_present` and a 2-bit index; then per block and object `b_ext_position` and three 2-bit codes | `b_obj_div_block` (1), then per object and block, for dynamic objects only: `b_object_divergence`, `object_div_mode` (2 bits: table, reuse the previous, 6-bit code), `object_div_table` (2) or `object_div_code` (6, Table 42); `b_ext_prec_pos_block` (1), then per object and block, dynamic objects only: `b_ext_prec_pos`, a 3-flag presence mask, and a 2-bit code per flag set (§5.5.13 to §5.5.15) | disagree: no block-level flags, no divergence mode or code, no presence mask, a different loop order and object scope. **Q32** |
| B37 | `OBJECT_DIV_TABLE`: 0.500755, 0.608529, 0.704833, 1.0; `EXT_PREC_POS3D_LUT`: +1, +2, -1, -2 | Table 41 and Tables 44 to 46: the same values | agree |
| B38 | the position becomes "base + ext_offset / (resolution of base field)" | `pos3D_X = min(1, bits/62 + ext/(62 x 5))`, likewise Y with 62 x 5 and Z with 15 x 5 | disagree: v3.6 leaves out the factor 5, so read literally it makes the refinement five times too large. **Q32** |
| B39 | the bed object element (id 6): "the same ObjectInfoBlock applied to each bed channel, position fixed to the speaker" | id 6 is reserved in Table 26; for a bed object the render info is not coded at all (status forced 0) | standard silent; v3.6 gives no bit syntax. **Q28** |
| B40 | §15.11.1: x/62, y/62, z/15 as normalised coordinates; §15.11.2: the room mapping X = 2(x - 0.5), Y = 2(0.5 - y), Z = z | §4.2.1: x from the left wall (0) to the right (1), y from the front wall (0) to the back (1), z from the floor (-1) to the ceiling (1); the front-wall centre is (0.5, 0, 0) | agree on the axes and their direction; the mapping to a signed cube is v3.6's own |
| B41 | §15.11.3: 17 speaker positions, e.g. L (0.134, 0.134, 0), LFE (0.134, 0.134, 0), Ls (0, 0.366, 0), Lb (0, 0.866, 0), Lw (0.067, 0.25, 0) | §4.2.3 gives speaker-anchored objects no numbers. The informative Annex B (Table B.10) has L (0, 0, 0), LFE (0, 0, -1), Ls (0, 0.5, 0), Lb (0, 1, 0), Lw (0, 0.161, 0), in the same normalised axes | disagree with Annex B for 14 of 17 labels (C, Lts and Rts agree). Not wire format. **Q39** |
| B42 | §15.16: SHALL: `object_count` within 159; `b_chan_distribute` and `b_lfe_only` not both set; `bed_assign` consistent across frames; sample offsets under the access unit's samples; timestamps increasing; active objects not muted (`gain_code != 2`); payload within the frame's capacity | none of these is in the standard. The standard's gain code for -inf is 1, not 2, and `b_bed_chan_distribute` is one flag for the whole program | standard silent; the `gain_code` and the two flag names do not match the standard's syntax (B6, B25). **Q36** |
| B43 | §15.6.3 / §15.16: `object_count` = beds + ISF + dynamic, and equals the channel count of substream 3 | §5.6.4.8: objects are ordered beds, ISF, dynamic; §8.3.2.2: for E-AC-3 the same total is `complexity_index_type_a`, at most 16 | agree on the order and the total; the link to substream 3 is TrueHD's (standard silent). **Q34** |

### C. Contradictions inside v3.6

| # | Where | What |
|---|---|---|
| C1 | §15.4 against §16.3 | the same bytes (`evolution_payload`) are a bit-level container in §15.4 and a Thrift container in §16.3; §16.3.1 calls the payload "a single Thrift blob". Not related anywhere in v3.6; the owner's answer nests them (above). **Q22** |
| C2 | Appendix E and §15.16 against §15.6 | Appendix E still uses the v3.5 names: `multiple_bed_instances_present` (now `b_multiple_bed_instance`), `bed_object_chan_distr` (no such field now; the nearest is `b_chan_distribute`), and "`interm_spatial_format` SHALL be NULL", which forbids what §15.6 describes in detail (ISF objects through `isf_config`, 4 to 30 of them). Whether a TrueHD Atmos program may carry ISF objects is therefore open. **Q36** |
| C3 | §15.2 against §2.3, §7.2, §15.3, §17.5 | §15.2: Atmos is 48 kHz only. §7.2 and §17.5: restart sync 0x31EC marks substreams 2 and 3; §15.3: substream 3; §2.3: all substreams share one 13-bit sync (0x18F5). No rate condition appears in §7.2, §15.3, §8.3 or §9.3. The library follows the sync and does not test the rate. **Q35** |
| C4 | §8.3, §9.3 against §15.3 | `huff_lsbs` up to 31 and a Filter B range of 2^31 are for "substreams 2/3 in Atmos"; §15.3 lists them for substream 3. The library keys on the 0x31EC sync (any substream carrying it): 31 and a 32-bit filter there, 24 and 24 bits elsewhere. **Q35** |
| C5 | §15.17 against §14.2 | "Max Channel Count" 12, 14, 16 per Atmos presentation; §14.2's `sixteench_channel_count` is 5 bits and its use is not stated. Is it 12, 14 or 16, the substream 3 channel count, or `object_count`? §15.17 does not say whether a program with fewer objects is padded to 12, 14 or 16 channels. **Q34** |
| C6 | §15.6.1 | the example "9.1.6" is a 14 channel mask (B9). §15.6.2 lists a 30 object ISF layout, which cannot fit a 16 channel substream. **Q34** |
| C7 | §15.4 against §16.6 | `evo_protection()` is called an HMAC; §16.6 authenticates the frame with a Thrift ContentSignature (ECDSA). Whether a frame carries both is not said. **Q37** |
| C8 | §16.1 | `if (evolution_frame_present)` is a condition no field defines. The library treats any extra data region that passes its framing checks as a candidate evolution frame and reports the checks. **Q38** |

### D. Questions for the owner

Numbering continues the list at the top of this file. In each, "the standard" is TS 103 420 §5 and "recommendation" is what the library does
until told otherwise. The library's evolution frame reader is **provisional, owner to confirm** (question 22): it is written and tested, but
no TrueHD stream here has an evolution frame, so nothing decides it.

22. **How the two layouts nest (A19, C1).** The owner's answer: the §15.4 container is the outer one and the Thrift `ContentSignature` is inside one
    of its payloads. Still open, and not to be guessed: which payload id carries the Thrift blob (one of the ids other than 11, presumably);
    whether the blob starts at the first byte of that payload or after a header; what the signature's digest covers (§16.3.3, §16.6.1: the
    other payloads, the whole frame, or something else); what `evo_protection()` covers (the owner's text says an HMAC over the OAMD and JOC
    structures, §16.6 says ECDSA); and whether each frame carries a signature or one frame in many does (§16.3.3 point 3). The library reads
    the outer container (`parse_evolution_frame`, `libs/truehd/include/iclforge/truehd/io/evolution.hpp`), carries every payload as bytes with
    its id and size, and does not look inside a payload that is not OAMD. **Recommendation:** `forge probe DISC detail=evolution` on a disc's
    TrueHD stream settles the first three structural points and the last from the stream (section H lists the fields); the digest scope and what
    the protection covers need the signing material or the owner's source and are not visible in a probe, which prints no value.
23. **How `variable_bits(n, max_ext)` is coded (A12).** v3.6 §15.4 describes an escape value (all ones, add, read n more). The standard
    (§5.5.1), ETSI TS 102 366 Annex H and TS 103 190-1 all use a read-more flag after every group. The two disagree from the first
    `variable_bits` of the frame on. `max_ext` matches `max_num_groups` of §5.5.1, which suggests the source code uses the standard's coding and
    the prose is a paraphrase. **Recommendation:** the standard's coding (`EvolutionReading::kEmdf`). The reader also has the literal v3.6
    reading (`kSpec36`), and `forge probe` reports which of the two parses a stream, so a real stream can settle it.
24. **The EMDF details §15.4 omits or changes (A2, A5, A7, A8, A9, A15).** Version other than 0; the payload id escape at 31; `smploffst` as 11
    bits plus a reserved bit against `variable_bits(11, 2)`; the 8 bits after the codec data flag, which the standard calls reserved; and a
    primary protection length code of 0, which Annex H reserves and v3.6 allows. **Recommendation:** the standard's reading for each, as
    `kEmdf`; `kSpec36` differs in exactly these and in question 23's coding.
25. **The payload configuration a TrueHD writer sends (A6, A8, A9).** Table 56 fixes it for E-AC-3: one OAMD payload per frame, frame
    aligned, no sample offset or duration, `groupid` shared with JOC (there is none in TrueHD), priority 0. Table 56 also says
    `codecdatae` 1 where Annex H says 0. **Recommendation:** write what `libs/objects` writes for E-AC-3 (Table 56 with `codecdatae` 0,
    `groupid` 0) and read anything; nothing is written yet.
26. **The program assignment (B4 to B7, B11 to B13).** The standard's syntax (§5.5.3): `b_lfe_present` in the dynamic-only branch;
    `content_description` as four flags that gate the bed, ISF, dynamic-object and reserved-data groups; `b_bed_chan_distribute` first,
    then the instance count (bits + 2), then `b_lfe_only` before the assignment; the ISF index and the dynamic object count only when
    flagged, the count being bits + 1. §15.6 differs in all of these. The "SHALL be 0" on multiple bed instances is a TrueHD rule the
    standard cannot confirm. **Recommendation:** the standard's syntax (it is what `iclforge::objects` parses); §15.6 read as a summary.
    Is it?
27. **Non-standard beds (B10).** `custom_speaker_count` and `speaker_label_idx` are "variable" in §15.6; the standard has 17 flags (Table 13)
    and no count. **Recommendation:** Table 13.
28. **Element framing and the reserved ids (B14, B16, B17, B35, B39).** The standard frames each element with its size in bytes, the
    alternate-data id, a discard flag and padding, so that an unknown element can be skipped. §15.7 has none of that. Ids 3 (headphone) and 6
    (bed object) are reserved in Table 26; §15.13 asks for the headphone layout to be confirmed from a document that reserves the id, and §15.15
    gives no bit syntax. **Recommendation:** the standard's framing; ids 3, 4, 6 and above skipped by size. If real streams carry a headphone
    or bed object element, the owner supplies the layout.
29. **Timing and object info blocks (B18, B21 to B24).** Block 0 has a `block_update_info` too; ramp codes 0, 1, 2 mean 0, 512, 1536 samples;
    code 3 reads a flag and then a 4-bit table index or an 11-bit value; the info status indices are 2 bits (§15.8.2's "variable" is 2 bits)
    and forced to 0 for inactive objects and for bed and ISF objects' render info, to 1 in block 0; objects are coded object by object, not
    block by block; `b_reserved_data_not_present` and the additional table data exist. **Recommendation:** the standard.
30. **Basic and render info (B25 to B29, B31, B32).** Gain: code 1 is -inf, code 2 carries the 6 bits (1 dB steps, +15 to -49 dB), code 3
    repeats the previous object's. Priority: `b_default_object_priority`, scale bits / 32. Position: the differential flag is read only
    after block 0 and means differences when set; the z sign bit 0 is negative. Zone and elevation belong to the zone flag only. Size code 0 is
    zero size. The presence-flag order of `obj_render_info[]` is ambiguous inside the standard (B27) and only matters for status 3.
    **Recommendation:** the standard; for the flag order, Table 31's numbering as `iclforge::objects` reads it, until a stream with status 3 shows
    otherwise.
31. **The trim element (B34).** The standard's loop is conditional on the global mode and its length `NUM_TRIM_CONFIGS` is not given
    (`iclforge::objects` finds 6 or 9 from the element's own size). §15.12's nine fixed 4-bit levels do not exist in it. What is the count in
    TrueHD, and are the surround and height levels Tables 36 and 37? **Recommendation:** the standard's syntax, the size-driven count.
32. **The extended object element (B36, B38).** Block-level flags, a divergence mode and code (Table 42), a 3-flag presence mask for the
    position refinement, dynamic objects only, and a refinement of 1/5 of the base step. **Recommendation:** the standard.
33. **The time base (A6, B42).** The standard's OAMD payload covers one E-AC-3 frame (1536 samples): up to 8 updates, each at
    `sample_offset + 32 x block_offset_factor` samples, ramps to 2048. A TrueHD access unit is 40 samples (§3.3). §15.16 says sample offsets
    must be below the access unit's duration, which fits `sample_offset` (at most 31) but not a block offset factor up to 63. How many access
    units does one evolution frame cover, how often is one sent, and what do `sample_offset`, `block_offset_factor` and the ramp refer to?
    **Recommendation:** the owner states it; the probe reports the access unit index of every frame so the cadence can be read off.
34. **Channel accounting (B2, B9, B43, C5, C6).** `object_count` up to 159 against a substream of at most 16 channels; a 30-object ISF layout
    cannot fit; 12, 14 and 16 (§15.17) against `sixteench_channel_count` (§14.2) and `object_count`; the LFE and the bed channel order in the
    substream; the "9.1.6" mask that is 14 channels. **Recommendation:** treat 16 as the limit of `object_count` for TrueHD, state the channel
    order as the standard's (beds in Table 12's order with L/R first, then ISF, then dynamic), and say whether a 7.1.4 program with fewer
    objects is padded to 12 channels.
35. **Sample rate, sync and limits (C3, C4; G below).** Is Atmos 48 kHz only, and is the rule for the encoder or for the decoder? Does
    0x31EC mark substream 3 only (§15.3) or 2 and 3 (§7.2, §17.5)? Do the 31-bit `huff_lsbs` and the 2^31 filter range apply to every
    substream with sync 0x31EC or by index? What width is an Atmos channel's output (the decoder keeps the low 24 bits of a value, as
    the lossless check's three bytes do)? **Recommendation:** the decoder keys the `huff_lsbs` limit on the sync, accepts any rate and
    refuses nothing the sync does not allow; the encoder writes 48 kHz only. Section G says what the decoder does and the tests that hold it.
    **Updated:** spec-answers A3 says substream 3 is legal at 96 and 192 kHz, and the encoder now writes it at 48, 96 and 192 kHz (a 7.1 bed at all three); the two higher rates are
    PROVISIONAL (`notes/feature-truehd-atmos-96-192.md`). The decoder reading is unchanged.
36. **Appendix E and §15.16 (B42, C2).** Appendix E uses the v3.5 field names and says ISF SHALL be NULL, which §15.6 contradicts.
    Can an Atmos program carry ISF objects? **Recommendation:** treat ISF as allowed (the standard defines it), and the rest of §15.16 as
    rules for an encoder that this library's encoder will keep (nothing is enforced on the read side).
37. **Integrity (A3, A16, C7).** What is `key_id`, what does `evo_protection()` hold, and does a frame carry both it and a `ContentSignature`? The
    owner's answer says an HMAC-SHA-256 with a secret key signs the OAMD and JOC structures; §16.6 says ECDSA P-256 over the Thrift
    `SignedInfoWire`. The two agree if the HMAC is the protection bits (a 4 or 16 byte field is shorter than an HMAC-SHA-256, so it would be a
    truncation, which is a further question) and the ECDSA is the nested signature. A secret key cannot be checked here in any case. Out of
    scope for now: the library reports the protection lengths and bytes and verifies nothing, and the probe says so and prints no byte of either.
38. **`evolution_frame_present` (C8).** §16.1 conditions the frame on a flag no field defines. **Recommendation:** any extra data region is
    a candidate; the nibble, the framing and the parity are reported, not enforced.
39. **Speaker positions (B41).** §15.11.3's positions differ from the standard's informative Annex B for 14 of 17 labels. They are not
    wire format; they matter to a renderer. **Recommendation:** do not use §15.11.3 until the owner says where its numbers come from; the
    renderer uses `libs/render`'s own.

### E. What the public standard confirms, and what rests on the owner's word

Confirmed by TS 103 420: the widths and extension rules of the version, object count and element count (B1, B2, B15); `b_dyn_object_only_program`
and `b_alternate_object_data_present` (B3, B14); the sample offset, ramp duration, divergence, extended position and trim level tables
(B19, B22's 16 entries, B37, B34's centre levels); the ISF object counts (B11); the bed groups and the 17 channel labels (B8, B10);
the widths of the distance, screen and snap fields and of the position and the z magnitude (B29, B30, B33); the room axes (B40); OAMD as
payload id 11 (A6); the shape of the EMDF payload configuration, size and protection (A4, A10, A11, A13, A14, in the container reader's
terms).

Rests on the owner's word alone, because the standard is silent on TrueHD: that the payload travels in the extra data and as
`evo_frame()` (A18, A19); its protection being an HMAC (A16); everything about substream 3 (restart sync 0x31EC, 15 matrices, 32-bit Filter B,
`huff_lsbs` 31, terminator B, the 12, 14 and 16 channel presentations); the program rules that tie `object_count` to the substream's
channels; the constraints of §15.16; the extra data framing, its check nibble and parity (§16.1, §16.2, §16.4).

Where the owner's text and the public text differ, nothing but a stream or the owner decides: A5, A7, A12, A15 (the container) and B4 to B6, B10 to
B12, B16, B18, B21 to B26, B28, B29 (the z sign), B31, B32, B34, B36, B38 and B41 (the payload). The library follows the standard in all of them
(`iclforge::objects` already does) and says so in the question.

### F. The reader (provisional)

`libs/truehd/include/iclforge/truehd/io/evolution.hpp` reads what questions 22 to 24 leave open, in the form the owner's text and the
standard agree on, so that a real stream can say which is right. **Provisional, owner to confirm**: no stream here has an evolution
frame. The owner's reading (2026-10-29, above) is that §15.4's container is the outer one with the Thrift ContentSignature nested in one of its
payloads, which this reader follows: it reads the outer container and carries every payload as bytes with its id and size.

- `read_extra_data(bytes)` is `parse_access_unit`'s own extra data reading, for bytes held apart from their unit. `read_evolution(extra)`
  reports the check nibble (§16.2), the framing, the parity (§16.4), `evo_reserved` zero (§16.8) and the capacity rule (§16.8, with
  `extra_data_length` as the words less one, question 19), none enforced, and reads `evolution_payload` as `evo_frame()`.
- `parse_evolution_frame(bytes, reading)` returns the version, the key id, each payload (id, configuration, bytes), the protection field
  (the two length codes and the bytes), the length in bits and whether the bits after it are all zero, or an `EvolutionError` of one of ten
  kinds, each with the bit offset of the field that failed. `EvolutionFrame::oamd()` is the payload with id 11. The protection bytes are
  returned, not verified; no signature is looked at.
- Two readings. `kEmdf` (the default) is the EMDF container as `iclforge::objects` reads it for E-AC-3; `kSpec36` is §15.4 to the letter
  (rows A2, A5, A7, A12, A15). `forge probe` reads every frame both ways and says which read.
- The library links `iclforge::base` alone. The OAMD payload is parsed by a program that links `iclforge::objects` too, through
  `iclforge::objects::oba::parse_payload(bytes)`, which takes a bare payload: **no change to libs/ac3 or libs/objects is needed**. (The
  EMDF reader there, `parse_container`, wants the sync word and a length in front of the body; the tests give it those four bytes, and
  `forge` has no need of it.)
- Tests: `libs/truehd/tests/io/test_evolution.cpp` reads the vectors `tools/references/truehd_evolution.py` writes
  (`testdata/truehd/evolution/vectors.json`: 133 hand-built extra data regions, each read under both readings by the Python transcription,
  with a vector for each of the ten error kinds, every version 0 to 3, key ids 0 to 7 and beyond, every configuration flag, payload sizes at
  the edges of the size coding, every combination of protection codes, padding, a bad nibble, a bad parity and truncations), a frame
  written out bit by bit, `iclforge::objects::emdf::build_container`'s output (whose body is an `evo_frame()` under `kEmdf`), and 6,000
  random frames of random shape, whole and damaged, and 40,000 random byte strings, each compared with `parse_container`: the same payload
  ids, sizes, bytes and configuration, or both refuse. The two differ only where Annex H defines nothing (a version other than 0, which
  `parse_container` refuses and this reads) and that is asserted, not allowed silently. The last test takes an OAMD payload from
  `iclforge::objects`, frames it with the encoder, decodes the stream, reads the extra data back and parses payload 11.
- Each check was removed in turn (22 mutations: the primary protection code refusal, the payload id escape, the reserved bit after
  `smploffst`, the read-more flag, the terminator and payload size checks, the trailing-bits scan, the parity, nibble, reserved and capacity
  reports, the escape cap of `kSpec36`, the protection order, the discard flag, the version and key id escapes, the first-payload rule,
  the widths of `proc_allowed`, the group id and the codec data, the error kind of a missing terminator and the two-byte minimum of
  `read_extra_data`) and `ctest -L truehd` failed each time.
- `forge probe` (`apps/forge/cli/src/commands/truehd_evolution.cpp`) is the check to run on a real Atmos track. For a stream whose units
  carry extra data it prints, and writes under `truehd.evolution` with `json=1`: the units that carry it and the cadence (first and last unit,
  the smallest and largest gap), how many pass the check nibble, the framing, the parity, `evo_reserved` and the capacity rule, how many
  read as a frame under each reading and how many of those are clean (a payload, and only zero bits after the protection field), the
  payload ids, the protection length codes, and for payload id 11 what `iclforge::objects` reads from it: the object count, the bed
  channels, the dynamic objects and the update blocks. It says that the protection bytes and any signature are not verified, and prints
  the first four bytes of the first frame. No audio and no payload byte
  beyond those four. The tests (`apps/forge/cli/tests/test_cli_truehd.cpp`) run it on a stream the encoder makes with an OAMD payload in
  every other unit, on one with a wrong check nibble and a wrong parity byte, on a frame written in the letter of §15.4 (only that reading
  reads it cleanly), on the hand-built stream whose extra data is opaque, and on a stream with no extra data; 13 mutations of the survey
  were tried and 11 fail the tests (the two that do not change what is chosen only when both readings read the same bytes cleanly). The
  JSON of a stream inside Matroska, MP4 or a transport stream is still invalid, as it was before this change (the probe writes the `container`
  key twice, a defect being fixed on another branch and not touched here): with that key repaired the `evolution` object is valid in all three.
- What this does not show: that any TrueHD stream looks like this. The vectors, the Python transcription and the C++ reader share one
  author's reading of §15.4; the E-AC-3 reader does not, and is why `kEmdf` is the default.

### G. Substream 3 against the decoder (TH spec v3.6 §7.2, §8.3, §9.3, §10.3, §15.3)

What a stream whose substream 3 uses restart sync 0x31EC, a 32-bit Filter B range, up to 15 matrices and `huff_lsbs` up to 31 does in
this decoder, and what holds it. The library and v3.6 agree on every point below, because the decoder is more permissive than v3.6
wherever the two differ; nothing needed fixing. (The brief named `hb_eight_channels`; the tree has no such stream. The eight channel case
is entry 32: three substreams, the third with sync 0x31EB, made by the encoder and checked in FFmpeg's strict decode.)

| v3.6 | The decoder | Held by |
|---|---|---|
| restart sync 0x31EC marks the object substreams (§7.2: 2 and 3; §15.3: 3) | read in any substream: the three syncs 0x31EA, 0x31EB and 0x31EC are accepted everywhere and only the sync's own rules differ; an MLP stream is not held to 0x31EA | `hb_sixteen_channels`, `hb_substream3_limits` (0x31EC in substreams 2 and 3), `test_decoder.cpp` (0x31EC in substream 0) |
| `min_chan`, `max_chan`, `max_matrix_chan` at most 15 in substream 3 (§15.3); 7 for TrueHD and 5 for MLP otherwise (§10.3) | by substream index: 15 in substream 3, 7 or 5 in the others, `kBadParameter` above | `test_substream3.cpp` (8 refused in substream 0 under 0x31EA and 0x31EC, 7 accepted), `hb_substream3_limits` (15 accepted in substream 3) |
| up to 15 primitive matrices in substream 3 (§10.3: 2, 6, 8 and 15 by substream, 6 or 8 globally) | the 4-bit count, up to 15, in every substream; the smaller limits are not enforced (a superset of v3.6) | `hb_substream3_limits` (15 matrices in one block header, in a 16-channel substream; FFmpeg's decode refuses 0x31EC, so none outside this repository) |
| `huff_lsbs` at most 24, 31 for the object substreams (§8.3) | at most 24, or 31 when the restart sync is 0x31EC, whatever the substream index; above that `kBadParameter` (the message now says which limit) | `test_substream3.cpp` (31 accepted under 0x31EC and decoded, 25 refused under 0x31EA and 0x31EB, 24 accepted under all three), `hb_substream3_limits` (residuals that need `huff_lsbs` 29 to 31) |
| Filter B (and A) output ±2^23 for substreams 0 and 1, ±2^31 for 2 and 3 (§9.3) | 32-bit samples and 64-bit sums in every substream; no 24-bit limit is applied anywhere (entry 41), so the 32-bit range is read as it is sent | `hb_substream3_limits`: a prediction filter of gain about -6 and an IIR filter whose residual reaches 2^28 or more, and coded channels of 25 bits before 15 matrices, decode to the 24-bit signal they were built from (the Python reference decodes it too) |
| terminatorB (0x1234) ends substream 3 (§15.3, §16.5.2) | read after the last block of substream 3 | `hb_sixteen_channels`, `hb_substream3_limits` |
| Atmos is 48 kHz only (§15.2) | superseded by spec-answers A3: any rate is decoded, the encoder writes 48, 96 and 192 kHz (provisional above 48) | `[truehd][encoder][atmos]` round trips at 96 and 192 kHz, `object_ramp_step` (question 35) |

The stream `hb_substream3_limits` is made by `tools/references/truehd_writer.py`: four substreams, the last of 16 channels with sync 0x31EC,
`max_matrix_chan` 15 and 15 primitive matrices on channels 8 to 15, two channels with a FIR filter of gain -5.9 and two with an IIR filter whose
residual reaches 2^28, `huff_lsbs` 29 to 31, terminatorB. `python3 tools/checks/verify_truehd_interop.py --handbuilt --forge forge --reference`
holds `forge decode` and the Python reference to its signal (29 hand-built streams, 0 failing) and FFmpeg 6.1.1 to refusing it, as the manifest says.
Only PCM of 24 bits is given back: a value of an object channel that needs more would lose its top bits in the output (and in the lossless check,
which folds the low three bytes), and v3.6 says nothing about the width (question 35).

### H. What the probe prints, and which question each field answers

For the owner, on a disc's TrueHD stream, on the owner's machine. Metadata only: nothing derived from the audio, no payload byte, no digest,
certificate, signature or protection byte, and no value of any Thrift field is printed. The file's path is (the `file` member). The command, for
a bare `.thd` or a `.mkv`, `.mp4` or `.ts` / `.m2ts` that holds the track:

    forge probe DISC_STREAM detail=format json=1 > probe.json
    forge probe DISC_STREAM detail=format > probe.txt

(`detail=evolution` is the first part alone and does not decode; `detail=structure` is the second part and decodes the whole stream, lenient, and
discards the samples.) Paste back `probe.txt`, or `probe.json` if the text is not enough. If the track is in a Blu-ray `.m2ts` that forge
does not read, extract the TrueHD stream with any tool first and probe that.

| Question | Fields (JSON path under `truehd`) | What they show |
|---|---|---|
| 2: the extension of the channel meaning (§14.2) | `structure.major_syncs[]`: `size_bytes`, `extra_channel_meaning`, `extra_channel_meaning_length`, `sixteench_channel_count`, `dyn_object_only`, `content_description`, `channel_assignment`, `isf`, `dynamic_object_count`, `substream_info`, `extended_substream_info` | the size the major sync's CRC confirmed for the extension (28 bytes without one) against the length field: bits, bytes or words |
| 51 to 55: the channel meaning (§12.3, §12.5, §14.1) | `channel_meaning`: `presentations.2ch|6ch|8ch` (`in_stream`, `control_enabled`, `dialogue_norm`, `dialogue_norm_dbfs`, `mix_level`, `source_format`), `heavy_drc_start_up_gain`, `drc_start_up_gain`, `distinct_in_stream` | the fields as the disc's encoder wrote them, per presentation: whether the dialogue norm is ever above 31 for 2 channels, whether a stream with a non-zero dialogue norm sets its control bit, what the mix level and source format take for a known programme, and whether the major syncs of one stream differ |
| 3: terminators (§3.5, §16.5) | `structure.decode.segment_tails[]` per substream: `zero_bits_only`, `terminator_a_at_once` (0xD234E or 0x348D3 right after the last block), `terminator_b_at_once` (0x1234, substream 3), `end_marker_at_the_end` (terminatorA and the 12-bit count ending the segment), `other`, `bits_after_last_block_min/max` | whether every segment of substreams 0 to 2 ends with terminatorA, whether substream 3 ends with terminatorB, and whether the count follows. A stream with terminators in every segment fails a strict decode; this pass is lenient and counts them |
| 10: heavy DRC (§7.1, §12.2) | `structure.restart_headers[]`: `tail_16_bits` (value and count), `tail_distinct_values`, `failures` (a restart header whose CRC-8 fails), `max_shift`, `max_lsbs`, `max_bits`, `max_bits_repeat`, `data_check_present` | a non-zero tail is where heavy DRC's gain and time would be; a header whose CRC fails would mean the header is longer than the library reads. `structure.decode.lossless_check_failures` and `check_failures` say whether the stream still decodes |
| 11: where a bypassed LSB comes from (§10.2) | `structure.decode.matrices.matrices_with_lsb_bypass`, `block_headers_with_matrices`, with `structure.decode.lossless_checks_ok` and `lossless_check_failures` | if matrices bypass LSBs and every restart interval's lossless check passes, the library's reading (one bit a sample, from the sample data) is right for that stream; failures say it is not |
| 5, 6, 18, 19 (marked correct by the owner; provisional until scored) | `structure.decode.lossless_checks_ok` / `lossless_check_failures` over a whole disc stream; `evolution.detail.frames[].extra_data_length`, `evo_frame_byte_length`, `length_fits` | a stream that decodes with no lossless failure supports the readings of noise, the channel shift and the filter history; the extra data lengths against the frame length show whether `extra_data_length` is the words less one |
| 20, 35: how the layouts nest, signing | `evolution.detail.shapes[]`: `payload_ids`, `frames`, `first_unit`, `last_unit`, `payload_bytes` (min and max per payload), `primary_protection_code`, `secondary_protection_code`, `thrift_walks[]` (`payload_id`, `walk.offset`, `walk.consumed`, `walk.fields[]` with `id`, `type`, `element`, `count`) | which payload id holds a Thrift struct and at what offset; its fields by id, type and length; whether a shape with that payload is on every frame or on one frame in many (a signature per frame or per stream); the protection field's size |
| 21, 22, 23: the coding of the container | `evolution.readings.emdf` and `.spec36` (`frames`, `clean_frames`, `errors`), `evolution.detail.frames[]`: `reading`, `emdf_error`, `spec36_error`, `version`, `key_id`, `payloads[].config`, `bits_used`, `trailing_zero` | which reading reads every frame cleanly (a payload, and only zero bits after the protection), the configuration flags the payloads carry, the version and key id |
| 24 to 30, 32: the object metadata | `evolution.oamd.programs[]`: `object_count`, `dynamic_only`, `lfe`, `bed_assignment`, `bed_channels`, `isf_index`, `dynamic_objects`, `update_blocks`; `evolution.oamd.unread` | whether `iclforge::objects` reads the payload (and so whether it follows TS 103 420's syntax), the bed and the object count against the channels of substream 3 (`structure.restart_headers[3]`, `max_chan`) |
| 31: the time base | `evolution.cadence` (`first_unit`, `last_unit`, `min_gap_units`, `max_gap_units`), `evolution.detail.shapes[]` | how often a frame comes, in access units of 40 samples |
| 33: rate, sync, limits | `structure.major_syncs[].sample_rate`, `structure.restart_headers[]` (`syncs` per substream, `max_matrix_chan`, `max_lsbs`), `structure.decode.matrices` | the rate, the sync of each substream, the largest `huff_lsbs` and matrix channel the stream uses |

The tests of these fields are in `apps/forge/cli/tests/test_cli_truehd.cpp` (a stream with a Thrift payload in one frame and OAMD alone in the others, whose output is
checked for not containing any of its values; the FFmpeg fixtures; the hand-built 16-channel and LSB bypass streams) and in
`libs/truehd/tests/decoder/test_substream3.cpp` (the decoder's counters).

**Extension deltas as a coefficient ramp (provisional; read from the controlled encode `ctl_c`).** In the section sent at output sample 12,280, with the next at
12,320 (one block of 40 samples apart), raw + delta / 8 equals the next section's raw coefficient for every coefficient with a delta, in all 8 matrices, with widths 5 to 10
and `f_shift` 0 to 2 (`SUBSTREAM3.md` section 6 gives numbers). Between sections 13 and 38 blocks apart the coefficient moves by more than delta / 8, by a factor of 2 to 38 that depends on the matrix, so what a delta means across several blocks is not known. On the 1 kHz object's channel (matrix channel 0) the only
samples that differ from the sine in interval 2 are 9 in this section (4 to 8 off the sine's rounding); a flat 2^-4 or a ramp of 2^-3 over the block leaves none, the rule in force (2^-(w + 1))
leaves 9. No setting changes a count of passing intervals, so the decoder keeps its rule. Question 65: does a delta of a matrix not followed by another section within one block ramp the
coefficient over the block to raw + delta / 8, and what do the 10,240 and 10,760 sections (13 and 38 blocks before the next section) do over their blocks? Recommendation: ramp over the block, i / block, until a controlled encode with a longer ramp says otherwise.

**Extension deltas are slopes per access unit (answers question 65; confirmed on the repository's code for 14 files, provisional against outside decoders).** Entry 69's earlier readings of the extension
(a constant refinement of 2^-(width + 1), then a ramp of delta/8 over a block) are replaced. Found on the owner's controlled encodes `ctl_e` to `ctl_h` (one sine object over a smooth path, a 1 s
path, a jump, a vertical path): the raw coefficient of a section equals the previous raw plus N times delta / 2^`ext_field2`, N being the number of 40-sample access units between the
sections, and `ext_field2` (the two bits after each width) is the scale. A session with a private copy of the decoder then fitted the rest and measured it on 42 streams: the object coefficients run at 2^-18
and keep their running value when a section sends none (A = 0), the deltas stand unless the extension is turned off (A2 = 0) or replaced (B2 = 1), the extension adds
`(Σ row × delta >> S) × ramp` with S = `ext_field2` - `f_shift` + `frac_bits`, the ramp restarts at 0 in each access unit and grows by 6552 a sample at 48 kHz, and the coefficients move by `delta << (18 - S)` at the
unit's end. 106,308 of 106,308 substream 3 checks passed there (8 Blu-ray streams, the two long Sollevante encodes, 22 controls), and the object channels of three DEE encodes matched Dolby Reference Player's raw
output sample for sample. One detail the corpus does not distinguish: the 32-bit truncation of the scaled fine sum (this decoder truncates). The mask with the LSB bypass was first read as mask-then-add; a stream built to separate the two (two bypass rows with a quantiser step of 2, built from the specification) decodes in the Dolby player as: a matrix without bypass masks the whole sum, a matrix with bypass is not masked and its bits are added to the unmasked value. DEE gives a bypass row a step of 0, so its streams cannot tell. This decoder follows the player. 96 and 192 kHz are untested. This repository now implements the rule (`libs/truehd/src/decoder/kernels.hpp`, `apply_object_matrix`) and the hand-built `hb_substream3_object_extension`
holds it; the lab on the owner's 14 excerpts and controls at this commit (`e2`, `e5`, `e7`, `e8`, `e12`, `ctl_c`, `ctl_d`, `ctl_e` to `ctl_h`, `EX_00002a`, `EX_00002b`, `z_short`) passes every interval, 1,477 of 1,477 checks. **Question 65 is closed by this**; question 66: at 96 and 192 kHz, is the ramp step (0x666 >> r) × 4 for an access unit of 40 << r samples? Recommendation: keep it until a stream at those rates exists.

**Segment terminator and peak data rate (Dolby player, read from a stream built to test them; provisional).** The player rejects a 0x1234 at the end of a substream-3 segment unless the segment belongs to the last access unit (error 0xE5); this decoder accepts it anywhere. A `peak_data_rate` declared too small stops the player (0x79) and this decoder does not check it (spec section 18.2 has the law). An encoder that writes streams for the player must put terminatorB in the last access unit only and declare a sufficient peak rate; `libs/truehd/notes/feature-truehd-atmos-encoder-stream.md` is the place for the encoder side.
## Forge tools on a finished stream (work package 3)

**80. What a cut and a join leave at their seams (§3.4, §4, §7.3).** `forge cut` and `forge cat` change no byte. A cut starts at an access
unit with a major sync, where every substream carries a restart header and a decoder holds nothing from before; it ends on any unit
boundary, since a stream may end inside a restart interval. A join is whole units back to back, and its second stream opens with a major
sync for the same reason. The seam keeps the second stream's own words: the access unit's `input_timing` (the encoder's arrival model
counts it up from its stream's first unit, entry 37) restarts at the second stream's value, and the restart headers' `output_timing` do
too. FFmpeg's strict decode of a join is the two decodes in order, and of a cut the same slice of the whole decode
(whether the words should be renumbered is open). `forge`'s own strict decode stops
at the join, for the reason of question 20, and `truehd-check=lenient` decodes it. **Provisional, owner to confirm**; no player has been
asked about the timing words.

## Encoder quality (WP5)

**90. A channel's own output shift and quantiser step (TH spec §8.2).** The encoder sent one output shift and one quantiser step for
all channels, the smallest the whole interval allowed. A 5.1 programme whose L, R, Ls and Rs are 16 bit material (7 or 8 clear low bits)
and whose C and LFE use all 24 bits then sent the low 8 bits of four channels for nothing: `thd-fx-6ch-music-48k24` was 101,314 bytes
against FFmpeg's 63,254 and DEE's 58,688. The block header carries a shift for each matrix channel and a step for each channel, the
decoder keeps both per channel (`state.quant_step[ch]`, the matrix keeps the low bits its output channel's step clears), and FFmpeg's
strict decode reads them: the encoder now finds each channel's clear low bits in the interval and sends them as that channel's shift
(at most 7) and step (the rest, at most 15). A pair matrix is tried only between rows with the same shift and step (the fold is then the
same arithmetic in both). The standard downmix folds channels into each other with one step, so a stream with it keeps the common one.
The same 5.1 stream is 56,672 bytes. The size is the evidence and the strict decode the check; how another encoder chooses a channel's step
is not looked at (README rule 4 of the work packages).

**91. Two substreams at 176.4 and 192 kHz for 3 or more channels (TH spec §9.6, "192/176.4 kHz Restrictions"; question 90). Provisional, owner to confirm.**
The restrictions read, for these two rates: filter A (FIR) order at most 4 in substream 0; no filter B (IIR) in substream 0; no LSB bypass in
substream 0; **a second substream shall not be present**. The encoder followed the last line and wrote one substream of 3 to 6 channels,
which FFmpeg 8.0.1's strict decode refuses ("Assignment of matrix channel 0 to invalid output channel -22", "No restart header present in
substream 0"), while FFmpeg's own encoder writes such streams as two substreams (2 and the rest, the layout it uses at 48 kHz) and its
decoder reads them. The stream and the text disagree, and the stream of the one reader there is wins (this file's preamble): the encoder
lays out 3 to 6 channels at 176.4 and 192 kHz as at 48 kHz, 2 channels in substream 0 and the rest in substream 1; 1 and 2 channels stay in
one substream; more than 6 channels stay refused (FFmpeg caps the stream at 6 as well). Substream 0 keeps the written limits (order 4, no
IIR, no LSB bypass), as every substream of such a stream does here (the order cap applies to all of them, so substream 1 could code a little
smaller with order 8, which the specification does not say it may). Measured: the 192 kHz 5.1 programme row of `compare_truehd_encoders.py`
decodes exactly in FFmpeg's strict decode (1,953,458 bytes, 1.149 of FFmpeg's 1,699,984); `verify_truehd_encode_interop.py --full` is
43 cases, 0 failing, with `synth-6ch-192` at 1.012; `fuzz_truehd_encoder_space.py` ran 2,815 cases and the regression seeds with 0
failing, where 10 of 110 failed with one substream; a library test decodes 2, 3 and 6 channels at both rates with the encoder's own check
on. Not known: whether a Dolby decoder (a Blu-ray player) accepts the stream: there is no reference 192 kHz multichannel stream, and DEE has
no option for these rates, so no oracle but FFmpeg answers it. Checked against FFmpeg's own 192 kHz 5.1 stream with `forge probe detail=structure`: forge's has the same structure
(substream 0 and substream 1 both restart sync 0x31EA at the time, since substream 1 is the last substream of a presentation of at most
6 channels (§7.2); entry 97 then moved substream 1 to 0x31EB; `substream_info` 0x3C; `extended_substream_info` 0; channels 2 and 6); the peak data rate differs on purpose (18 Mbit/s declared
by default against FFmpeg's 9.588). The reference specification's own text now agrees (the "second substream" clause was read as wrong
for 3 or more channels and rewritten in the reference copy, v3.24, §9.7 and §5.3); FIR order in substream 1 may go to 8 there, and
stays capped at 4 here. **Question for the owner (95), the owner's lean is to keep two substreams:** is a stream written against the
text of the v3.9 specification's "shall not" acceptable where the reference decoder and FFmpeg's encoder both do the other thing, or
should `truehd-encode` refuse 3 or more channels at these rates until a player has been tried? **The owner answered yes (2026-10-31): keep two substreams.** The reference session then checked four forge
streams (192 kHz 6 and 3 channels, 176.4 kHz 3 channels, 176.4 kHz stereo as the one-substream control, from the repository's own 5.1
reference programme, in an independent decode and in FFmpeg's): all decode to their source sample for sample in both decoders, every
restart header and segment passes its CRC and parity, substream 1 has sync 0x31EA, `substream_info` is 0x3C (0x14 for the lone stereo
substream) and `extended_substream_info` 0, no LSB bypass is written, the per-unit timing is far inside 75 ms and a unit is about 1 KB
against the 16,000 bit block limit. Not checked by it: the FIR order of each substream and the exact number of blocks per segment (a
unit of 160 samples holds at most 2). The order is held here: a test encodes 192 and 176.4 kHz streams of 2, 3 and 6 channels at
orders 8 and 4 (same bytes) and at 2 (different bytes). The declared peak rate is the configured ceiling (18 Mbit/s, 17,992,800 at 176.4
kHz), not the stream's measured peak, on purpose (entry 12): it is the rate the stream is declared and checked not to exceed. The change is one line (`stage_layout` in `libs/truehd/src/encoder/encoder.cpp`) and
`test_encoder.cpp` holds the two substreams.

**96. FIR order at 192 kHz costs 2 to 4 per cent on real music (TH spec §9.6; entry 35; question 14).** On two 40 s excerpts of the concert's
192 kHz FLAC stereo track forge's stream is 1.018 and 1.037 of FFmpeg's (27,711,254 and 27,527,458 bytes against 27,209,944 and
26,556,322), where at 96 kHz it is 0.973 and at 48 kHz 0.93 to 0.95. The one substream of a stereo stream at 176.4 and 192 kHz is held to
FIR order 4 as the specification says (the "in substream 0" limits of §9.7 of the reference copy), and FFmpeg's encoder writes order 7 and its
decoder reads it. **Recommendation:** keep the specification's limit: the loss is small, the specification does not say why the limit is there (a hardware
decoder's filter cycles is a guess), and the one reader that shows order 7 is accepted is not a Blu-ray player. If the owner wants to
trade the limit for size, an option `fir-order-over-spec` could lift it for authoring to software players, off by default. Left as is.

**97. The restart sync of substream 1 in a stream of two substreams (TH spec §7.2; entry 48; question 90). Done, owner agreed 2026-10-31.** The retail 192 kHz and 48 kHz
5.1 TrueHD tracks of one of the owner's UHD Blu-rays, an animated feature (read with `forge probe detail=structure`, structure only) are two substreams of 2 and
6 channels with `substream_info` 0x3C and `extended_substream_info` 0, which is the layout forge now writes at 192 kHz, and their substream 1
carries restart sync **0x31EB** (substream 0 0x31EA), where forge and FFmpeg's encoder write 0x31EA there because the reference
specification exempts the last substream of a presentation of at most 6 channels. The owner's 7.1 Blu-rays carry 0x31EB in substreams 1 and 2
(entry 48), so every retail stream seen has 0x31EB in substream 1. FFmpeg's strict decode takes either: forge's 192 kHz and 48 kHz 5.1
streams written with 0x31EB in substream 1 (a temporary change, not kept) decode to their source sample for sample. **Recommendation:** write
0x31EB in substream 1 of every stream of two or more substreams, as retail discs do, since a Blu-ray player has been shown to accept it
and the exemption is only a reading of the specification; the change is one condition in `noise_flag` (`encoder.cpp`) and moves the
golden bytes of the 3 to 6 channel tests. **Done:** `noise_flag` now returns true for substream 1 of any stream of two or more substreams;
`test_encoder.cpp` reads 0x31EA, 0x31EB for 6 channels; the 43-case interop matrix is 43 cases with none failing, the fuzzer ran 1,674 cases and
the regression seeds with none failing, and the 158 TrueHD and forge tests pass (one skipped here). Both retail layouts (two substreams of 2
and 6 channels at 48 and 192 kHz) are now what forge writes, which answers question 90's last doubt about a Dolby decoder: the retail
discs are what such decoders play.

**98. When an access unit starts to arrive, and `substream_info` for three substreams (TH spec §3.4, §6.4, §18.1; the Dolby Reference Player).**
The Dolby Reference Player (DRP 4.3.0.19359, a black box: its messages and the decoded audio only) refused two of the streams
`forge truehd-encode` wrote. **(a) 7.1:** presentation 8 of a three substream stream failed with 12000 x `0x6f Incompatible ch_count/ch_assign
combination` (presentations 2 and 6 decoded exactly). Everything `forge probe detail=structure` prints of the stream matches the committed
Dolby-made 2, 6 and 8 channel stream (syncs, channels of each substream, header size) except the major sync's `substream_info` byte: the encoder wrote
0x3C (the two substream value, ERRATA question 15) and Dolby's stream has **0x7C**; DRP decodes forge's Atmos beds (0xFC, four substreams) on
presentation 8. The bytes of 1, 2, 3 and 4 substreams are 0x14, 0x3C, 0x7C and 0xFC, so the encoder now writes 0x7C for three. **(b) 192 kHz 5.1:** every presentation failed from 5.0 s with 92 x `0x78 Access unit latency above spec limit`, 2 x
`0x75 AU transmission duration exceeds latency` and 2 x `0x79 Access unit latency below spec limit`, and the audio was wrong from the first loud
unit on. The cause is the encoder's timing, not the audio: it stamped every unit's `input_timing` exactly one unit (160 samples) ahead of its decode
time, whatever the unit's size. A unit that takes more channel time than that at the declared peak rate (here 170 samples, a noise burst at 5 s, 1.06
units) arrived after it was due, and since each unit starts when the channel is free the lead of every unit after it was smaller: 150, 140, ... 42,
-82, -92 samples (read from the stream with the unit prefix `forge`'s own parser documents), which DRP names in the order it printed: the unit
takes longer than its lead (0x75), the lead is below the limit (0x79), and the negative lead as an unsigned 16 bit number is above it (0x78). The
old model checked something else: that the unit arrived within 75 ms *after* its slot, which is not what DRP checks. What a real encoder does is on the
owner's discs: in the 48 kHz 5.1 TrueHD track of a UHD Blu-ray (read with the unit prefix) the lead is 40 samples, one unit, for every unit except the
few with a major sync, which are larger and have a lead of `ceil(bytes x 8 x rate / declared peak rate)`: 390 bytes at 2.835 Mbit/s is 52.8 samples
and its lead 53, 324 bytes 44 and 44, and the unit after it is back at 40. So a unit is stamped `max(one unit, its channel time)` ahead, and one
that needs more than a unit takes the time from the units before it, which have idle channel time. The encoder now finds the starts from the end
backwards over the units it has written and not released (the channel carries one unit at a time, a unit is due at its decode time, no unit is more
than one unit ahead unless it needs more, and none more than 75 ms ahead): where no unit needs more than a unit the result is the old timing, byte
for byte (the four DRP-accepted streams of the acceptance run are unchanged); the burst's units are met by about 13 units before it, a lead of
at most 412 samples, 2.15 ms. A unit is released when the 75 ms (90 units) after it are written, so the encoder holds 75 ms more back than
before (a restart interval and 90 units). **Consequences:** a stream that needs more than the peak rate for longer than the 75 ms of lead the
channel can build is now `kRateExceeded` from its first unit that is late, where the old model let it go for 75 ms of lateness (the interop case
`synth-71-96-s24`, white noise in 8 channels at 96 kHz, 18.4 Mbit/s raw, now uses `rate-violations=1`); the limit of the lookahead is the
restart interval (a stream written with `restart_interval_units` 8 sees 98 units, not the 218 of the default). **Not known:** DRP's own limits
(whether it also refuses a lead of more than 75 ms, or one below one unit by less than the unit's need) were read from this one stream, not from
a table; the encoder keeps every lead between `max(one unit, need)` and 75 ms. **Confirmed by DRP 4.3.0.19359 on the corrected streams (2026-11-03, `D:/ac3bld/drp-acceptance/results-r2.md`):** plain-71 and downmix-71 decode
presentation 8 with no message and 0 differing samples in 8 channels (was 12000 x 0x6f); plain-51-192k24 has no 0x75, 0x78 or 0x79 and its 2 and 6
channel presentations are exact over the whole 1,920,000 frames, from 5.0 s on too (was wrong from frame 959960); plain-20, plain-51-48k24,
plain-51-96k24 and plain-51-48k16, byte-identical to the first round's, are accepted and exact as before. DRP's own limits are still not known. Tests: `a burst that needs more than a unit of channel time is met by the units before it` (inside a
restart interval and across the boundary of two; fails with the old fixed lead), `a stream that never needs more than a unit of channel time keeps one
unit of lead` and `the substream info byte follows the number of substreams`.

**99. The data-rate gate reads each unit's `input_timing`, not a queue at the declared rate (TH spec §3.4, §18; entries 37 and 98; question 12; `forge qc`, `forge probe`, the Forge window's QC).**
`RateModel` (`apps/shared/media/src/probe_truehd.cpp`) simulated a queue served at the first major sync's declared peak rate, each unit starting when the
channel was free and carrying the backlog forward, and failed a unit that finished more than 75 ms after its slot. That is the encoder's old model
(entry 37), and entry 98 had already found it is not what the Dolby Reference Player checks. It failed streams Dolby's own encoder wrote: the four
streams of `D:/ac3bld/dee-single-channel` (DEE 6.5.4, 7.1 and 5.1, a tone in one channel at a time; `sc-71-p8`: field 600, 1.80 Mbit/s declared,
average 1.22 Mbit/s, largest unit 5.22 Mbit/s, worst delivery 753 ms, 55,812 of 64,800 units late) while their parity, CRC and lossless checks
all passed; the 0.25 s gold streams passed (they are short). A second session reading the specification found the same on a DEE Atmos stream, and
that §18.2's law is per unit. **The law as built**, per unit, from the stream's own timing words: a unit takes `duration = ceil(bytes x 8 x rate / declared rate)`
samples to arrive; `delta[n] = (input_timing[n] - input_timing[n-1]) mod 65536`; the lead is the decode time less the start, `output_timing - input_timing` at a unit with a
restart header (`output_timing` is the unit's first sample, entry 37) and moved by `nominal - delta` from one unit to the next. A unit is out of the law when **(1)**
`delta[n] < duration[n-1]` (the unit before had not arrived), **(2)** `delta[n] < nominal / 4` (10 samples at 48 kHz), **(3)** `lead[n] < max(duration[n], nominal)`
(it arrives after its decode time, or leads by less than a slot), or **(4)** `lead[n] > 75 ms` (3,600 samples at 48 kHz). No backlog is carried: a burst sent early, as a real
encoder does, is within the law. `violations` counts the units out of it and `worst_overrun_ms` is the largest miss (the JSON keys `worst_latency_ms` and
`latency_limit_ms` are gone).
**What carries each bound.** (1) and the arrival half of (3) are the per-unit law above and entry 98's DRP findings (0x75) and the owner's UHD disc. (2), the slot floor of (3)
and (4) were proposed by a session that quoted a document of the analysis project (dee-analysis's own `TRUEHD_REFERENCE_SPECIFICATION.md`, not the licensed specification,
whose provenance the owner has not cleared), and **no number was taken from it**: each was tested here as a hypothesis against the streams the project holds. The four Dolby
single-channel streams, the 13 DEE gold streams and the 26 FFmpeg fixtures show a lead never under one slot (40 at 48 kHz, 80 at 96 kHz, 160 at 192 kHz; the single-channel
streams reach exactly 40), never over the 75 ms (largest 3,586 of 3,600 at 48 kHz and 7,190 of 7,200 at 96 kHz), and a step between starts never under 11 samples at 48 kHz
(`sc-71`; the floor is 10). A stream written at 1 Mbit/s with `truehd-rate-check=lenient` leads from -37,872 to +32,495 samples and has 11,411 units out of the law.
Check (1) alone passes a stream the encoder wrote past its rate with `lenient` (it serialises the units but lets them arrive after their decode time), which is why (3) is there.
**Also found:** entry 37 reads §3.4 as "a unit starts no sooner than one unit duration after the previous started". The Dolby streams contradict it (steps of 11, 17 and 36 samples at
48 kHz where a slot is 40), so it is not a check.
**Checked:** 0 violations on the four DEE single-channel streams, the 13 DEE gold streams, the 26 FFmpeg fixtures of `testdata/truehd` and two streams `forge sine` wrote; the 27 hand-built
streams of `testdata/truehd/handbuilt`, whose timing words are not meant to mean anything, report violations in their goldens. **Not known:** that the floors and the ceiling sit
exactly where the Reference Player puts them (only that every stream seen is inside and the Dolby ones come within 14 samples of the ceiling and 0 of the floor), whether the
declared rate is the smallest that satisfies (1) (an authoring question, not a gate), and what a stream does to a player whose lead is out of the law. Tests:
`probe json=1` of every fixture is its golden document (the `rate_model` member), `qc` of a stream written over its rate exits 6, and the cases `[gui][truehd][rate]` of
`apps/forge/gui/tests/test_truehd_rate_model.cpp` hold each of the four, with a mutation for each.

**102. A substream with no channel of its own, and a mono presentation (TH spec §7.4).** The library refused a restart header whose `min_chan` is above
`max_chan` or whose `max_chan` is above `max_matrix_chan`. FFmpeg's FATE sample `truehd/ticket-1726-monocut.thd` is a mono stream of two substreams:
substream 0 (sync 0x31EA) codes two channels, and substream 1 (sync 0x31EB) has `min_chan` 2, `max_chan` 1 and `max_matrix_chan` 0. **Reading:** `min_chan`
equal to `max_chan + 1` says that the substream codes no channel; its matrices make its presentation (one channel here) from the channels of the substreams
before it, and the limit of `max_chan` to `max_matrix_chan` holds only for a substream that codes a channel. Every other range that runs backwards is still
refused. Evidence: with this reading all 805 access units of the sample decode, the 12 lossless checks pass, and the 32,200 samples are those of FFmpeg
9.1's decode, bit for bit; `tools/references/truehd_syntax.py`, which does not check the range, gives the same samples. Tests: `test_syntax.cpp` and
`test_decoder.cpp` build such a header and such a stream.

**103. The MLP streams the encoder writes (TH spec §1.4, §5.2, App. D; entries 16, 17 and 40).** With `EncoderConfig::kind` = `kMlp` the encoder writes
0xF8726FBB: one substream of 1 to 6 channels, 16, 20 or 24 bit words, at the six sample rates. The segments, restart headers, filters, matrices, codebooks and
checks are those of a TrueHD substream 0; only the major sync differs. `format_info` is §5.2's: the word length and the rate of group 1, 0xF for both fields of
group 2 (absent), and the arrangement of App. D. The specification does not describe three fields, so their values are the ones that FFmpeg 6.1.1's `mlp` encoder,
run as a program over 6 rates, 14 layouts and 2 word lengths, puts in its streams:

| Field | Value |
|---|---|
| `flags` | 0x4000 |
| `substream_info` | 0x04, plus 1 for one or two channels, plus 2 at 176.4 and 192 kHz |
| byte 0 after it | a rate code in the high five bits (9, 13, 17 at 44.1, 88.2, 176.4 kHz; 10, 14, 18 at 48, 96, 192), then 4 + the word length code |
| byte 1 | one bit for each channel, from bit 0 |
| bytes 2, 3 and 6 | 0 |
| bytes 4 and 5 | 0x80 |
| byte 7 | by arrangement: 0x1F for 0, 2, 8 and 11; 0x1B for 1; 0x19 for 3; 0x03 for 4; 0x1A for 7; 0x18 for 9; 0x02 for 10; 0x00 for 12 |

The arrangements are the 11 that this encoder writes too; the other ten of App. D put the channels in another order, and are refused. **Provisional:** the 20 bit
code in byte 0, which no FFmpeg stream has, and whether a DVD-Audio player asks for anything more (the disc allows two channels at 176.4 and 192 kHz). There is no
downmix presentation: a stream of two substreams needs a `substream_info` that no MLP stream here shows. **Checked:** FFmpeg's strict decode returns the source of
the 11 `mlp-` cases of `verify_truehd_encode_interop.py`, sample for sample. The last unit has no end-of-stream marker (entry 14): FFmpeg writes none
in MLP, and its MLP decoder refuses a unit that has one. A source that does not fill the last unit is thus followed by up to one unit of zero samples. `test_encoder_mlp.cpp` holds the fields and the round trip.

**Tools that stay unwritten.** The IIR filter: question 91 measured no gain on real recordings. The LSB bypass outside `kBedMatrices`: it carries the low bit that a
matrix with a gain of 2 on its own channel loses, and the pair matrices have a gain of 1. A negative output shift: it gains headroom (question 7), which the encoder finds
by lowering the gains of a downmix instead, and FFmpeg's decoder does not apply it, so every player that uses FFmpeg would give other samples than the source.

**104. An outside decoder reads the encoder's Atmos streams (entries 61 to 64 and 71).** On 2026-12-31, `truehdd` 0.8.0 (the open-source `truehd` package, library
0.9.0), run as a closed program with nothing of its source read, decoded streams of `forge truehd-atmos` with 12 object channels in the `kIndependent` layout. At 48, 96
and 192 kHz each object channel is the source, sample for sample. At 48 and 96 kHz the positions of a moving object agree within one coding step (0.033), and a fixed
object has its position and its gain of -6 dB. Its report is that the streams conform and are not for disc authoring, with no errors; the warnings are about the high
resolution output timing field. The 192 kHz stream was written with `allow_rate_violations`, and has buffer and latency warnings too. Lossless streams of 2.0, 5.1 (with
the standard downmix) and 7.1 conform and are valid for Blu-ray, with no errors. **Not checked:** `kBedMatrices`, positions at 192 kHz, and a licensed decoder.
