# The room

On the Room page, you make an application into an object. This page explains the list and the views, how to place
an application, the ten slots, and the keys.

[The signal path](signal-path.md) explains which stream Crucible sends.
[Keyboard and screen readers](accessibility.md) gives all the keys, the focus order and the announcements.

## The shape of the page

The page has six blocks with numbers.

| Block | Position | What it contains |
|---|---|---|
| **01 APPLICATIONS** | left rail | the applications that Crucible can find, and the rule for the list |
| **02 ROOM** | centre | the plan and the elevation, or the 3D view, and the card of the selected application |
| **03 BED** | centre, below | a chip for each application that you did not place |
| **04 SIGNAL PATH** | right rail | the three stations, and the button that changes the default output |
| **05 SIGNING** | right rail | if there is a key, and the name of its file |
| **06 LYRICS** | right rail, below | the lyrics of the selected application, and the current line |

![The Room page: the applications list, the plan and elevation views with two applications placed, the bed, the signal path and the signing card](screenshots/crucible-room.png)

*Hearth is in slot 1 (front left, high) and Microsoft Edge is in slot 2 (rear right, ear level). This computer has
no silent device, and the signal path shows a warning.*

Press `Ctrl+1` to go to this page. The header of the window shows the signal path in one line. The status strip shows
the counters and the Start/Stop button.

## 01 The applications list

**The list is not the same on each platform.** The line below the list gives the rule of the platform.

- **Windows:** the list shows each application that has a window. An application without audio is grey until it plays.
  The windows and tabs of a browser are one entry.
- **Linux:** the list shows an application while it plays. PipeWire gives it a stream when its sound starts, and
  removes the stream when its sound stops.
- **macOS:** the list shows an application while macOS holds sound open for it. The application is grey while it makes
  no sound. There is no recorded run on a Mac.

On each platform, an application that you placed stays in the list while it runs.

The applications with sound are first. Next are those with a session but no sound, and then those without a session.
Each group is in the order of the names. The list can thus change its order while you look at it, but your selection
stays on the same application.

Each row shows these items:

- the icon of the application, or a letter if there is no icon
- its name, and a tag: **placed** or **full-screen**
- a level bar from −60 to 0 dBFS
- a line of details. For an application that you placed, it is the slot and the position, for example
  `slot 3 · 0.85, 0.15, +0.00`, or `slots 3+4` for a split pair. For one in the bed, it is `bed` and the reason:
  `full-screen`, `no audio`, `idle`, `no tap` or `background`.

Two settings select which applications are in the list: applications with no audio, and background processes with no
window. See [Settings](settings.md#06-behaviour).

## 02 The room: plan and elevation

Three numbers give a position:

| Axis | From | To |
|---|---|---|
| **x** | 0, the left of the room | 1, the right |
| **y** | 0, in front of you | 1, behind you |
| **z** | −1, the floor | +1, the ceiling. 0 is ear level |

The **plan** shows the room from above, with the front at the top. You are the diamond in the middle. The small squares
are the five bed speakers: L, R, C, Ls and Rs.

The **elevation** shows the room from the side, with the front at the
left and the ceiling at the top. The line through the middle is ear level. A line from each marker to ear level shows
its height.

If there is space for 240 px for each view, the two are adjacent. If not, one is above the other. The maximum is 560 px.
In a narrow window, the room becomes smaller. In a short window, the centre column and the right rail scroll separately,
and **06 LYRICS** is at the bottom of the rail.

**To move an application, drag its marker.** The engine gets the position while you drag.

- In the plan, you change x and y. The height does not change.
- In the elevation, you change the depth and the height. The left-right position does not change.

If the engine moves a marker, the marker moves smoothly for 90 ms.

**To place an application, drag its chip from the bed into a view.** In the plan, it goes to that position at ear level.
In the elevation, it goes to that depth and height, in the middle between left and right.

**A split application has three items**: a marker at the centre of the pair, and a dot for each side, L and R. You can drag
each dot separately, and the marker stays in the middle. If you drag the marker, the two dots move. In the elevation, the
view moves the dots apart when one would hide the other.

## The 3D view

![The Room page in its 3D view: the 7.1.4 speaker ring and the two placed applications as icons in the room](screenshots/crucible-room-3d.png)

*The same positions in 3D.*

The build contains the 3D view only if its Qt has Quick 3D. The **Plan + elevation / 3D** switch then appears. If the
build has no 3D view, you can do the same work in the plan and the elevation. On Linux, Quick 3D is an optional part
([Install](install.md#what-you-get-and-what-you-do-not)).

You are at the centre of the room. Each application is a card with its icon, at the position of its object. A split pair
has two cards.

The view also shows a speaker layout: 5.1, 7.1 or 7.1.4. Select it in **Settings > Appearance > 3D layout**.
These speakers are a reference only, and do not show what your endpoint has.

Use the mouse in this view:

- To move an application at its height, drag it.
- To move it up or down, hold `Shift` while you drag, or drag with the right button.
- To place an application at ear level, drag its chip into the view.
- To turn the camera, drag an empty area.
- To zoom, turn the wheel.
- To see the full name of a speaker, put the pointer on it.

There is no key for the camera ([Keyboard and screen readers](accessibility.md#what-is-still-mouse-only)). The keys move the
selected application, and the view shows this. When you go to a different view and return, the camera is the same.

A screen reader cannot read the 3D cards. The frame of the view tells it how many applications there are. It also
tells the user to select one in the list and to move it with the arrow keys.

## The selected application

To select an application, click its row or its marker, or press `Up` and `Down` in the list. Its card then appears below
the room, with its name, its position and these buttons:

| Button | What it does |
|---|---|
| **Place in the room** | uses a slot and puts the application in the centre. After that, the button is **Send to bed** |
| **Centre** | puts it in the middle of the room at ear level |
| **Split** / **Mono** | makes a stereo application into two objects, or into one again |
| **Standard stereo** | puts the two sides of a split pair back at their usual distance. It appears only after you drag them apart |

Below these buttons are nine positions that you can select with one click:

| Put | Position |
|---|---|
| in front, behind | on the centre line, a tenth of the room from the front or rear wall |
| left, right | adjacent to you, a tenth of the room from that wall, at ear level |
| overhead | the middle of the room, near the ceiling (z +0.80) |
| front left, front right, rear left, rear right | the four corners, 0.15 of the room from each wall, at ear level |

**Size** is a slider from a point to the full room. The metadata of the object carries the size, and the renderer of the
receiver uses it. The bed of the encoder uses each object as a point. Thus the size has no effect in a mode where Crucible
decodes its own stream. With the keyboard, `Left` and `Right` change it by 5%, or by 1% with `Shift`. `Home` sets a point,
and `End` sets the full room.

**There are three ways to put an application back in the bed**:

- Click **Send to bed**.
- Double-click the marker.
- Press `Delete` or `Backspace` while the room has the focus.

The text in the bed also tells you to drag a marker back to it. This does not operate at this time, because that part of the
code is not complete.

## 03 The bed, and the ten slots

The encoder carries fifteen dynamic objects and has no separate input for the bed. The bed uses five of the objects, at the
L, R, C, Ls and Rs positions. The renderer sends each of these to its nearest speaker. Thus there are **ten slots for the
applications that you place**. This number does not change while the stream runs.

When you place an application, it gets the lowest free slot. When you send it back to the bed, the slot is free again, and
carries silence. A split application uses two consecutive slots, left and then right. If there is no free slot, the
application stays in the bed. When a slot becomes free, the application gets it automatically. The line `N of 10 slots placed`
above the room shows how many you use.

The bed shows a chip for each application that you did not place. A chip with a lock is a full-screen application. Drag a chip
into a view to place it, or press `Enter` on it to put it in the centre of the room.

A sudden change of position makes a click in the sound. To prevent this, each slot moves to its new position smoothly, with a
time constant of three frames (100 ms with 32 ms frames). When a slot gets an application, its sound fades in.

## What height and depth do, and what they do not

**With a signing key, on an endpoint that accepts E-AC-3 exclusively**, the object metadata carries x, y, z and the size. The
renderer of the receiver puts the application at your position. This is the Atmos mode in
[the mode table](signal-path.md#what-the-mode-line-means). The table also shows what your positions become in the other modes.

**Without a key**, the stream is only the 5.1 bed. Left, right, front and rear operate, because the bed has speakers there. The
height and the size have no effect, because only object metadata can carry them.

The window tells you this in four places:

- the note above the room
- the dim elevation
- the line below the size slider
- the announcement for `Page Up`.

The mode is then DD+ 5.1. See
[Troubleshooting](troubleshooting.md#placements-pan-but-height-does-nothing).

## The full-screen rule

The full-screen application in front always goes to the bed, because the 7.1 output of a full-screen game *is* the bed. Its slot
is free while it is full-screen, and it gets a slot again after that. Its row has the tag **full-screen**, and its chip has a
lock. If you press a key to move it, Crucible tells you that it stays in the bed.

Some platforms cannot tell Crucible which application is full-screen:

| Platform | The rule |
|---|---|
| **Windows** | On. Crucible asks the shell for the notification state, and gets the process of the window in front. |
| **Linux, X11** | On. Crucible reads `_NET_WM_STATE` and `_NET_WM_PID` of the active window through libxcb. It is off in a build without libxcb. The tests use a simulated connection, and there is no recorded run in a real X11 session. |
| **Linux, Wayland** | Off. A Wayland application cannot get data about the windows of other applications. |
| **Linux, no display** | Off. An SSH session or a container has no window manager. |
| **macOS** | Off. `NSWorkspace` and AppKit do not give this data. `CGWindowListCopyWindowInfo` with `CGDisplayBounds` could give it, but Crucible does not use them. |

The note below the applications list gives the reason.

## The keyboard route through the room

The room is **one tab stop**. The keys do the same thing in the plan, the elevation and the 3D view.

1. Press `Tab` until you are in the applications list.
2. Press `Up` or `Down` to select an application.
3. Press `Enter` to put it in the centre of the room. The focus goes to the room.
4. Press the arrow keys to move it.

| Key | In the room |
|---|---|
| `Left` `Right` | move it left or right by 0.05 of the width |
| `Up` `Down` | move it to the front or to the back |
| `Page Up` `Page Down` | move it up or down. If the height has no effect, the announcement tells you |
| `Shift` + arrow | use the fine step, 0.01 |
| `Ctrl` + arrow | use the coarse step, 0.25, which is a quarter of the room |
| `Home` | put it in the centre |
| `Enter` `Space` | place an application that is in the bed. If it is in the room, tell its position |
| `Delete` `Backspace` | send it to the bed |
| `Plus` `Minus` | increase or decrease the size by 5% (`=` is the same as `Plus`) |

An application in the bed starts from the centre, so one arrow key places it and moves it. You do not have to wait between two
key presses, because the room adds them.

## 06 Lyrics

You can import a lyrics file for the selected application. The right rail then shows the current line, and the lines before and
after it. These are the file types:

| File | Notes |
|---|---|
| `.lrc` | UTF-8, or UTF-16 with a byte-order mark. The [format](../karaoke/index.md#lyrics) is the same as in Hearth |
| SubRip `.srt` | |
| Advanced SubStation Alpha `.ass` | |
| MIDI karaoke `.kar` | The words must be UTF-8 |
| CD+G `.cdg` | A picture of 300 by 216 pixels, not text. Crucible identifies it by its extension |

Crucible identifies the text files by their contents, not by their names. In an `.lrc` file, `[mm:ss.xx]` is the time of a line,
and `<mm:ss.xx>` is the time of a word. If the words have times, the strip shows which words are complete. The current word has
an underline that fills from left to right.

![The Room page with Hearth selected and its lyrics imported: under 06 Lyrics in the right rail, the file's name and line count, Start again, Stop and Follow the media session, the nudge buttons, the line before, the line being sung with one word filled, and the two lines after it](screenshots/crucible-lyrics.png)

*"Auld Lang Syne" from the karaoke example, for Hearth. Hearth gives no media session, so the strip started at 5.75 s with
`--lyrics "Hearth=examples/karaoke/auld-lang-syne/auld-lang-syne.lrc@00:05.75"`. The strip tells you that it cannot find a pause
or a seek.*

**Where the position comes from.** The audio of an application does not give the position in the song. Crucible gets it from the
**media session** of the application. If there is none, you start the lyrics yourself.

The media session is the data that the media controls of the system use:

- Windows: the System Media Transport Controls (Windows 10, version 1809 or later)
- Linux: MPRIS on the D-Bus session bus
- macOS: the now-playing information.

Crucible finds the session by the name of the program. The strip follows the session immediately after the import, also when you
pause or seek in the player. It shows the session and the track.

- If no session agrees with the application but other sessions play, the strip shows a button for each one. Click your player.
- **Start** starts the lyrics by hand, with the clock of the window. The strip then cannot follow a pause or a seek. Click
  **Follow the media session** to use the session again.
- A session without a position, for example a live stream, cannot control the lyrics. The strip tells you this.
- If the session goes away, the lyrics continue with the clock, and the strip tells you.
- If the track of the session changes, the lyrics stop, because they are for the previous track. Import the lyrics of the new
  track, or tell the strip to follow it with these lyrics.
- **-0.1 s** and **+0.1 s** show the words earlier or later, by a maximum of ten seconds. Use them if the output has a delay.
- **Stop** stops the lyrics but keeps them. **Clear** removes them.

Crucible can also send the position through OSC, for example to a lighting system. This is off by default. See
[Settings, block 08](settings.md#08-lyric-events-out).

Some systems cannot give the sessions. The strip then tells you why, and you can use **Start** and the time buttons:

- a Linux build without the D-Bus module of Qt
- **macOS**. The only interface is a private framework. Developers report that macOS 15.4 and later refuse it to programs without
  an entitlement from Apple. There is no recorded run of this part on a Mac.

Crucible reads the sessions only while an application with lyrics needs one. To set this function to off, set
`ICLFORGE_CRUCIBLE_MEDIA_SESSIONS=off`.

The lyrics go away when the application leaves the list. If Crucible cannot read an `.lrc` file, the page gives the
reason. For example, the text is not UTF-8 or UTF-16, or the file has no lyrics. Crucible can import a file without times, but it cannot
follow it.
