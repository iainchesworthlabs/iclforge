# Objects & motion

The Objects tab is in Advanced and Expert. In Guided, step 4 (**Movement**) changes the same settings. If you do not know the terms bed, JOC and OAMD, read [Atmos and JOC](../../concepts/atmos-joc.md) first.

To make objects, set **Encode as Dolby Atmos objects** to on. The tab then shows `on`:

![Objects mode on: room plan and elevation, object list, motion timeline](screenshots/objects-tab.png)

Object mode changes the format:

- **The codec** is E-AC-3 (the default) or AC-4. AC-3 cannot carry objects.
- **With E-AC-3**, the stream has a 5.1 bed with JOC and OAMD data. You cannot change the bed. The strip above the tabs shows `E-AC-3 · 5.1 bed + <n> objects · … · .ec3`.
- **With AC-4**, the stream has [AC-4 objects](#ac-4-objects).

If the bit rate for E-AC-3 is less than 384 kbps, a note appears: `Objects over a 5.1 bed want 384 kbps or better`. The metadata and the audio share the same frame. Click **Set it** to correct the bit rate.

## Objects come from the assignments

The [assignment table](source-assignment.md#assigning-channels) selects the channels that become objects. If you did not assign a channel, each source channel becomes an object. After you assign one, only the table
applies:

- **A new object** makes a dynamic object. You can put it in the room and move it.
- **A bed position** makes a static object at that speaker. In a JOC stream, the bed comes from the objects. Thus a bed channel is the same as an object that stays at the speaker. The LFE position uses
  only the LFE send.
- **Nothing** removes the channel.

The maximum is sixteen objects (TS 103 420), and the LFE of the bed is one of them. Forge refuses an encode with more, and tells you the number.

If there are no objects, the list tells you, and has an **Open assignments** button. **Add an object** and **Change what feeds them →** also open the table.

In Guided, two buttons change the table for you. **Everything moves** makes each channel an object. **Keep the bed, add movers** makes objects only from the channels without an assignment. You can then change the table.

## Sounds available, room plan, elevation, object list

- **Sounds available** shows each source, for example `orbit51.wav · 6 ch · in use`. **Import audio…** adds a file. **Add live input** changes the rail to Live capture. **Change →** opens the assignment table.
- **Room — plan** shows the room from above, with the front at the top. Drag in the view to put the selected object in a position.
- **Room — elevation** shows the room from the side. The horizontal axis is the *depth*. You can change y and z here, but not x. The view shows the ceiling, the ear level, the floor and the speakers of the bed. The selected object
  shows its height, for example `obj n · z 0.NN`.
- **Objects** has a row for each object: the number, the **Sound** (its source channel), X/Y/Z, the path, the LFE send and the number of keyframes.

If an object has a path, a drag changes only its *idle* position, and not the path. A note below the room tells you this.

**Height changes the metadata, and not the bed.** A 5.1 bed has no speakers above you. Two objects in the same direction, at different heights, are the same in the bed. Only the object data is different.

The path of an object is `static`, the name of a preset, or `<n> keys` for your own path. The line with the count shows how many objects you can use, for example `4 of 13 objects · 2 pinned to the bed`.

**LFE send** (0.00 to 1.00) sends the selected object to the LFE channel. This is the only way to that channel, because panning does not use it.

The number of an object can change when you change the assignments. Its motion does not change, because the motion belongs to the source channel. If you remove a different source, the motion of the other objects stays
([Multi-source & assignment](source-assignment.md#the-source-list)).

## Motion

The timeline shows a band for each source and a lane for each object. The squares in the lanes are the keyframes.

**Forge calculates the length of the timeline.** It is the largest `offset + duration` of the sources. If there is no source with a duration, it is 8 s.

- **To move the playhead**, click or drag on the timeline. This pauses the preview.
- **To add a keyframe**, double-click a lane, or click **Add key**. The keyframe has the current position of the object. Its gain is `0.7/√n`, which is the same as for an object without a path. Thus the level does not change.
- **To move a keyframe in time**, drag it. If you put it on a different keyframe, it replaces that one.
- **To remove a keyframe**, right-click it, or select it and click **Delete key**.
- **To hear and see the motion**, click **Preview**. Forge plays the 5.1 bed of the Atmos encoder in real time. The views and the playhead follow the audio clock.

### Zoom, pan and snap

At first, the timeline shows the full length. To zoom, turn the mouse wheel, or click **+**, **−** or **Fit**. The maximum is 40×. To pan, drag the strip above the lanes.

Keyframes and source bands snap to the marks: 1 s, or 0.1 s when you zoom in. The minimum is 32 ms, which is one OAMD frame (1536 samples at 48 kHz). The format cannot carry more detail.

### Per-source offsets and keyframe timing

Each source has a **band** at the top of the timeline, from its start offset to its end. To change the offset, drag the band, or change **Start offset** in [the rail](loading-a-source.md#01-input). The offset is silence before the audio, as with the
`offset=` token of `forge` ([CLI options and grammars](../cli/metadata-options.md)).

**The time of a keyframe is the time in the programme.** When you drag a band, the keyframes do not move. To move the keyframes of that source together with it, hold **Shift** while you drag. No keyframe goes before 0.

### Trajectory presets

Step 4 of Guided has these presets:

| Preset | Motion |
|---|---|
| *Stay put* | none |
| *Circle the room* | one circle each eight seconds |
| *Lift overhead* | from the floor to the ceiling and back each eight seconds |
| *Place them myself* | opens this tab |

A preset makes usual keyframes, so you can change them on the timeline. For a file, the preset repeats full cycles to the end of the programme. In a live session, it repeats until you stop.

### Export paths

**Export paths…** writes the motion of each dynamic object to a file for `forge atmos-path` and `atmos-encode`. An object without a path has one keyframe at time 0. The name of the file selects the format:

- **`.json`** writes an `iclforge::objects::oba::ObjectScene`. It has the names of the objects, the interpolation of each segment, and the orientation of the scene. See
  [Spatial and Atmos objects](../../library/spatial-and-atmos.md#the-serialised-form).
- **Other names** write columns of text: `object_index time_s x y z gain lfe_send`, with one line for each keyframe.

`forge` reads the two formats, and identifies them by the first character. In the JSON format, a channel that is part of the bed becomes a silent object in the centre of the room. Thus the numbers of the other objects stay correct.

After the export, the `atmos-encode` line in the command bar includes the file. You can then make the same motion from the command line. See [`atmos-encode`](../cli/commands.md).

### Signed output

The Atmos output of the Forge GUI has no signature. To get a signed file, export the paths and run the `forge atmos-encode` command from the command bar, with `sign-objects` and a key:

```bash
forge atmos-encode in.wav out.ec3 448 0 paths.json sign-objects signing-key=/path/to/key
```

Use the source, the bit rate, the object count, the paths, `src=` and `map=` from your command bar. You cannot add a signature to an existing file. See [Object signing](../../library/signing.md).

**Author a path** and **Drive it live** (top right) are the two ways to make motion. For live motion, start a [live session](live-session.md) and drag the objects in the room.

For developers: the timeline uses `Keyframe` and `KeyframePath` for each object, and `ObjectScene` for the scene. See [Spatial and Atmos objects](../../library/spatial-and-atmos.md).

## AC-4 objects

To write AC-4 objects (ETSI TS 103 190-2):

1. Select AC-4 on the Format tab.
2. Set the switch on the Objects tab to on.

The strip above the tabs shows `AC-4 · <n> objects · … · .ac4`. The assignments, the room, the timeline, the presets and **Export paths…** operate as they do for E-AC-3.

The **AC-4** tab has these controls:

| Control | `forge atmos-encode … codec=ac4` option | Default |
|---|---|---|
| Coding: A-JOC, or direct-coded object substreams | `coding=ajoc`, `coding=direct` | A-JOC |
| dialnorm, in whole dB from 1 to 31 | `dialnorm=` | 31 |
| CRC on each raw sync frame | `crc=off` (raw stream only) | on |

A-JOC codes a downmix, and the matrices that make the objects from it. Direct coding sends each object as its own channel. The other controls of the tab do not apply to objects, so they are off or do not appear. The frame rate is native, and the rate mode is
constant.

**The limits.** The frame has 2 048 samples, with one position for each object. The maximum is 64 objects, and one of them can be the LFE. The Objects tab shows the count, for example `<n> of 64 objects`. The page tells you before you start if Encode will refuse one of
these:

- a container that is not a raw stream or MP4
- more than 64 objects, more than one LFE, or only an LFE
- a measured dialnorm, or a value that is not a whole number from 1 to 31
- a source that Forge resampled, because no command line can repeat this.

Encode also refuses these, with the reason from the encoder:

- a keyframe with a gain that is not from +15 to −49 dB, or silence
- a keyframe with a position that is not in the room
- a bit rate that is too low for the number of objects.

**The objects.**

- A channel that you assign to **an object** is a dynamic object. The fold to mono and the trim apply.
- A channel that you assign to a speaker is an object at the position of that speaker, at unity gain. The positions come from the polar coordinates of ADM (the left speaker is at 0.25, 0.067).
- A channel that you assign to an LFE is the LFE object. There is no LFE send in AC-4.
- There is no bed. The meters show the objects in 5.1.

**The command.** The command bar shows one command:

`forge atmos-encode <source> out.ac4 <kbps> <objects> <name>-paths.json [src=… map=… offset=…] codec=ac4 [coding=direct] [dialnorm=…] [crc=off]`

For MP4, the output is `out.mp4`. Forge writes `<name>-paths.json` adjacent to the stream. With the sources and this file, the command writes the same bytes as the window, because the two use the same code
(`apps/shared/media/src/ac4_objects_core.hpp`). The Qt Quick tests examine this for a raw stream, an MP4 file, and a run with two sources.

**What is not possible with AC-4:**

- a live session with AC-4 objects
- AC-4 objects from the Movement step of Guided, which writes E-AC-3
- a preview of the AC-4 stream. **Preview** uses the 5.1 bed of the E-AC-3 encoder, with the first fifteen objects. To examine the file, use Open stream or Inspect objects.
- an ADM BWF or IAB master as the source. Use `forge atmos-adm` or `atmos-iab` with `codec=ac4`.

## Next

[Live capture & session](live-session.md): objects from a live source.
