# Keyboard and screen readers

You can operate Crucible without a mouse. The controls have a role, a name and a description for a screen
reader. This page gives the keys, the focus order, the announcements, the text size, the motion settings and
the contrast. It also lists the functions that need a mouse.

## The key map

| Key | What it does |
| --- | --- |
| `Tab` / `Shift+Tab` | Go to the next or the previous control. Crucible skips disabled controls. |
| `Space` or `Enter` | Press the button, change the checkbox, or open the section that has the focus. |
| `Left` `Right` `Home` `End` | Select in a segmented control (Room / Signal path / Settings, Theme, Palette, Text size, Motion, Latency, 3D layout). `Left` on the first item goes to the last item. |
| `Ctrl+1` `Ctrl+2` `Ctrl+3` | Go to the Room, Signal path or Settings page. |
| `F1` | Open About. |
| `Esc` | Close the dialog. |

In the **applications list**:

| Key | What it does |
| --- | --- |
| `Up` / `Down` | Select an application. The room, the bed tray and the card change with it. |
| `Enter` or `Space` | Put the selected application in the centre of the room. The keyboard focus goes to the room. |

The **right rail** contains the signal path, the signing key and the lyrics. If the window is too short to show
all of it, use these keys:

| Key | What it does |
| --- | --- |
| `Page Down` / `Page Up` | Scroll the rail by most of a page, from any control in it. |

You can also use the mouse wheel or the scroll bar on its right edge.

The **room** is one tab stop. The keys move the selected application, and they are the same in each view:

| Key | What it does |
| --- | --- |
| `Left` / `Right` | Move it to the left or the right by 0.05 of the width. |
| `Up` / `Down` | Move it to the front or the back. |
| `Shift` + an arrow | Use the fine step, 0.01. |
| `Ctrl` + an arrow | Use the coarse step, 0.25, which is a quarter of the room. |
| `Page Up` / `Page Down` | Move it up or down. Height needs objects. If the stream is only the 5.1 bed, the keys have no effect, and the announcement tells you. |
| `Home` | Put it back in the centre. |
| `Enter` or `Space` | Place an application that is in the bed. If it is in the room, tell its position. |
| `Delete` or `Backspace` | Send it back to the bed. |
| `Plus` / `Minus` | Increase or decrease the size of the object by 5%. `=` is the same as `Plus`. |

An application in the bed starts from the centre of the room. Thus one arrow key places it and moves it. A
full-screen application does not move, because it is the bed. If you press a key, Crucible tells you this.

On a **bed chip**, `Enter` puts that application in the centre of the room, and the focus goes with it. On the
**size slider**, `Left` and `Right` change the size by 5%, or by 1% with `Shift`. `Home` sets it to a point, and
`End` sets it to the full room.

## The focus order

`Tab` goes through the window in this order:

1. the signal-path line in the header
2. the page switch
3. About
4. the page.

On the Room page, the order is:

1. the applications list
2. the switch for the room view, if the build has the 3D view
3. the room
4. the buttons of the selected application
5. the size slider
6. the bed chips
7. the right rail
8. the Start/Stop button in the status strip.

The right rail scrolls when the window is short, and a bar on its right edge shows this. The Lyrics block is
the last one, so a short window hides it first. Crucible always scrolls to show the control that has the focus.

The control that has the focus has a two-pixel ring around it. When you click a button, the focus does not go
to it, so you see no ring. When you click an application row, a marker or a bed chip, the focus goes there,
because the arrow keys continue from it.

The window shows one page at a time. `Tab` does not go to a control on a hidden page.

## What is announced

Crucible tells the screen reader about a change one time, when it occurs:

- the engine starts, stops, or refuses to start, with the reason
- the output mode or the endpoint changes
- the default output changes
- Crucible installs, makes or removes the silent device
- the condition of the signing key changes
- you move an application in the room with the keyboard. The announcement gives the application, its position in
  words, and the figures.

Crucible reads its condition some times each second. It compares each sentence with the last one, and announces
only a change. The diagnostics file contains the same sentences, so a bug report shows what the window said.

Each room object gives its name, its position in words and in figures, and if it is the selected one. It also
has an action that selects it. Each station of the signal path is a group with a name and its own warning. Each
endpoint row has the name of its endpoint. The two buttons on the row also have that name, so that you can
identify each "Hear it here" button.

## Text size

**Settings > Appearance > Text size** is 100%, 125%, 150%, 175% or System. All the sizes in the window change
with it. The height of a control comes from its label, so larger text makes a larger button.

100% is the default. System uses the point size of the platform theme, where 9 pt is 100%. On Windows, 9 pt is
the base size, and the Text size setting of Windows changes it. Many Linux desktops use 10 or 11 pt as their
usual size, so System makes the window 11 to 22% larger there. If you do not want this, select a percentage.

## Motion

**Settings > Appearance > Motion** is System, Reduced or Full. System is the default. It uses the setting of the
operating system:

- Windows: **Animation effects**
- macOS: **Reduce motion**
- Linux: the animation setting of the desktop (`enable-animations` in GNOME, or an instant animation speed in
  KDE).

If the platform has no such setting, or Crucible cannot read it, System means full motion. Reduced and Full
ignore the setting of the system. Crucible keeps your selection in `appearance/motion`.

The window has only these animations:

| Full | Reduced |
| --- | --- |
| The marker of an application moves smoothly for 90 ms between the steps of the engine | The marker goes immediately to the position |
| A level bar moves smoothly for 60 ms between readings | The bar shows each reading immediately |
| A spinner turns during a wait | Three squares that do not move show during the wait |

The level readings, the position in the lyrics and the live meters are data. They follow the signal, and
Reduced does not change them.

Crucible reads the setting of the system when the window starts, and each time that the window becomes active.

## Colour and contrast

The tests measure the contrast of the palettes. In all three palettes, light and dark, these are the minimum
values:

| Item | Contrast |
| --- | --- |
| Body text on the background | 7:1 |
| Muted text, and the accent colour for text | 4.5:1 |
| The focus ring and the borders of controls | 3:1 |
| The label on a filled accent control | 4.5:1 |

The window has two accent colours. The **accent** is for shapes: a bar, a dot or a border. The **accent fill**
is for a control that has a label, for example a primary button, a selected segment or a badge. Each palette
gives the fill and its label as a pair:

| Palette and mode | Fill | Label | Label on fill |
| --- | --- | --- | --- |
| Signal, light | `#b82009` | white | 6.46:1 |
| Signal, dark | `#ff5c40` | the background | 6.04:1 |
| Ink, light | `#2f54d0` | the background | 5.79:1 |
| Ink, dark | `#7d9bff` | the background | 7.02:1 |
| Console, light | `#b25e00` | white | 4.67:1 |
| Console, dark | `#f0a03c` | the background | 8.63:1 |

In four of the six, the fill is the same as the brand accent. In Signal light, a label on the brand red has a
contrast of only 3.95:1, so the fill is a darker red. In Console light, the label is white, because the
background colour gives only 4.22:1.

The accent of the System palette comes from the desktop. Crucible makes that colour darker (light mode) or
lighter (dark mode) until the label has a contrast of 4.6:1. The hue does not change. The tests do this for
1,440 desktop colours, and each one gets 4.6:1 or more. The fill also has a minimum of 3:1 on the background and
on the surface. The brand accent has a minimum of 3:1 on the background.

**Exceptions.** Some lines of text use the brand accent or the error colour, and not the accent for text. They
are the line that the singer sings, the tag of a singer, and the error lines in some dialogs. In Signal light,
their contrast on the background is 3.76:1.

## What is still mouse-only

- **The camera of the 3D room.** You turn it and zoom it with the mouse. No key turns the camera, but the
  picture shows what the other keys do to an object.
- **One side of a split pair.** With the mouse, you can drag the two objects apart. The keyboard moves the pair
  as one object. **Standard stereo** puts the two objects back.

## What has not been checked

The Qt Quick tests (`tst_accessibility.qml`, `tst_keyboard.qml`) examine the names, roles, descriptions and
announcements on this page in each build. They run on the offscreen platform, which has no accessibility
bridge. Thus they show that the window gives the correct data, but not what a screen reader says.

`tst_accessibility.qml` examines the contrast table. `tst_motion.qml` examines the motion rules, with a simulated
answer from the operating system. We read the real answer only on Windows. The macOS call and the Linux reads
(gsettings, and `kdeglobals` for KDE) agree with the documented interfaces, but there is no recorded run of
them.

**There is no manual test with a screen reader.** NVDA on Windows and Orca on Linux still need a test. Until
then, the text about screen readers on this page is the design, and not a test result.
