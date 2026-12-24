# Multi-source & assignment

An assignment gives each source channel a destination. The meters, the soundfield, the object list and the `map=` tokens of the command line all
come from these assignments. You can change them in three places, and each one changes the same data:

- the full table on the [Format tab](format-and-channels.md#assignments)
- the **What each sound does** list in step 1 of Guided
- the **Assign** link in the [Input block](loading-a-source.md#01-input), which opens the table.

**AC-4 is different.** With AC-4 and without object mode, Forge encodes one source in its own layout, as `ac4-encode` does. If you add a second
source or an assignment, Forge refuses the encode: *"AC-4 encodes one source in its own layout, as forge ac4-encode takes a WAV file; remove the
other sources and the assignment."* It also refuses a start offset above 0.

In object mode, the table selects the objects for AC-4 and for E-AC-3. See [Objects & motion](objects-and-motion.md#ac-4-objects).

To add more sources, click **+ Add files…**. If the sample rate of a source is different from the first one, Forge resamples it. See
[Loading a source](loading-a-source.md#01-input).

![Two sources loaded, nothing assigned yet: every channel named in the warning, the meters silent](screenshots/source-assignment.png)

## The source list

Each file has a row in the rail, with its name, its number of channels, its duration, its **start offset** and a **Remove** button.

- If you remove the first source, Forge also removes all the other sources and the assignments.
- If you remove a different source, Forge clears all the assignments. An assignment uses the position of a source in the list, and those
  positions change.

The motion of [objects](objects-and-motion.md) stays. It belongs to the source and the channel, and not to a position in the list. If you remove a
source, Forge removes only the objects of that source. When you assign the other channels to objects again, their motion is there. This is also
true if you assign a channel to a different destination and then back to an object.

## Assigning channels

Each source channel has a row (`<file>` · `ch <n>`), with a destination and a trim:

| Destination | What it does |
|---|---|
| **Bed · `<position>`** | Sends the channel to a position of the current layout (`L`, `C`, `R`, `Ls`, `Rs`, `LFE`, `Lrs`, `Vhl`, …). If you send a full-range channel to `LFE` or `LFE2`, Forge applies a 120 Hz low-pass filter. An LFE channel that goes to `LFE` automatically, from one source, does not change |
| **A new object** | Makes an Atmos object. This sets object mode to on, sets the bed to 5.1, and increases the bit rate to a minimum of 384 kbps. See [Objects & motion](objects-and-motion.md) |
| **One object, folded to mono** | For a two-channel source. Makes one mono object from the two channels, with a gain that prevents clipping. A different selection on one of the rows cancels this |
| **Programme 1 / Programme 2** | The two programmes of a [`1+1` dual-mono bed](format-and-channels.md#dual-mono). With 1+1, these and **Nothing** are the only destinations |
| **Nothing** | The channel goes nowhere, and Forge does not show a warning |

The column on the right tells you the result, for example `Carried as a channel`, `An object, placed in the room` or `Deliberately silent`.

**With more than one source**, each channel must have a destination. If not, a warning gives the names of the channels, and Forge refuses the
encode. If two channels have the same destination, Forge adds them.

**With one source**, the destination is **Automatic** until you change it. Forge pans the channels into the bed by direction. You can change one
channel only, for example to make it an object.

**Trim** is a gain from −24 to +24 dB. The default is 0. Forge applies it to the channel in the bed, in the programme or in the object, and the
meters include it. On the command line, it is a suffix in the `map=` token, for example `L@-3.5`. See
[CLI options and grammars](../cli/metadata-options.md).

**Auto-assign by name**, in the heading of the table, gives a position to each channel that does not have a destination. It uses the usual AC-3 layout of
the source. For example, the third channel of a 5.1 WAV file goes to `C`, and a stereo pair goes to `L` and `R`. If the layout does not have a
position, the channel stays without a destination. It does not change the destinations that you set.

## Guided round trip

Step 1 of Guided has the same rows, in **What each sound does**. **Open the full assignment table →** opens the Format tab of Advanced. To go
back, click **Back to guided**. Your changes stay, because the two change the same data.

## Next

[Format & channels](format-and-channels.md): the bed and the other channels that you can assign to.
