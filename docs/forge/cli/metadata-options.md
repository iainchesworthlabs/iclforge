# Options & grammars

Give the options on this page after the positional arguments of a [command](commands.md), in any order. The parser accepts each option in any position.

Not all the commands use all the options. Each command also uses `quiet`, `verbose` and `--help`. This table shows which commands use the metadata options:

| Command | Options that it uses |
|---|---|
| `silence` | None |
| `record`, `live mode=channels` | `drc=`, `heavy`, `dialnorm=<n>`, `cmixlev=`, `surmixlev=`, `mixmeta`, `lfemix=`, `dmixmod=`, `fast-mdct=off`, `container=`, `fmp4-window=`, `layout=`, `codec=` and `watchdog=` |
| `live` only | `capture2=`, `objects=`, `map=` and `downmix=` |
| `live mode=atmos` | From the metadata group, only `dialnorm=<n>` and `fast-mdct=off`. The TS 103 420 structure of its stream is fixed. |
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
  drc=<profile>     §7.7.1 dynamic range control per block
                    film-standard | film-light | music-standard | music-light | speech
  heavy             §7.7.2 heavy compression: a peak ceiling in the
                    mono downmix, at syncframe resolution
  ceiling=<dBFS>    that ceiling (default -0.5)
  dialogue=<dBFS>   where heavy compression puts dialogue (default -20)
  drc2=<profile>    Ch2's own DRC profile, layout 1+1 only (§7.7.1) - not
                    inherited from drc=, set both to compress both programmes alike
  heavy2            Ch2's own heavy compression, layout 1+1 only (§7.7.2.2)
  ceiling2=<dBFS>   that ceiling for Ch2 (default -0.5)
  dialogue2=<dBFS>  where Ch2's heavy compression puts dialogue (default -20)
  dialnorm=auto     measure BS.1770 loudness and derive dialnorm (§5.4.2.8)
  dialnorm=<1..31>  set it directly (default 31)
  dialnorm2=auto | <1..31>   Ch2's own dialnorm, layout 1+1 only (§5.4.2.16, default 31)
  cmixlev=-3|-4.5|-6      centre downmix level (Table 5.9)
  surmixlev=-3|-6|off     surround downmix level (Table 5.10)
  mixmeta           E-AC-3 only: emit the mixmdate group (Table E1.2)
  lfemix=<0..31>|off      E-AC-3 LFE mix level, 10-code dB (§E2.3.1.11)
  dmixmod=ltrt|loro|none  preferred stereo downmix (Table D2.2)
  ltrtcmixlev=<dB>  Lt/Rt centre level, Table D2.3: +3|+1.5|0|-1.5|-3|-4.5|-6|off
  lorocmixlev=<dB>  Lo/Ro centre level, Table D2.5 (same eight values)
  ltrtsurmixlev=<dB>      Lt/Rt surround level, Table D2.4: -1.5|-3|-4.5|-6|off
                    (the three louder codes are reserved)
  lorosurmixlev=<dB>      Lo/Ro surround level, Table D2.6 (same five)

  annexd            AC-3 only: emit bsid 6, spending the two 14-bit timecod
                    fields on Annex D's xbsi1/xbsi2 instead (§D1)
  dsurexmod=none|off|ex|pliiz     Dolby Surround EX (Table D2.7)
  dheadphonmod=none|off|on        Dolby Headphone (Table D2.8)
  adconvtyp=standard|hdcd         A/D converter type (Table D2.9)
  encinfo           AC-3 Annex D: set the encoder's own reserved bit (§D2.3.1.12)

  infomdat          E-AC-3 only: emit the infomdat group (Table E1.2)
  bsmod=<service>   type of service, Table 5.7: cm | me | vi | hi | dialogue |
                    commentary | emergency | voiceover (or 0..7)
  dsurmod=none|off|on     Dolby Surround, 2/0 only (Table 5.11)
  mixlevel=<dB SPL> peak mixing level, 80..111 (§5.4.2.14)
  roomtyp=none|large|small        mixing room (Table 5.12)
  mixlevel2= / roomtyp2=  Ch2's own pair, layout 1+1 only (§5.4.2.22/23)
  langcod / langcod2      emit the reserved 0xFF language byte (§5.4.2.12); AC-3 only
  copyright         set copyrightb (§5.4.2.24; default clear)
  origbs=on|off     original bit stream vs. a copy (§5.4.2.25; default on)
  sourcefscod       E-AC-3: source sampled at twice fscod's rate (§E2.3.1.63)
  timecode=HH:MM:SS[:FF[.N]]      AC-3 bsid 8 only (§5.4.2.26-28)

  pgmscl=<dB>|mute  E-AC-3 programme scale factor, -50..+12 dB (§E2.3.1.13)
  pgmscl2=<dB>|mute Ch2's own, layout 1+1 only (§E2.3.1.15)
  extpgmscl=<dB>|mute     the external programme's (§E2.3.1.17)
  mixdef=none|premix|reserved|ext  mixing-parameter block (Table E2.6)
  premixcmp=<sel>:<src>:<scale>   dynrng|compr : external|local : 0..7
                    (§E2.3.1.19-21)
  mixdata=<0..4095> the twelve bits mixdef=reserved reserves (§E2.3.1.23)
  extmix=<L>,<C>,<R>,<Ls>,<Rs>,<LFE>[,<dmix>]   mixdef=ext external channel
                    scale codes 0..15 (Table E2.8), 'off' for a channel the
                    external programme lacks
  auxmix=<a1>,<a2>  mixdef=ext auxiliary channel scales, same codes
  speechmix=<d>[,<d1>:<att1>[,<d2>:<att2>]]     mixdef=ext speech enhancement
                    data (§E2.3.1.44-51)
  paninfo=<0..239>[:<0..63>]      E-AC-3 pan position, 1.5 degree steps
                    clockwise from centre, mono/1+1 only (§E2.3.1.53-58)
  paninfo2=         Ch2's own, layout 1+1 only
  blkmixcfg=<b0,..,b5>    E-AC-3 per-block mixing configuration, six 0..31
                    words or '-' for a block that sends none (§E2.3.1.59-61)
  couple            enable channel coupling - honored by 'encode' and 'sine' ('sine' can also
                    spell it as a 'c' layout suffix); E-AC-3 coupling is the tools argument's
                    cpl token instead
  strict            decode: exit 2, after writing what could be decoded, when any frame or unit was
                    lost after the first one decoded (an AC-4 frame waiting for an I-frame, a
                    concealed frame or unit, a TrueHD unit a lenient decode dropped); the frames
                    that wait before the first one decodes are not a loss. Without it such a decode
                    exits 0 and warns, as it always has
  keep-partial      encode/eac3-encode/atmos-encode/atmos-cbi: if the run fails partway, keep
                    whatever frames were already encoded (named beside the intended output as
                    <name>.partial.<ext>) instead of discarding them - off by default, matching
                    the GUI's own keep-partial-output setting
  fast-mdct=off     force the direct §8.2.3.2 forward MDCT instead of the default §7.9.4 fast
                    path (coefficients within ~3e-12 max relative error of the direct form, so
                    a stream differs only where that tips a quantisation decision; the direct
                    form is the validation oracle) - applies wherever this command
                    encodes, incl. atmos/record/live/eac3-sine/eac3-encode, and wherever
                    decode/monitor/live reconstruct JOC objects under joc-domain=mdct;
                    eac3-encode's [tools] positional can also reach this field via a bare
                    nofastmdct token, which wins if both are given; bare fast-mdct (the old
                    opt-in) is a no-op
  fast-imdct=off    decode: force the direct §7.9.4 step-3 inverse instead of the default
                    radix-4 FFT evaluation - the decode-side mirror of fast-mdct=off above,
                    with the same relationship to its oracle (both codecs; bare fast-imdct,
                    the old opt-in, is a no-op)
  search=<what>     AC-3 encode (encode/sine) and E-AC-3 encode (eac3-encode/eac3-sine): choose
                    §7.2.2's transmitted bit allocation parameters per frame, from the error a
                    decoder will reconstruct, instead of taking the rate-derived defaults.
                    distortion minimises that error; perceptual weights it by a tonality/masking
                    model first. off (the default) keeps the fixed values every release before
                    this emitted. E-AC-3 narrows it: CBR only (silently inert under vbr=),
                    distortion only (perceptual parses and does nothing), AHT streams excluded
                    from the measurement, and the candidates are dbpbcod - kAllocCodes' 3
                    against Table E1.4's 2 - crossed with Table 7.11's rate-adaptive fgaincod,
                    which unlike AC-3's is not free (it opens the per-block fgaincode element)
                    and so is scored after a refit rather than assumed. Costs encode time - see
                    docs/library/quality.md for the measured figures
  mode=reference    both switches above in one word: every transform this command runs falls
                    back to the spec's own direct evaluation. mode=performance (the default
                    state) names the fast paths. Tokens apply in order, so a later
                    fast-mdct=off / fast-imdct=off still adjusts one half on its own
  joc-domain=mdct   atmos*/decode: estimate and apply the JOC reconstruction matrix over 256
                    MDCT bins instead of the default §7.1 64-band complex QMF - cheaper, ~5 dB
                    worse per object, and not the domain a licensed decoder reconstructs in.
                    Not part of mode= in either direction (=qmf names the default)
  dither=off        pin §7.3.4 dithflag at 0 instead of deciding it per channel per block from
                    content - the same reach as fast-mdct=off (encode/sine and the
                    atmos/record/live session builders); eac3-encode's [tools] positional can
                    also reach this field via a bare nodither token. Real dither values are
                    decoder-defined (the spec's own "any reasonably random sequence"), so this
                    is for a run that needs bit-for-bit agreement between two decoders of the
                    same stream more than it needs dither's own perceptual benefit -
                    tools/checks/verify_gold_reference.sh is the one caller that does
  delta=off         skip §7.2.2.6 delta bit allocation wherever this command encodes.
                    For eac3-encode, the equivalent spelling inside the fourth positional
                    [tools] argument is nodelta; it is not a tools=nodelta key/value option
  fgaincod=<code>   pin §7.2.2.4's fast gain (Table 7.11) for the whole encode instead of
                    letting the encoder choose it - auto (the default) or 0..7, where a higher
                    code leaks more of the fast masking curve. auto is each codec's own
                    behaviour and they differ: AC-3 follows a measured rate curve, because
                    fgaincod rides an element it already sends every block; E-AC-3 leaves
                    Table E1.4's implied 0x4 and writes nothing, because there any other code
                    opens a per-block fgaincode element in all six blocks (1 + 3*(nchans +
                    cplinu) bits each). Pinning it on eac3-encode pays that cost and takes the
                    code out of search='s candidate set
  numblkscod=<N>    atmos* encode: 0-3 (default 3), the short syncframes of §E2.3.1.4 - see
                    the tools token below, whose numblkscod:N this is for the commands that
                    have no [tools] positional
  bed-only          decode: render an Atmos stream's 5.1 bed and skip §6 JOC object
                    reconstruction. The bed is bit-identical either way - this is a memory
                    option, not a quality one: reconstruction needs an
                    oba::joc::ReconstructionState (147,504 bytes in one block) plus a QMF
                    pair, ~233 KB together, which does not fit on every target the library
                    builds for (see docs/platforms/bare-metal/esp32-s3.md). Harmless on a
                    stream with no object layer
  sign-objects      atmos/atmos-path/atmos-encode/atmos-cbi: write a keyed EMDF object
                    signature (needs signing-key=); metadata on a TrueHD stream: sign its
                    evolution frames (iclforge's own tag, not Dolby's); see
                    docs/concepts/object-signing.md
  verify-objects    decode/monitor (and decode of TrueHD): check each frame's object signature against
                    signing-key= instead of just playing it - a mismatch refuses the command;
                    omitted (the default) decodes signed and unsigned streams alike, unchecked
  gate-objects      decode/monitor/spatial: the licensed policy - frames whose object
                    signature verifies against signing-key= play as objects, any other
                    (unsigned, another key's, altered) plays as its 5.1 bed and the decode
                    carries on, where verify-objects would refuse. Not combinable with
                    verify-objects
  signing-key=<path>  the key file sign-objects/verify-objects/gate-objects use (or
                    ICLFORGE_SIGNING_KEY_FILE / ICLFORGE_SIGNING_KEY). Repeat it to give
                    verify-objects and gate-objects several keys - a frame is good under any
                    of them; sign-objects takes one
  sign-content      ac4-encode/atmos-encode/atmos-adm/atmos-iab (codec=ac4): sign the AC-4 file
                    once it is written, with content-key= and content-chain=; see
                    docs/library/signing.md
  verify-content    decode/ac4-verify: refuse unless the AC-4 content signature, its chain
                    and a trust anchor or pin all check, and the signer information is as CS
                    spec v2.6 section 5.3 asks: a 128 byte nonce, a publisher UUID that is
                    there, and one of the expect-publisher-uuid= accounts if any are given
  check-content     decode/ac4-verify: print what the content-signature checks find and carry
                    on, judging the certificates at the signed date unless verify-time=
                    says otherwise. Not combinable with verify-content
  unanchored-ok     with verify-content: accept a signature that checks out against a chain
                    no trust-anchor= or pin= vouches for (still reported as unanchored)
  content-key=<path>  the operator's P-256 private key, PEM or DER (or
                    ICLFORGE_CONTENT_KEY_FILE / ICLFORGE_CONTENT_KEY)
  content-chain=<path>  the certificates for that key, a bundle; repeat for more (or
                    ICLFORGE_CONTENT_CHAIN_FILE)
  trust-anchor=<path>  a certificate to trust as the top of the chain; repeat for more
  trust-key=<path>  a P-256 public key (PEM "PUBLIC KEY" or DER) to trust to sign; a chain whose
                    signing certificate carries it is anchored; repeat for more
  pin=<hex>         a certificate by SHA-1 (40 hex) or SHA-256 (64 hex) fingerprint, trusted
                    wherever it appears in the chain; repeat for more
  leaf-title=<text|any>  the title the signing certificate must carry (default
                    Code/Content Signer)
  signed-date=<YYYY-MM-DDTHH:MM:SS>  the date a new signature records, UTC (default now,
                    which is what CS spec v2.6 section 5.3 asks for; another date is warned about)
  publisher-uuid=<UUID>  ac4-sign/sign-content: the UUID of your publisher account, written as
                    the signature's publisherUUID; it is not in the signing certificate and is not
                    compared with it. Without it a warning, and verify-content refuses the
                    signature
  expect-publisher-uuid=<UUID>  ac4-verify/decode: a publisher account to accept; repeat for
                    more. A signature naming another is a finding in ac4-verify and a refusal
                    with verify-content; without it the UUID is only reported
  publisher-name=<text>  your legal or trade name
  product-id=<n>    your product identifier, a whole number (default 0)
  product-name=<text>, wrapper-name=<text>  the product and, if one is used, the PACE wrapper
  os-name=<text>, os-version=<text>, os-description=<text>  the operating system of the
                    signing host; informational, and bound by the signature
  verify-time=now|signed|ignore|<YYYY-MM-DDTHH:MM:SS>  when every certificate must be valid:
                    now by default (ac4-verify, verify-content), the signed date for
                    check-content
  verify            eac3-encode: decode every access unit as it is encoded and diff the
                    decoder's model against the encoder's own, refusing the run at the first
                    disagreement - off by default, since it roughly doubles the work
  bap-census=<path> decode (AC-3 and E-AC-3): write a JSON census of the decode, per coded
                    stream, of how many (block, bin) pairs the allocator gave zero bits - the
                    evidence tools/checks/compare_wav.py's masked comparison rests on; a
                    verification aid, refused for AC-4 and by every other command

qc options (qc; any order, after the positional arguments):
  preset=<name>     gate the measurement against a named delivery spec
                    ebu-r128-s2 | atsc-a85 | atsc-a85-streaming | netflix | apple-music-atmos
  preset=all        gate against every preset above
                    omitted: measure and report only, no gate
  report=<file>     also write the measurement and its verdicts to a file:
                    .json for a script, .html for a person; repeat it for
                    both. Written when a gate fails too
  layout=bed        the default - meter the independent substream's own
                    Table 5.8 bed (BS.1770 Annex 1's basic algorithm)
  layout=rendered   meter the whole assembled program instead, every
                    dependent substream's height/wide/rear channels
                    included (BS.1770-5 Annex 3's extended algorithm)
  objects=<layout>  re-render dynamic objects by their own OAMD position
                    onto <layout> (71|512|514|714) and meter that too
                    (BS.1770-5 Annex 4); dynamic-object-only programmes
                    only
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
tools:  Annex E coding tools, '+'-joined — none | cpl | spx | aht | tpn |
        nofastmdct | nodither | nodelta | numblkscod:N | all
        (cpl:N / spx:N pin a band edge, aht:N the gain mode, ecpl selects
        enhanced coupling instead of standard, tpn selects transient
        pre-noise processing)
        cpl:N / spx:N pin that tool's band edge (e.g. cpl:4+spx:5);
        aht:N pins the GAQ mode — aht:0 is AHT with GAQ switched off;
        atten:N pins the SPX notch depth, noatten removes it;
        ecpl only takes effect alongside cpl (e.g. cpl+ecpl);
        nofastmdct forces the direct-form forward MDCT instead of the
        default §7.9.4 fast path, nodither pins dithflag at 0 instead of
        deciding it from content, and nodelta skips delta bit allocation;
        these control effort rather than enabling Annex E tools, so 'none'
        and 'all' leave them alone, and the older opt-in spelling
        'fastmdct' still parses as a no-op;
        numblkscod:N (0-3, default 3) shortens the syncframe to 1/2/3/6
        blocks (5.3/10.7/16/32 ms) — every substream of the access unit
        takes the same value, AHT is unavailable below 3 (Table E1.3 has
        no ahte bit there — combining it with aht/auto is refused up
        front, not silently dropped), and 'none'/'all' leave it alone too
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
vbr (eac3-encode only): off | q:0..1[,min:kbps][,max:kbps]
                            | avg:kbps[,win:frames][,min:kbps][,max:kbps] - E-AC-3 only
        quality is encoder-relative, not a fixed target — bit cost rises
        steeply above roughly half the range, so a high quality with no
        max bound will often refuse real programme material outright;
        bitrate_kbps still matters in vbr mode — it feeds the same
        coupling/spx frequency defaults it always has, not a target rate
        avg:kbps instead of q: is average-rate (ABR) mode: the encoder
        steers the SNR offset to hold that long-run average, with a
        sliding-window bit reservoir underneath it, so a quiet frame
        stays cheap and a busy one may cost more. It takes no quality —
        that is the knob it exists to move — so q: and avg: are refused
        together. win:frames sets the window (32 frames by default,
        about a second at 48 kHz); min:/max: still bound each frame.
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
        AC-3 carries only mono | stereo | 1+1 | 51 — everything wider needs the dependent
        substreams that only E-AC-3 has.
        71 renders 8 speakers from 10 coded channels
        714 renders 12 speakers from 14 coded channels
        For 'sine' and 'eac3-sine' each speaker gets its own tone; append
        'c' to a 'sine' layout (stereoc, 51c) to enable channel coupling.
        For 'encode' and 'eac3-encode' it names the OUTPUT layout: a
        source narrower than it leaves the channels it lacks silent, and
        a wider one folds down per §7.8 using cmixlev/surmixlev.

        [layout] also takes a comma-separated Table E2.5 location list
        instead of one of the names above, for anything Annex E allows
        that has no preset: e.g. L,C,R,LFE,Vhl,Vhr or L,C,R,LFE,LFE2,Vhc.
        AC-3 accepts one too, as long as it needs no dependent substream
        (e.g. L,R,Cs or L,C,R,Cs - Table 5.8 modes no preset names).
        Locations: L C R Ls Rs Lc Rc Lrs Rrs Cs Ts Lsd Rsd Lw Rw Vhl Vhr
        Vhc Lts Rts LFE2 LFE - a paired location (Lc/Rc, Lrs/Rrs, Lsd/Rsd,
        Lw/Rw, Vhl/Vhr, Lts/Rts) must be given both halves.

        With no [layout], 'encode' and 'eac3-encode' follow the source: a WAV
        that states which speakers its channels are (a WAVE_FORMAT_EXTENSIBLE
        channel mask, which 'decode' writes from three channels up) is encoded
        as exactly those - FL FR BC is 2/1, FL FR FC BC is 3/1 - and one that
        states none is read by its channel count.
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
source options (encode/eac3-encode/atmos-encode/live; any order, after the positional
arguments):
  src=<path>        an additional input source; repeat for more than one
  map=<spec>        <source>.<channel>[-<channel2>]:<dest>[@<trim>][,...] - dest is a channel
                     name, obj, objm, p1, p2 or none; a channel range is only legal with obj,
                     objm or none, and folds to one mono object with objm; trim is an optional
                     signed dB gain in [-24,24] on dest, e.g. L@-3.5
                     once given, every loaded channel must appear - explicit 'none' silences
                     the goes-nowhere warning without giving it anywhere to go
  offset=<sourceIndex>:<seconds>   leading silence ahead of that source's own channels
                     (seconds >= 0), same 0-based numbering as src=
                     the programme is still as long as the longest one once every offset is
                     applied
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
  container=raw     the bare elementary stream (the default)
  container=mkv     Matroska, written incrementally as the take runs
                    (container=matroska is an accepted alias)
  container=ts      an MPEG-2 Transport Stream, same DVB profile as 'ts'
  container=spdif   an IEC 61937 WAV carrier, same bursts as 'spdif'
  container=fmp4    a DIRECTORY of fragmented MP4/CMAF segments plus live
                    HLS playlists and a dynamic DASH MPD, updated as the
                    session runs - the output path names the folder
                    (container=cmaf is an accepted alias)
  fmp4-window=<n>   container=fmp4 only: keep only the last <n> segments in
                    the playlist/MPD (a rolling live window); 0, the
                    default, keeps every segment
  layout=<name>     the encoded layout (default stereo); anything wider
                    than AC-3 carries promotes the stream to E-AC-3
  codec=ac3|eac3|ac4  force the codec instead of deriving it from layout=;
                    ac4 encodes AC-4
  watchdog=<sec>    stop the session if capture delivers nothing for this
                    long (default 3, 0 disables)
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

`layout=` and `codec=` are for a **channel** session. `live mode=atmos` always encodes the structure of TS 103 420, which is a 5.1 E-AC-3 bed and an object layer. The program refuses these two options with `mode=atmos`.

```bash
forge record out.ec3 30 448 0 layout=51
forge record out.ec3 30 384 0 layout=stereo codec=eac3
forge live out.ec3 0 30 448 -1 -1 channels layout=714
forge record out.ac4 30 192 0 layout=51 codec=ac4 drc=film-light
```

### `watchdog=`

If you disconnect or disable a capture device during a session, the device supplies reads of zero bytes. The program cannot see the difference between this and a device that is late.

`watchdog=<seconds>` sets how long this can continue before the session stops with an error. The default is 3, the same as the
[device-drop detection](../gui/live-session.md#device-drop-detection) of the GUI. `watchdog=0` sets it to off. Use 0 for a device that is usually silent for a longer time.

When the watchdog stops the session, the captured audio stays on the disk. The command exits with `5` (runtime) and gives the name of the device. The device of `live capture2=` has its own watchdog with the same time.

## Live options (`live`): `capture2=`, `objects=`, `downmix=`

```text
live options (live; any order, after the positional arguments):
  capture2=<index>  a second capture device, clock-conformed to the first (see 'devices')
  objects=<N>       the object-slot budget for mode=atmos (1..15)
  downmix=off       refuse an AC-3-only passthrough endpoint instead of running
                    the parallel 5.1 AC-3 leg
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
  follow=off        refuse a sink that rejects the source format instead of
                    transcoding to AC-3 or falling back to decoded PCM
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

## Common options (every command): `quiet`, `verbose`

```text
common options (every command; any order, after the positional arguments):
  quiet             no status output at all - errors on stderr and, for a '-'
                    output, the payload on stdout. Nothing else is printed.
  verbose           print the stderr progress line whatever the run's length,
                    and name every source/routing decision as it is made.
  --help, -h        this command's own help
```

`quiet` stops the *status* output: the meters, the routing summary, the `dialnorm=auto` measurement line and the "wrote N frames" summary. Errors continue to go to stderr. For a `-` output, the audio data continues to go to stdout.

`quiet` does **not** stop the output of a command that makes a report. `levels`, `loudness`, `qc`, `devices` and `outputs` always print their result.

`verbose` shows the progress line for all runs. Without it, the program shows the line only for a run of 500 frames or access units or more. That is 16 seconds of audio at 48 kHz. The progress line always goes to stderr. On stdout, it would put incorrect data in a stream that you send to a different program.

```bash
forge encode in.wav out.ac3 448 51 quiet && echo "encoded"
forge decode long.ec3 - verbose > out.wav
```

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
  programmeN=<path>  author another programme into the same stream, as an
                    independent substream of its own (§E2.3.1.2's I(N-1))
  programmeN-layout=<name>   its layout; omitted follows its own source
  programmeN-bitrate=<kbps>  its own rate, spent ON TOP of the primary's; omitted is half
  programmeN-<field>=...     its own metadata - the same key vocabulary the primary programme's
                    own bare tokens above use (bsmod=, dsurmod=, dmixmod=, cmixlev=/surmixlev=,
                    lfemix=, pgmscl=/extpgmscl=, mixdef=/premixcmp=/mixdata=/extmix=/auxmix=/
                    speechmix=, paninfo=, blkmixcfg=, dialnorm=<1..31>|auto, drc=/ceiling=/
                    dialogue=, heavy, infomdat, copyright, sourcefscod, and more) applied to this
                    programme's own plan::Metadata instead of the primary's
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
  programme=<0..7>  which programme of a multi-programme stream to work on, by the §E2.3.1.2
                    substreamid of its independent substream; omitted takes the first the
                    stream carries (mp4, fmp4 and ts omit it to carry every programme)
```

`programme=` selects one programme of a stream that was made with `programme2=` above. The commands that play, change or wrap a stream (`monitor`, `spatial`, `play`, `transcode`, `spdif`) have the same option.

Each command operates on one programme and does not mix programmes, because programmes are alternatives. If you do not give the option, the command uses the first programme of the stream. When there is more than one, the command tells you which programme it selected and which others there are, for example `programme 0 of 2 (0, 1)`. If the stream does not have the programme that you give, the command shows an error with a list of the programmes.

`decode` and `monitor` can also mix an **associated service** (§E3.10) into a programme. An associated service is a description, a commentary or a voice-over. The stream carries it with the main programme, and gives its gains and its pan.

```text
  associated=<0..7>|<service>  mix this programme into the one being decoded or played: a substream
                    id, or a service name (visually-impaired, audio-description, hearing-impaired,
                    commentary, emergency-information, spoken-subtitles) that the stream's own
                    bsmod labels
  associated-gain=<dB>  the listener's level for it, 0 dB or less, on top of the stream's own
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

- With `metadata`, give a value from 1 to 31. For a measured value, use `forge normalize`.
- With `transcode`, the value replaces the value of the source. `dialnorm=auto` measures the *source*, the same as an encode from a WAV file. For an AC-4 source, it measures the presentation that it transcodes, at the coded level.

A transcode to AC-4 uses `dialnorm=` and `drc=` for the dialnorm and the DRC profile of AC-4. It refuses `heavy`, `drc2=`, `dialnorm2=`, `mixmeta`, `infomdat` and `annexd`. A transcode from AC-4 has the [presentation options](commands.md#ac-4-presentations-presentation-language-associated) and `channels=5.1`.

## Qc options (`qc`): `preset=`, `layout=`, `objects=`

```text
qc options (qc; any order, after the positional arguments):
  preset=<name>     gate the measurement against a named delivery spec
                    ebu-r128-s2 | atsc-a85 | atsc-a85-streaming | netflix | apple-music-atmos
  preset=all        gate against every preset above
                    omitted: measure and report only, no gate
  report=<file>     also write the measurement and its verdicts to a file:
                    .json for a script, .html for a person; repeat it for
                    both. Written when a gate fails too
  layout=bed        the default - meter the independent substream's own
                    Table 5.8 bed (BS.1770 Annex 1's basic algorithm)
  layout=rendered   meter the whole assembled program instead, every
                    dependent substream's height/wide/rear channels
                    included (BS.1770-5 Annex 3's extended algorithm)
  objects=<layout>  re-render dynamic objects by their own OAMD position
                    onto <layout> (71|512|514|714) and meter that too
                    (BS.1770-5 Annex 4); dynamic-object-only programmes
                    only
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
decode, levels and loudness of TrueHD or MLP (after the positional arguments; ignored with a warning for other streams):
  truehd-presentation=best|2ch|6ch|8ch|all
                    the substreams read; best (default) is the highest of substreams 0 to 2
  truehd-check=strict|lenient
                    strict (default) stops with exit status 2 at the first failed check;
                    lenient counts failed checks and decodes on
decode of a TrueHD Atmos stream, with truehd-presentation=all (provisional):
  truehd-render=LAYOUT
                    place the objects of substream 3 on the layout (a name such as 7.1 or
                    7.1.4, or a list such as L,R,C,LFE,Ls,Rs,Lrs,Rrs) and write the speaker
                    feeds as the output WAV instead of the channels
```

With a TrueHD or MLP stream, a command refuses each option that it does not apply (exit status 1), and gives its name. For the options that each command accepts, see [Commands](commands.md#options-that-a-truehd-or-mlp-run-refuses). `truehd-encode` has its own options and `verify`:

```text
truehd-encode (after the positional arguments):
  truehd-downmix=none|standard
                    none (default): the first two channels are substream 0 as they are;
                    standard: a stereo and 5.1 downmix, undone exactly by the later substreams
  truehd-downmix-gains=C,S,LFE,R
                    four gains in dB, 0 to -60 or off, for C, Ls and Rs, LFE, and Lrs and Rrs
                    folded into the downmix (default -3,-3,off,-3)
  truehd-core=<in.ac3>|<kbit/s>
                    an .m2ts output only: add the AC-3 core of a Blu-ray track, from an
                    AC-3 file at 48 kHz or encoded from the stream (also for ts and remux)
  truehd-restart=N  access units between restart headers, 1 or 8 to 4096 (default 128)
  truehd-peak-rate=KBPS
                    the rate the stream is declared not to exceed, kbit/s (default 18000)
  truehd-rate-check=strict|lenient
                    strict (default) refuses a stream that cannot be sent within the peak rate;
                    lenient writes it and counts
  truehd-fir-order=0..8
                    the largest FIR prediction order tried (default 8)
  truehd-matrix=on|off
                    decorrelate channel pairs with a primitive matrix (default on)
  truehd-stereo-mode=stereo|ltrt|headphone
                    the 2 channel mode the stream declares (default stereo)
  verify            decode every access unit as it is coded and compare it with the input
```

`truehd-atmos` has the same options and these:

```text
truehd-atmos (after the positional arguments; provisional; the input is a WAV of object channels or an ADM master):
  truehd-bed=FILE   the 7.1 bed as a WAV (L R C LFE Ls Rs Lrs Rrs, the objects' length and rate);
                    without it the bed is the objects placed on 7.1 by the renderer
  truehd-objects-lfe=on|off
                    on (default): the first channel of the objects WAV is the LFE;
                    off: every channel is an object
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
                    the presentation's dialogue norm (6 bits for 2 channels, 5 for the others)
  truehd-mix-level-2ch=0..63   truehd-mix-level-6ch=0..63   truehd-mix-level-8ch=0..63
                    the presentation's mix level (6 bits; no unit is given, so the number is not converted)
  truehd-source-format-6ch=0..31   truehd-source-format-8ch=0..63
                    the presentation's source format (5 and 6 bits; no table is given); the 2 channel
                    presentation has none
  truehd-control-2ch=on|off    truehd-control-6ch=on|off    truehd-control-8ch=on|off
                    the presentation's control-enabled bit (what it gates is not given)
  truehd-heavy-drc-start-up-gain=-32..31
  truehd-drc-start-up-gain=-64..63
                    the two DRC start-up gains (6 and 7 bits, signed)
```

## Probe options (`probe`): `json=`, `detail=`

```text
probe options (probe; any order, after the positional arguments):
  json=1            emit the JSON document instead of the human table
                    (schema iclforge.probe/1 - docs/forge/cli/commands.md)
  detail=frames     add a per-access-unit dump: offsets, sizes, CRC,
                    substream headers and each frame's object layer
  detail=blocks     the same, plus every block's coding tools and
                    exponent strategies - what a codec bug report needs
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

These commands operate on an encoded stream, not on PCM. Only `transcode` encodes again. For the data that each command keeps, see [Commands → Stream tools](commands.md#stream-tools-an-encoded-stream-in-an-encoded-stream-out). They ignore each metadata option that their sections do not name.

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
