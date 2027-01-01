# Options & grammars

Give the options on this page after the positional arguments of a [command](commands.md), in any order. The parser accepts each option in any position.

Not all the commands use all the options. Each command also uses `quiet`, `verbose` and `--help`. This table shows which commands use the metadata options:

| Command | Options that it uses |
|---|---|
| `silence` | None |
| `record`, `live mode=channels` | `drc=`, `heavy`, `dialnorm=<n>`, `cmixlev=`, `surmixlev=`, `mixmeta`, `lfemix=`, `dmixmod=`, `fast-mdct=off`, `container=`, `fmp4-window=`, `layout=`, `codec=` and `watchdog=` |
| `live` only | `capture2=`, `objects=`, `map=` and `downmix=` |
| `live mode=atmos` | From the metadata group, only `dialnorm=<n>` and `fast-mdct=off`. The TS 103 420 structure of its stream is fixed. With `codec=ac4`, it uses `coding=` and `dialnorm=<1..31>`. |
| `atmos`, `atmos-path`, `atmos-encode` | `dialnorm=<n>`, `fast-mdct=off`, `joc-domain=`, `numblkscod=` and the object-signing options |
| `atmos-adm`, `atmos-iab` | `dialnorm=<n>`, `fast-mdct=off`, `joc-domain=` and `numblkscod=`. They do not use the object-signing options. |
| `atmos-encode`, `atmos-adm`, `atmos-iab` with `codec=ac4` | `coding=` and `dialnorm=<1..31>`. `atmos-encode` also uses `crc=`. |

`dialnorm=auto` measures the full programme before the encode starts. Thus these rules apply:

- `record` and `live` refuse it, because a live capture has no full programme to measure.
- `atmos` and `atmos-path` ignore it and give no warning.
- `atmos-encode` measures its input, but not when you give `src=` or `map=`. A set of objects from more than one source has no one fixed layout to measure.

For the options of AC-4, see [AC-4 options](#ac-4-options).

```text
metadata options (any order, after the positional arguments):
  drc=<profile>     §7.7.1 dynamic range control for each block:
                    film-standard | film-light | music-standard | music-light | speech
  heavy             §7.7.2 heavy compression: a peak limit in the mono downmix,
                    for each syncframe
  ceiling=<dBFS>    that limit (default -0.5)
  dialogue=<dBFS>   the dialogue level of heavy compression (default -20)
  drc2=<profile>    the DRC profile of Ch2, layout 1+1 only (§7.7.1). It does
                    not come from drc=. Set the two if you want the same
                    compression.
  heavy2            the heavy compression of Ch2, layout 1+1 only (§7.7.2.2)
  ceiling2=<dBFS>   that limit for Ch2 (default -0.5)
  dialogue2=<dBFS>  the dialogue level of heavy compression for Ch2 (default
                    -20)
  dialnorm=auto     measures the BS.1770 loudness and sets dialnorm from it
                    (§5.4.2.8)
  dialnorm=<1..31>  sets dialnorm (default 31)
  dialnorm2=auto|<1..31>
                    the dialnorm of Ch2, layout 1+1 only (§5.4.2.16, default
                    31)
  cmixlev=-3|-4.5|-6
                    the centre downmix level (Table 5.9)
  surmixlev=-3|-6|off
                    the surround downmix level (Table 5.10)
  mixmeta           E-AC-3 only: writes the mixmdate group (Table E1.2)
  lfemix=<0..31>|off
                    the LFE mix level of E-AC-3, 10-code dB (§E2.3.1.11)
  dmixmod=ltrt|loro|none
                    the stereo downmix that the stream prefers (Table D2.2)
  ltrtcmixlev=<dB>  Lt/Rt centre level, Table D2.3: +3|+1.5|0|-1.5|-3|-4.5|-6|off
  lorocmixlev=<dB>  Lo/Ro centre level, Table D2.5 (the same eight values)
  ltrtsurmixlev=<dB>
                    Lt/Rt surround level, Table D2.4: -1.5|-3|-4.5|-6|off (the
                    three louder codes are reserved)
  lorosurmixlev=<dB>
                    Lo/Ro surround level, Table D2.6 (the same five)

  annexd            AC-3 only: writes bsid 6, with xbsi1 and xbsi2 of Annex D
                    in the two 14-bit timecod fields (§D1)
  dsurexmod=none|off|ex|pliiz
                    Dolby Surround EX (Table D2.7)
  dheadphonmod=none|off|on
                    Dolby Headphone (Table D2.8)
  adconvtyp=standard|hdcd
                    the type of the A/D converter (Table D2.9)
  encinfo           AC-3 Annex D: sets the reserved bit of the encoder
                    (§D2.3.1.12)

  infomdat          E-AC-3 only: writes the infomdat group (Table E1.2)
  bsmod=<service>   the type of service, Table 5.7: cm | me | vi | hi |
                    dialogue | commentary | emergency | voiceover (or 0..7)
  dsurmod=none|off|on
                    Dolby Surround, 2/0 only (Table 5.11)
  mixlevel=<dB SPL> the peak mixing level, 80..111 (§5.4.2.14)
  roomtyp=none|large|small
                    the mixing room (Table 5.12)
  mixlevel2=, roomtyp2=
                    the same for Ch2, layout 1+1 only (§5.4.2.22/23)
  langcod, langcod2 write the reserved 0xFF language byte (§5.4.2.12), AC-3
                    only
  copyright         sets copyrightb (§5.4.2.24; the default is clear)
  origbs=on|off     an original bitstream, or a copy (§5.4.2.25; default on)
  sourcefscod       E-AC-3: the source has twice the sample rate of fscod
                    (§E2.3.1.63)
  timecode=HH:MM:SS[:FF[.N]]
                    AC-3 bsid 8 only (§5.4.2.26-28)

  pgmscl=<dB>|mute  the programme scale factor of E-AC-3, -50..+12 dB
                    (§E2.3.1.13)
  pgmscl2=<dB>|mute the same for Ch2, layout 1+1 only (§E2.3.1.15)
  extpgmscl=<dB>|mute
                    the same for the external programme (§E2.3.1.17)
  mixdef=none|premix|reserved|ext
                    the block of mixing parameters (Table E2.6)
  premixcmp=<sel>:<src>:<scale>
                    dynrng|compr : external|local : 0..7 (§E2.3.1.19-21)
  mixdata=<0..4095> the twelve reserved bits of mixdef=reserved (§E2.3.1.23)
  extmix=<L>,<C>,<R>,<Ls>,<Rs>,<LFE>[,<dmix>]
                    the scale codes of the external channels for mixdef=ext,
                    0..15 (Table E2.8). Use 'off' for a channel that is not in
                    the external programme.
  auxmix=<a1>,<a2>  the scales of the auxiliary channels for mixdef=ext, with
                    the same codes
  speechmix=<d>[,<d1>:<att1>[,<d2>:<att2>]]
                    the speech enhancement data for mixdef=ext (§E2.3.1.44-51)
  paninfo=<0..239>[:<0..63>]
                    the pan position of E-AC-3, in clockwise steps of 1.5
                    degrees from the centre, mono and 1+1 only (§E2.3.1.53-58)
  paninfo2=         the same for Ch2, layout 1+1 only
  blkmixcfg=<b0,..,b5>
                    the mixing configuration of each E-AC-3 block: six words
                    0..31, or '-' for a block without one (§E2.3.1.59-61)

  couple            uses channel coupling, for 'encode' and 'sine' ('sine' also
                    has a 'c' at the end of the layout). For E-AC-3, use the
                    cpl token of [tools].
  strict            decode: exit 2 if a frame or unit was lost after the first
                    one that decoded. The output still has all that decoded. A
                    lost unit is an AC-4 frame that waits for an I-frame, a
                    concealed unit, or a TrueHD unit that a lenient decode
                    dropped. Frames that wait before the first one are not a
                    loss. Without strict, such a decode exits 0 with a warning.
  verify            eac3-encode: decodes each access unit after its encode, and
                    compares the decoder with the encoder. It stops at the
                    first difference. The default is off, because this is about
                    twice the work.
  bap-census=<path> decode of AC-3 and E-AC-3: writes a JSON census. For each
                    coded stream, it has the number of (block, bin) pairs to
                    which the allocator gave zero bits.
                    tools/checks/compare_wav.py uses it for its comparison with
                    a mask. This is only for verification. AC-4 and all other
                    commands refuse it.
  keep-partial      encode, eac3-encode, atmos-encode, atmos-cbi: if the run
                    fails, keeps the frames that are already encoded. The file
                    is adjacent to the output, with the name
                    <name>.partial.<ext>. The default is off. The GUI has the
                    same preference.
  fast-mdct=off     uses the direct §8.2.3.2 forward MDCT, and not the fast
                    §7.9.4 path. The maximum relative error of the fast path is
                    about 3e-12, so a stream changes only if that changes a
                    quantisation. This applies to each encode, and to the JOC
                    objects of a decode with joc-domain=mdct. For eac3-encode,
                    nofastmdct in [tools] does the same. fast-mdct alone is the
                    default.
  mode=reference    uses the direct calculations of the specification for each
                    transform: the §8.2.3.2 forward MDCT, and the §7.9.4 step-3
                    inverse in 'decode'. The tests of the fast paths use these.
                    Select it if agreement with the specification is more
                    important than speed. mode=performance is the default. It
                    has an SNR of 215 to 285 dB against reference on programmes
                    of 180 s, and decodes 4.5 to 4.7 times as fast. The order
                    of the options is important: a later fast-mdct=off or
                    fast-imdct=off still changes one part.
  fast-imdct=off    decode: uses only the direct §7.9.4 step-3 inverse, the
                    decode part of mode=reference. fast-imdct alone is the
                    default.
  joc-domain=mdct   atmos* and decode: calculates the JOC matrix over 256 MDCT
                    bins, and not over the §7.1 complex QMF of 64 bands (the
                    default). It uses less time, but it is about 5 dB worse for
                    each object. A licensed decoder does not use this domain.
                    mode= does not change it, because the result is different,
                    and not only the speed.
  bed-only          decode: plays the 5.1 bed of an Atmos stream, and does not
                    make the JOC objects (§6). The bed is the same, bit for
                    bit. Use it to save MEMORY: the objects need about 233 KB.
                    This is an oba::joc::ReconstructionState (147,504 bytes in
                    one block) and a QMF pair. Some targets do not have this
                    memory (see docs/platforms/bare-metal/esp32-s3.md). It has
                    no effect on a stream without objects.
  numblkscod=<N>    atmos* encode: 0 to 3 (default 3), the short syncframes of
                    section E2.3.1.4 with 1, 2, 3 or 6 blocks (5.3, 10.7, 16 or
                    32 ms). The OAMD ramp and the JOC matrix use the same short
                    frame, so objects get more updates. The headers use more
                    bits, as with numblkscod:N in the tools of eac3-encode.
  search=<what>     selects the bit allocation parameters of §7.2.2 for each
                    frame, from the error that a decoder will have. distortion
                    makes that error as small as possible. perceptual first
                    applies a weight from a tonality and masking model. off
                    (the default) uses values from the bit rate. The search
                    makes the encode slower (see docs/library/quality.md). For
                    eac3-encode, it applies to CBR only. It tries the two
                    values of dbpbcod in Table E1.4, and fgaincod with its cost
                    in bits. With vbr= or perceptual, it does nothing there.
  fgaincod=<code>   the fast gain of §7.2.2.4 (Table 7.11) for the full encode:
                    auto (the default) or 0..7. A higher code uses more of the
                    fast masking curve. With auto, AC-3 follows a measured rate
                    curve, because it sends this value in each block. With
                    auto, E-AC-3 uses the 0x4 of Table E1.4 and writes nothing.
                    A different code in E-AC-3 costs 1 + 3*(nchans + cplinu)
                    bits in each of the six blocks. search= then does not
                    change the code.
  dither=off        sets dithflag (§7.3.4) to 0, and does not select it for
                    each channel and block. This applies to each encode. For
                    eac3-encode, nodither in [tools] does the same. Each
                    decoder makes its own dither values. Use this if you must
                    have the same bits from two decoders
                    (tools/checks/verify_gold_reference.sh does this).
  delta=off         does not use the delta bit allocation of §7.2.2.6: the
                    corrections from the real coefficients, and the second fit
                    that compares them. This applies to each encode. For
                    eac3-encode, nodelta in [tools] does the same. It is the
                    first step to make an encode faster, for a processor with
                    little time. The ESP32-S3 page has the measurements.
  sign-objects      atmos, atmos-path, atmos-encode, atmos-cbi: writes an EMDF
                    object signature with your key (needs signing-key=). For
                    truehd-atmos, and for metadata with a TrueHD stream, it
                    signs the evolution frames. The tag is that of iclforge,
                    and not that of Dolby. A truehd-atmos stream has the Atmos
                    flag (0x1000) with or without a tag. Thus a licensed
                    decoder checks its frames and writes "Consecutive Evo
                    frames fail security check" in its log. See
                    docs/concepts/object-signing.md.
  verify-objects    decode and monitor (also decode of TrueHD): checks the
                    object signature of each frame with signing-key=. If one is
                    not correct, the command stops. Without this option, signed
                    and unsigned streams decode the same, without a check.
  gate-objects      decode, monitor and spatial: the behaviour of a licensed
                    decoder. A frame with a correct signature plays its
                    objects. All other frames (unsigned, a different key,
                    changed) play the 5.1 bed, and the decode continues. You
                    cannot use it with verify-objects.
  signing-key=<path>
                    the key file for sign-objects, verify-objects and
                    gate-objects (or ICLFORGE_SIGNING_KEY_FILE,
                    ICLFORGE_SIGNING_KEY). For verify-objects and gate-objects,
                    repeat it for more keys. A frame passes with one of them.
                    sign-objects takes one key.

AC-4 content signature options (ac4-sign, ac4-verify, ac4-encode, atmos-encode, decode;
    any order, after the positional arguments):
  sign-content      ac4-encode, atmos-encode: signs the file after the encode.
                    It needs content-key= and content-chain=.
  verify-content    decode: stops (exit 2) if the signature, its chain or its
                    anchor is not correct. ac4-verify exits with 6. It also
                    refuses a signer nonce that is not 128 bytes, and a
                    signature without a publisher UUID. If you give
                    expect-publisher-uuid=, the UUID must be one of those (CS
                    spec v2.6 section 5.3).
  check-content     decode: shows the result of the checks and continues. The
                    certificates must be valid at the signed date, or as
                    verify-time= tells it.
  unanchored-ok     with verify-content: also accepts a correct signature whose
                    chain gets to no trust-anchor= or pin=. The report calls it
                    unanchored, and never valid.
  content-key=<path>
                    your private key, P-256, PEM or DER (or
                    ICLFORGE_CONTENT_KEY_FILE, ICLFORGE_CONTENT_KEY)
  content-chain=<path>
                    the certificates for that key, in one file. Repeat it for
                    more (or ICLFORGE_CONTENT_CHAIN_FILE).
  trust-anchor=<path>
                    a certificate that you trust as the top of the chain.
                    Repeat it for more.
  trust-key=<path>  a P-256 public key (PEM or DER) that you trust. A chain is
                    anchored if its signing certificate has this key. Repeat it
                    for more.
  pin=<hex>         the SHA-1 (40 hex) or SHA-256 (64 hex) fingerprint of a
                    certificate that you trust, at each position in the chain
  leaf-title=<text|any>
                    the title of the signing certificate (default Code/Content
                    Signer)
  signed-date=<YYYY-MM-DDTHH:MM:SS>
                    the date in a new signature, in UTC. The default is now,
                    the time of signing that CS spec v2.6 section 5.3 asks for.
                    A different date gives a warning.
  publisher-uuid=<UUID>
                    ac4-sign, sign-content: the UUID of your publisher account
                    (section 5.3). The signing certificate does not have it.
                    Without it, there is a warning, and verify-content refuses
                    the result.
  expect-publisher-uuid=<UUID>
                    ac4-verify, decode: a publisher account that you accept.
                    Repeat it for more. ac4-verify reports a different UUID as
                    a finding, and verify-content refuses it. Without this
                    option, the report only shows the UUID.
  publisher-name=<text>
                    your legal name or trade name
  product-id=<n>, product-name=<text>, wrapper-name=<text>
                    the product, and the PACE wrapper if you use one
                    (product-id is 0 by default)
  os-name=<text>, os-version=<text>, os-description=<text>
                    the operating system of the computer that signs, for a
                    later audit of the signature
  verify-time=now|signed|ignore|<YYYY-MM-DDTHH:MM:SS>
                    the time at which each certificate must be valid. now is
                    the default (signed for check-content). signed uses the
                    date that the signer wrote.
```

`drc=` and `heavy` have a different meaning when you decode:

- `drc=<scale>` applies the partial compression of §7.7.1. `0` ignores the compression, and `1` applies it as the encoder set it.
- `heavy` uses the `compr` word where the stream has one. It applies the gain of the word and no other gain. `drcmode=rf` adds the 11 dB of RF mode to each word.

When you encode, `ceiling=` and `dialogue=` are levels at the output of an RF-mode decode. That decode normalises `dialnorm` and adds the 11 dB. Thus the default, `dialogue=-20`, does not ask the word for more gain.

`drc=` and `heavy` apply to AC-3 and E-AC-3. `fast-imdct=off` and `mode=` select the calculation of the inverse transform, and they also apply to the two codecs. `monitor` and `spatial` use the same four options as `decode`, because the three commands use the same decoder configuration (`iclforge::ac3::DecoderConfig`).

AC-4 has no `drc=` or `heavy` in its decoder. It has `output-level=` and its own names for `drcmode=` (see [AC-4 options](#ac-4-options)). If you give `drc=` or `heavy` to `decode` with an AC-4 stream, `decode` names them in a warning and ignores them.

[Metadata](../../library/metadata.md) tells you what each of these fields is in the library: `dynrng`, `compr`, `dialnorm` and the downmix levels. Each option on this page sets one configuration field of that page.

## Bit stream information: `annexd`, `infomdat` and the service fields

The options in this group set data that a receiver reads *about* the programme. They do not change an output sample. From this data, a receiver finds:

- if a track is a complete main programme or an audio description
- if a stereo pair is a Dolby Surround matrix
- the acoustic level of the room in which the mix was made.

AC-3 and E-AC-3 carry this group in different ways. Thus there are two options that open the group:

| Option | Codec | Effect | These options also set it |
|---|---|---|---|
| `annexd` | AC-3 only | Writes `bsid` 6 | `dmixmod=`, the four Lt/Rt and Lo/Ro level options, and the three `xbsi2` options |
| `infomdat` | E-AC-3 only | Writes the `infomdat` element of Table E1.2 | `bsmod=`, `dsurmod=`, `dsurexmod=`, `dheadphonmod=`, `adconvtyp=`, `mixlevel=`, `roomtyp=`, `copyright`, `origbs=` and `sourcefscod` |

With `bsid` 6, the two 14-bit `timecod` fields of AC-3 have a different use. §D1 says that they were never used for their initial purpose. Annex D writes these fields in their place:

- `xbsi1`: `dmixmod`, and separate centre and surround levels for Lt/Rt and Lo/Ro.
- `xbsi2`: `dsurexmod`, `dheadphonmod` and `adconvtyp`.

For example, `forge encode in.wav out.ac3 384 51 dmixmod=ltrt` writes a stream with `bsid` 6. You do not have to give `annexd`. The program refuses `timecode=` together with `annexd`, because they use the same 28 bits. `dmixmod=` has an option value for each of the three defined codes of Table D2.2. The code `11` is reserved, and the library does not write it.

AC-3 does not need an option such as `infomdat`, because its bit stream information always contains those fields.

Some fields are only in the stream for some layouts:

| Field | Layouts |
|---|---|
| `dsurmod`, `dheadphonmod` | 2/0 |
| `dsurexmod` | 2/2 and 3/2 |
| `mixlevel2`, `roomtyp2`, `paninfo2`, `pgmscl2` | 1+1 |

You can set a field that the layout does not have. This is not an error, and the field is not written. Thus one set of options can describe a programme at any layout.

`langcod` has no value. It only tells the encoder to write the language byte, and §5.4.2.12 reserves that byte as `0xFF`. The standard removed its language table. The signalling layer gives the ISO 639-2 language code.

```bash
forge encode in.wav out.ac3 384 51 bsmod=vi mixlevel=105 roomtyp=large copyright dmixmod=ltrt ltrtcmixlev=-1.5 dsurexmod=ex adconvtyp=hdcd
```

This example writes an AC-3 associated service for persons with a visual impairment. The mix level is 105 dB SPL in a large X-curve room. The copyright bit is set. The preferred downmix is Lt/Rt, with the centre at −1.5 dB. The stream is marked as Surround EX and as the output of an HDCD converter. The stream has `bsid` 6, because only Annex D has a location for the downmix, the Surround EX and the converter fields.

## Programme mixing (E-AC-3): `pgmscl`, `mixdef`, `paninfo`, `blkmixcfg`

The five downmix levels of the `mixmeta` group tell a receiver how to fold *this* programme down. The options in this section tell a receiver how to mix it with a *second* programme. The second programme is an audio description or a commentary, and §E2.3.1.17 calls it the "external program".

Only an independent substream carries this group. A dependent substream is a part of a programme and has no second programme.

`mixdef=` selects one of the four options of Table E2.6. The selection controls which other options are written:

| Value | What is written |
|---|---|
| `none` | No mixing-parameter block |
| `premix` | `premixcmp=` only |
| `reserved` | The twelve bits of `mixdata=` |
| `ext` | A block with a length, which contains `extmix=`, `auxmix=` and `speechmix=` if you give them |

If you give one of these options, `mixmeta` is also set.

```bash
forge eac3-encode in.wav out.ec3 448 none 51 pgmscl=-6 extpgmscl=+3 \
    mixdef=ext premixcmp=dynrng:external:0 extmix=0,2,0,off,off,15 \
    blkmixcfg=3,-,7,-,-,31 bsmod=commentary mixlevel=98 roomtyp=small
```

In `extmix=`, `off` tells the receiver that the external programme does **not** have that channel. This is the cleared flag of §E2.3.1.31. It is different from the scale code `0`, which is −1 dB in Table E2.8.

`blkmixcfg=` has one word for each block. Use `-` for a block that has no word. The `blkmixcfginfoe` flag of that block is then clear.

`decode` shows the two groups. It prints each service, production, Surround and programme-mixing field of the stream below the `dynrng` and `compr` lines. If the stream has none of these fields, there are no added lines.

## The `tools:` token (`eac3-encode`)

This argument selects the Annex E coding tools. Put a `+` between the tools:

```text
tools:  Annex E coding tools, with '+' between them:
        none | auto | cpl | ecpl | spx | aht | tpn | noatten | nofastmdct | nodither | nodelta | numblkscod:N | all
        auto selects the tools from the bit rate for each channel, and ignores
        the tokens that set a tool to on or off. Use it for usual streams.
        cpl:N and spx:N set the band edge of the tool (for example
        cpl:4+spx:5).
        ecpl uses enhanced coupling, together with cpl (cpl+ecpl).
        aht:N sets the GAQ mode. aht:0 is AHT without GAQ.
        tpn is transient pre-noise processing.
        atten:N sets the depth of the SPX notch. noatten removes it.
        nofastmdct uses the direct forward MDCT, and not the fast §7.9.4 path.
        nodither sets dithflag to 0. nodelta does not use delta bit
        allocation. These three are not coding tools, so none and all do not
        change them. fastmdct (the old name of the default) has no effect.
        numblkscod:N (0-3, default 3) makes a syncframe of 1, 2, 3 or 6 blocks
        (5.3, 10.7, 16 or 32 ms). Each substream of the access unit has the
        same value. Below 3, there is no AHT (Table E1.3 has no ahte bit
        there). none and all do not change this value.
```

The tool set is the fourth positional argument. It is not an `=` option. These are some examples:

| Argument | Tools |
|---|---|
| `cpl+spx:5+aht:0` | Coupling with an automatic band edge, spectral extension from band 5, and AHT without GAQ |
| `cpl+ecpl+tpn` | Enhanced coupling with an automatic band edge, and transient pre-noise processing |
| `cpl+nodelta` | Coupling, without delta bit allocation |
| `cpl+numblkscod:1` | Coupling, with two blocks in each syncframe |

For example: `forge eac3-encode in.wav out.ec3 192 cpl+spx:5+aht:0`.

`ecpl` and `tpn` are independent tools. You can use them together, and also with `spx` and `aht`. `all` does not select `ecpl` or `tpn`: give their names if you want them. In this argument, use `nodelta`. For the other commands, the equivalent option is `delta=off`.

A short syncframe decreases the latency of the encode. With `numblkscod:1`, a syncframe has two blocks (10.7 ms), and the usual syncframe is 32 ms. Use it for live monitoring or for a network link where 32 ms is too long. There is a cost: the `bsi` and `audfrm` headers occur three times as frequently for the same audio. At a fixed bit rate, those bits come from the mantissas.

The `atmos*` encode commands have no `[tools]` argument, because the object encoder selects the coding tools of its bed. For the frame length, they have the option `numblkscod=N`. The object layer changes with the length of the frame:

- The `ramp_duration` of the OAMD update is one short frame. Table 24 has the values 1536 and 512, Table 25 has 256, and a frame of three blocks writes 768 as the 11-bit value.
- The JOC matrix interpolates across the QMF timeslots of the frame. There are four timeslots in each block, and not a fixed 24.

Thus the objects get an update more frequently. The headers have the same cost as above. The OAMD and JOC container is also in each syncframe, and thus uses a larger part of the bits.

## The `vbr` token (`eac3-encode` only)

```text
vbr (eac3-encode only):
        off | q:0..1[,min:kbps][,max:kbps] | avg:kbps[,win:frames][,min:kbps][,max:kbps] (E-AC-3 only)
        The quality is relative to the encoder, and is not a fixed target.
        Above about half the range, it needs many more bits. A high quality with
        no max frequently refuses real audio.
        In vbr mode, bitrate_kbps is not a target rate. It sets the default
        frequencies of coupling and spx.
        avg:kbps is the average rate (ABR) mode. The encoder changes the SNR
        offset to keep that average, with a bit reservoir. A quiet frame uses
        few bits, and a complex frame can use more. avg has no quality, so you
        cannot use q: and avg: together. win:frames sets the window (default
        32 frames, about one second at 48 kHz). min and max apply to each
        frame.
```

There are two rate controls. The start of the argument selects one of them.

**`q:` (VBR).** `forge eac3-encode in.wav out.ec3 192 none stereo q:0.4,max:320` encodes at quality 0.4. The rate does not go above 320 kbps. VBR has no target rate, but `bitrate_kbps` (192 in this example) continues to set the default band edges of coupling and spectral extension. For the measured cost of a quality value, and a comparison with CBR, see
[E-AC-3 rate control: what VBR and ABR are worth](../../concepts/ac3-eac3.md#e-ac-3-rate-control-what-vbr-and-abr-are-worth).

**`avg:` (average rate, ABR).** `forge eac3-encode in.wav out.ec3 192 none stereo avg:192` writes a stream with a long-term average of 192 kbps. The size of each frame changes with the content.

The encoder keeps one SNR offset across the frames. It increases the offset while the stream is below its target, and decreases it while the stream is above. A reservoir with a sliding window sets a hard limit. No window of `win:` frames can use more than its budget.

These rules apply to `avg:`:

- You cannot give a quality with it. The program refuses `q:0.5,avg:192`. A quality sets the SNR offset, and ABR must move that offset.
- You do not give a start value. The first frame of the stream sets the offset from its own budget search.
- `win:` sets the window in frames. The default is 32, which is 1.02 seconds at 48 kHz. A shorter window keeps the average more accurately. A longer window can move more bits from a quiet passage to a loud one.
- `min:` and `max:` set limits for each frame. The program refuses a `min:` above the average or a `max:` below it, because the encoder cannot then get the average.

For the usual constant bit rate (CBR), do not give this argument, or give `off`. CBR is the default. AC-3 (`encode`) has CBR only, because its `frmsizecod` field selects from a fixed table of frame sizes. `eac3-silence` and `eac3-sine` also have CBR only, because they have no `vbr` argument.

## The `layout` grammar

```text
layout: mono | stereo | 1+1 | 51 | 71 | 512 | 514 | 714
        AC-3 has only mono | stereo | 1+1 | 51.
        All other layouts need the dependent substreams of E-AC-3.
        71 has 8 speakers, from 10 coded channels
        714 has 12 speakers, from 14 coded channels
        For 'sine' and 'eac3-sine', each speaker has its own tone. Add 'c' to a
        'sine' layout (stereoc, 51c) for channel coupling.

        For 'encode' and 'eac3-encode', the layout is that of the OUTPUT. If the
        source has fewer channels, the others are silent. If it has more, the
        encoder folds them down (§7.8) with cmixlev and surmixlev.

        [layout] can also be a list of the locations in Table E2.5, with commas,
        for a layout that has no name here. For example: L,C,R,LFE,Vhl,Vhr or
        L,C,R,LFE,LFE2,Vhc. AC-3 accepts a list that needs no dependent
        substream, for example L,R,Cs or L,C,R,Cs (Table 5.8).
        Locations: L C R Ls Rs Lc Rc Lrs Rrs Cs Ts Lsd Rsd Lw Rw Vhl Vhr Vhc Lts
        Rts LFE2 LFE. Give the two halves of each pair: Lc/Rc, Lrs/Rrs, Lsd/Rsd,
        Lw/Rw, Vhl/Vhr, Lts/Rts.

        Without [layout], 'encode' and 'eac3-encode' use the layout of the
        source. If the WAV has a channel mask (WAVE_FORMAT_EXTENSIBLE), the mask
        gives the speakers: FL FR BC is 2/1, and FL FR FC BC is 3/1. 'decode'
        writes this mask for three channels or more. Without a mask, the number
        of channels gives the layout.
```

`71` and `714` code more channels than they render. In §E3.8.2, the channels of a dependent substream replace some channels of the bed. For the encoder side of this, see
[Wide layouts](../../library/encoding-eac3.md).

`1+1` is not a speaker layout. It is two independent programmes of one channel in one syncframe: the "1+1 dual mono" of §5.4.2. The program never selects it from the number of channels in the source, and thus you must give its name.

`encode` and `eac3-encode` can read the two channels in two ways (see [Commands](commands.md)):

- One WAV file with two channels: channel 0 is Ch1, and channel 1 is Ch2.
- Two mono WAV files: `in.wav` is Ch1, and the last positional argument, `in2.wav`, is Ch2.

`dialnorm2=`, `drc2=` and `heavy2` set the metadata of Ch2. They do not use the values of Ch1. If you want the same values for the two programmes, set each option. `decode` writes Ch1 and Ch2 in the same order. `levels` shows them as `Ch1` and `Ch2`, because they have no speaker positions.

## Source options (`encode`/`eac3-encode`/`atmos-encode`): `src=`, `map=` and `offset=`

```text
source options (encode, eac3-encode, atmos-encode, truehd-encode, live; any order, after
    the positional arguments):
  src=<path>        one more input file. Repeat it for more.
  map=<spec>        <source>.<channel>[-<channel2>]:<dest>[@<trim>][,...]
                    <dest> is a channel name, obj, objm, p1, p2 or none. A
                    range of channels is possible only with obj, objm and none.
                    @<trim> is a gain in dB for that channel, -24 to 24, for
                    example L@-3.5. If you use map=, it must have each channel
                    of the sources. 'none' is for a channel that goes nowhere,
                    and stops the warning. On atmos-encode and live mode=atmos,
                    obj makes an object from one channel. objm makes one mono
                    object from adjacent channels. The objects have the order
                    of map=.
  offset=<sourceIndex>:<seconds>
                    silence before the channels of that source (seconds >= 0).
                    The first source is 0, and src= adds the others. The
                    programme is as long as the longest source with its offset.
  lyrics=<path>     encode, eac3-encode, ac4-encode: a lyrics file (.lrc, .srt,
                    .ass or .kar). The command writes it adjacent to the stream
                    as <stream>.lrc in UTF-8, where Hearth finds it. If that
                    file is already there, it does not change.
  lyrics-encoding=<page>
                    the code page of a lyrics= file that is not UTF-8 or UTF-16
                    (windows-1252, windows-1251, shift-jis, gbk, big5, euc-kr,
                    ...). The output is UTF-8. Without this option, the command
                    refuses such a file, because it does not guess. It reads
                    UTF-8 and UTF-16 as they are.
```

### More than one source

`src=` reads one more WAV file. `in.wav` is source 0, and the `src=` files get the subsequent numbers in the sequence that you give. For example, `src=a.wav src=b.wav` makes `a.wav` source 1 and `b.wav` source 2. All the sources must have the sample rate of `in.wav`.

For `live mode=atmos`, the sources are the capture devices. Source `0` is `capture_device`, and source `1` is `capture2=` if you give it. There, `map=` connects their channels to object slots (see [`objects=` and `map=`](#objects-and-map-modeatmos)).

With one source, you do not need `map=`. The program puts the channels in position automatically, and the output is the same as when these options did not exist. With more than one source, `map=` is mandatory. You must give each channel of each source a destination, or `none`.

### The entries of `map=`

An entry has the form `<source>.<channel>:<dest>`. Put a comma between entries. The first `<channel>` is 0. These rules apply:

- You can give a range of channels (`<channel>-<channel2>`) only when `<dest>` is `obj`, `objm` or `none`. A location or a programme is for one channel only.
- `obj` with a range makes one object from each channel.
- `objm` folds the full range into ONE mono object. The channels have equal weights. The sum has a scale of `1/n`, so that the total of the channels does not clip.
- The program refuses two entries with the same location, and more than one entry for a dual-mono programme.

Two commands use the object destinations, `atmos-encode` and `live mode=atmos`. The `obj` rows are first, in the sequence of source and channel. The `objm` groups are after them. The GUI uses the same grammar, and thus you can do a GUI assignment again on the command line (see [GUI → Multi-source & assignment](../gui/source-assignment.md)). With `codec=ac4`, a location row becomes an object at that speaker, and an LFE row becomes the LFE object. See [AC-4 objects from a WAV](commands.md#ac-4-objects-from-a-wav).

```bash
forge atmos-encode stems.wav out.ec3 448 src=vo.wav \
    map=0.0:obj,0.1:obj@-3,0.2-3:objm,1.0:obj,1.1:none
```

`encode` and `eac3-encode` have no object layer. They discard the audio of a row with an object destination. They also discard a `p1` or `p2` row when the layout is not dual mono. For each of these rows, they print a warning with the source, the channel and the destination.

### Trim

You can add `@<trim>` at the end of a `<dest>`. The trim is a gain from −24 to 24 dB, and the program rounds it to 0.1 dB. Examples are `L@-3.5` and `obj@2`. For a bed position or a dual-mono programme, the trim is a part of the routing matrix. For `obj` and `objm`, it applies to the object. If you do not give a trim, there is no gain, the same as `@0`.

```bash
forge eac3-encode roundtrip-stereo.wav out.ec3 384 none 51 \
    src=roundtrip-51.wav \
    map=0.0:C,0.1:none,1.0:L,1.1:R@-3,1.2:none,1.3:LFE,1.4:Ls,1.5:Rs \
    offset=1:2.5
```

In this example, the left channel of `roundtrip-stereo.wav` (source 0, channel 0) is the centre, and its right channel is silent. `roundtrip-51.wav` (source 1) supplies the other channels. Its right channel (`1.1`) has a trim of −3 dB. Its centre channel (`1.2`) goes to `none`, because the first source supplies the centre.

You do not have to give the `[vbr]` and `[in2.wav]` arguments here, although they come before the options. The parser removes the options from the argument list first. An option is an argument that contains `=`, or one of the known words. The other arguments keep their positions.

### Offset

`offset=1:2.5` puts 2.5 seconds of silence before source 1. All the channels of that source move together. The numbers are the same as for `src=`: `0` is the primary file, and `1` to `N` are the `src=` files.

The programme becomes longer to include the source that ends last. Thus an offset does not cut the end of a source. You can also use `offset=` with one source, without `src=` or `map=`: `forge encode in.wav out.ac3 384 51 offset=0:2.5`.

### Loudness with more than one source

`dialnorm=auto` and `dialnorm2=auto` operate with `src=` and `map=`. The program first routes the full programme to measure it, and then routes it again to encode it. The measurement is the gated BS.1770-4 measurement, the same as for one file. It uses the audio after the routing and the trim. For `1+1`, it measures Ch1 and Ch2 separately. For the other layouts, there is one measurement of the routed bed.

### Assignments to the LFE channel

The GUI and the command line are different here:

- In the GUI, a full-bandwidth channel that you assign to `LFE` or `LFE2` goes through a 120 Hz low-pass filter. A subwoofer, and the +10 dB of headroom of the LFE channel, are for low bass only.
- `forge` does not filter. Its `map=` routing changes only the gain. Content that you send to `LFE` or `LFE2` (such as `1.3:LFE` above) keeps its full bandwidth.

When there is one source with no `src=` or `map=`, neither of them changes the LFE channel of that source.

The source table of the GUI (**Add input…** and one assignment field for each channel) uses this same grammar. See
[GUI → Multi-source & assignment](../gui/source-assignment.md).

## Record/live options (`record`, `live`): `container=`, `layout=`, `codec=`, `watchdog=`

```text
record/live options (record, live; any order, after the positional arguments):
  container=raw     the elementary stream alone (the default)
  container=mkv     Matroska, written while the take runs
  container=ts      an MPEG-2 Transport Stream, with the DVB profile of 'ts'
  container=spdif   an IEC 61937 WAV, with the bursts of 'spdif'
  container=fmp4    a DIRECTORY of fragmented MP4/CMAF segments, with live HLS
                    playlists and a dynamic DASH MPD. The output path is the
                    name of the folder.
  fmp4-window=<n>   container=fmp4 only: keeps only the last <n> segments in
                    the playlist and the MPD. 0, the default, keeps all of
                    them.
  layout=<name>     the encoded layout (default stereo). A layout that AC-3
                    cannot carry changes the stream to E-AC-3.
  codec=ac3|eac3|ac4
                    the codec. Without it, layout= selects the codec.
  watchdog=<sec>    stops the session if the device gives no audio for this
                    time (default 3, 0 sets it to off)
```

### `container=`

Each container is written **while the capture runs**. The two front ends use the same code for this, `RecordingSink` (`apps/shared/media/src/recording_sink.hpp`). This has two results:

- A take of any length uses the memory of one frame.
- If the program stops after an hour, you have a file with an hour of audio that you can play.

| Value | What it writes | Same bytes as |
|---|---|---|
| `raw` (default) | The `.ac3` or `.ec3` elementary stream. For AC-4, the `.ac4` sync frames with their CRC. | The frames in sequence |
| `mkv` (alias `matroska`) | Matroska, from `iclforge::containers::matroska::Writer`, with a Segment of unknown size | `mkv` with the same frames, but with a different Segment header |
| `ts` (alias `mpegts`) | MPEG-2 Transport Stream, DVB profile | `ts` with the same frames |
| `spdif` | IEC 61937 bursts in a PCM16 WAV carrier | `spdif` with the same frames |
| `fmp4` (alias `cmaf`) | A directory of fragmented MP4/CMAF segments with HLS and DASH manifests, from `Fmp4FolderWriter` (`apps/shared/media/src/fmp4_folder_writer.hpp`) | See below |

The program refuses all other values. Plain `mp4` is not one of the values, because the program cannot write it before the take ends. The `moov` and `stco` boxes need the offset of each frame, and the `dac3` or `dec3` box needs a scan of the bit stream. To make an MP4 file, use the [`mp4` command](commands.md#containers) with the completed file.

For `container=fmp4`, the output path is the name of a **folder**, because this container is a set of files:

- `init.mp4` is written at the first frame.
- A `segment*.m4s` file is written at the end of each fragment.
- `audio.m3u8`, `master.m3u8` and `manifest.mpd` are written again with each segment.

Thus a web server can supply the folder *while the session runs*. During the session, the playlist has no `#EXT-X-ENDLIST`, and the MPD is `type="dynamic"` with an `availabilityStartTime`. When the session stops, the last fragment is written, and the manifests change to their VOD and static forms.

`live` does not keep the take in memory for this container. `record` encodes a fixed length first, and then sends its frames through the same writer. The two commands write the same folder for the same take.

`fmp4-window=<n>` limits the manifests to the last *n* segments. `#EXT-X-MEDIA-SEQUENCE`, and `@startNumber` and `SegmentTimeline` in the MPD, move with the window. Only the manifests change: the program does not delete segments.

RFC 8216 §6.2.2 tells you to keep a minimum of three target durations in a live playlist. The program accepts an `<n>` below 3, but a player can have problems with it. The default is 0, which lists all the segments. Use the default if you will supply the full folder after the session.

```bash
forge record out.mkv 30 192 0 container=mkv
forge record out.ts  30 448 0 container=ts layout=51
forge live out.wav 0 30 448 -2 -2 atmos container=spdif
forge live out.mkv 0 30 448 -2 -2 atmos container=mkv
forge live out_dir 0 30 448 -2 -2 atmos container=fmp4 fmp4-window=20
```

### `layout=` and `codec=`

`layout=` uses [the `layout` grammar](#the-layout-grammar): a name, or a list of locations from Table E2.5 with commas between them. The default is `stereo`.

The program puts the captured channels into the layout **by direction**, not by number. For example, a microphone with two channels and `layout=51` fills L and R, and the other channels are silent. If the source has more channels than the layout, the program folds it down as §7.8 specifies, with `cmixlev=` and `surmixlev=`. `encode` does the same with a file.

The layout selects the codec. A layout that is wider than AC-3 can carry needs dependent substreams, and thus the stream becomes E-AC-3. You can also set the codec:

- `codec=eac3` uses E-AC-3 for all layouts. Use it to test a receiver with Dolby Digital Plus.
- `codec=ac3` uses AC-3. If AC-3 cannot carry the layout, the program refuses it and gives the name of the layout.
- `codec=ac4` uses AC-4 (ETSI TS 103 190), with the same encoder as `ac4-encode`.
- `codec=truehd` uses TrueHD, without a layout. See [TrueHD in a live session](#truehd-in-a-live-session).

These are the properties of a session with `codec=ac4`:

| Property | Value |
|---|---|
| Layouts | Mono, stereo, 5.0 (`layout=L,C,R,Ls,Rs`) or 5.1. For other layouts, the program refuses the session and gives the reason before it opens the device. |
| Sample rates | 48 or 44.1 kHz |
| `dialnorm=` | The dialnorm of AC-4 |
| `drc=` | The profile, as `drc_eac3_profile` |
| I-frames | One in each 24 frames |
| Codec mode | The mode for the bit rate |
| `container=raw` | The sync frames with their CRC |
| `container=ts` | The DVB signalling of `ts` |
| `container=spdif` | The IEC 61937-14 bursts of `spdif`, with the smallest burst type that is large enough for the largest frame of the rate |
| `container=fmp4` | A CMAF track with fragments at I-frames, the `ca4m` and `ca4s` brands and the manifest values of Annex G |
| `container=mkv` | Refused, because Matroska has no codec ID for AC-4 |
| Monitor (`live`) | Decodes the AC-4 that it encodes |
| Passthrough (`live`) | The parallel 5.1 AC-3 stream (`downmix=`), because we did not find a receiver that accepts AC-4 over IEC 61937 |

`layout=` is for a **channel** session. `live mode=atmos` encodes objects, and refuses `layout=` and `codec=ac3`:

- Without `codec=`, or with `codec=eac3`, the stream has the structure of TS 103 420: a 5.1 E-AC-3 bed and an object layer.
- With `codec=ac4`, the stream has [AC-4 objects](#ac-4-objects-in-a-live-session), and no bed.

### AC-4 objects in a live session

`live mode=atmos codec=ac4` writes each object slot as an AC-4 object. These are the differences from the table above:

| Property | Value |
|---|---|
| Objects | The slots of [`objects=` and `map=`](#objects-and-map-modeatmos), 1 to 15. There is no bed and no LFE object. |
| `coding=` | `ajoc` (the default) or `direct`, as for `atmos-encode` |
| Positions | One for each object in each AC-4 frame (2048 samples), with a ramp from the last one. With `positions=`, the program uses the last position that came before the frame. It moves a position or a gain that AC-4 cannot code to the nearest one that it can. |
| Monitor | Decodes the AC-4 and plays the objects in 5.1 |
| Passthrough | A second encode of the same objects as E-AC-3 at 640 kbps. A receiver that accepts only AC-3 gets the 5.1 bed of that stream (`downmix=`). |

### TrueHD in a live session

`live codec=truehd` writes a lossless stream while the capture runs. It is only for `mode=channels`:

| Property | Value |
|---|---|
| Channels | The channels of the device, one to eight. The program does not route or fold them. Eight channels are L R C LFE, the back pair and the side pair. |
| Sample rates | 48 or 44.1 kHz. `record codec=truehd` also accepts the higher rates. |
| Containers | A raw `.thd`, `container=mkv`, `container=ts` (the transport stream of Blu-ray) and `container=spdif` (MAT bursts in a WAV file with eight channels). `container=fmp4` is refused, because CMAF, HLS and DASH have no definition for TrueHD. |
| Other options | `capture2=`, `watchdog=` and `downmix=`. The program refuses `layout=` and the metadata options. |
| Monitor | Decodes the TrueHD that it encodes. The encoder supplies 107 ms of audio at a time (at 48 kHz), and thus the monitor has that additional delay. |
| Passthrough | The TrueHD stream in MAT bursts, if the output accepts them. If not, a parallel AC-3 stream at `[bitrate_kbps]`, in mono, stereo or 5.1. `downmix=off` refuses the AC-3 stream. There is no recorded run with a receiver. |

The meters show the parallel AC-3 mix, and not the TrueHD channels.

```bash
forge record out.ec3 30 448 0 layout=51
forge record out.ec3 30 384 0 layout=stereo codec=eac3
forge live out.ec3 0 30 448 -1 -1 channels layout=714
forge record out.ac4 30 192 0 layout=51 codec=ac4 drc=film-light
forge live out.ac4 0 30 384 -1 -2 atmos codec=ac4 coding=direct
forge live out.mkv 0 30 448 -1 -2 channels codec=truehd container=mkv
```

### `watchdog=`

If you disconnect or disable a capture device during a session, the device supplies reads of zero bytes. The program cannot see the difference between this and a device that is late.

`watchdog=<seconds>` sets how long this can continue before the session stops with an error. The default is 3, the same as the
[device-drop detection](../gui/live-session.md#device-drop-detection) of the GUI. `watchdog=0` sets it to off. Use 0 for a device that is usually silent for a longer time.

When the watchdog stops the session, the captured audio stays on the disk. The command exits with `5` (runtime) and gives the name of the device. The device of `live capture2=` has its own watchdog with the same time.

## Live options (`live`): `capture2=`, `objects=`, `downmix=`

```text
live options (live; any order, after the positional arguments):
  capture2=<index>  a second capture device, which follows the timing of the
                    first (see 'devices')
  objects=<N>       the number of object slots for mode=atmos (1..15)
  positions=osc:<port> | midi:<device> | gamepad:<device>
                    mode=atmos only: an external source moves the objects (see
                    'help live' for the messages)
  downmix=off       refuses a receiver that accepts only AC-3, and does not
                    send it a parallel 5.1 AC-3 stream
```

### `capture2=`

`capture2=<index>` adds a second capture device to the session. Use the number that `devices` shows, the same as for `capture_device`.

`capture_device` is the clock master. It controls the frame timing and the length of the session. The second device can have a different sample rate, but it must be an AC-3 rate (32, 44.1 or 48 kHz). A resampler changes the audio of the second device to the rate and the clock of the master. It corrects the difference between the nominal rates, and also the drift between the two clocks.

The channels of the second device come after the channels of the master. Thus an `atmos` session with two devices has more channels for its object slots. At the end of the session, the program prints the measured drift in parts per million, with its sign.

```bash
forge live out.ec3 0 30 448 -2 -2 atmos capture2=1
```

This example captures 30 seconds from device 0 (the clock master) and device 1. It writes E-AC-3 with Atmos objects to `out.ec3`. It has no monitor and no passthrough.

### `objects=` and `map=` (`mode=atmos`)

The number of object slots is set **one time, at the start of the session**. It cannot change, because a decoder reads the number of objects from the OAMD of the first access unit only. The object room of the GUI has the same rule. Its chips use a fixed number of slots, and a new assignment of a chip does not make a new slot.

Without these options, `live mode=atmos` makes one slot for each captured channel, with a maximum of 15. The LFE of the bed is object 16, and TS 103 420 §8.3.2.2 has a limit of 16. `objects=<N>` sets the number of slots. If there are more slots than channels, the remaining slots are silent.

`map=` connects the capture channels to the slots. It uses the [grammar for files](#source-options-encodeeac3-encodeatmos-encode-src-map-and-offset), but the sources are the capture devices. Source `0` is `capture_device`, and source `1` is `capture2=` if you give it. These are the destinations:

- `obj` makes the channel an object.
- `objm` folds a range of channels into one mono object.
- `none` does not use the channel.

The `obj` rows are first in the sequence of objects, and the `objm` groups are after them. A `@<trim>` applies to the audio of that channel.

```bash
# Four objects: capture channels 0 and 1 on their own, 2-3 folded to one, and
# capture2's first channel as the fourth. Two more slots are allocated and left
# silent, so the stream declares six objects throughout.
forge live out.ec3 0 60 448 -2 -2 atmos capture2=1 objects=6 \
    map=0.0:obj,0.1:obj@-3,0.2-3:objm,0.4:none,0.5:none,1.0:obj,1.1:none
```

The program refuses `map=` with `mode=channels`, because that session has no object slots. It also refuses an `objects=` value that is smaller than the number of objects in `map=`.

### `downmix=`

A session can need E-AC-3 when the `passthrough_device` accepts only AC-3. This occurs with an object session, or with a layout that is wider than AC-3 can carry. `live` then makes a **parallel 5.1 AC-3 stream** from the bed and sends it to the receiver. The file and the monitor continue to get the full stream. The bed is already a downmix of the full programme, and thus there is no second fold. The GUI has the same function, the
[parallel downmix leg](../gui/live-session.md#parallel-downmix-receiver-leg).

With `downmix=off`, there is no parallel stream. The program gives a warning that the device does not accept E-AC-3 over IEC 61937, and writes the file only. If a receiver accepts neither format, the program refuses the passthrough with or without this option.

```bash
forge live out.ec3 0 30 448 -2 1 channels layout=714      # capped 5.1 AC-3 to receiver 1
forge live out.ec3 0 30 448 -2 1 channels layout=714 downmix=off
```

## Play options (`play`): `follow=`

```text
play options (play; after the positional arguments):
  follow=off        refuses a device that does not accept the source format.
                    Without it, 'play' transcodes to AC-3 or plays decoded PCM.
```

### `follow=`

When you give a `device_index` to `play`, it finds out which formats that device accepts. Where the backend can read them, it uses the Short Audio Descriptors in the EDID or ELD of the device. At this time, only ALSA supplies them (see [Linux](../../platforms/linux.md)). For the other backends, it uses the same live probe as `outputs`.

If the device does not accept the format of the source, `play` changes the format automatically:

- For E-AC-3 on a device that accepts only AC-3, it transcodes the stream to AC-3 and plays that. It uses a temporary file and the same code as `forge transcode`, and thus keeps the dialnorm, `compr` and the mix metadata. An optical link can carry AC-3 but not PCM with more than two channels. Thus this is the only way to send 5.1 through it.
- For a device that accepts neither format, it decodes the stream to PCM. It uses the code of `monitor`, which folds the programme to the number of channels of the device, as §7.8 specifies.

`follow=off` stops these two changes, and `play` refuses the stream. Use it for a script that must get an error, and not a new encode. If you do not give a `device_index`, `play` does not examine the default device, and `follow=` has no effect.

AC-4 is different. We did not find a receiver that accepts it over IEC 61937. Thus `play` always decodes an AC-4 stream to PCM on an ordinary output. With `follow=off`, which permits only passthrough, `play` refuses AC-4 (exit `4`).

```bash
forge play programme.ec3 2                # follows the sink (the default)
forge play programme.ec3 2 follow=off     # the old plain refusal instead
```

## Common options (every command): `quiet`, `verbose`, `decryption-keys=`

```text
common options (every command; any order, after the positional arguments):
  quiet             prints no status. Errors go to stderr. If the output is
                    '-', the payload goes to stdout. There is nothing else.
  verbose           always shows the progress line on stderr, and names each
                    source and each routing decision. Without quiet and
                    verbose, only a run of more than a few seconds shows that
                    line.
  decryption-keys=<file>
                    your keys for a protected input: Matroska/WebM, MP4 or
                    MPEG-TS. Each line of the file is one of these, in hex:
                      <key ID>:<key>         Common Encryption, WebM
                      sample-aes:<key>:<IV>  HLS SAMPLE-AES in MPEG-TS
                      cissa:<key>            DVB-CISSA in MPEG-TS. For two
                                             keys: cissa-even:, cissa-odd:
                    Without it: ICLFORGE_DECRYPTION_KEYS_FILE, or the list in
                    ICLFORGE_DECRYPTION_KEYS. The output is not protected.
  decryption-key=<key ID>:<key>
                    one such line. Repeat it for more keys. Other users of the
                    computer can see a command line, so a file is safer.
  --profile[=PORT]  lets a Tracy 0.15.1 profiler on this computer connect, to
                    record where the time goes. Without it nothing listens.
                    ICLFORGE_PROFILE=1 does the same. --profile-wait=SEC waits
                    for the profiler first, --profile-remote lets another
                    computer connect, and --no-profile never starts it.
  --help, -h        the help of this command. 'forge help <command>' is the
                    same.
Exit codes: 0 success, 1 usage, 2 input, 3 output, 4 unavailable here,
            5 runtime, 6 QC gate failed, 7 internal. 'forge help exit-codes' explains each.
```

`quiet` stops the *status* output: the meters, the routing summary, the `dialnorm=auto` measurement line and the "wrote N frames" summary. Errors continue to go to stderr. For a `-` output, the audio data continues to go to stdout.

`quiet` does **not** stop the output of a command that makes a report. `levels`, `loudness`, `qc`, `devices` and `outputs` always print their result.

`verbose` shows the progress line for all runs. Without it, the program shows the line only for a run of 500 frames or access units or more. That is 16 seconds of audio at 48 kHz. The progress line always goes to stderr. On stdout, it would put incorrect data in a stream that you send to a different program.

```bash
forge encode in.wav out.ac3 448 51 quiet && echo "encoded"
forge decode long.ec3 - verbose > out.wav
```

`decryption-keys=` has no effect on an input that is not protected. An incorrect list stops the run before it opens the input: the exit code is `2` for a file, and `1` for `decryption-key=`. An incorrect list in the environment gives only a warning. For the details, see [Protected files](../../concepts/protected-files.md).

## Exit codes

Each command returns one of eight codes. From the code, a script can find *why* a command failed. `forge help exit-codes` prints the same table.

| Code | Meaning |
|---|---|
| `0` | Success. |
| `1` | Usage. An argument is incorrect or missing, a command or option is unknown, or the encoder cannot make the configuration. Examples are an illegal bit rate for a layout, and more objects than a stream can carry. The same command line will always fail. |
| `2` | Input. The file is missing, or the program cannot read it, or it is not a valid AC-3, E-AC-3, AC-4, WAV or ADM file. This is also the code for a stream that stops decoding before its end. With `decode ... strict`, it is also the code for a stream that lost frames or units after the first good one. The audio that decodes is written first. |
| `3` | Output. The program could not make, write or complete the output file. |
| `4` | Not available here. This build or this computer cannot do the command. Examples are no audio backend, no capture or render device, a device that refuses the format, or a library that is not in the build. The same command line can operate on a different computer. |
| `5` | Runtime. The run started and then failed for a different reason. Examples are a capture device that stopped (the watchdog of `record` and `live`), or an output device that stopped during `play`, `monitor`, `identify` or `live`. Other examples are a loudness measurement with nothing above the gate, and a signature that could not be completed. |
| `6` | A QC gate failed. The stream is out of limits. If `qc` could not read the file, the code is `2`. |
| `7` | Internal. An exception came out of a command. This must not occur. |

`qc` exits with `0` only when the file decodes with no errors **and** all the gates that you select pass.

In two conditions, an input problem gives `1` and not `2`:

- All the failures of `probe`.
- `decode` of an AC-3 or E-AC-3 stream when the program cannot find the frames of its independent substreams (`stream framing failed`, `no programmes in stream`).

If a script looks for `2` to find an incorrect input, it must also look for `1` with these commands.

```bash
forge qc out.ec3 preset=ebu-r128-s2
case $? in
  0) echo "in spec" ;;
  6) echo "out of spec" ;;
  *) echo "qc could not run" ;;
esac
```

## Programme options (`eac3-encode`)

```text
programme options (eac3-encode; any order, after the positional arguments; N = 2..8):
  programmeN=<path>  adds a programme to the same stream, as its own independent
                    substream (I(N-1) of §E2.3.1.2)
  programmeN-layout=<name>
                    its layout. The default is that of its own source.
  programmeN-bitrate=<kbps>
                    its own bit rate, which adds to that of the first
                    programme. The default is half.
  programmeN-<field>=...
                    its own metadata, with the same keys as the first programme:
                    bsmod=, dsurmod=, dmixmod=, cmixlev=, surmixlev=, lfemix=,
                    pgmscl=, extpgmscl=, mixdef=, premixcmp=, mixdata=, extmix=,
                    auxmix=, speechmix=, paninfo=, blkmixcfg=,
                    dialnorm=<1..31>|auto, drc=, ceiling=, dialogue=, heavy,
                    infomdat, copyright, sourcefscod and more
```

A/52 Annex E permits eight *independent* substreams (I0 to I7) in one elementary stream. They are different from the dependent substreams of a wide layout:

- A dependent substream adds channels to one programme.
- An independent substream is a full programme with its own layout, bit rate, level and service label.

Broadcast DD+ uses independent substreams for the services of §5.4.2.2, such as a second language, an audio description or a commentary. One stream carries the main mix and the alternatives, and a receiver plays one of them.

```bash
forge eac3-encode film51.wav out.ec3 448 none 51 off \
    programme2=commentary.wav programme2-layout=mono programme2-bitrate=96 \
    programme2-bsmod=commentary programme2-dialnorm=20 \
    programme3=description.wav programme3-layout=mono programme3-bitrate=96 \
    programme3-bsmod=vi programme3-dialnorm=auto
```

This example writes three programmes:

| Substream | Content | Bit rate | `bsmod` |
|---|---|---|---|
| I0 | The main mix, 5.1 | 448 kbit/s | The default |
| I1 | A mono commentary | 96 kbit/s | Commentary |
| I2 | A mono audio description, with a dialnorm from its own audio | 96 kbit/s | Visually impaired |

The bit rates **add**, because the substreams share a frame period and not a frame. Thus this file has a rate of 640 kbit/s.

Each `programmeN-` option applies to its own programme only. A programme does not get a value from the primary programme or from a different `programmeN-`. If you do not give a field, the programme gets the usual default of that field. For example, `dialnorm=` is 31 and `bsmod=` is complete main.

Use the `programmeN=` numbers in sequence: `programme2=` first, then `programme3=`. §E2.3.1.2 gives the substream numbers in sequence and does not permit a gap. The program refuses `programme4=` without `programme2=` and `programme3=`.

The program also refuses these options:

- `programmeN-layout=1+1`. A 1+1 programme already has two programmes in one substream, with `dialnorm` and `dialnorm2`. Use 1+1 for the primary programme, or give the added programme a different layout.
- The options for the second channel of 1+1: `dialnorm2=`, `drc2=`, `heavy2`, `ceiling2=`, `dialogue2=`, `mixlevel2=`, `roomtyp2=`, `pgmscl2=` and `paninfo2=`. An added programme cannot be 1+1, and thus has no second channel.
- The AC-3 fields: `annexd`, `encinfo`, `langcod`, `langcod2` and `timecode=`. An added programme is always an E-AC-3 substream, which does not have these fields.
- `programmeN=` together with `src=` or `map=`. The source router supplies channels to one programme only.

**FFmpeg refuses a stream with more than one programme.** It refuses the full stream, not only the second programme. See
[Validation](../../verification.md#where-the-oracles-dont-reach).

## Programme options (`decode`, `qc`, `levels`): `programme=`

```text
programme options (decode, qc, levels, monitor, spatial, play, transcode, spdif, mkv, mp4, fmp4,
ts; any order, after the positional arguments):
  programme=<0..7>  the programme of a stream with more than one, by the substreamid
                    of its independent substream (§E2.3.1.2). The default is the
                    first one. For mp4, fmp4 and ts, the default is all of them.
```

`programme=` selects one programme of a stream that was made with `programme2=` above. The commands that play, change or wrap a stream (`monitor`, `spatial`, `play`, `transcode`, `spdif`) have the same option.

Each command operates on one programme and does not mix programmes, because programmes are alternatives. If you do not give the option, the command uses the first programme of the stream. When there is more than one, the command tells you which programme it selected and which others there are, for example `programme 0 of 2 (0, 1)`. If the stream does not have the programme that you give, the command shows an error with a list of the programmes.

`decode` and `monitor` can also mix an **associated service** (§E3.10) into a programme. An associated service is a description, a commentary or a voice-over. The stream carries it with the main programme, and gives its gains and its pan.

```text
  associated=<0..7>|<service>
                    mixes this programme into the one that decodes or plays. Give a
                    substream id, or a service name (visually-impaired,
                    audio-description, hearing-impaired, commentary,
                    emergency-information, spoken-subtitles) for its bsmod.
  associated-gain=<dB>
                    your level for it, 0 dB or less, in addition to that of the
                    stream
```

```bash
forge decode broadcast.ec3 mixed.wav associated=visually-impaired
forge decode broadcast.ec3 mixed.wav programme=0 associated=1 associated-gain=-3
forge monitor broadcast.ec3 associated=audio-description
forge monitor broadcast.ec3 programme=0 associated=1 associated-gain=-6
```

`programme=` selects the main programme. The status output shows which programmes are in the mix and the range of each gain. The mixer applies these values:

| Audio | Gains |
|---|---|
| The associated programme | Its own `pgmscl`. For a mono service, also its `paninfo`, from Tables E3.15 to E3.17. |
| The main programme | Its own `pgmscl`, and the `extpgmscl` and channel scales of the associated programme. If `channels=2` or `1` folds the main programme, `dmixscl` replaces the channel scales. |

For the rules, and for the fields that have no processing in Annex E, see
[Mixing an associated service](../../library/decoding.md#mixing-an-associated-service-iclforgeac3associatedservicemixer).
The command refuses a stream that does not have the service. It also refuses a stream with a main programme in 1+1 dual mono.

These rules apply to `associated=` with the commands that play:

- `monitor` mixes while it plays, with a second decoder. If the stream cannot supply the service, `monitor` refuses it before it opens the output. The message and the exit code are the same as for `decode`.
- If the device has fewer channels than the programme, `monitor` first folds the main programme. It then uses `dmixscl`, the same as `decode channels=2`. It does not fold the service, and thus the pan of a mono description applies.
- `play` does not mix, because it sends one coded programme to a receiver and does not decode it. It tells you that it ignores `associated=`. If the device accepts only PCM, `play` uses `monitor`, which mixes.
- `spatial` puts the objects of one programme in position. It ignores `associated=` in the same way as `play`.

```bash
forge decode out.ec3 main.wav                # programme 0
forge decode out.ec3 commentary.wav programme=1
forge levels out.ec3 programme=1
forge qc out.ec3 programme=1 preset=atsc-a85
forge monitor out.ec3 -1 programme=1         # hear the commentary
forge transcode out.ec3 commentary.ac3 192 programme=1
```

`monitor` and `spatial` show which programme they play before they open a device. If the stream does not have the programme that you give, they refuse it (exit `1`), also on a computer with no output.

`play` sends one programme to the receiver. A receiver plays independent substream 0 and ignores the others. Thus `play` removes the selected programme from the stream and gives it the number 0. If `play` changes the format, `monitor` makes the PCM and `transcode` makes the AC-3, and the two use `programme=` in the same way.

`spdif` writes the same data that `play` sends: the bursts of one programme, with the number 0. Thus `unspdif` gets back that programme only. `spdif` shows the number of the programme that it wraps. If the stream does not have the programme, `spdif` refuses it (exit `1`) and writes no file. It does not decode, and thus it tells you that it ignores `associated=`.

```bash
forge spdif out.ec3 main.wav                 # programme 0, as play sends it
forge spdif out.ec3 commentary.wav programme=1
```

`mkv`, `mp4`, `fmp4` and `ts` write only the programme that you select. They change its number to 0 and calculate its CRC again, because a player uses substream 0 only. The audio and the other fields do not change. Without `programme=`:

- `mp4`, `fmp4` and `ts` carry all the programmes. TS 102 366 F.2 and A/52 Annex G §3.3 define a sample or a PES payload in this way.
- `mkv` keeps the first programme and gives a warning.

AC-3 has no substreams, and thus the commands ignore `programme=` for it. AC-4 has presentations and not programmes (see the next section). With an AC-4 stream, `decode` names `programme=` in a warning and ignores it. `monitor`, `play` and `spdif` ignore it and give no warning.

## AC-4 options

This section lists each AC-4 option, the commands that read it, and its values. For more data, see these parts of the Commands page:

- [`ac4-encode`](commands.md#ac4-encode)
- [Presentations](commands.md#ac-4-presentations-presentation-language-associated)
- [Immersive layouts](commands.md#ac-4-immersive-speakers-and-decoding)
- [Objects](commands.md#ac-4-objects)
- [Output level and DRC](commands.md#the-output-stage-channels-downmix-drcmode)

### Options to read AC-4

Seven commands select a presentation in the same way: `decode`, `monitor`, `play`, `qc`, `levels`, `loudness` and `transcode`. The other options are for the commands that play or write the decoded audio.

| Option | Commands | Values |
|---|---|---|
| `presentation=<n>` | All seven | The presentation at position `n` of the table of contents, 0 to 1023 |
| `presentation-id=<id>` | All seven | The presentation with that `presentation_id`, 0 to 1023 |
| `language=<tag>` | All seven | A BCP 47 tag. It selects the nearest presentation, and has priority over `associated=`. |
| `associated=<service>` | All seven | `visually-impaired`, `audio-description`, `audio-description-subtitles`, `spoken-subtitles`, `emergency-information`, `hearing-impaired` or `commentary` |
| `dialogue-gain=<dB>` | All seven | The level of the dialogue against the music and effects. The limit is 12 dB, or the maximum of the stream if that is smaller. |
| `associated-gain=<dB>` | All seven | The gain of the associated audio, 0 dB or less |
| `md-compat=<0..7>` | All seven | The `md_compat` level of the decoder. The default is 7. |
| `conceal=repeat\|mute\|off` | `decode`, `monitor` | What replaces a frame that does not decode. The default is `off`. |
| `output-level=<dBFS>` | `decode`, `monitor`, `play` | The target level for the dialnorm of the stream, −60 to 0. Without it, the coded level does not change. |
| `drcmode=<mode>` | `decode`, `monitor`, `play` | `default`, `home-theatre`, `flat-panel-tv`, `portable-speakers`, `portable-headphones` or `off`. All of them, except `off`, need `output-level=`. |
| `dialogue-enhancement=<dB>` | `decode`, `monitor`, `play` | 0 to 12 dB, and not more than the limit in the stream |
| `headphones` | `decode`, `monitor`, `play` | The output is for headphones |
| `decoding=full\|core` | `decode`, `monitor`, `play` | The full immersive element, or its 5.X.2 core |
| `speakers=<layout>` | `decode`, `monitor`, `play` | `5.1`, `5.1.2`, `5.1.4`, `7.1`, `7.1.2` or `7.1.4` |
| `channels=2\|1\|5.1\|as-coded`, `downmix=loro\|ltrt\|mono\|auto`, `mix-lfe`, `mix-lfe=on\|off` | `decode`, `monitor`, `play` | The fold of clause 6.2.17. `channels=5.1` folds the last pair of a 7.X stream. `transcode` also has `channels=5.1`. |
| `syntax-trace=<file>` | `decode` | Writes each syntax element that the decoder reads, one on each line |

`decode` can also write the AC-4 objects, with `objects_dir` and `adm_out`.

Some options are for one codec family only:

| Options | Result |
|---|---|
| `drc=`, `heavy`, `ltrt-phase=`, `fast-imdct`, `mode=`, `programme=`, `bed-only`, `joc-domain=` with AC-4 | `decode` names them in a warning and ignores them |
| `bap-census=`, `verify-objects`, `gate-objects` with AC-4 | `decode` refuses them |
| The AC-4 options with AC-3 or E-AC-3 | `decode` names them in a warning and ignores them |
| `channels=5.1`, `syntax-trace=` with AC-3 or E-AC-3 | `decode` refuses them |

### Options to write AC-4

`ac4-encode` has all the options of this table. The last three rows show the options of the other commands that write AC-4.

| Options | Function |
|---|---|
| `frame-rate=`, `rate-mode=`, `codec-mode=`, `iframe-interval=`, `iframes=`, `fragment=`, `crc=` | The frame rate, how the frames share the bit rate, the codec mode, and the positions of the I-frames. With `crc=off`, the sync frames of a raw stream have no CRC. |
| `experimental=<tools>`, `objects=<scene file>` | The tools that no other reader has a test for, and the scene file for an object stream |
| `dialnorm=`, `loudness=`, `drc=`, `drc-home-theatre=`, `drc-flat-panel-tv=`, `drc-portable-speakers=`, `drc-portable-headphones=` | The dialogue level, the measured loudness values, and the DRC profile for all four decoder modes or for one |
| `cmixlev=`, `lorocmixlev=`, `ltrtcmixlev=`, `surmixlev=`, `lorosurmixlev=`, `ltrtsurmixlev=`, `lfemix=`, `dmixmod=`, `loro-correction=`, `ltrt-correction=` | The gains of the stereo downmix, its preferred method and its loudness corrections |
| `height-downmix=`, `height-gain=` | The downmix of the immersive layouts to 5.X |
| `dialogue-channels=`, `dialogue-stem=`, `dialogue-method=`, `dialogue-max-gain=`, `dialogue-hybrid=` | Dialogue enhancement |
| `substreamN=`, `substreamN-<option>=`, `presentationN=`, `presentationN-<option>=` | More substreams (N from 1 to 32), and the presentations that play them (N from 1 to 64) |
| `syntax-trace=<file>` | Writes each syntax element that the encoder writes, one on each line |
| `atmos-encode`, `atmos-adm`, `atmos-iab` with `codec=ac4` | `coding=ajoc\|direct` and `dialnorm=1..31`. `atmos-encode` also has `crc=`. |
| `transcode` to `.ac4` or with `codec=ac4` | `drc=<profile>` and `dialnorm=`. It refuses the AC-3 and E-AC-3 options that AC-4 does not have. |
| `live mode=atmos` with `codec=ac4` | `coding=ajoc\|direct`, `container=` (not `mkv`) and `dialnorm=<1..31>` |
| `record`, `live` with `codec=ac4` | `layout=` (mono, stereo, 5.0 or 5.1), `container=` (not `mkv`), `dialnorm=<1..31>` and `drc=` with a profile |

`ac4-encode` refuses `heavy`, `heavy2`, `drc2=`, `dialnorm2=`, `mixmeta`, `infomdat` and `annexd`. They are for AC-3 and E-AC-3 metadata that AC-4 does not have.

## Stream-tool options (`transcode`, `metadata`)

| Option | Command | Meaning |
|---|---|---|
| `codec=ac3` / `codec=eac3` / `codec=ac4` | `transcode` | The output codec, when the name of the output does not show it. This is so for stdout (`-`) and for a file name that does not end in `.ac3`, `.ec3` or `.ac4`. Without the option, `transcode` refuses such a name. |
| `compr=<dB>` | `metadata` | Writes the compression word of §7.7.2 into the stream, as the 8-bit value for that gain |
| `compr2=<dB>` | `metadata` | The same for Ch2 of a 1+1 dual-mono stream |
| `bsmod=<0..7>` | `metadata` | The service type of Table 5.5 (0 = complete main, 1 = music and effects, 2 = visually impaired, …) |
| `dsurmod=<0..3>` | `metadata` | The Dolby Surround mode of Table 5.11. For coding mode 2/0 only, because §5.4.2.7 does not send it for other modes. |

`compr=` and `compr2=` round **down** to the next value that the word can have. The purpose of §7.7.2 is "an assured upper limit of instantaneous peak reproduced signal level". A gain above the given value would break that limit. The encoder uses the same rule (`iclforge::ac3::meta::encode_compr_at_most`).

`compr=` is different from `heavy`, `ceiling=` and `dialogue=`. Those options tell an *encoder* to calculate a compression word from the audio. `compr=` gives the word itself, because `metadata` has no audio to measure. It can only change a `compr` word that is already in the stream. If the stream has none, `metadata` refuses the option.

`dialnorm=` and `dialnorm2=` also operate with these commands:

- With `metadata`, give a value from 1 to 31. An AC-4 stream takes 0 to 31.75 in steps of 0.25, and it has [more options](commands.md#cut-cat-metadata-and-normalize-of-ac-4). For a measured value, use `forge normalize`.
- With `transcode`, the value replaces the value of the source. `dialnorm=auto` measures the *source*, the same as an encode from a WAV file. For an AC-4 source, it measures the presentation that it transcodes, at the coded level.

A transcode to AC-4 uses `dialnorm=` and `drc=` for the dialnorm and the DRC profile of AC-4. It refuses `heavy`, `drc2=`, `dialnorm2=`, `mixmeta`, `infomdat` and `annexd`. A transcode from AC-4 has the [presentation options](commands.md#ac-4-presentations-presentation-language-associated) and `channels=5.1`.

## Qc options (`qc`): `preset=`, `layout=`, `objects=`

```text
qc options (qc; any order, after the positional arguments):
  preset=<name>     compares the measurement with a delivery specification:
                    ebu-r128-s2 | atsc-a85 | atsc-a85-streaming | netflix | apple-music-atmos
  preset=all        compares it with each of them. Without preset=, qc only
                    measures and reports.
  report=<file>     also writes the measurement and the results to a file:
                    .json for a script, .html for a person. Repeat it for the
                    two. It writes the file also if a gate fails.
  layout=bed        (default) measures the Table 5.8 bed of the independent
                    substream (BS.1770 Annex 1)
  layout=rendered   measures the full programme, with the height, wide and rear
                    channels of the dependent substreams (BS.1770-5 Annex 3)
  objects=<layout>  also renders the dynamic objects at their OAMD positions
                    onto <layout> (71|512|514|714), and measures that
                    (BS.1770-5 Annex 4). The programme must have dynamic
                    objects only.
```

Without `preset=`, `qc` measures and prints all its values, and gives no PASS or FAIL. `preset=<name>` compares the BS.1770-4 measurement with the limits of one delivery specification. `preset=all` compares it with all of them.

Each preset has a target integrated loudness, a tolerance around it in LU, and a maximum true peak. The values are in `iclforge::ac3::meta::qc_preset()`
([`iclforge/ac3/meta/qc.hpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/ac3/include/iclforge/ac3/meta/qc.hpp)). Each value comes directly from the specification:

<!-- ste-off -->

| Preset | Loudness | Max true peak | Source (version, date) |
|---|---|---|---|
| `ebu-r128-s2` | −23.0 LUFS ±1.0 LU | −1.0 dBTP | EBU R 128 s2 "Loudness in Streaming" (Geneva, **November 2023, v3**), recommendation (e): programmes "should be streamed unchanged, that is at −23.0 LUFS". The tolerance and the true peak are in EBU R 128 (Geneva, **November 2023, v5**), recommendations (h) and (m). |
| `atsc-a85` | −24.0 LKFS ±2.0 dB | −2.0 dBTP | ATSC **A/85:2026-07** (approved **8 July 2026**) §6 "Target Loudness and True Peak Levels for Content Delivery or Exchange" |
| `atsc-a85-streaming` | −25.0 LKFS ±2.0 LU | −2.0 dBTP | ATSC **A/85:2026-07** (approved **8 July 2026**) Annex L.5: "Selecting a Loudness value between −23 and −27 LKFS is recommended". Table M.1 of Annex M gives the same range. |
| `netflix` | −27.0 LKFS ±2.0 LU | −2.0 dBTP | Netflix "Sound Mix Specifications & Best Practices" **v1.6**, Near-field Audio Prerequisites for Mix Facilities. Netflix "Dolby Atmos Home Mix Deliverable Requirements" **v2.3** gives the same values for Atmos. |
| `apple-music-atmos` | **≤ −18.0 LKFS** (a maximum, not a range) | −1.0 dBTP | Apple "Immersive Audio Source Profile" (Apple Video and Audio Asset Guide), Dolby Atmos music deliverables: "should not exceed −18 LKFS measured as per ITU-R BS. 1770-4" |

<!-- ste-on -->

The true peak is always a maximum. Two presets are different from the others:

- `atsc-a85-streaming` is a **range**. Annex L.5 tells a streaming service to select "only one specific and consistent Target Loudness" from −23 to −27 LKFS. The value −25.0 ±2.0 has the same limits. It is only the middle of the range, and the Annex does *not* recommend it as a target. The Annex names −23, −24 and −27 as the values that operators use.
- `apple-music-atmos` has a **maximum** loudness, because Apple gives a limit and not a range. Thus a quiet master passes at all levels below the limit. `qc` prints the limit as `limit <= -18.0 LKFS`.

### Specifications deliberately not given a preset

These specifications have no preset, because it would give the same result as a preset in the table:

- **EBU R 128 s4** "Loudness Normalisation of Cinematic Content" (November 2023). Its recommendations (m) and (l) have the same loudness and true peak as `ebu-r128-s2`. Its recommendation (j) also has a maximum Loudness-to-Dialogue Ratio of 5 LU. `LoudnessMeter` has no dialogue gate, and thus it cannot measure that ratio.
- **Netflix Dolby Atmos Home Mix Deliverable Requirements v2.3**. It has the same three values as `netflix`. It also tells you to measure the loudness and the peaks through a 5.1 render, which is a selection for `layout=`.
- **Amazon**. Many pages give −24 LKFS and −2 dBTP for Prime Video, but all the sources that we found are summaries from other companies. The specification of Amazon is available only to its partners. We did not read it, and thus there is no preset. The values are also the same as `atsc-a85`.

### `layout=bed` (default) and `layout=rendered`

`layout=` selects *which channels* `qc` measures. The selection also sets the BS.1770 algorithm:

| | What is measured | Algorithm |
|---|---|---|
| `layout=bed` (default) | The Table 5.8 bed of the independent substream | The basic algorithm of BS.1770 Annex 1, with the weights of Table 3 for each `acmod` |
| `layout=rendered` | The full programme. The channels of each dependent substream go over the bed in the sequence of Table E2.5. | The extended algorithm of BS.1770-5 (11/2023) Annex 3, with the weights of Table 4 for each channel position |

If a stream has dependent substreams, `layout=bed` tells you that its values do not include them:

```text
qc: atmos.ec3 (E-AC-3, 3/2 + LFE, 48000 Hz, 62 access unit(s), 1.98 s)
  layout=bed  (BS.1770 Annex 1, Table 3 weights over the Table 5.8 bed)
  note: this stream carries dependent substreams whose channels (height, wide, rear)
        are NOT in the figures above - layout=rendered measures them as well
```

Use `layout=rendered` to measure 7.1, 5.1.2, 5.1.4 and 7.1.4, because Table 5.8 does not contain their added channels. Table 4 of Annex 3 gives a weight for the position of each channel. The weight is **1.41 (+1.5 dB)** for an azimuth from 60° to 120° with an elevation below 30°. It is **1.00** for all other positions. These are the weights for the locations of Table E2.5:

| Weight | Locations | BS.2051 label |
|---|---|---|
| 1.41 (+1.5 dB) | `Ls` `Rs` `Lsd` `Rsd` `Lw` `Rw` | M±110, M±090, M±060 |
| 1.00 (0 dB) | `L` `C` `R` `Lc` `Rc` | M+000, M±030, M±SC |
| 1.00 (0 dB) | `Lrs` `Rrs` `Cs` | M±135, M+180 |
| 1.00 (0 dB) | `Vhl` `Vhr` `Vhc` `Lts` `Rts` `Ts` | All U and T positions |
| Not measured | `LFE` `LFE2` | None |

The names of the channels do not show these weights correctly:

- The rear pair of a 7.1 layout does **not** have the surround weight, because M±135 is more than 120°.
- **No** height channel has the surround weight, because Table 4 does not include the upper layer.
- The wide channels *have* the surround weight, because they are at 60°, which is in the range.

Other meters can be different for the rear pair. We measured ffmpeg's `ebur128` one channel at a time. It gives the back surrounds of 7.1 the weight 1.41, because it uses the channel *name* with Table 3 of Annex 1. Tables 4 and 5 of Annex 3 give M±135 the weight 1.00, and `layout=rendered` obeys them.

Thus you can see a difference of 1.5 dB on those two channels. On 5.1, the two meters agree to less than 0.02 dB. Use `ebur128` to do a check of `layout=bed`, but not of `layout=rendered`.

For a 5.1 stream, `layout=bed` and `layout=rendered` give the same result, because `Ls` and `Rs` are at M±110. In Table 5.8, only 2/1 and 3/1 give different results. Annex 1 has no weight for one surround channel, and this meter uses +1.5 dB for it. Annex 3 uses the position `Cs`, a rear centre at M+180, with the weight 1.00.

### `objects=<layout>`

`layout=` measures *channels*, and does not use the position of an object. The encoder of this project puts each object onto the flat 5.1 ring when it encodes (`iclforge::spatial::pan_room`). Thus an object above the listener gives the same result as an object on the ring.

ITU-R BS.1770-5 (11/2023) Annex 4 tells you how to measure objects. First render the audio to a loudspeaker configuration, and then measure that with Annexes 1 and 3. Report the configuration and the renderer, because two good renderers can give results that are different by some LU. Table 6 of Annex 4 shows an example.

`objects=<layout>` does this for the layouts `71`, `512`, `514` and `714`. It renders each dynamic object at its OAMD position, with its height, with the direction-based panner of `iclforge::spatial`. The layout renderer of `iclforge::ac3::plan` uses the same geometry. It then measures the result with the Annex 3 algorithm:

```text
$ forge qc atmos.ec3 objects=514
qc: atmos.ec3 (E-AC-3, 3/2 + LFE, 48000 Hz, 62 access unit(s), 1.98 s)
  layout=bed  (BS.1770 Annex 1, Table 3 weights over the Table 5.8 bed)
  ...
  objects=5.1.4  (BS.1770-5 Annex 4: objects re-rendered by their own OAMD
  position, via iclforge::spatial's direction panner, then Annex 3)
  objects: measured (BS.1770-4 gated / EBU Tech 3342 / BS.1770-4 Annex 2):
  ...
```

`objects=` and `layout=` are independent. `objects=` adds a third report and does not replace the others.

`objects=` is only for a programme that has **dynamic objects only**. `atmos-encode` makes this type of programme, and the JOC reference streams of Dolby declare it. In this type, the bed is already the 5.1 downmix of the objects. Thus `objects=` starts with silent channels and adds the audio of each object (`DecodedAccessUnit::object_audio`). If it added the objects to the bed, it would count them twice.

A programme from a different encoder can have other content in its bed, which the decoder cannot separate. `qc` refuses that programme:

```text
$ forge qc plain_channel_based.ec3 objects=514
error: programme 0 carries no dynamic-object-only OAMD - objects= needs OAMD dynamic
objects (try layout=rendered or layout=bed instead)
```

For the format of the report and the exit codes, see [Commands → `qc`](commands.md#decoding-inspection).

## TrueHD and MLP options (`decode`, `levels`, `loudness`, `truehd-encode`, `truehd-atmos`, `metadata`)

```text
decode, levels and loudness of TrueHD or MLP (after the positional arguments; other streams ignore
them with a warning):
  truehd-presentation=best|2ch|6ch|8ch|all
                    the substreams to read. best (the default) is the highest of
                    substreams 0 to 2.
  truehd-check=strict|lenient
                    strict (the default) stops with exit status 2 at the first
                    failed check. lenient counts the failed checks and continues.
decode of a TrueHD Atmos stream, with truehd-presentation=all (provisional):
  truehd-render=LAYOUT
                    puts the objects of substream 3 on the layout, and writes the
                    speaker channels as the output WAV. The layout is a name such as
                    7.1 or 7.1.4, or a list such as L,R,C,LFE,Ls,Rs,Lrs,Rrs.
```

With a TrueHD or MLP stream, a command refuses each option that it does not apply (exit status 1), and gives its name. For the options that each command accepts, see [Commands](commands.md#options-that-a-truehd-or-mlp-run-refuses). `truehd-encode` has its own options and `verify`:

```text
truehd-encode (after the positional arguments):
  truehd-downmix=none|standard
                    none (the default) keeps the first two channels as substream 0.
                    standard makes a stereo and a 5.1 downmix, and the later
                    substreams undo it exactly.
  truehd-downmix-gains=C,S,LFE,R
                    four gains of the downmix in dB, 0 to -60 or off: for C, for Ls
                    and Rs, for LFE, and for Lrs and Rrs (default -3,-3,off,-3)
  truehd-core=<in.ac3>|<kbit/s>
                    an .m2ts output only: add the AC-3 core of a Blu-ray track, from an
                    AC-3 file at 48 kHz or encoded from the stream (also for ts and remux)
  truehd-restart=N  access units between restart headers, 1 or 8 to 4096 (default 128)
  truehd-peak-rate=KBPS
                    the maximum rate that the stream declares, kbit/s (default 18000)
  truehd-rate-check=strict|lenient
                    strict (the default) refuses a stream that is too large for the
                    peak rate. lenient writes it and counts.
  truehd-fir-order=0..8
                    the largest FIR prediction order (default 8)
  truehd-matrix=on|off
                    a primitive matrix that decorrelates pairs of channels (default on)
  truehd-stereo-mode=stereo|ltrt|headphone
                    the 2 channel mode that the stream declares (default stereo)
  verify            decodes each access unit after its encode, and compares it with
                    the input
```

`truehd-atmos` has the same options and these:

```text
truehd-atmos (after the positional arguments; provisional; the input is a WAV of object channels, or an ADM or IAB master):
  truehd-bed=FILE   the 7.1 bed as a WAV, with the length and rate of the objects. The
                    channel mask gives the speakers. Without a mask, the order is
                    L R C LFE Ls Rs Lrs Rrs. Without this option, the renderer puts
                    the objects on 7.1 for the bed.
  truehd-objects-lfe=on|off
                    on (the default) uses the first channel of the objects WAV as the
                    LFE. off makes each channel an object.
```

The next options set the channel meaning of TH spec section 14, which is in each major sync. `truehd-encode` writes it, and `metadata` changes it in a completed stream. There is one set for each presentation (2, 6 and 8 channels). The program refuses a value that is too large for its field, and gives the name of the option. A field that you do not give is 0, and a control bit is off, as in the streams from FFmpeg.

**These options are provisional.** No other tool can show that they are correct until we have the DEE set, because FFmpeg writes zeros. The specification gives the width of each field. For the 6 and 8 channel dialogue norms, it also gives a unit (n is −n dBFS). It does not give these:

- a unit for the mix level
- a table for the source format
- the function of a control bit.

See [`libs/truehd/ERRATA.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/truehd/ERRATA.md), questions 51 to 55.

```text
truehd-encode and metadata, of TrueHD (after the positional arguments):
  truehd-dialnorm-2ch=0..63    truehd-dialnorm-6ch=0..31    truehd-dialnorm-8ch=0..31
                    the dialogue norm of the presentation (6 bits for 2 channels, 5
                    for the others)
  truehd-mix-level-2ch=0..63   truehd-mix-level-6ch=0..63   truehd-mix-level-8ch=0..63
                    the mix level of the presentation (6 bits). The specification
                    gives no unit, so the program does not convert the number.
  truehd-source-format-6ch=0..31   truehd-source-format-8ch=0..63
                    the source format of the presentation (5 and 6 bits). The
                    specification gives no table. The 2 channel presentation has none.
  truehd-control-2ch=on|off    truehd-control-6ch=on|off    truehd-control-8ch=on|off
                    the control-enabled bit of the presentation. The specification
                    does not tell its function.
  truehd-heavy-drc-start-up-gain=-32..31
  truehd-drc-start-up-gain=-64..63
                    the two DRC start-up gains (6 and 7 bits, signed)
```

## Probe options (`probe`): `json=`, `detail=`

```text
probe options (probe; any order, after the positional arguments):
  json=1            writes the JSON document, and not the table (schema
                    iclforge.probe/1, docs/forge/cli/commands.md)
  detail=frames     adds each access unit: offset, size, CRC, substream headers
                    and the object layer
  detail=blocks     the same, with the coding tools and exponent strategies of
                    each block. Use this for a report of a codec error.
  detail=evolution  TrueHD and MLP: the structure of the evolution frames in
                    the extra data. This is the container fields, the payload
                    ids and sizes, the shapes, and the field ids and types of
                    each Thrift payload.
  detail=structure  TrueHD and MLP: the extension of the major sync, the
                    restart headers, a decode check, and the data after each
                    last block
  detail=format     the two above. Metadata only, and no content.
  detail=matrix     TrueHD: each matrix section and output_shift of the block
                    headers, in all the substreams (needs a decode)
  detail=checks     TrueHD and MLP: decodes the stream for the lossless check
                    of each restart interval. The exit code is 1 if one fails.
  detail=rate       TrueHD, for each restart interval: the bit rate, the rate
                    of the largest unit, and the smallest margin in the 75 ms
                    arrival model. truehd-bitrate= sets the rate of the model.
```

`json=1` prints a JSON document. `json=0` prints the table, which is also the default. Thus a script can always give the option (`json=$want`). The document has a version. For its schema, its compatibility rules and the units of its fields, see
[Commands → `probe`](commands.md#json-output-json1).

You can use `detail=` with the table or with JSON. It adds data and does not change the summary of the stream:

| `detail=` | What it adds |
|---|---|
| *(not given)* | Nothing. There is only the summary, which is sufficient for a pipeline or a CI gate. |
| `frames` | One entry for each access unit: its byte offset, size and start time. For each syncframe, also the header, the CRC result, the authenticity tag and the object layer. |
| `blocks` | The same as `frames`. For each syncframe, also the tool flags of Table E1.3. For each block, also the coding tools and the exponent strategy of each coded stream. |

The dump of a long file is large, but it does not use more memory, because `probe` writes each access unit immediately. For an example of the block dump, see [Commands → `probe`](commands.md#per-frame-and-per-block-detail).

## Defaults

This table shows the defaults of the optional positional arguments:

| Command | Defaults |
|---|---|
| `silence`, `sine`, `eac3-silence`, `eac3-sine` | 5 s at 192 kbps. The tone commands use 1000 Hz at 50% amplitude. The three commands with `[layout]` use `stereo`. |
| `orbit` | 8 s at 448 kbps, 4 s for each orbit |
| `atmos` | 8 s at 448 kbps, 4 objects, 6 s for each orbit |
| `encode`, `eac3-encode`, `ac4-encode` | 192 kbps |
| `atmos-encode`, `atmos-cbi`, `atmos-adm`, `atmos-iab` | 448 kbps |
| `atmos-path` | 8 s at 448 kbps, with the objects of its scene file |
| `record` | 5 s at 192 kbps from device 0 |
| `live` | 10 s at 192 kbps |
| `fmp4` | 48 frames in each fragment |
| `play`, `monitor`, `spatial` | Device `-1`, the default output |
| `transcode` | 448 kbps, or 192 kbps for AC-4. The layout of the source, or 5.1 if the target cannot code that layout. |
| `cut` | From 0 s to the end of the stream |

## What the encoder accepts

| Codec | Sample rates | Bit rates |
|---|---|---|
| AC-3 | 32, 44.1 or 48 kHz (Table 5.6) | One of the 19 nominal rates of Table 5.18, from 32 to 640 kbps |
| E-AC-3 | The AC-3 rates, and the `fscod2` half rates of Annex E: 16, 22.05 and 24 kHz | Not limited to the table. The maximum is the largest size that the 11-bit `frmsiz` can give (1024 kbps for each substream at 48 kHz). The minimum is the rate that can contain the coded channels. |
| AC-4 | 48 or 44.1 kHz | 8 to 3 000 kbps, if the rate can contain the smallest frame of each substream |

If a bit rate is not permitted for E-AC-3, the encoder tells you which limit it broke.

`record` and `live mode=channels` encode to `layout=`, which is `stereo` by default and 7.1.4 at the maximum. For how they put the channels of the device into the layout, see [`layout=` and `codec=`](#layout-and-codec).

The E-AC-3 Atmos commands accept 1 to 15 objects. The LFE of the bed is object 16, and TS 103 420 §8.3.2.2 has a limit of 16. With `codec=ac4`, a stream has a maximum of 64 objects, and one of them can be an LFE object. The frame length is then 2 048 samples.

## Command-specific notes

### `transcode`, `metadata`, `normalize`, `cut` and `cat`

These commands operate on an encoded stream, not on PCM. Only `transcode` encodes again. For the data that each command keeps, see [Commands → Stream tools](commands.md#stream-tools-an-encoded-stream-in-an-encoded-stream-out). They ignore each metadata option that their sections do not name. But for AC-4 and TrueHD, they refuse it. `metadata` also refuses an option of AC-4 for a stream of a different codec.

### `mkv`

`mkv` reads the format, the packet limits, the sample rate and the number of channels from the bit stream. Thus you cannot give it incorrect values. It puts the dependent substreams of E-AC-3 into their access unit and counts the channels that they render.

### `spdif`

`spdif` puts the IEC 61937 bursts of an AC-3, E-AC-3 or AC-4 file into a 16-bit PCM WAV file. Play that file through an S/PDIF or HDMI output with no change to its bits: set the volume to 100% and do not mix it. The receiver then shows that it gets Dolby Digital.

`spdif` finds the codec from the stream (`bsid`, or the sync word of AC-4). For E-AC-3, the carrier has four times the sample rate of the content, the same as `make_eac3_format` in WASAPI. That rate is legal, but not usual for a PCM16 file. The WAV file has two channels. If an AC-4 stream needs the HBR16 burst, it has eight.

The S/PDIF container option of the GUI uses this command automatically after the encode. See [GUI → Format & channels](../gui/format-and-channels.md).

### `atmos` and `atmos-encode`

`atmos` makes objects that move around the room at different heights and speeds. It writes a 5.1 E-AC-3 bed with JOC and OAMD data (TS 103 420). FFmpeg shows the result as "Dolby Digital Plus + Dolby Atmos".

`atmos-encode` makes an object from each channel of a source file. By default, the objects do not move, and the program puts them at different positions. The optional `[paths.txt]` file, in the format of `atmos-path`, gives them a movement. The file uses the channel numbers of the WAV file. A channel that is not in the file keeps its default position. With `codec=ac4`, `atmos-encode` writes AC-4 objects (see [AC-4 objects from a WAV](commands.md#ac-4-objects-from-a-wav)).

The mode of `atmos` has two values:

- `objects` (default) writes the JOC and OAMD container.
- `bed51` does not write the container. Use it for a decoder that refuses an object container that it cannot validate. The 5.1 bed then plays.

`bed51` also removes the object marker of TS 103 420 §8.3.1 from `addbsi`. Thus the stream is ordinary 5.1 E-AC-3 for all tools:

- `scan` shows no `Atmos complexity` line.
- `fmp4` writes no Atmos extension in the `dec3` box, and no `CHANNELS="<N>/JOC"` in its playlists.
- FFmpeg does not show "+ Dolby Atmos".

For how a decoder sees the difference, see [Atmos & JOC](../../concepts/atmos-joc.md).

### `sign-objects`

`sign-objects` with `signing-key=<path>` signs the EMDF protection tag of the object container. A decoder that validates the tag then makes the objects, and does not play the bed only.

`atmos`, `atmos-path`, `atmos-encode` and `atmos-cbi` have this option. `atmos-adm` and `atmos-iab` do not. An AC-4 object stream (`codec=ac4`) has no such container, and thus the command refuses the option.

Signing is off by default. `sign-objects` without a key is an error. The key can also come from `ICLFORGE_SIGNING_KEY_FILE` or `ICLFORGE_SIGNING_KEY`. The algorithm is in this repository, but you must supply the key, and the tool does not keep it. For more data, see [Object signing](../../concepts/object-signing.md).

### `fast-mdct=off`

By default, each encode uses the fast forward MDCT of §7.9.4. `fast-mdct=off` uses the direct form of §8.2.3.2, which is the reference for the tests. It applies to all the commands that encode, which include the `atmos*` commands, `record`, `live`, `eac3-sine` and `eac3-encode`.

These measurements are the reason for the default (see `tools/ci/quality_race.py fast-mdct`):

| Comparison | Result |
|---|---|
| Maximum relative error of a coefficient against the direct form | ~3e-12 |
| SNR between a direct and a fast encode, end to end | 331 dB |
| Change of SNR against an independent decoder, 192 to 448 kbps | 0.000 dB |

`eac3-encode` can also use the word `nofastmdct` in its `[tools]` argument. It sets the same field and has priority over `fast-mdct=off`. `tools=nofastmdct` does not operate, because there is no `tools` option. The tool words `none` and `all` do not change this field, because the fast MDCT is not a coding tool.

`eac3-silence` does not use a forward transform, and thus has no use for this option. The old words `fast-mdct` and `fastmdct` are still accepted, and have no effect.

### `fast-imdct=off`

This is the same option for the decoder. By default, `decode` uses an FFT for step 3 of the inverse transform in §7.9.4. `fast-imdct=off` uses the direct sum of the specification, which is the reference for the tests. It applies to AC-3 and E-AC-3.

The FFT is in `libs/dsp/include/iclforge/dsp/detail/fft_stockham.hpp`. It is radix-4, with one radix-2 pass at the end when log2(P) is odd (P = 128 and P = 512). These measurements are the reason for the default. They are from the radix-4/2 code that it replaced:

| Comparison with the direct sum | Result |
|---|---|
| Maximum relative error of the transform, peak-normalised | 7.8e-14 |
| SNR of a 180-second decode, AC-3 | 214.9 dB |
| SNR of a 180-second decode, E-AC-3 | 284.7 dB |
| Speed of the decode | 4.5 to 4.7 times faster |

The decoders of `qc`, `levels` and the playback commands use the default of the library. A difference of this size cannot change their results. The option has no effect on an encode, because the encoder always uses the direct inverse. The old word `fast-imdct` is still accepted, and has no effect.

### `mode=performance|reference`

`mode=` sets the two options above together:

- `mode=reference` turns the two fast calculations off. All the transforms then use the direct forms of the specification.
- `mode=performance` names the fast calculations. This is the default, and thus it changes nothing.

Use `mode=reference` when the arithmetic must agree with the specification to the bit. Examples are a comparison with an external reference decoder, new validation files, or a possible defect in a transform.

The program applies the options in sequence. For example, `mode=performance fast-imdct=off` does a fast encode with a reference decode. For `eac3-encode`, a word in the `[tools]` argument has priority over `mode=`.

### `joc-domain=qmf|mdct`

This option selects the domain of the JOC matrix. `atmos`, `atmos-path` and `atmos-encode` calculate the matrix in this domain, and `decode` applies it.

| Value | Domain | Mean SNR for each object, four positions | Moving objects |
|---|---|---|---|
| `qmf` (default) | The complex filterbank of TS 103 420 §7.1, with 64 subbands. §6.6.6 specifies it, and a licensed decoder uses it. | 27.7 to 28.6 dB | 26.5 dB |
| `mdct` | An approximation with 256 MDCT bins, from before this project had a filterbank | 22.8 dB | 20.2 dB |

`mdct` uses less calculation in the encoder. It is only correct if the decoder uses the same option. Use it to make the same output as a release before 0.9.0, and not for new material.

`mode=` does **not** change this option. The fast and direct transforms give the same result by different methods, but the two JOC domains give different results. See
[Atmos & JOC](../../concepts/atmos-joc.md#which-domain-the-matrix-lives-in).

The two domains also have different latencies. When `decode` writes objects with `objects_dir=`, the objects are 576 samples after the bed with `qmf`, and 256 samples with `mdct`.

### `verify`

`verify` is for `eac3-encode`. The program decodes each access unit immediately after the encode. It then compares the model of the decoder with the model of the encoder (`iclforge::ac3::verify`, see [Validation](../../verification.md#six-independent-checks)). The comparison includes:

- the bit offsets of each substream and block
- the decoded exponents, `bap` and the delta correction
- the gain mode and the gains of AHT
- the coordinates of coupling, enhanced coupling and spectral extension.

At the first difference, the program refuses the run (exit 1). It shows the substream, the block, the coded stream and the bin:

```text
error: verify: the encoder and decoder disagree about access unit 0
frame 0 substream 0 block 2 channel 1: bap[10] encoder=8 decoder=9
```

If there is no difference, the program prints one more line. The output stream is the same as without `verify`. The option is off by default, because the program must decode all that it encodes, which makes the run almost two times as long.

`verify` finds a defect that you cannot hear after an encode and a decode. It is most important for `ecpl`, `tpn`, `fscod2` and `714`, because no external decoder can do a check of them. See
[Validation](../../verification.md#where-the-oracles-dont-reach).

`encode` (AC-3) does not have this option. Only the library has the function for AC-3 (`iclforge::ac3::verify::MirrorEncoder`).

### `keep-partial`

An encode can stop before its end, for example when a frame does not fit the configuration. By default, the program then discards the output. With `keep-partial`, it keeps the frames that it encoded in `<name>.partial.<ext>` (`out.ec3` becomes `out.partial.ec3`). The error message and the exit code are the same with or without the option.

`encode`, `eac3-encode` and the commands that make objects from a file (`atmos-encode`, `atmos-adm`, `atmos-iab` and `atmos-cbi`) have this option. The GUI has the same setting and uses the same file name (see [GUI → window layout](../gui/index.md#settings)).

## Next

- [Atmos & JOC](../../concepts/atmos-joc.md): the terms JOC and OAMD, and how the objects and the bed work together
- [Spatial & Atmos objects](../../library/spatial-and-atmos.md): the library API that these commands use
