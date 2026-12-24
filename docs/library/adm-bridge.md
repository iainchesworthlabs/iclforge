# ADM ↔ Atmos bridging: `iclforge::adm`

The bridge is the part of `iclforge::adm` that connects masters to encoders and decoders. Its headers are `iclforge/adm/bridge.hpp`, `iclforge/adm/coordinates.hpp` and `iclforge/adm/iab_bridge.hpp`.

| Direction | Function | Input | Output | Commands |
|---|---|---|---|---|
| **Read**, ADM | `build()` | An ADM graph from [`parse_bw64`](adm.md) | One path and one mono PCM buffer for each channel, for [`AtmosEncoder`](spatial-and-atmos.md) | `forge atmos-adm` |
| **Read**, IAB | `build_iab()` | IAB frames ([Bridging IAB](#bridging-iab)) | The same | `forge atmos-iab` |
| **Write** | `write()` | The PCM and the object metadata of a decoded programme | An `AdmDocument` for `write_bw64()` | `forge decode ... adm_out` |

With `codec=ac4`, the two read commands use the AC-4 object encoder ([AC-4](ac4.md#encoding-objects)). The programme for the write direction can be from `iclforge::ac3::Eac3Decoder` or from `iclforge::ac4::Decoder`. [Commands](../forge/cli/commands.md) describes the commands.

The bridge has no build option of its own. It is in a build with `ICLFORGE_BUILD_ADM=ON` ([ADM / BW64 reading](adm.md)).

```cpp
const auto document = iclforge::adm::parse_bw64(path);
if (!document) { /* ... */ }

const auto bridged = iclforge::adm::build(*document);
if (!bridged) {
    fmt::printf("build failed: %.*s\n",
                static_cast<int>(iclforge::adm::describe(bridged.error()).size()),
                iclforge::adm::describe(bridged.error()).data());
    return 1;
}

// The LFE bed channel(s) are not objects (see below): the encoder is built for the others, and the LFE
// goes in as its own span.
iclforge::ac3::oba::AtmosEncoder encoder{{.bitrate_kbps = 448}, static_cast<int>(bridged->object_slot_count())};
// Per frame: slice bridged->pcm[i] to the frame's sample range for each i with !bridged->is_lfe[i],
// evaluate iclforge::objects::oba::evaluate_placements(bridged->paths, t) and take those channels'
// placements, and call encoder.encode_frame(objects, placement, lfe) with the LFE channel's slice as
// `lfe` (empty when the master has none). examples/encode_adm.cpp does exactly this.
```

Full program: [`examples/encode_adm.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/encode_adm.cpp).

## Where it lives

The bridge is in `libs/adm/`. It does not know the codecs. Its headers use the object types of `iclforge::objects` and the IAB types of `iclforge::iab`, and not `iclforge::ac3`. Thus it stops at the objects that the Atmos encoder takes. `libs/ac3` is in each build, and cannot need the optional `iclforge::adm` with its Boost dependency.

The installed package has it only as a shared library (`iclforge::adm_shared`, and the alias `iclforge::adm`).

## What gets mapped

**Bed or object.** The type of the `audioPackFormat` selects this:

- `kDirectSpeakers` becomes a bed channel.
- `kObjects` becomes a dynamic object.
- For all other types, the error is `BridgeError::kUnsupportedType`. This also applies to a pack in a pack, and to an object with packs of different types.

**Bed channels are objects that do not move.** `AtmosEncoder` has no separate input for a bed. `forge` and Forge GUI use the same method.

**The LFE is not an object.** `BridgeResult::is_lfe` marks a channel with the `speakerLabel` `LFE`, `LFE1` or `LFE2` (BS.2076-2 Table 12).

- Give its PCM to `AtmosEncoder::encode_frame(objects, placement, lfe)` as `lfe`, and make the encoder for the other channels only.
- An object cannot go only to the LFE, because its gain also applies to the speakers. Thus the path of this channel is silent (gain 0, `lfe_send` 1).
- The LFE does not use one of the fifteen objects. `BridgeResult::object_slot_count()` gives the number of the others.
- A stream has one LFE. If a bed has two, add them before the encode. `forge atmos-adm` does this, and tells you.

**Position and gain.** `build_channel_path()` changes the `audioBlockFormat` elements into one `iclforge::objects::oba::ObjectPath`. It follows BS.2076-2 §10.3 and its Figures 7 to 10:

| Block | Behaviour |
|---|---|
| `jumpPosition` = 0 | Interpolates during the *full* block |
| `jumpPosition` = 1 | Jumps at the *start* of the block, or moves during `interpolationLength`. Then it holds. |
| The first block | Always holds |

**Coordinates** (`coordinates.hpp`). BS.2076-2 §8 has polar positions (positive azimuth to the left, positive elevation up). It also has Cartesian ones (X to the right, Y to the front, Z up, from -1 to 1). The bridge changes the two into `iclforge::objects::oba::Position`, with X and Y from 0 to 1 and Z from -1 to 1. A test compares the result for the speakers `M+030`, `M-030` and `M-110` with the constants of this project.

**Time.** The time of a block is `object.start_s + block.rtime_s`. The `start` of an `audioObject` is relative to the *programme*, also for an object in an object (BS.2076-2 Table 24, §5.6.7). The `start` and `end` of an `audioProgramme` (Table 37) are for the alignment with video, and are not in this sum.

**Channels.** The bridge goes from `audioProgramme` to `audioContent`, `audioObject`, `audioPackFormat` and `audioChannelFormat`. It finds loops of references, which §5.6.7 does not permit. Then `<chna>` connects each `audioTrackUIDRef` to a PCM channel.

## Object extent and channel lock

- **Size.** `width`, `height` and `depth` become `iclforge::objects::oba::ObjectSize`. BS.2076-2 (Tables 15 to 17) and TS 103 420 §5.6.1.2 have the same values from 0 to 1 on the same axes. The path interpolates them as it does the position.
- **Channel lock.** `channelLock` becomes `ObjectPlacement::snap`. In BS.2076-2 §10.2 and TS 103 420 §5.6.1.5.1, it tells a renderer to use the nearest speaker. OAMD has no field for `maxDistance`, and thus the lock always applies.

The bitstream has the two values, but `AtmosEncoder` does not use them for its 5.1 bed. If the bed had the size, a renderer would apply it a second time ([Spatial & Atmos objects](spatial-and-atmos.md#extent-and-rendering-constraints)).

## What does not get mapped

| ADM | Reason |
|---|---|
| `diffuse` (§10.1) | It is a balance between direct and diffuse sound, and not a size. OAMD has no field for it. |
| The range of `objectDivergence` (§10.5) | OAMD has no field for `azimuthRange` and `positionRange`. The divergence **value** is mapped. |
| `headLocked` | OAMD has no field for it |
| `maxDistance` of `channelLock` | The flag in OAMD is one bit |
| A `zoneExclusion` that is not in Table B.18 | Refer to [Zone constraints](#zone-constraints) |
| Matrix, HOA, Binaural and User Custom packs | `BridgeError::kUnsupportedType` |

`BridgeResult::unmapped[i]` lists the functions that channel `i` has but the output does not. `forge atmos-adm` shows a `warning:` line for each such channel.

**Matrix, HOA and Binaural.** `AtmosEncoder` takes mono objects with a position. A Matrix pack is a mix with coefficients, HOA has no position, and Binaural is a complete render. The parser reads the three and the writer writes them, but the bridge does not apply them. We have no file from a different tool, and no reference renderer, to examine such a function.

### Divergence and screen reference

The bitstream has the two (`b_object_use_screen_ref` of §5.5.11, and the `obj_div_block` of §5.5.13 and §5.5.14). The bed of the encoder does not use them.

- **The value of `objectDivergence`** (0 to 1) becomes `ObjectPlacement::divergence`. The writer uses the nearest value of Table 42. TS 103 420 Annex B does not describe this, and thus it is our interpretation (`libs/adm/ERRATA.md`). In ADM and in OAMD, the value is the part of the energy that moves to two other objects (§5.2.7).
- **`screenRef`** becomes `screen_reference` with `screen_factor` 1 and `depth_factor` 1, because the ADM flag is on or off. The bridge does not read or write the reference screen (`audioProgrammeReferenceScreen`, Annex B.2.1.3).
- **In the write direction,** a divergence above zero becomes `objectDivergence`. A `screen_factor` of one half or more becomes `screenRef`. A smaller one becomes a position in the room.

### Zone constraints

OAMD has the presets of TS 103 420 Annex B.2.6 (Tables B.18 and B.19):

| ADM `zone` elements (excluded) | `ZoneConstraint` |
|---|---|
| `ZM1` | `kBackExcluded` |
| `ZM2_Left`, `ZM2_Right` | `kSideExcluded` |
| `ZM3_ScreenLeft`, `ZM3_SideLeft`, `ZM3_ScreenRight`, `ZM3_SideRight` | `kCentreAndBackOnly` |
| `ZM4` | `kScreenOnly` |
| `ZM5` | `kSurroundOnly` |
| `ZU` and `ZB` together | `enable_elevation = false` |

- The bridge identifies a zone by its label, or by its six limits in Table B.19 (`kZoneBoundTolerance`, 0.05).
- For other zones, the bridge keeps the part that it can map, and `unmapped` reports the rest. Examples are a different cuboid, only one of `ZU` and `ZB`, or two horizontal presets together.
- `adm_zone_exclusion_to_constraint()` and `constraint_to_adm_zone_exclusion()` do the two directions. `write()` writes the label and the limits.
- Table B.19 has `0.5611` for the `minX` of `ZM3_SideRight`. We write `0.51611`, because the other pairs are symmetrical (`libs/adm/ERRATA.md`).
- A path keeps the value of a block until the next keyframe, as for `snap`.

## Bridging IAB

`build_iab()` in `iclforge/adm/iab_bridge.hpp` takes the full result of `iclforge::iab::parse_iabitstream()` or `iclforge::iab::parse_mxf_iab()`. It gives the same type of output as `build()`.

**Identity.** An IAB file has no graph for the full programme. Each `IaFrame` has its own beds and objects (§9.2, §9.4). Thus `build_iab()` goes through the frames two times:

1. It lists each bed channel and object of all the frames. The MetaID (§10.3.1) identifies them, together with the ChannelID for a bed channel. This sets the number and the sequence of the channels.
2. It makes one `ObjectPath` for each of them. If a frame does not have the channel, its PCM is silent, and the path continues without a new keyframe.

**What it does not read.** It uses only elements that are always active. It ignores those for a different target environment (§10.3.2, §10.5.1). It also ignores beds and objects in other beds and objects (§9 Table 4), because Annex C.1 has them for alternative mixes.

**Bed channels.** The ChannelID (§10.3.5 Table 19) gives the position, and only the gain (§10.3.8) can change. Thus a path has one keyframe for each frame. The LFE channels (`0xD`, `0x86`, `0x87`) are not objects, as for ADM.

Each channel of Table 19 has a position:

- A code with an `iclforge::objects::oba::BedLabel` uses `bed_label_position()`.
- "Side Surround" (`0x5`, `0x9`) has the position of "Surround" (`0x6`, `0xA`), because a bed has only one of the two. Thus the usual cinema bed is correct (L, C, R, Lss, Rss, Lrs, Rrs, LFE, Lts, Rts).
- The others use the typical positions of ST 2098-5 Annex B, in the table below. That annex is informative, and the position is our interpretation (`libs/adm/ERRATA.md`).
- For a reserved code (`0x18` to `0x7F`, and above `0x89`), the error is `BridgeError::kUnsupportedIabChannel`.

| ChannelID | Channel | Position (x, y, z) |
|---|---|---|
| `0x1` / `0x3` | Left / Right Center | (0.25, 0, 0) / (0.75, 0, 0): between the centre and the left or right screen speaker |
| `0xB` / `0xC` | Left / Right Top Surround | (0.25, 0.5, 1) / (0.75, 0.5, 1): on the ceiling, between the centre and the left or right screen speaker |
| `0x10` | Center Height | (0.5, 0, 1): behind the screen, above the centre speaker |
| `0x11` / `0x12` | Left / Right Surround Height | (0 or 1, 2/3, 1): at the side and rear near the ceiling, from one third of the room to the back |
| `0x13` / `0x14` | Left / Right Side Surround Height | (0 or 1, 0.5, 1): above the side surrounds |
| `0x15` / `0x16` | Left / Right Rear Surround Height | (0 or 1, 1, 1): above the rear surrounds |
| `0x17` | Top Surround | (0.5, 0.5, 1): on the ceiling above the centre of the room |

**Object positions** do not change (`iab_position_to_room()`). The `x` and `y` of §11.1 are the same as in `iclforge::objects::oba::Position`. The `z` is 0 at the height of the screen speakers and 1 at the ceiling, and has no values below 0. No standard tells us that the two heights are the same, and thus this is our interpretation.

**Spread** (§10.5.15-17) becomes `ObjectSize` (`iab_spread_to_size()`). The two standards have values from 0 to 1 on the same axes, but no clause makes the scales equal. `OBJECT_SPREAD_NONE` is size zero.

**Zone control** becomes `ZoneConstraint` and `b_enable_elevation`. `iab_zones_to_constraint()` takes the nine gains of §10.5.11-14 (Table 24). `iab_zones19_to_constraint()` takes the nineteen gains of an `ObjectZoneDefinition19` (§10.6 Table 28), which replace the nine. A gain of 0.5 or more includes the zone, because OAMD has no gain for a zone (TS 103 420 Table 20).

| Preset | Included horizontal zones |
|---|---|
| none | all |
| back excluded | all but the two rear zones |
| side excluded | all but the two wall zones |
| centre and back | screen centre and the two rear zones |
| screen only | the three screen zones |
| surround only | the two wall zones and the two rear zones |

- For a different pattern, the bridge uses a preset that includes all the zones of the pattern, with the nearest additional zones. Then `IabZoneMapping::exact` is false. A preset never excludes a zone that the author included.
- For example, the left screen zone alone becomes "screen only", and the left wall alone becomes "surround only".
- `b_enable_elevation` is on if an overhead zone is included.
- If a `zone19` update has no position, it applies from the next sub block with a position.

The bitstream has the size and the zones, but the bed of `AtmosEncoder` does not use them.

**What is not exact** is in `IabBridgeResult::unmapped` for each channel, and `forge atmos-iab` shows it as a warning:

- a zone pattern that is not a preset, with the preset that the bridge used
- a zone gain between 0 and 1
- `ObjectDecorCoef` and `ChannelDecorCoef` (§10.5.18, §10.3.10), for which OAMD has no field
- an `ObjectSnapTolerance` below 1 (§10.5.9), because OAMD has only the flag.

**The PCM.** `IabBridgeResult::pcm` owns its samples, because they come from many frames. `BridgeResult::pcm` refers to the samples in your `AdmDocument`.

## Write direction

`write()` takes a `WriteInput`, with a sample rate and one `WriteChannel` for each channel. It returns an `iclforge::adm::AdmDocument` for `iclforge::adm::write_bw64()`.

| Channel | `bed_label` | Result |
|---|---|---|
| Bed | Set | A static `DirectSpeakers` channel at `bed_label_position()`. It ignores `updates`. |
| Dynamic object | Empty | An `Objects` channel, with one `audioBlockFormat` for each of the `updates` |

Each `audioTrackUID` has the sample rate, and a `bitDepth` of `iclforge::adm::kWriteBitDepth`.

**The limits** are those of our decoders. The programme has only dynamic objects, or has one bed. There are no objects in other objects, and all positions are Cartesian.

- **E-AC-3.** `forge decode` with `adm_out` writes the dynamic objects. For a bed programme, such as the output of `atmos-cbi`, it also writes the bed channels, with their labels from Table 12. The LFE is from the decoded bed.
- **AC-4.** `iclforge::ac4::DecodedFrame::objects` has the bed and dynamic objects. The decoder renders an intermediate spatial format into channels.
- **Not written, with a warning:** ISF objects, a second bed, a Table 13 assignment and an LFE2.

**`WriteObjectUpdate`** is one OAMD update. Its time is in samples from the start of the full decode, and not of the access unit. To make the list, go through `DecodedAccessUnit::object_metadata->blocks` of each unit. Add the `sample_offset` of each block to the number of samples before that unit.

In TS 103 420, a value starts at `sample_offset`, moves during `ramp_duration` samples, and then holds. This is the same as `jumpPosition = 1` with `interpolationLength` in BS.2076-2 §10.3. Thus each update becomes one `audioBlockFormat`. The first one holds.

**Coordinates.** `room_to_adm_cartesian()` is the inverse of `adm_cartesian_to_room()`: `x_adm = 2·x_room - 1`, `y_adm = 1 - 2·y_room` and `z_adm = z_room`. The writer makes only Cartesian positions, as in the Dolby Atmos Master ADM Profile.

## Masters with more objects than a stream

A master can have 128 bed channels and objects. E-AC-3 Atmos carries 15 and the LFE. To decrease the number:

1. Call `build()` or `build_iab()` with `max_objects = kMasterObjectSlots`.
2. Remove the LFE channels. Then call `iclforge::objects::oba::reduce_objects()` (`iclforge/objects/reduce.hpp`) with the number of objects that the encoder takes.

`reduce_objects()` mixes sources that are near each other into shared objects. It makes a new decision for each block of 1536 samples, and the loudness of each source is its weight. A source that changes to a different object has a cross-fade. The sum of the mixed objects is the same audio as the sum of the sources. Sources in one object also have the same position, extent and rendering flags. `ReducedObjects::mean_displacement` tells you how far they moved. This method is our own, because TS 103 420 gives only the limit.

`forge atmos-adm`, `atmos-iab` and `truehd-atmos` do this when it is necessary, and give a warning. With `codec=ac4`, the limit is 64 objects with the LFE.

## API

```cpp
enum class BridgeError : std::uint8_t {
    kNoProgramme, kProgrammeNotFound, kUnresolvedReference, kObjectReferenceCycle,
    kUnsupportedType, kChannelTrackMismatch, kNoAudioForTrack, kEmptyBlockSequence,
    kTooManyChannels, kEmptyInput,
    kEmptyIabStream, kUnsupportedIabChannel, kNoIabEssenceForChannel,
    kBadIabAudio,  // build_iab() only
};
std::string_view describe(BridgeError error);

std::expected<iclforge::objects::oba::ObjectPath, BridgeError> build_channel_path(
    const iclforge::adm::AudioChannelFormat& channel, double object_start_s, bool force_lfe);

struct BridgeResult {
    std::vector<std::string> channel_ids;
    std::vector<std::vector<std::string>> unmapped;  // per channel: ADM features not carried
    std::vector<bool> is_bed;
    std::vector<bool> is_lfe;                  // the LFE bed channel(s): not objects - see "What gets mapped"
    std::vector<iclforge::objects::oba::ObjectPath> paths;   // pass directly to evaluate_placements
    std::vector<std::span<const float>> pcm;   // borrowed from the AdmDocument passed to build()
    std::uint32_t sample_rate = 0;
    std::size_t channel_count() const;         // paths.size()
    std::size_t lfe_count() const;             // channels marked is_lfe
    std::size_t object_slot_count() const;     // the rest: what AtmosEncoder takes as objects
};
std::expected<BridgeResult, BridgeError> build(const iclforge::adm::AdmDocument& document,
                                               std::string_view programme_id = {},
                                               std::size_t max_objects = kAtmosObjectSlots);  // 15

iclforge::adm::CartesianPosition polar_to_adm_cartesian(const iclforge::adm::PolarPosition& polar);
iclforge::objects::oba::Position adm_cartesian_to_room(const iclforge::adm::CartesianPosition& cartesian);
iclforge::objects::oba::Position adm_position_to_room(const iclforge::adm::Position& position);
iclforge::adm::CartesianPosition room_to_adm_cartesian(const iclforge::objects::oba::Position& room);
AdmZoneMapping adm_zone_exclusion_to_constraint(std::span<const iclforge::adm::ExclusionZone> zones);
std::vector<iclforge::adm::ExclusionZone> constraint_to_adm_zone_exclusion(
    iclforge::objects::oba::ZoneConstraint zone, bool enable_elevation);
iclforge::objects::oba::Position iab_position_to_room(const iclforge::iab::Position& position);  // direct passthrough

struct IabBridgeResult {
    std::vector<std::string> channel_ids;
    std::vector<bool> is_bed;
    std::vector<bool> is_lfe;                  // as BridgeResult's: not objects
    std::vector<iclforge::objects::oba::ObjectPath> paths;
    std::vector<std::vector<float>> pcm;       // OWNED - see "Bridging IAB" above
    std::uint32_t sample_rate = 0;
    std::vector<std::vector<std::string>> unmapped;  // per channel: carried approximately or not at all
    std::size_t channel_count() const;         // paths.size()
    std::size_t lfe_count() const;             // channels marked is_lfe
    std::size_t object_slot_count() const;     // the rest: what AtmosEncoder takes as objects
};
std::expected<IabBridgeResult, BridgeError> build_iab(
    std::span<const iclforge::iab::IABitstreamFrame> frames,
    std::size_t max_objects = kAtmosObjectSlots);

struct WriteObjectUpdate {
    std::uint64_t sample_offset = 0;
    int ramp_duration_samples = 0;             // iclforge::objects::oba::UpdateBlock::ramp_duration verbatim
    iclforge::objects::oba::DynamicObject state;
};
struct WriteChannel {
    std::string name;
    std::span<const float> pcm;
    std::optional<iclforge::objects::oba::BedLabel> bed_label{};    // set: bed/LFE; empty: dynamic object
    std::span<const WriteObjectUpdate> updates{};     // dynamic objects only
};
struct WriteInput {
    std::uint32_t sample_rate = 0;
    std::vector<WriteChannel> channels;
};
std::expected<iclforge::adm::AdmDocument, BridgeError> write(const WriteInput& input);
```

**`BridgeResult`** has one array for each property. Thus you can give `paths` directly to `iclforge::objects::oba::evaluate_placements`.

**The limit of 15 objects.** `object_slot_count()` is a maximum of 15. TS 103 420 §8.3.2.2 permits 16, and the LFE is always the 16th. Thus a 9.1.6 bed (15 speakers and an LFE) is correct, with a `channel_count()` of 16. `build()` and `build_iab()` refuse a larger master with `kTooManyChannels`, but you can give a higher `max_objects`. See [Masters with more objects than a stream](#masters-with-more-objects-than-a-stream).

**`sample_rate`** is the value from the file. Your program changes it to `iclforge::ac3::SampleRate`, and refuses a rate that the encoder does not have.

**The encoder configuration** (`AtmosConfig`), such as `bitrate_kbps` and `dialnorm`, is not in ADM data. `build()` does not give you values for it.

## Tests

| File | What it tests |
|---|---|
| `libs/adm/tests/test_adm_bridge.cpp` | The coordinates, all the block types of §10.3, the errors of `build()`, and the selection of a programme |
| `libs/adm/tests/test_iab_bridge.cpp` | The positions, each code of Table 19, and the zones for all 127 horizontal patterns. Also the `unmapped` texts, the identity between frames, and the time of the keyframes. |
| `apps/forge/cli/tests/test_cli_atmos_adm.cpp`, `test_cli_atmos_iab.cpp` | The `forge` program: the commands `atmos-adm` and `atmos-iab` with a file, and two errors |

The first two files each also have one test of all the steps. It makes a file, parses it, bridges it, encodes it with `AtmosEncoder` and decodes it with `Eac3Decoder`. Then it makes sure that the energy is in the correct channels at the correct time. The tests of the program do the same with the output of `forge`.

---

See also: [ADM / BW64 reading](adm.md) and [IAB reading](iab.md) for the two parsers, and [Spatial & Atmos objects](spatial-and-atmos.md) for the encoder and its coordinates.
