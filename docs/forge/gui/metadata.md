# Metadata

This tab is in the Expert tier. In Advanced, only the Loudness part is available, on the
[Format tab](format-and-channels.md#presets-codec-bit-rate-container). In Guided, the
[loudness contract](index.md#the-loudness-contract) sets the loudness automatically, unless you changed the fields.

If the codec is AC-4, the [AC-4 tab](format-and-channels.md#ac-4) replaces this tab. It has the dialnorm, the DRC profile, the
stereo downmix and the dialogue enhancement of AC-4.

![Metadata tab: Loudness, Downmix, Heavy compression, Mixing metadata, Service and production](screenshots/metadata-tab.png)

## Loudness

- **DRC profile** is `none`, `film-standard`, `film-light`, `music-standard`, `music-light` or `speech` (§7.7.1).
- **dialnorm** is a number from 1 to 31. If **measure** is on, Forge calculates it from the BS.1770-4 gated loudness of the full
  programme (§5.4.2.8). An incorrect value makes the playback too loud or too quiet.
- **DRC profile — programme 2** and **dialnorm — programme 2** appear only with a [`1+1` dual-mono bed](format-and-channels.md#dual-mono). Each programme
  has its own DRC profile and its own dialogue level. Each **measure** checkbox measures only its own programme.

## Downmix

**Centre downmix** and **Surround downmix** (Table 5.9 / Table 5.10) set the levels when a decoder folds a wide source to fewer
speakers.

## Heavy compression

The checkbox shows two number boxes: a **ceiling**, in tenths of a dB, and a **dialogue** level. This is the mono downmix with a
limited peak of §7.7.2, with one value for each syncframe. The default ceiling is −0.5 dBFS.

The two values are levels at the output of a decoder in RF mode. That decoder applies dialnorm and adds 11 dB with each word. Thus
the default dialogue level of −20 dBFS adds no more gain.

With a `1+1` dual-mono bed, there is a second card, **Heavy compression — programme 2**. Its values apply only to Ch2.

## Mixing metadata

This is for E-AC-3 only. The checkbox shows the preferred stereo downmix mode and the LFE mix level (the `mixmdate` group, Table
E1.2).

## Service and production

These fields give data about the programme. They do not change how a decoder decodes it.

- **service** is the type of service (`bsmod`): complete main, music and effects, visually impaired, hearing impaired, dialogue,
  commentary, emergency, or voice over / karaoke. ATSC A/53 and DVB use it for associated services. Voice over and karaoke have the
  same value.
- **mixed at** is the level of the mixing room, from 80 to 111 dB SPL, or `not stated`.
- **room type** is `not indicated`, `large, X curve` or `small, flat`. You can set it after you set a level.
- **Dolby Surround** and **Dolby Headphone** tell if the programme is for one of these. They appear only for a 2/0 bed.
- **Surround EX** appears for a bed with surround channels (2/2 and 3/2).
- **A/D** is the type of the analogue-to-digital converter, `standard` or `HDCD`.
- **Copyright** and **Original bit stream** are the two flags with those names.
- **Annex D (bsid 6)** is for AC-3 only. AC-3 can carry the surround, headphone and Surround EX flags only with Annex D, which uses
  the two time code fields for them (§D1).

E-AC-3 puts this group in `infomdat`. If you set one of the fields, E-AC-3 sends the group.

The library page [Metadata](../../library/metadata.md#bit-stream-information-iclforgeac3metabsihpp) gives the fields and their
sections in the standard. The [CLI metadata options](../cli/metadata-options.md) (`drc=`, `dialnorm=`, `cmixlev=`, `heavy`,
`mixmeta`, …) set the same data.

## Next

[Objects & motion](objects-and-motion.md): how to add Atmos objects.
