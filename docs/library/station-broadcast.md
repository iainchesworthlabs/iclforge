# A worked scene: the station broadcast

[`examples/station_broadcast.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/station_broadcast.cpp) is the largest Atmos example of the library. It is one program that makes a full scene of 115 seconds, with the synthesis, the motion, the mix and the encode. It needs no other files.

- One `ObjectScene` has the automation of each ship.
- The gains in `ObjectPlacement` do the edits.
- `lfe_send` puts the wormhole into the LFE.
- The program encodes the scene two times: with the EMDF container and without it.

The scene is from the title sequence of *Star Trek: Deep Space Nine*, and from a fan edit in which the music comes *from* the station. Each sound has its source in the scene. The anthem is a radio broadcast from the station, and the other events change what you hear of it.

## The cue sheet

The times are from the start of the scene. In the reference videos, the original title sequence starts at 0:01, and the fan edit at about 0:14.

| Cue | Scene | Object work |
|---|---|---|
| 0:00 | A comet moves from left to right | `x` goes from 0.02 to 0.98 across the front of the room |
| 0:02 | The broadcast of the station fades up | Far front centre (0.5, 0.04), gain 0.05: thin, far away and mono |
| 0:14 | The station comes into view | The gain steps to 0.30 |
| 0:26 | A cargo ship flies past | Two objects move together from the rear right: the engine and its radio. At the nearest point, the radio (0.75) is louder than the station (0.30). |
| 0:38 | Cut to a close view of the station | The band-pass filter of the broadcast opens, and its gain doubles. The object is the same, and the mix makes the edit. |
| 0:52 | A runabout leaves the dock and flies overhead | `z` goes to 0.65. A renderer with top speakers uses this height, and the 5.1 bed folds it into the ring. |
| 1:01 | The anthem becomes loud again for the reprise | The full theme starts at 1:01, with its loudest part from 1:19 |
| 1:12 | A second runabout crosses the port side | From the rear left to a dock at the front left |
| 1:24 | A maintenance pod welds on an upper pylon | A static object at the front right, with height |
| 1:43 | The wormhole opens behind the station | A very low core goes almost only to `lfe_send`, the only route to the LFE. Two other objects divide and go up and across the room. The final chord of the music is on the flash at 1:44, as in the original. |
| 1:51 | The wormhole closes | The pitch and the gains go back to the front centre |

There are ten objects with names in one `iclforge::objects::oba::ObjectScene`. Each has its own automation, which the program evaluates at the *end* of each frame. `forge atmos-path` does the same, because the two layers of metadata interpolate to that point. That command reads the same type from a file, and the timeline of the GUI edits it. Thus this scene could also be a JSON file.

## What it adds beyond `atmos_objects.cpp`

- **Motion from a table.** Each object has a table of cues. The distance is in the gains. When a ship is louder than the broadcast, two gain curves cross.
- **Doppler, outside the library.** The example calculates the radial velocity from its paths, and changes the pitch of its oscillators before the encoder. The library does not do this, because the samples are audio and the position is metadata.
- **Two methods for the fallback.** The program encodes the scene with objects (`out.ec3`), and with `emit_object_metadata = false` (`out_bed51.ec3`). The 5.1 mix is the same. The second file is for decoders that validate `emdf_protection` and refuse the full stream ([two limitations](../concepts/atmos-joc.md#two-limitations)).
- **The bed as a file.** `encoder.bed()` is what an older decoder plays. The program writes it as `out_bed.wav`, and an Lo/Ro downmix for headphones as `out_stereo.wav`.

## Running it

```
station_broadcast                          # smoke test: 0:24–0:34 in memory
station_broadcast out [seconds] [wav]      # full render, writes four files
```

To listen immediately, play `out_stereo.wav`, or play the E-AC-3 stream with FFmpeg (`ffplay out_bed51.ec3`). For a consumer device with Dolby decoding, use the `bed51` file.

**The music.** The anthem in the program is a synthesizer cover of the main title of *Deep Space Nine* (Dennis McCarthy). It is the arrangement of seasons 1 to 3. We made it by ear, in C major. It has the solo horn on a pad, the trumpet fanfare, and a final open fifth at the wormhole.

There is no published transcription of the middle section. Thus we composed that part again from the theme.

**The licence.** To distribute a cover, you need the applicable licence in your country. The author of this repository has a separate arrangement for this. If you distribute a fork, you need your own.

**Your own music.** The third argument replaces the cover with a WAV file that you have the rights to. The program mixes the file to mono and resamples it. It plays from 0:02 through the same filters, and thus the cut at 0:38 also applies to it.

---

See also: [Spatial & Atmos objects](spatial-and-atmos.md) for the API of this scene, and [Atmos & JOC](../concepts/atmos-joc.md) for what stays of the object layer.
