# Spatial & Atmos objects

## The spatial object layer

`iclforge/render/spatial.hpp` puts mono sources on the ring of ITU-R BS.775, and renders them to a 5.1 bed. Use it for objects in plain AC-3. The output is a usual 5.1 stream, *without data about the positions*.

```cpp
iclforge::spatial::BedRenderer renderer;
// add_object allocates, so call it before rendering starts.
const std::size_t object = renderer.add_object({.azimuth_deg = 0.0, .gain = 0.7});
```

The renderer operates on blocks of 256 samples, which is the rate of the automation. The gains change linearly in a block. Thus an object that moves does not cause a click. The render functions, `pan_ring` and `pan_direction` do not allocate memory.

```cpp
// One full turn every two seconds.
renderer.set_target(object, {.azimuth_deg = 180.0 * seconds, .gain = 0.7});

// Six writable 256-sample spans into this block of the frame:
// L, C, R, SL, SR, LFE. render_block overwrites them.
std::array<std::span<float>, 6> block_out{};
for (std::size_t ch = 0; ch < 6; ++ch) {
    block_out[ch] = std::span<float>{bed[ch]}.subspan(
        static_cast<std::size_t>(block * iclforge::spatial::kBlockSamples),
        iclforge::spatial::kBlockSamples);
}
const std::array<std::span<const float>, 1> audio{std::span<const float>{source}};
renderer.render_block(audio, block_out);
```

Full program: [`examples/spatial_objects.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/spatial_objects.cpp).

For only the gains, use `pan_azimuth(deg)` or `pan_room(x, y)`. The two use pairs of speakers with constant energy (VBAP on the horizontal ring, Σg² = 1).

There is no `z`, because a 5.1 ring has no height speakers. A high source is on the ring at its azimuth, at its full level. An object goes to the LFE only through `lfe_send`.

## Objects with metadata: `iclforge::ac3::oba::AtmosEncoder`

With `iclforge/ac3/oba/atmos.hpp`, the positions stay in the stream. The output is one 5.1 E-AC-3 stream. The OAMD and JOC data is in an EMDF container in a block skip field (TS 102 366 Annex H). A decoder that does not know this data plays the full 5.1 bed.

```cpp
constexpr int kObjects = 3;
// Object metadata competes with the mantissas for the same frame, so an
// object stream wants more headroom than a plain 5.1 one.
iclforge::ac3::oba::AtmosEncoder encoder{{.bitrate_kbps = 448}, kObjects};
```

```cpp
// Positions are room-anchored per §4.2.1: x 0 at the left wall to 1 at
// the right, y 0 front to 1 back, z -1 at the floor to +1 at the
// ceiling (0 is listener height).
std::array<iclforge::objects::oba::ObjectPlacement, kObjects> placement{};
placement[obj] = {
    .position = {.x = 0.5 + 0.45 * std::cos(angle),
                 .y = 0.5 + 0.45 * std::sin(angle),
                 .z = 0.25 * static_cast<double>(obj)},
    .gain = 1.0,
};

const auto unit = encoder.encode_frame(views, placement);
```

### Extent and rendering constraints

An object can be larger than a point. `ObjectPlacement` also has the size and the rendering constraints of TS 103 420 §5.6.1, and the encoder writes them all to OAMD:

```cpp
placement[obj] = {
    .position = {.x = 0.5, .y = 0.2, .z = 0.4},
    .gain = 1.0,
    // §5.6.1.2 Table 17, each axis in [0, 1]. Table 17 has three shapes and
    // only three: a point source, one value shared by all three axes, and
    // three separate ones - build_payload picks the cheapest that fits.
    .size = {.width = 0.4, .depth = 0.1, .height = 0.4},
    // §5.6.1.5.1 b_object_snap - what ADM calls channelLock: render to the
    // nearest speaker instead of panning between speakers.
    .snap = false,
    // §5.6.1.6 Table 20/21: which horizontal zones the renderer may use,
    // and whether the Top-Bottom zone is in play at all.
    .zone = iclforge::objects::oba::ZoneConstraint::kScreenOnly,
    .enable_elevation = true,
    // §5.5.14 / Tables 40-42: the share of the object's energy spread into two
    // objects along X (§5.2.7), 0 to 1. Quantized to Table 42's values and sent
    // in the extended_object_element, which is written only when an object
    // diverges.
    .divergence = 0.0,
    // §5.6.1.1.18-.20: the position is screen-anchored rather than room-anchored,
    // with screen_factor (1/8 to 1) and depth_factor (1/4 to 2) saying how far
    // the renderer follows the screen.
    .screen_reference = false,
    .screen_factor = 1.0,
    .depth_factor = 1.0,
};
```

**The encoder sends these properties, and does not apply them.** In §4.3, the renderer makes the speaker signals from the size. If the downmix of the encoder also applied the size, the effect would be there two times. Thus the 5.1 bed has each object as a point.

`iclforge::render::LayoutRenderer` applies them, from the `DisplayObject` that `describe_objects` returns. Hearth, the ESP32 player and the AC-4 object rendering of `forge decode` use this renderer. It follows §5.2 and the speaker zones of Table A.7:

| Property | Operation of the renderer |
|---|---|
| **Channel lock** (`snap`, §5.2.5) | The object is in the one nearest speaker at unit gain. This has priority over the size. |
| **Zone constraints** (§5.2.6, Tables 20 and 21) | The renderer does not use the speakers of an excluded zone, and moves the object to the others at the same level. A surround pair is in the back zone in a 5.X layout, and in the side zone in a larger one. `b_enable_elevation` controls the Top-Bottom zone. If no speaker is permitted, the renderer ignores the constraint. |
| **Size** (§5.2.2) | The renderer uses a maximum of 27 points in the volume of `width`, `depth` and `height`. It pans each point, and calculates the mean power. The object is in more speakers, but is not louder. |

A bed channel is always a point without these properties. The renderer does not apply the **divergence** of an object (§5.2.7), but the stream and the report have it. The standard does not give the positions of its two objects.

`Keyframe` has the same four fields. `size` changes gradually between keyframes, as position and gain do (BS.2076-2 §10.3). `snap`, `zone` and `enable_elevation` change only at the next keyframe.

Full program: [`examples/atmos_objects.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/atmos_objects.cpp).

| `AtmosConfig` | Default | Notes |
|---|---|---|
| `sample_rate` | `k48000` | For the `eac3::FrameConfig` of the bed. |
| `bitrate_kbps` | 448 | For each substream. The object data uses a part of the frame, and thus the stream needs more than a plain 5.1 stream. |
| `dialnorm` | 31 | 1 to 31 (§5.4.2.8). |
| `num_bands_idx` | 4 | A position in `oba::joc::kNumBands` (Table 50). More bands use more bits, and do not make the matrix more accurate. |
| `fine_quant` | `false` | The half-step quantizer of §6.3.3.7, with about one more bit for each coefficient. Use it if the objects are almost the same. |
| `fast_mdct` | `true` | The fast MDCT of §7.9.4 for the bed and for the matrix. `false` selects the direct calculation, for tests. In the CLI, this is `fast-mdct=off`. |
| `joc_domain` | `oba::joc::Domain::kQmf` | The domain of the matrix. `kQmf` is the filterbank of §7.1 with 64 complex bands, as in a licensed decoder. `kMdctBand` is an approximation with less calculation. It is about 5 dB worse for each object, and the decoder must use the same setting. In the CLI, this is `joc-domain=mdct`. |

There is a maximum of 16 objects (`oba::joc::kMaxObjects`, TS 103 420 §8.3.2.2). `encoder.bed()` gives the 5.1 bed of the last frame, which an older decoder plays. `encoder.parameters()` gives the matrix before the quantization.

The matrix is the minimum mean-square estimate `M = P Dᵀ (D P Dᵀ + εI)⁻¹`. The encoder made the downmix, and thus knows `D` exactly. For objects with sufficient distance between them, the result is almost exact. `P` is the power of each object in each band, from the QMF of §7.1 ([Which domain the matrix lives in](../concepts/atmos-joc.md#which-domain-the-matrix-lives-in)).

There are two limits, and they are not errors ([Atmos & JOC](../concepts/atmos-joc.md#two-limitations)):

- No calculation can separate objects that have the same direction.
- The decoder of Dolby does not accept these objects as objects.

## Channel-based-immersive (CBI) beds

TS 103 420 also has a second type of programme, with only a *bed*. This is a fixed speaker layout (5.1.4, 7.1.4, 9.1.6) in OAMD and JOC. Its channels have speaker labels and not positions, and `program.dynamic_objects` is 0. The DEE encoder of Dolby makes it with `--input-format cbi_wav`. Most Atmos content that is channel-based uses it ([Atmos & JOC](../concepts/atmos-joc.md#oamd)).

For this, `AtmosEncoder` has a second constructor. It takes a `BedProgram` (the bed of Table 12), and not a number of objects:

```cpp
using iclforge::objects::oba::bed;
const std::uint16_t layout = bed::kLR | bed::kC | bed::kLfe | bed::kLsRs |
                             bed::kTflTfr | bed::kTblTbr;  // 5.1.4
iclforge::ac3::oba::AtmosEncoder encoder{{.bitrate_kbps = 448}, iclforge::ac3::oba::BedProgram{.bed = layout}};
```

Use `encode_bed_frame`, and not `encode_frame`. There is no `ObjectPlacement`, because the label gives the position (TS 103 420 §5.5.9). Give one span for each channel, in the sequence of `iclforge::objects::oba::bed_labels(layout)`, with the LFE in its position there:

```cpp
// channels.size() == iclforge::objects::oba::bed_channel_count(encoder.program()).
const auto unit = encoder.encode_bed_frame(channels);
```

**The downmix.** Each channel other than the LFE goes to the ring of five channels at the position of its speaker, and JOC reconstructs it. L, C, R, Ls and Rs have unit gain. The others (Lb and Rb, the height pairs, Lw and Rw) have a small constant attenuation. This is our own selection (`kExtensionDownmixScale` in `atmos.cpp`), and a JOC decoder removes it exactly. The LFE goes directly to the LFE of the bed, and is not a JOC object (§6.3.2.2).

**The sequence of the channels.** We compared it with real DEE streams for the three layouts, in `libs/ac3/tests/oba/test_dee_joc_fixture.cpp`. For 9.1.6, the sequence of Table 12 is different from the input sequence of a production tool. The wide channels are last in the bed, but come after the rears at the input. The objects of the decoder have the labels of the bed.

In the CLI, use `forge atmos-cbi` ([CLI commands](../forge/cli/commands.md)).

## Getting the objects back: `oba::joc::reconstruct`

If a frame has JOC, `Eac3Decoder` puts the audio of the objects in `DecodedSubstream::object_audio`. `DecoderConfig::joc_domain` selects the domain, with `kQmf` as the default. The audio of the objects is **later than the bed**:

```cpp
// 256 samples of encode+decode, plus the JOC transform pair's own delay.
const int delay = 256 + iclforge::objects::oba::joc::reconstruction_delay(config.joc_domain);
```

`oba::joc::reconstruction_delay()` returns 576 for `kQmf` (the window of 640 taps less one step of 64 samples), and 256 for `kMdctBand`. Always use this function, and not a constant. If you compare the objects with the source and the shift is incorrect, the result is wrong, but can look correct.

You can also use the filterbank separately: `iclforge::dsp::QmfAnalysis` and `QmfSynthesis` in `iclforge/dsp/qmf.hpp`. It has 64 complex bands, one time slot for each 64 samples, and perfect reconstruction.

## Scripted motion: `iclforge::objects::oba::motion`

`AtmosEncoder::encode_frame` takes a new `ObjectPlacement` for each call. `iclforge/objects/motion.hpp` calculates it from a path and a time:

```cpp
// A closed-form orbit - evaluated exactly rather than decimated into
// keyframes, so it stays an exact circle.
const auto orbit = iclforge::objects::oba::make_orbit_path(/*rate_hz=*/0.5, /*phase_rad=*/0.0,
                                             /*height=*/0.5, /*gain=*/0.6, /*lfe_send=*/0.0);

// Sparse authored points, linearly interpolated between neighbours and held
// at the ends rather than extrapolated.
auto keyframed = iclforge::objects::oba::KeyframePath::create({
    {.time_s = 0.0, .position = {.x = 0.0, .y = 0.5, .z = 0.0}, .gain = 0.0},
    {.time_s = 0.8, .position = {.x = 0.5, .y = 0.9, .z = 0.0}, .gain = 0.8},
    {.time_s = 1.6, .position = {.x = 1.0, .y = 0.5, .z = 0.0}, .gain = 0.0},
});
```

```cpp
// One call per frame gets every object's placement at that instant, in
// path order - exactly the span encode_frame() wants.
const auto placement = iclforge::objects::oba::evaluate_placements(paths, seconds);
const auto unit = encoder.encode_frame(views, placement);
```

Full program: [`examples/scripted_object_motion.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/scripted_object_motion.cpp).

`ObjectPath` is a `std::variant` of the two types, with one `evaluate(time_s)`. It is for one object. The orbit of `forge atmos` and the `atmos` mode of `live` use it. For more than one object with a file, use `ObjectScene`.

## The scene: `iclforge::objects::oba::ObjectScene`

`iclforge/objects/scene.hpp` describes a full *scene*. It has objects with names, a bed, the automation, and a file format. `forge atmos-path`, the timeline of the GUI and the station broadcast example share it.

A scene has **only metadata**. It tells you the position of an object at a time. The encoder makes the audio of the bed from it. For a render that is adapted to a room, use a program such as [Cavern](https://github.com/VoidXH/Cavern). `Orientation` turns the scene before the encoder gets it, and the bitstream is that of a usual scene.

```cpp
using iclforge::objects::oba::Interpolation;
auto built = iclforge::objects::oba::ObjectScene::create({
    {.name = "flyby",
     .automation = {{.time_s = 0.0, .position = {.x = 0.0, .y = 0.5, .z = 0.5}, .gain = 0.6,
                     .interp = Interpolation::kSmooth},
                    {.time_s = 1.5, .position = {.x = 0.5, .y = 0.1, .z = 0.5}, .gain = 0.6,
                     .interp = Interpolation::kSmooth},
                    {.time_s = 3.0, .position = {.x = 1.0, .y = 0.5, .z = 0.5}, .gain = 0.6}}},
});
const auto& scene = *built;

std::vector<iclforge::objects::oba::ObjectPlacement> placement(scene.object_count());
scene.evaluate_into(seconds, placement);        // allocation-free, once per frame
const auto unit = encoder.encode_frame(views, placement);
```

Full program: [`examples/scripted_object_motion.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/scripted_object_motion.cpp).

### Interpolation and ramp semantics

Each point sets how the object moves to the next point:

| `Interpolation` | Between two points |
|---|---|
| `kHold` | A step. The value stays until the time of the next point. Use it to turn a gain on or off, or for an immediate move. You can hear a step in the position as a click. |
| `kLinear` (default) | A straight line for each value. `KeyframePath` does the same, and thus an older keyframe file gives exactly the same values. |
| `kSmooth` | `f*f*(3-2f)`: the value starts and stops gradually. Use it where you can hear the corners of a straight line. |

Before the first point and after the last, the value stays constant. An object with one point never moves.

Calculate the position at the **end** of the frame. `AtmosEncoder` moves its bed from the last placement to the new one during the frame, and arrives at the new one at the end.

### Orientation

`Orientation` turns the full scene around the centre of the room, in the output of `evaluate()`:

- The angles are in radians, and `orientation_from_degrees()` converts them.
- The sequence is yaw, pitch, roll. A position outside the room moves to its limit.
- A positive yaw turns the scene clockwise, as you see it from above. A positive pitch lifts the front, and a positive roll lifts the right.
- If all the angles are zero, the positions do not change by one bit.

```cpp
scene.set_orientation(iclforge::objects::oba::orientation_from_degrees(90, 0, 0));  // front wall → right wall
```

### The live half: `SceneCursor`

`SceneCursor` is the same timeline, but an external source can replace the position of an object while the program runs. `forge live positions=` has three live sources: OSC (the next section), a MIDI input and a game controller. The last two are in the audio library of the applications, and they give the same updates as OSC. On Android, the application passes the MIDI bytes and the controller events to the library ([Direct control](../platforms/android.md#direct-control-objects-that-stay-where-you-put-them)).

```cpp
iclforge::objects::oba::SceneCursor cursor{std::move(scene)};
cursor.push({.object = 0, .placement = {.position = {.x = 0.75}, .gain = 0.9}});
cursor.sample_into(seconds, placement);   // overridden objects report the pushed value
cursor.release(0);                        // back to the authored timeline
```

The last value is the one in use, and the cursor calculates no values between two updates. A controller has a different rate from the frames, and `AtmosEncoder` already makes the movement smooth. The orientation of the scene also applies to these positions.

### The OSC wire form

`iclforge/objects/scene_osc.hpp` reads updates from OSC messages, for example from a show controller or a DAW. It gives them to `SceneCursor` during a session. It reads one UDP packet, and returns zero or more updates. Add each to the present placement of its object:

```cpp
// Stands in for one UDP datagram addressed to /object/0/xyz, as a show-
// control rig configured to speak this project's convention would send
// it.
const auto datagram = osc_xyz_message("/object/0/xyz", 0.9F, 0.1F, 0.5F);
```

```cpp
iclforge::objects::oba::OscParseStats stats;
for (const auto& update : iclforge::objects::oba::parse_osc_packet(datagram, &stats)) {
    if (update.release) {
        cursor.release(update.object);
        continue;
    }
    // The merge that keeps this object's authored gain (0.7 above)
    // rather than resetting it to a default-constructed placement's
    // 1.0 - see apply()'s own header comment for why this step exists
    // and cannot be skipped in favour of pushing `update` directly.
    const auto base = cursor.scene().evaluate(update.object, 0.0);
    if (const auto merged = iclforge::objects::oba::apply(update, base)) {
        cursor.push({.object = update.object, .placement = *merged});
    }
}
```

Full program: [`examples/osc_object_control.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/osc_object_control.cpp).

The addresses must be exact, because the OSC patterns (`?`, `*`, `[]`, `{}`) are not available. `<n>` is the number of the object, from 0:

| Address | Type tag | Meaning |
|---|---|---|
| `/object/<n>/xyz` | `,fff` | The position in the room (§4.2.1): x and y from 0 to 1, and z from -1 to 1. |
| `/object/<n>/gain` | `,f` | The linear gain, as in `ObjectPlacement::gain`, and not dB. |
| `/object/<n>/lfe` | `,f` | The linear LFE send. |
| `/object/<n>/release` | `,` (no args) | Call `SceneCursor::release(object)`. The object goes back to its timeline. |

**Always use `apply()`.** `SceneCursor::push()` replaces the *full* placement. If you push an update that has only a position, the gain becomes 1.0 and the LFE send becomes 0. `apply()` puts the update on a *base* placement, usually `cursor.scene().evaluate(object, time_s)`. The other fields then stay as they are.

**`apply()` does not use the position of the base.** `ObjectScene::evaluate()` already turned that position by the `Orientation`, and `SceneCursor::sample_into()` turns a pushed position again. Thus, if an update has only a gain or an LFE send, and the object did not get a position before, `apply()` returns `std::nullopt`. Keep this update, and apply it when a position arrives.

This header has no sockets, threads or I/O. It has a fuzz test (`libs/objects/fuzz/fuzz_osc_parse.cpp`) and unit tests (`libs/objects/tests/test_scene_osc.cpp`). The UDP receiver is `iclforge::audio::LivePositionSource`, which is not in the installed library ([Using the libraries](index.md)). For an example with a real socket, use `forge live mode=atmos positions=osc:[<bind>:]<port>`.

### The serialised form

`to_json()` writes a scene, and `scene_from_json()` reads it. The format is JSON and not YAML, because the library has its own reader. RFC 8259 is small, and thus the reader is complete. A part of YAML is not compatible with other YAML tools.

```json
{
  "iclforge_scene": 1,
  "orientation": { "yaw_rad": 0, "pitch_rad": 0, "roll_rad": 0 },
  "objects": [
    {
      "name": "flyby",
      "bed": [],
      "automation": [
        { "t": 0, "x": 0, "y": 0.5, "z": 0.5, "gain": 0.6, "lfe": 0, "interp": "smooth" }
      ]
    }
  ]
}
```

- **Numbers** have the shortest decimal form that gives the same `double`. Each point is on one line, and the sequence of the fields is constant. Thus a version control system shows only the real changes.
- **An unknown field is an error.** If the reader ignored an incorrect name such as `"gian"`, the gain would be 1.0 without a message. The version in `iclforge_scene` is for future formats.
- **`orientation`** also accepts `yaw_deg`, `pitch_deg` and `roll_deg`, but not the two units for one axis.
- **`bed`** has the labels of TS 103 420 Table 12: `"lr"`, `"c"`, `"lfe"`, `"ls_rs"`, `"lb_rb"`, `"tfl_tfr"`, `"tsl_tsr"`, `"tbl_tbr"`, `"lw_rw"` and `"lfe2"`. An empty list is a dynamic object.

**The older keyframe text.** `scene_objects_from_keyframe_text()` and `to_keyframe_text()` read and write the columns of `forge atmos-path` ([CLI commands](../forge/cli/commands.md)). `read_scene()` and `scene_from_text()` accept the two formats. If the first character is `{`, the text is JSON.

**Missing objects.** A keyframe file can have the objects 0 and 2, and not 1. Your program must select what object 1 does. For example, `atmos-path` puts it in the centre of the room, and `atmos-encode` keeps the static position of that channel. Thus `read_scene()` returns a `SceneContents` with the empty positions. Fill them, and then call `ObjectScene::create`.

If you do not need this, use `scene_from_text()`.

### Not in the C API or the Python bindings

The two bindings have `AtmosEncoder`, but not `ObjectScene`. Their interfaces will become stable, and we do not want an experimental type there. A part of the type is also of no use, because a program could load a scene but not calculate its positions. In these languages, read and write the JSON, and give the placements to the encoder.

`forge atmos-path`, the scene option of `atmos-encode`, the export of the GUI and the [station broadcast](station-broadcast.md) scene use this layer.

### The same authoring for AC-4 objects

The [AC-4 object encoder](ac4.md#encoding-objects) takes the PCM and an `iclforge::ac4::ObjectProperties` for each object. It reads no scene format. The applications use the layers on this page, and the bridges for ADM and IAB. They make one metadata update for each frame (`apps/shared/media/src/ac4_objects_core.hpp`). These are `forge atmos-encode`, `atmos-adm` and `atmos-iab` with `codec=ac4`, and the encoder page of Forge GUI. `ObjectScene`, `motion.hpp` and `AtmosEncoder` do not know AC-4.

## Objects-or-nothing: `AtmosConfig::emit_object_metadata`

This field selects if the stream has the EMDF container with OAMD and JOC. It is on by default. A decoder that knows objects plays them, and a decoder that ignores the container plays the 5.1 bed.

Some decoders **examine** `emdf_protection` ([Object signing](../concepts/object-signing.md)). If the tag is not correct, such a decoder can refuse the full stream. For such a decoder, turn the container off. The stream then has only the 5.1 bed. You must select one of the two, because a stream cannot have the two behaviours.

```cpp
iclforge::ac3::oba::AtmosEncoder encoder{{.bitrate_kbps = 448, .emit_object_metadata = false}, kObjects};
```

This also removes the object marker of TS 103 420 §8.3.1 from `addbsi` (`flag_ec3_extension_type_a` and `complexity_index_type_a`). If it stayed, the stream would announce objects that it does not have. These use the marker:

- `ScannedStream::oba_complexity_index`, from `iclforge::ac3::io::scan`
- the Atmos extension of the `dec3` box, from `iclforge::ac3::io::build_codec_config_box`
- the `CHANNELS="<N>/JOC"` attribute in the HLS playlist of `forge fmp4`
- the "Dolby Digital Plus + Dolby Atmos" text of FFmpeg.

Full program: [`examples/atmos_fallback.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/atmos_fallback.cpp). It encodes the same objects with and without the container, and decodes the two as a 5.1 bed.

The size of the stream does not change, because the bit rate is constant. Without the container, the bed gets the remaining bits. Thus the two beds are almost the same, but not bit for bit.

---

Refer also to:

- [Encoding E-AC-3](encoding-eac3.md), for the stream that contains the objects
- [Object signing](../concepts/object-signing.md), for decoders that examine the tag
- [A worked scene: the station broadcast](station-broadcast.md), for a complete scene of 115 seconds
- [ADM → Atmos bridging](adm-bridge.md), for the beds and objects of an ADM BWF master.
