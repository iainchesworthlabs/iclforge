# Channel plans & routing

`iclforge::ac3::plan::LayoutId` has eight layouts, from mono to 7.1.4. The two APIs on this page are more general. You can use all the channel selections of Table E2.5, and any number of sources.

## Custom channel selections: `Plan::custom_locations`

The headers are `iclforge/ac3/encoder/plan.hpp` and `iclforge/ac3/core/eac3_tables.hpp`. Set `Plan::custom_locations`, and it replaces `layout`. `iclforge::ac3::eac3::chanmap::allocate` then divides the locations into two parts:

- a bed, which is the widest `acmod` of Table 5.8 that has only these locations
- the number of dependent substreams that the other locations need.

```cpp
const auto locations = iclforge::ac3::plan::parse_channels("L,C,R,Ls,Rs,LFE,Ts,Lw,Rw");

const iclforge::ac3::plan::Plan plan{
    .codec = iclforge::ac3::plan::Codec::kEac3,
    .custom_locations = *locations,
    .bitrate_kbps = 640,
};
```

```cpp
const auto channel_plan = iclforge::ac3::plan::resolve(plan);   // the bed + dependent chanmaps
const auto config = iclforge::ac3::plan::eac3_config(plan);      // AccessUnitConfig, ready to encode
iclforge::ac3::eac3::AccessUnitEncoder encoder{config};
```

Full program: [`examples/custom_layout.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/custom_layout.cpp). It encodes 5.1 with a top surround channel and a front wide pair, which no `LayoutId` has.

**Names.** `parse_channels` and `format_channels` convert between a list and Table E2.5 names, for example `"Ls"` or `"LFE2"`. A pair (Lc/Rc, Lrs/Rrs, Lsd/Rsd, Lw/Rw, Vhl/Vhr, Lts/Rts) must have its two members, because Table E2.5 has only one bit for the pair.

**Errors.** `allocate()` gives one of these:

| Error | Cause |
|---|---|
| `AllocationError::kNoBedFit` | No `acmod` of Table 5.8 has only locations from your list |
| `kOrphanLfe2` | The list has `LFE2`, but no full-bandwidth channel for its substream |

**Reports.** `iclforge::ac3::plan::coded_channels(plan)` and `coded_channel_names(plan)` operate in the same way for a special selection and for a named layout.

**AC-4.** `Plan::codec` can be `Codec::kAc4`, for a program that gives the plan to `iclforge::ac4::Encoder` ([AC-4](ac4.md)). `iclforge::ac3` does not encode AC-4, and thus `eac3_config(plan)` does not apply. `iclforge::ac3::plan::validate(plan)` accepts only these for AC-4:

- the layouts mono, stereo and 5.1, or `custom_locations` that are mono, stereo, 5.0 or 5.1 (`PlanError::kLayoutNotInAc4`)
- 48 or 44.1 kHz (`kSampleRateNotInAc4`)
- no `vbr` (`kVbrNeedsEac3`).

`forge ac4-encode` does not use a plan. It takes the immersive layouts, and the experimental 7.X and 3.0 ones, from the channels of the WAV file.

## One source that states its speakers

The number of channels does not give the layout. Three channels can be 3/0 (FL FR FC) or 2/1 (FL FR BC). Four can be 2/2 (FL FR BL BR) or 3/1 (FL FR FC BC). `route(target, channels, ...)` knows only the number. Thus it reads three channels as L R C, and four as L R Ls Rs, which is incorrect for the other files.

The `dwChannelMask` in a `WAVE_FORMAT_EXTENSIBLE` header tells you which it is. `forge` and Forge GUI take it to the encoder in this way:

```cpp
using namespace iclforge::ac3;
const auto read = io::read_wav(path);                       // WavData::channel_mask
const auto stated = plan::wav_mask_locations(read->channel_mask, read->channels.size());
if (stated) {                                               // nullopt: states none, or none usable
    if (const auto chosen = plan::source_layout(plan::Codec::kAc3, *stated)) {
        if (chosen->layout) { p.layout = *chosen->layout; }
        else { p.custom_locations = chosen->custom_locations; }
    }
    const auto routing = plan::route(plan::resolve(p), *stated, clev, slev);
}
```

- **`wav_mask_locations`** returns one Table E2.5 location for each channel, in the sequence of the file. It returns nothing if the mask is 0 or has a different number of speakers. It also returns nothing for `SPEAKER_TOP_BACK_CENTER`, which Table E2.5 does not have. `SPEAKER_BACK_LEFT/RIGHT` are the surrounds, or the rear surrounds if the file also has the sides. `iclforge::audio::locations_of` reads them in the same way, and a test compares the two.
- **`source_layout`** returns the named layout with exactly these locations, or a special selection. It returns nothing if the codec cannot carry the set. AC-3, for example, has no dependent substream.
- **The `route()` overload with locations** uses the speakers of the source. A 2/1 source folds to stereo with the coefficients of §7.8 for 2/1. The routing pans a 5.1.2 file to a 7.1 target, and does not read it as 7.1 because of its eight channels. If a location is there two times, `route()` refuses it.
- **`plan::wav_channel_mask(locations)`** is the inverse, for a file that you write. `forge decode` uses it to name the speakers of its output.

## Multiple sources: `iclforge::ac3::plan::Assignment`

The header is `iclforge/ac3/encoder/assignment.hpp`. The usual `plan::route()` puts *one* source in position by direction, for example a microphone in 5.1. With more than one source, you tell it the destination of each channel. The sources can be files, capture devices, or the two programmes of dual mono.

```cpp
const std::array<iclforge::ac3::plan::SourceShape, 2> sources{{
    {.channels = 2, .label = "music.wav"},
    {.channels = 1, .label = "voiceover.wav"},
}};

iclforge::ac3::plan::Assignment assignment;
assignment.set(0, 0, {.kind = iclforge::ac3::plan::DestinationKind::kLocation, .location = Location::kLeft});
assignment.set(0, 1, {.kind = iclforge::ac3::plan::DestinationKind::kLocation, .location = Location::kRight});
// -6 dB under the music, so the voiceover reads without burying it.
assignment.set(1, 0, {.kind = iclforge::ac3::plan::DestinationKind::kLocation,
                      .location = Location::kCentre,
                      .trim_db = -6.0});
```

```cpp
const auto routing = iclforge::ac3::plan::route(target, sources, assignment);
iclforge::ac3::plan::render(*routing, source_views, coded_views, iclforge::ac3::kSamplesPerFrame);
```

Full program: [`examples/multi_source_assignment.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/multi_source_assignment.cpp). It puts stereo music and a mono voice into one 5.1 stream.

**The destinations** (`Destination::kind`):

| Kind | Meaning |
|---|---|
| `kUnassigned` | No destination |
| `kLocation` | A speaker |
| `kObject` | An object |
| `kObjectMono` | A range of channels that folds to one mono object |
| `kProgramme1`, `kProgramme2` | The programmes of dual mono |

**The trim.** `trim_db` changes the gain of the channel, in decibels:

- For a speaker or a programme of dual mono, it is in the gains of the `Routing`.
- For an object, it is the gain of the object. `route()` does nothing for objects, because their audio goes through the Atmos path.
- `set()` and `parse_destination()` limit it to the range from -24 to +24 dB, in steps of 0.1 dB. Thus `format_destination` and `parse_destination` give the same value again.
- For `kUnassigned`, it is always 0, because `set()` deletes that row.

**The result.** `route()` returns `nullopt` in these conditions:

- `sources` is empty
- two rows have the same location
- the target plan does not have a location.

It is not an error if a channel of the target has no source. That channel is silent. `Assignment::unassigned(sources)` lists the source channels without a destination, for example for a warning in a GUI.

`dual_mono_routing()` does the same for 1+1, with one channel for each programme. `format_assignment` and `parse_assignment` convert an assignment to and from the `map=` option of the CLI (`kAssignmentSyntax` has its full syntax).

---

See also: [Encoding E-AC-3](encoding-eac3.md) for `AccessUnitEncoder` and `AccessUnitConfig`, which use a `ChannelPlan`. The [header map](header-map.md) has the automatic `route()` for one source (`iclforge/ac3/encoder/plan.hpp`).
