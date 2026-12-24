# Choosing the speaker layout of a sink

The **layout** of a Hearth sink gives the speakers that it plays to, one for each output slot of its DAC. It is a name, such as `2.0`, `5.1`, `7.1.4` or `9.1.6`. It can also be a list, such as `L,R,C,LFE,Ls,Rs`, for a DAC with its outputs in a different sequence.

The setup of the I2S output and the chip set which layouts a board can use. The board tells you which layouts it accepts, and why it refuses the others. The screen (Preferences), the web page of the device and the REST routes give the same answer.

## What a board can take

| What sets the limit | Where you set it | Effect |
|---|---|---|
| The slot width, 16 or 32 bits | **Slot width** on the page, or `PUT /slot-width` | On an ESP32-S3 or ESP32-C6, a TDM frame is 128 bits: four 32-bit slots or eight 16-bit slots. On an ESP32-P4, it is 512 bits: sixteen or thirty-two slots. On an ESP32-P4 before revision v3.0, it is 256 bits: eight or sixteen slots. |
| A second I2S line | **Wiring** on the page, or `PUT /wiring` (ESP32-S3 only) | Doubles the slots. A DAC must be connected to the second data pin. |
| The build | Fixed | The ESP32-C6 build decodes streams with a maximum of two channels |

The slot width and the second line must agree with the DAC. You can change them while nothing plays, and the list below then changes.

## The list

`GET /layout-options` lists thirteen layouts: `1.0`, `2.0`, `2.1`, `5.0`, `5.1`, `5.1.2`, `7.1`, `5.1.4`, `7.1.2`, `7.1.4`, `9.1.2`, `9.1.4` and `9.1.6`. Each has one of these results:

- **supported:** the board accepts it, and there is a test of a play of this width in real time on this type of board.
- **with limits:** the board accepts it, but there is a condition, and a sentence gives it:
    - The build decodes fewer channels than the layout has.
    - The layout needs the second line, for which there is no recorded test with a DAC on each line.
    - A test showed that a stream of this width was too slow.
    - There is no recorded test of this width on this type of board. The text is then "Not verified", which does not mean that it fails.
- **unavailable:** the board cannot play it, and a sentence tells you why. For example: "7.1.4 needs 12 slots; this board's output carries 4 (32-bit slots, one line). 16-bit slots and a second line would carry 16." The `fix` field gives the setting that changes this: `slot-width`, `second-line`, `slot-width-and-second-line`, or `hardware` if no setting does.

```bash
curl http://hearth-1a2b3c.local/layout-options
```

**The same result applies in each place.** `PUT /layout` refuses an unavailable layout with `409` and the same sentence. For a layout with a limit, it answers `ok` and then the limit. The screen and the page show the same layouts in grey, with the same sentences.

## What each board offers

This table shows the result with the initial settings of each board. The host tests of the project examine each board below with the layout parser and the rule of the board.

| Board | Setting | Slots | Result |
|---|---|---|---|
| ESP32-S3 N16R8 | 32-bit slots, one line | 4 | `1.0` and `2.0` are supported, and `2.1` is not verified. `5.0` to `7.1` need 16-bit slots. `5.1.4` and wider need 16-bit slots and a second line. |
| ESP32-S3 | 16-bit slots, two lines | 16 | It accepts each layout. There is a test of `2.0` only. Layouts with more than eight slots need the second line. |
| ESP32-C6 | 16-bit slots, one line | 8 | `1.0` and `2.0` are supported. Layouts up to `7.1` have the two-channel limit of the build. Wider layouts are unavailable, and no setting changes this. |
| ESP32-P4 before v3.0 | 32-bit slots | 8 | `1.0` and `2.0` are supported. `2.1` to `7.1` are not verified. Wider layouts need 16-bit slots, which give 16 slots. |
| ESP32-P4 v3.x (the P4X kit) | 32-bit slots | 16 | All thirteen are supported. A 5.1 stream at `9.1.6` used sixteen slots in real time without an underrun. |

A test here is a play in the board suite without an underrun. It is not a listening test.

## On the screen

A board with a screen has **Speaker layout** in the Sound group of Preferences. It shows the current layout in words, and a **Change** button. The button opens a sheet with two methods:

- **Quick picks** shows the usual layouts in two groups: *Around you* (`1.0` to `9.1`) and *With heights* (`5.1.2` to `9.1.6`). If the board cannot use a layout, it is grey. Touch it to see why.
- **Build yours** asks how many speakers are around you, how many subwoofers and how many height speakers there are. It also asks if the height speakers are high or in the ceiling.

The sheet shows the room of the selected layout adjacent to the buttons. **Apply** and Cancel are always on the screen, because only the buttons scroll.

![The Speaker layout sheet on the P4X kit's 1024 by 600 screen, Quick picks: 7.1.4 chosen and in use, its room drawn beside the buttons](screenshots/p4-panel-layout-quick-kit.png)

![Build yours on the kit, at the widest the grammar has: nine around you, one subwoofer and six heights in the ceiling, the room of sixteen speakers beside them](screenshots/p4-panel-layout-build-kit.png)

The board plays speakers **in the ceiling** as directly above you. It plays **high** speakers, on the wall or up-firing, all in the same way, because the renderer has one upper level. The sheet does not have small speakers with bass management, because a layout name cannot give them. Use a speaker list for these, through the route or the web page.

The next picture shows the sheet on an ESP32-S3 with four slots. The top of the sheet tells you what the board can carry, and a touch on a grey layout shows the reason.

![On an ESP32-S3 that carries four slots, a touch on the greyed 5.1: it needs 6 slots, the output carries 4, and 16-bit slots would carry 8](screenshots/p4-panel-layout-unavailable-s3.png)

On a smaller display, the room is at the end of the part that scrolls.

![The sheet on a 480 by 320 screen](screenshots/p4-panel-layout-small.png)

While music plays, Apply asks you first, because the sink opens again and the audio stops for a moment. If nothing plays, the change applies immediately.

![The question asked while a stream plays: Changing the speakers makes the music drop out for a moment. Change to 1.0? Change or Cancel](screenshots/p4-panel-prefs-layout-confirm.png)

## Changing the layout

`PUT /layout` with a name or a list sets the layout, and the board keeps it after a restart. The effect on a stream that plays depends on its source:

| Source of the stream | When the new layout applies |
|---|---|
| A Sendspin server that sends no layout, such as Music Assistant | At the next chunk |
| A Sendspin server that sends a layout, such as Hearth | The layout of the server applies to its stream |
| `POST /play` | At the next play |
