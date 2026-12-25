# iclforge::containers: TrueHD in the containers, and encryption

The first part of this page is about TrueHD. [Common Encryption](#common-encryption) and
[Encryption in the other containers](#encryption-in-the-other-containers) follow it.

TH spec §21 names the transport formats a TrueHD stream travels in and gives each a line or a table. It gives no byte
layout for any of them. This page records what the TrueHD code in `libs/containers` does for each, where the layout
comes from, and what is not known. "TH spec" is the owner's *Dolby TrueHD (MLP) Reference Specification*, v3.5.
Entries are cited from the code as "ERRATA C1" and so on.

The oracle for everything below is FFmpeg 6.1.1 (and 9.1 for the MAT layout), used as a program: its muxers write the layouts, its demuxers read
ours, and `tools/checks/verify_truehd_containers.py` compares both, bit for bit, over the committed fixtures
(`testdata/truehd/`, FFmpeg-made). FFmpeg's source is not read. **Every layout here therefore has one oracle.** No
document was found for the MP4 and MAT layouts, and no receiver or Blu-ray player was available to read either.

The scripts quoted as evidence (`boxdump.py`, `cmp_mp4_samples.py`, `ts_pmt_patch.py`, `matdump.py`, `matlayout.py`) were
exploration scripts of this work and are not in the tree. What stays is `tools/checks/verify_truehd_containers.py`, which
repeats the comparisons against whatever FFmpeg is installed, and the `[truehd]` cases of `iclforge-containers-tests`.

## Open questions for the owner

1. **The MP4 binding (C1 to C6).** TH spec §21 does not mention MP4. The `mlpa` sample entry and `dmlp` box are
   FFmpeg's. From memory a Dolby document defines `dmlp` as `format_info` (32), `peak_data_rate` (15), a reserved bit
   and 32 reserved bits, which is what FFmpeg writes (tagged *recalled*, not checked: it was not found online). Is
   there a Dolby document for TrueHD in ISO base media files to check against? If it differs, what changes is the box
   layout in `build_dmlp_payload`, whether `btrt` is required, whether the sample entry carries a channel layout, and
   whether samples carry the AU header and the major sync (C4).
2. **The MAT layout (M1 to M7).** TH spec §21.3 gives the frame size and 24 access units and nothing else. The start,
   middle and end code words, where an access unit starts, the meaning of Pd and the constant `0x9711` in the end code are
   FFmpeg's `spdif` output, byte for byte, at 44.1, 48, 96 and 192 kHz. Nothing here has been played into a receiver.
   Is there a MAT specification, or a receiver to try, before this is called HDMI-ready? The `0x9711` word is the same
   in every frame of every fixture; whether it is a constant or a field that these streams happen not to move is not
   known.
3. **A last MAT frame that is not full (M5).** FFmpeg drops it. The packer pads the rest of it with zeros and
   `MatPacker::flush()` writes it, so no audio is lost; a receiver should read the zeros as no access unit, but
   no receiver was tried. Pad, or follow FFmpeg?
4. **Blu-ray transport streams (C8). Settled: the writer has an M2TS mode** (`m2ts_options`), and writes the
   TrueHD and AC-3 core arrangement of a disc (`Writer::push_core`, C9). A disc's own PMT carries more descriptors
   than ours, and a disc has playlist and clip information files, which are not written. No disc player has read a file.
5. **The reader is more permissive than FFmpeg's demuxer (C8).** FFmpeg names stream_type 0x83 as TrueHD only under
   the `HDMV` registration. The reader accepts a bare 0x83 too, because FFmpeg's own muxer writes it that way, and
   reports which form it found (`ReadStream::signalling`). Keep it permissive?
6. **Matroska (C7).** TH spec §21.4 gives the CodecID and nothing else. No CodecPrivate, one whole access unit to a
   SimpleBlock, keyframe flag on the units with a major sync: all FFmpeg's. Does a Matroska document say otherwise?
7. **The PCM carrier of MAT in a WAV (`forge spdif`).** A MAT burst is 61,440 bytes. `forge spdif` writes it into a WAV as
   eight channels of 16-bit PCM, 3,840 frames to the burst, at 192,000 Hz for 48, 96 and 192 kHz content and 176,400 Hz for the
   44.1 family, because 24 access units of 40, 80 or 160 samples at those rates fill 3,840 frames at that rate. That is
   arithmetic on the burst size and an eight-channel assumption, not a statement of TH spec §21.3, and nothing has played the
   WAV into a receiver. Is eight channels at four times the family rate (HDMI's MAT carrier) the carrier? **Provisional,
   owner to confirm.** (The owner's decision of 2026-10-29 names this carrier. The audio library's passthrough sink now opens it on ALSA, PipeWire
   and WASAPI; no platform's sink has played it to a receiver, so it stays open. On 2026-11-01
   `aplay` of `forge spdif`'s WAV, from a Raspberry Pi over ALSA, was reported as TrueHD by an Onkyo TX-RZ740's eISCP status at 48 kHz (5.1 and 2.0
   channels) and 96 kHz (2.0), and its LCD showed "DD DTHD 2.0" and "fs: 96kHz" on a repeat; the owner is to confirm "DTHD" as the receiver's TrueHD. 176.4 kHz
   is unseen. The owner confirmed the reading again to the Crucible session on 2026-10-31, and Microsoft's "Representing Formats for IEC 61937 Transmissions" gives the same link.)
8. **TrueHD in a transport stream is Blu-ray's alone (`forge ts`).** The command writes TrueHD with `stream_type` 0x83 and the
   `HDMV` registration, and refuses the `dvb` and `atsc` profiles with a usage error, because neither defines TrueHD carriage in
   anything found for this work (C8 is about the same stream_type). Does DVB or ATSC define one?
9. **A disc's AC-3 core (C9).** TH spec §21.2 says only "stream type 0x83, aligned to access unit boundaries". What is
   known of a disc's layout comes from the owner's excerpt (`libs/truehd/ERRATA.md`, entry 66): 448 kbit/s, 1792-byte frames,
   one every 38 or 39 access units, between units. Its PES headers were not kept. The writer gives the core PES packets of
   their own under stream_id `0xFD` with the extension `0x76`, because that is the one value FFmpeg separates (C9); `0x72` for
   the TrueHD packets has no oracle, since FFmpeg reads them with it or without it. Do the disc's PES headers have these
   two values? `tools/checks/verify_truehd_local_streams.py` prints the layout of a transport stream's TrueHD PID (structure
   only) for the owner's discs: please send that back.
10. **MLP in MP4.** FFmpeg's MP4 muxer refuses an MLP stream, so no second writer or document confirms what this library
   writes for one: the same `mlpa` entry as TrueHD, with the major sync's own `format_info` in `dmlp` (C3). Keep it, or
   refuse MLP in MP4 as FFmpeg does? **Provisional, owner to confirm.**

## MP4 (`mlpa`, `dmlp`)

**C1. The sample entry.** An `mlpa` AudioSampleEntry (ISO/IEC 14496-12 §12.2.3, version 0: 28 bytes) whose one child is
`dmlp`. FFmpeg also writes `btrt` after it (20 bytes: `bufferSizeDB` 0, the maximum and the average bit rate). The
writer does not; FFmpeg decodes our files bit-exactly without it. `samplesize` is 16 whatever the stream's depth.

    $ python3 boxdump.py truehd_st48_s24.mp4        (FFmpeg 6.1.1, -c copy -strict -2)
        mlpa size=74 [AudioSampleEntry v0 channels=2 samplesize=16 pre_defined=0 samplerate=0.48000]
          dmlp size=18 payload=0050a00118fe00000000
          btrt size=20 payload=000000000015928000159280

**C2. The sample rate field is a plain integer.** In the entry the 32-bit `samplerate` holds the rate itself, not
16.16 fixed point (which cannot hold 96,000 or 192,000). Read as 16.16, FFmpeg's 96 kHz file shows `1.30464`, which is
`0x00017700`. The reader therefore takes the field as an integer when its low half is non-zero (no rate is a multiple
of 65,536) and as 16.16 otherwise, and lets `dmlp`'s rate code win when it names a rate.

    mlpa ... samplerate=1.30464   (96,000: 0x00017700)      mlpa ... samplerate=0.48000   (48,000: 0x0000BB80)

**C3. `dmlp`.** Ten bytes: `format_info` (32 bits), `peak_data_rate` (15 bits) and one reserved bit, then 32 reserved
bits, all zero. `format_info` is the major sync's field of that name, byte for byte, and `peak_data_rate` the major
sync's 15-bit field of that name, shifted left by one:

    major sync (stereo, 48 kHz):  f8726fba 0050a001 b752 0000 0000 8c7f ...   format_info 0x0050A001, peak word 0x8C7F
    dmlp:                         0050a001 18fe 00000000                      0x18FE = 0x0C7F << 1

The same holds for the 5.1 stream (`0007800f 18fe`), 44.1 kHz (`8050a001 1b34`), 96 kHz (`1050a001 0c7e`), 192 kHz
(`2050a001 063e`) and mono (`00f16002 18fe`). `is_vbr`, the top bit of the major sync's word, is not kept.

**The layout of the word is the stream's.** An MLP stream's `format_info` is TH spec §5.2's, not §5.1's: the two groups'
bit depths first, then their rates (`2f0f0001` is 24 bit, 48 kHz, no second group; the fixtures have `2f0f000c`,
`0f8f0001` and `2f1f0001` too). A TrueHD word opens with the rate code. The reader took the rate from the leading nibble
for both, and an MLP file's depth code 2 is also the code for 192 kHz, so a 48 kHz MLP file in MP4 read as 192,000 Hz in
`forge probe` and `forge demux` while its `mlpa` entry said 48,000. The reader now takes the rate from bits [23:20] when
bits [27:24] are 0xF, MLP's marker for no second group (TrueHD keeps those bits reserved and every stream seen has them
zero), and from [31:28] otherwise. An MLP stream with a second group of bits (a depth code of 0 to 2 at [27:24]) would be
read as TrueHD's layout; none is in the tree. FFmpeg 6.1.1's MP4 muxer writes TrueHD only (`Could not find tag for codec
mlp ... codec not currently supported in container`), so an MLP file in MP4 is this library's own, read by FFmpeg's
demuxer as 48,000 Hz (question 10).

**C4. A sample is one whole access unit.** Four-byte header, any major sync and extra data included, unmodified:
`cmp_mp4_samples.py` finds 300 of 300 samples identical to the raw stream's units for the stereo and 5.1 fixtures.

**C5. Timing.** `stts` has one entry of the access unit's duration (40, 80 or 160 samples; the media timescale is the
sample rate). `stss` lists the units that open with a major sync: 19 of 300 in the stereo fixture, every 16th unit.
FFmpeg writes one `elst` entry in the movie timescale (1000), `media_time` 0, the duration in milliseconds. The
writer's edit is in the media timescale, which its movie header shares, and the tool drops the padding samples the
last unit's end-of-stream marker counts (libs/truehd ERRATA 14): 11,025 of the 11,040 samples of the 44.1 kHz fixture.
FFmpeg's MP4 keeps all 11,040 in its `elst` and drops the padding at decode, so both end at the same PCM.

**C6. FFmpeg's flags.** Its MP4 muxer calls TrueHD experimental and wants `-strict -2`; a fragmented file wants
`-movflags delay_moov` as well ("Cannot write moov atom before TrueHD packets"). Its demuxer needs nothing. The
fragmented layout the writer produces is the one it writes for the other codecs, with `sync_samples` on the
major-sync units; FFmpeg reads it and decodes bit-exactly.

## Matroska (`A_TRUEHD`)

**C7.** `CodecID` `A_TRUEHD`, no `CodecPrivate`, `Audio` with `Channels`, `SamplingFrequency` and `BitDepth`; one
`SimpleBlock` per access unit, unit unmodified (`1148ffd8f8726fba...`: the header, then the sync); flag byte `0x80` on
units with a major sync and `0x00` on the others; `FlagLacing` 0. The writer writes the same, `BitDepth` only when the
caller sets it (the library does not know the stream's depth: the major sync does not carry it).

    Tracks / TrackEntry: CodecID = 'A_TRUEHD', Audio: Channels = 6, SamplingFrequency = 48000.0, BitDepth = 24
    Cluster: SimpleBlock ... flags=0x80 payload[656] first=1148ffd8f8726fba   (and 0x00 for the 15 units after)

FFmpeg writes MLP as `A_MLP`, one unit to a block in the same way, and the reader takes both names. A track with a
`ContentCompression` of zlib or header stripping gives the same units as an uncompressed one: FFmpeg and the reader
agree on E-AC-3 files that were compressed by hand in each way.

## MPEG-TS (stream_type 0x83)

**C8.** TH spec §21.2: stream_type 0x83. FFmpeg writes it with no descriptor, in PES packets of stream_id `0xBD` with a
PTS, holding about 19 access units each (16 PES for 300 units). Its demuxer does not name the stream from the
stream_type alone; the experiment, `ts_pmt_patch.py` on its own output, `ffprobe` and `ffmpeg -c copy -f truehd`:

    PMT without descriptors                    codec unknown, nothing demuxed
    program_info: registration 'HDMV'          truehd (and an extra ac3 stream), demuxed bytes == the raw stream
    program_info: 'HDMV' 0xFF 0x1B             the same
    ES info: 'HDMV' registration               unknown
    ES info: registration 'MLPA'               unknown

So the writer puts the program-level registration `05 04 'HDMV'` in the PMT and writes one access unit to a PES. The
reader takes 0x83 with or without it. Plain 188-byte packets are written by default; the reader also reads a 192-byte grid.

**M2TS.** `MuxOptions::source_packets` writes the 192-byte grid. The layout is that of FFmpeg's `-mpegts_m2ts_mode 1` (6.1.1),
taken from its output: a 4-byte header of two copy bits, 0, and a 30-bit arrival time in 27 MHz; the PMT on PID 0x0100 and the
audio, with the PCR, on 0x1100; null packets up to a multiple of 6,144 bytes; the program-level `HDMV` registration; and

    AC-3     stream_type 0x81, ES registration 'AC-3', PES stream_id 0xFD, extension 0x71
    E-AC-3   stream_type 0x84, ES registration 'EAC3', PES stream_id 0xBD
    TrueHD   stream_type 0x83, no ES descriptor,       PES stream_id 0xBD

Ours differs in three ways. A unit's packets arrive spread evenly over the time it lasts, and the PCR is the arrival time of its own packet
to the 27 MHz tick. TrueHD has stream_id 0xFD with the extension 0x72 (question 9). FFmpeg's second program descriptor (tag 0x88)
is left out, since nothing here says what it means. The reader takes 0x84, and 0xA1 for secondary audio, as E-AC-3 under the
`HDMV` registration alone. FFmpeg reads our files back byte for byte (`tools/checks/verify_truehd_containers.py`).

## IEC 61937 and MAT (data type 22)

**M1. The burst.** 61,440 bytes: Pa 0xF872, Pb 0x4E1F, Pc 0x0016 (data type 22, nothing else), Pd 0xEFF0, and 61,432
bytes of payload. Written as 16-bit little-endian words, so each byte pair of every field below is swapped in the
file. `unwrap_mat_stream` takes either order, found from Pa and Pb.

    $ matdump.py truehd_st48_s24.spdif
    preamble positions [0, 61440, 122880, ...]   deltas [61440, ...]
    Pa=0xf872 Pb=0x4e1f Pc=0x0016 (data_type=22) Pd=61424

**M2. A burst lasts 24 access units,** at every rate: 40-sample units at 44.1 and 48 kHz, 80 at 96, 160 at 192. TH spec
§21.3 says 24; the layouts of the four rates show it (`matlayout.py`). When the units' timing is uneven, more or fewer
than 24 start in one burst.

**M3. A unit's place is its time.** The carrier moves 2,560 bytes in the time one unit lasts. A unit starts as many bytes
after the start of the one before it as their `input_timing` fields (TH spec §3.1) are samples apart, at 2,560 bytes to a
unit's samples. The first unit opens at payload offset 20, after the start code, and counts as starting at burst offset 0. A
unit whose place is not free, because the one before it is long or a code word is there, starts at the next free byte. A
code word can fall inside a unit, which goes on after it, and a unit can end in the burst after the one it starts in.
Everything between units is zero.

In a stream of even timing that is unit k at 2,560 k. Until 2026-12-24 this entry gave that as the rule, with fixed slots,
because every fixture had even timing. A rate near a stream's peak does not:

    testdata/truehd/uneven/truehd_m51_s24_192k_uneven.thd   144 units, 2 to 248 samples apart, up to 2,904 bytes
    FFmpeg 6.1.1 and 9.1                                    the same 5 whole bursts, and MatPacker's are equal to them
    fixed slots                                             refused: a unit of more than 2,560 bytes has no slot

The same holds for streams that are not committed: a Dolby Encoding Engine stream (124 bursts), FATE's Atmos sample (5
bursts) and 192 kHz noise bursts (100 bursts). Of the 128 units in FFmpeg's bursts of the Atmos sample, the fixed slots
read back one.

A gap in the timing is kept as padding, for as many bursts as it lasts. A unit starts to arrive at least one unit and at
most 75 ms before its decode (TH spec §18.1), so the longest step from one start to the next is 75 ms: 3,600 samples at
48 kHz, 3.75 bursts. A large unit in a stream of a low peak rate makes such a step. At a declared 1.5 Mbit/s, one of 2,904
bytes at 192 kHz is followed by the next after 2,974 samples (`testdata/truehd/timing-gap`). Until 2026-12-24 a step of half
a burst or more was closed to one unit's time, and everything after it came early by the difference. FFmpeg 9.1 places the
units of that stream as this packer does, byte for byte; FFmpeg 6.1.1 closes the gap.

Two units that their timing puts more than 90 units' time apart do not follow on, as where two streams are joined; they are
placed one unit's time apart. FFmpeg 9.1 does the same on `truehd_cat_st48_s24.thd`. FFmpeg 6.1.1 places the units after
that join elsewhere. The limits differ: when the timing of the stream above was changed by hand, FFmpeg 9.1 kept a step of
7,680 samples (two bursts) and closed one of 9,000, where this packer keeps up to 14,400 (75 ms at 192 kHz).

**M4. Code words** (payload byte order), the same in every burst of every fixture:

    start, payload 0..19       07 9E 00 03 84 01 01 01 80 00 56 A5 3B F4 81 83 49 80 77 E0
    middle, payload 30708..    C3 C1 42 49 3B FA 82 83 49 80 77 E0
    end, payload 61408..61423  C3 C2 C0 C4 00 00 00 00 00 00 00 00 00 00 97 11
    stuffing, 61424..61431     eight zero bytes, which Pd does not count: Pd = 61,424

**M5. A last frame that is not full.** FFmpeg wrote 12 bursts for 300 units (12 x 24 = 288) and 11 for the 276 units
of the 44.1 kHz fixture (11 x 24 = 264): the trailing units are dropped. The packer pads instead (open question 3).
The script compares the whole frames only.

A burst is known to be whole when a unit reaches its end, so `MatPacker::push` returns it with the first unit of the next
burst, or with the unit that crosses into it.

A carrier that was cut from a longer one opens with the rest of a unit. `unwrap_mat_stream` drops what comes before the
first major sync, where a decoder has to start in any case, and leaves out a unit that the end cuts.

**M6. The code words are not in TH spec §21.3.** They are read off the bytes above. What the start code means, and
whether a receiver tests it, is not known.

**M7. FFmpeg does not read MAT.** Its `spdif` demuxer finds no stream in its own TrueHD output (`ffmpeg -f spdif -i
x.spdif -c copy -f truehd` ends "Output file does not contain any stream"), so the only oracle for reading is the
bytes FFmpeg writes: the unwrap of FFmpeg's bursts returns the raw stream's units, and the wrap of the same units
returns FFmpeg's bursts exactly. The script skips the "ours -> FFmpeg" leg and says why.

## An AC-3 core between the access units (C9)

**C9.** A TrueHD stream saved with its core, or a Blu-ray transport stream whose type 0x83 track carries one, has AC-3
syncframes between the access units. The reader hands the PES payloads back as they are (they add up to that stream);
`forge decode`, `probe`, `levels` and `loudness` set the AC-3 frames aside before reading access units
(`strip_ac3_core`, `apps/forge/cli/src/commands/truehd.cpp`): at each boundary a frame that begins `0x0B77` and has a valid
AC-3 header with bsid up to 10 and fits the data is taken as a core frame, an access unit that reads is kept, and the first
byte that is neither (after the first major sync) ends the walk, the rest being copied for the elementary reader to
resynchronise in. Before the first major sync, bytes that begin neither are dropped. A file that opens with core frames and
then an access unit is read the same way. The access units come out unchanged, and `note:` on stderr and
`ac3_core_frames` in the probe JSON say how many frames were set aside. `forge demux` writes the payloads as they are,
core included.

**Written.** `Writer::push_core` puts each AC-3 frame in a PES packet of its own ahead of the access unit that is playing when the
frame starts, and gives it that time plus one unit as its PTS, the offset the units have. A frame lasts 38.4 units, so there is one every
38 or 39, as on the owner's disc. Which extension marks a core was asked of FFmpeg: a 0x83 stream with a core was written with each of the
128 values, and FFmpeg separated the core from the TrueHD, both byte for byte, at 0x76 and at no other. FFmpeg gives the core
only when the TrueHD stream is selected too (`-map 0:a:0 -map 0:a:1`); with the core alone selected it drops the PID's packets.

What is tested: transport streams built by `tools/checks/truehd_standins.py` with AC-3 frames from FFmpeg's encoder, once
in PES packets of their own and once at the front of the packet that carries the access units after them, decode to the
fixture's samples (`tools/checks/verify_truehd_local_streams.py --self-test`; the old `forge decode` reads the same files
as AC-3 and stops with "no 0x0B77 sync word where a frame should begin"). What is not known is any real disc's layout:
that is open question 9.

## Common Encryption

The readers decrypt a track that ISO/IEC 23001-7 protects, with keys that the operator has. **The project does not hold
the text of that standard.** The schemes in `src/cenc/` are written from its public contents list, from the public
descriptions of W3C ("Stream Format and Initialization Data") and Apple, and from ISO/IEC 14496-12's sample groups and
auxiliary information. Where those leave a question open, files were made with `tools/generators/cenc_make_protected.py`
and given to three programs, whose source was not read: GPAC 2.2.1 (`MP4Box -decrypt`), FFmpeg 6.1.1 (`-decryption_key`)
and Shaka Packager 3.9.3. The entries give what each of them did, on 2026-12-25.

**E1. The block counter of `cenc` and `cens` is 64 bits, and wraps.** With an 8-byte IV, the counter is the other half of
the block, and nothing can carry. With a 16-byte IV whose low half is close to its end, the count wraps in FFmpeg and Shaka
Packager and the high half stays as it is. GPAC carries into the high half. The reader follows the first two.

**E2. A sample with no subsample map ignores the pattern.** A `tenc` that says 1:9 and a sample that has no map: FFmpeg and
GPAC read every whole block as encrypted, and Shaka Packager reads the pattern. The contents list of the standard has
"whole-block full sample encryption" and "pattern encryption" as separate clauses, which agrees with the first two, so the
reader does as they do. A file from Shaka Packager is not affected: for audio it writes no pattern (0:0).

**E3. Several protected ranges in one sample.** The four schemes go from one range to the next in different ways:

| Scheme | Reading | Agree | Do not |
|---|---|---|---|
| `cenc` | One key stream runs through the ranges, in the middle of a block if a range ends there | All three | |
| `cbc1` | One chain runs through the ranges. Each range is whole blocks, or its last part is clear | GPAC, Shaka Packager | FFmpeg |
| `cens` | Only the encrypted blocks count, through the whole sample. The pattern starts again in each range | FFmpeg, Shaka Packager | GPAC, for 1:0 and for 2:1 with ranges that are not whole patterns |
| `cbcs` | The chain starts from the IV in each range, and the pattern starts again | All three | FFmpeg, for 0:0 with a map |

A map with the pattern 0:0 in `cens` is read by Shaka Packager as this reader reads it, and by neither of the others.

**E4. The bytes after the last whole block are clear** in `cbc1`, `cens` and `cbcs`. All three agree.

**E5. The index of a sample group in a fragment.** An index in `sbgp` above 0x10000 is an entry of the `sgpd` in the same
fragment. A lower one is an entry of the movie's `sgpd`. If the movie has none, the reader takes the fragment's own, because
GPAC writes that.

**E6. Where the auxiliary information is.** The reader takes the IVs and the maps from `senc`, or from where `saio` and `saiz`
say. For a file without fragments, GPAC writes `senc` directly in `trak`, and `saiz` and `saio` in `stbl`; the reader looks
in both. The `uuid` box of PIFF is read as `senc`, but not with its flag 0x1, which replaces the parameters of the track.

**E7. Shaka Packager's rotation of raw keys.** For each period, it moves the key ID and the key one byte to the left, in a
circle, and names the new key ID in a `seig` group of the fragment (index 0x10001). The key ID in `tenc` is all zeros. A key
list for such a file needs an entry for each period.

**E8. What is refused as not supported:** a `csgp` box for `seig`, `sgpd` version 0 for `seig`, more than one key in a sample
(the multi-key form of `seig` and `senc` version 1 and later), and a scheme with a different name.

**E9. How a wrong key shows.** The encryption has no check of its own, so the reader looks at the first sample of each key: the
sync word of AC-3 and E-AC-3, the lengths of TrueHD's access units, and for IAMF whether the OBUs add up to a Temporal Unit. For
AC-4 it compares the version, the sampling frequency and the frame rate in the first four samples with the `dac4` box (7 bits in
each). A map that leaves those bytes clear hides a wrong key, and then only a decoder finds it.

What is not tested: a file from a commercial service, and a track that another program encrypted as `mlpa` or `ac-4`.

## Encryption in the other containers

**W1. WebM and Matroska.** `ContentEncryption` with AES (`ContentEncAlgo` 5) in counter mode is read as webmproject.org's "WebM
Encryption" gives it: a signal byte before each frame, an 8-byte IV, and the partitions of a frame that is only partly
encrypted. RFC 9559 defines the elements and gives no layout for the frame. No other `ContentEncAlgo` has a published one. If a track
is compressed and encrypted, the encoding with the highest `ContentEncodingOrder` is undone first (RFC 9559, `ContentEncodingOrder`).
Shaka Packager wrote the test file, with whole frames; the partitions are tested with files from the tests.

**S1. HLS SAMPLE-AES** follows Apple's "MPEG-2 Stream Encryption Format for HTTP Live Streaming". The first 16 bytes of each
syncframe are clear, and the rest is one AES-CBC chain, with a last part of a block clear. Two readings come from Shaka Packager's
output, not from the text:

- The chain starts again from the IV with each AC-3 syncframe, and with each E-AC-3 audio frame of six blocks. It goes on through
  the dependent substreams and through the other programmes of that audio frame.
- A wrong IV spoils the first frame of each chain only. The reader thus looks at the CRC of those frames, and stops after three
  that are wrong.

**D1. DVB-CISSA** version 1 (ETSI TS 103 127 V1.1.1 section 6.3) is AES-128-CBC with the IV "DVBTMCPTAESCISSA", on the payload of
each transport packet, or on that of each PES packet by the part of it in one transport packet. The 0 to 15 bytes at the end are
clear. The four vectors of Annex B are the only reference, for the cipher. The scrambled streams in the tests are the project's
own, because no available program writes one. More readings:

- `transport_scrambling_control` 1 is reserved, and is refused.
- If the PMT has a `scrambling_descriptor`, its mode must be 0x10. If it has none, the stream is taken to be DVB-CISSA, and a wrong
  guess shows as a wrong key.
- The reader looks for the start of a frame only in a PES packet that says it has one (`data_alignment_indicator`). A stream that
  is scrambled in the PES and never sets that bit does not show a wrong key.
