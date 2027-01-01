# Languages

The window of Crucible has seven languages: English, French, German, Spanish, Arabic, Hebrew and Yiddish. This page
is for translators and developers. It explains how Crucible selects the language, the right-to-left layout, the
glossary, and how to update and test the translation catalogues.

Forge and Crucible share the software for the translations: `LanguageManager`, the `.ts` and `.qm` files, and the list
of languages. [The localisation page of Forge](../forge/gui/localisation.md) explains it. This page has only the parts
that are special to Crucible.

## What the chooser offers

**Settings > Appearance > Language** lists System, and then the seven languages with their own names. A change
applies immediately, without a restart.

| Code | Language | Catalogue |
| --- | --- | --- |
| `en` | English | none. The `qsTr()` text is the source |
| `fr` | Français | `apps/crucible/ui/assets/translations/crucible_fr.ts` |
| `de` | Deutsch | `crucible_de.ts` |
| `es` | Español | `crucible_es.ts` |
| `ar` | العربية | `crucible_ar.ts` |
| `he` | עברית | `crucible_he.ts` |
| `yi` | יידיש | `crucible_yi.ts` |

## How the language is chosen at launch

Crucible looks at three sources, in this order. It uses the first one that gives a language of the window.

1. The environment variable `ICLFORGE_GUI_LOCALE`. Crucible does not write this value to the settings, so your own
   selection does not change. `crucible --language <code>` sets it for that run.
2. The `language/code` setting, which the chooser writes. If you select **System**, Crucible removes the setting.
3. The locale of the system. If the window does not have that language, Crucible uses English.

## Right to left

![The Room page in Arabic: the layout mirrored, the application list at the right and the signal path at the left, the speaker names and the status line still in Latin letters](screenshots/crucible-room-ar.png)

*The Room page with `--language ar`.*

Arabic, Hebrew and Yiddish set the layout direction of the application. The root of the window
(`apps/crucible/ui/assets/qml/Main.qml`) mirrors the layout:

- The rows go from right to left, and the anchors change sides.
- The title of the header is at the right edge.
- The arrow of a combo box is on the left of the control.

Qt does not mirror the padding of a `Text` or a `Control`. If the padding of a control is different on its two sides,
the control must read its `mirrored` property and exchange the values.

Two things do not change:

- **The markers and the speakers in the room views.** The views are pictures of a room, and L is the left speaker in
  each language. The captions, the rows and the labels of the views do mirror.
- **Figures.** A coordinate, a bitrate or a channel count goes from left to right in a right-to-left line. The
  bidirectional algorithm does this.

Archivo, the font of the window, has no Arabic or Hebrew letters. For these three languages, Crucible uses the two
Noto Sans fonts in its resources. `font_family_for()` in `apps/shared/preferences/src/language_manager.cpp` and
`Theme.rtlFonts` have the same list.

Two test cases in `apps/crucible/ui/tests/qml/tst_shell.qml` examine this. The title of the header must be in the right
half of the window in Arabic, and return in English. The L speaker of the plan must be in the left third of the view in
Hebrew.

## Writing a string that can be translated

Put each text that a person reads in `qsTr()`, as a full phrase. Do not make a line from pieces, for example
`qsTr("Restore ") + name`. The word order and the grammar change with the language. Use a placeholder for a value:

```qml
text: qsTr("Restore %1").arg(CrucibleController.previousDefaultName)
```

If a line is different in two conditions, write two full strings:

```qml
text: CrucibleController.objectsEnabled ? qsTr("apps → %1 · objects signed")
                                        : qsTr("apps → %1 · 5.1 bed only")
```

Also obey these four rules:

- **Do not write platform names in QML text.** The words that are correct on only one platform (Windows, PipeWire, a
  driver, a package) come from properties of `CrucibleController`: `nullSinkName`, `silentDeviceAdvice`,
  `silentDeviceFromPackage` and `movesDefault`. Use a general phrase in QML, and put the words of the platform in a
  `%1`.
- **Give a short string a comment.** `lupdate` copies a `//:` line above a `qsTr()` into the catalogue as an
  `<extracomment>` for the translator. For example, "Centre", "Put", "point" and "PIN" are verbs in this window.
- **Let the heading set the width of a column.** The fixed columns of the endpoint table use the width of the
  translated heading (`page.pcmColumn` and others in `OutputPage.qml`). "PCM CH" is "PCM-KAN." in German and
  "قنوات PCM" in Arabic.
- **Use an anchor, not an x position.** Mirroring moves an anchor, but not an `x` or a padding. If the two paddings of a
  control are different, select them from `control.mirrored`. For an example, see the arrows of the combo boxes in
  `OutputPage.qml` and `SettingsPage.qml`.

## The glossary

Use one translation for each term in a language. **The translations below are recommendations.** They come from an
audit of the machine translations, and not from a native speaker. A person who knows the language must confirm or
replace each one.

Do not translate these names in any language:

- ICL Forge, Crucible, `iclforge`, and the palettes Signal, Ink and Console
- Dolby Atmos, Atmos, Dolby Digital (Plus), E-AC-3, AC-3, JOC and PCM
- HDMI, PipeWire, WirePlumber and Windows
- the speaker names L/R/C/Ls/Rs, the labels of the bitrates, and 5.1 / 7.1 / 7.1.4.

German can join a brand to a different word with hyphens, for example Dolby-Atmos-Szene. A dash in the table means that
the audit made no recommendation. The reviewer selects a term and puts it in the table.

| Term | de | fr | es | ar | he | yi |
| --- | --- | --- | --- | --- | --- | --- |
| application | Anwendung | application | aplicación | تطبيق | יישום | אַפּליקאַציע |
| bed | Bett | lit | cama | الطبقة الأساسية | שכבת הבסיס | בעט |
| object | Objekt | objet | objeto | كائن | אובייקט | אָביעקט |
| slot | Platz | emplacement | ranura | فتحة | משבצת | שטעל |
| endpoint | Endpunkt | point de sortie | punto de salida | نقطة نهاية | נקודת קצה | ענדפּונקט |
| device | Gerät | périphérique | dispositivo | جهاز | התקן | מכשיר |
| silent device | stilles Gerät | périphérique silencieux | dispositivo silencioso | الجهاز الصامت | ההתקן השקט | דער שטילער מכשיר |
| default output | Standardausgabe | sortie par défaut | salida predeterminada | المخرج الافتراضي | פלט ברירת המחדל | דיפֿאָלט־אַרויסגאַנג |
| tap (verb, noun) | abgreifen / Abgriff | capter / prise | tomar / toma | التقاط | לכידה | אָפּנעמען / אָפּנעמער |
| pin (verb) | anheften | épingler | fijar | تثبيت | הצמדה | פֿעסטשטעלן |
| underrun | Underrun | underrun | underrun | انقطاع في المخزن المؤقت | underrun | underrun |
| receiver | Receiver | récepteur | receptor | جهاز الاستقبال | מקלט | רעסיווער |
| engine | Engine | moteur | motor | المحرك | מנוע | מאָטאָר |
| driver | Treiber | pilote | controlador | برنامج التشغيل | מנהל התקן | דרײַווער |
| signing key | Signaturschlüssel | clé de signature | clave de firma | مفتاح التوقيع | — | — |
| place (verb) | platzieren | placer | colocar | وضع | מיקום | שטעלן |
| room | Raum | pièce | sala | الغرفة | חדר | צימער |
| mode | Modus | mode | modo | نمط | מצב | מאָדוס |
| stream | Stream | flux | flujo | البث | זרם | — |
| address form | Sie | vous | tú | masculine singular imperative | plural imperative | איר |

The reviewer must correct these problems, which the audit found. The numbers are from the catalogues.

- **fr**: "endpoint" is `point de sortie` in nine entries and `point de terminaison` in two. The word "receiver" is `récepteur`
  in five and `ampli` in two. The word "underrun" is `sous-alimentation`, which means that a person does not eat sufficient food.
- **es**: "endpoint" is `punto de salida` in nine entries, `punto final` in one, and `salida` in others. "underrun" is
  `subdesbordamiento`.
- **de**: "silent device" is `stilles Gerät` in eighteen entries and `stummes Gerät` in two. The two are the label in the
  Advanced section and the launch setting in Behaviour. The word "pin" is `anheften` or `Anheftung` in six entries, but also
  `FESTLEGEN` and `Festlegung`.
- **ar**: "bed" is `القاعدة` in thirteen entries, `الطبقة الأساسية` in seven, and `سرير` (a bed to sleep in) in two. The words
  "mode" and "place" are both `وضع`, so you cannot see the difference between them. "underrun" has a translation about food.
- **he**: "bed" is `מיטה` (a bed to sleep in) in fifteen entries and `שכבת הבסיס` in seven. The address form is singular in
  some entries and plural in others. The button "Centre" is `מרכז`, a noun, but it must be a verb.
- **yi**: "device" is `מכשיר` in twenty-eight entries and `מיטל` (means, medium) in five. "endpoint" is `ענדפּונקט` in twelve
  and `ענדפּוינט` in five. Some compounds have an ASCII hyphen and others have a maqaf (U+05BE). Use the maqaf. The address
  form is usually `איר`, but it is `דו` in one entry.

## Regenerating the catalogues

`lupdate` reads the QML files of the application and the `tr()` calls in `crucible_controller.cpp`. It writes the
strings into the six `.ts` files:

```sh
cmake --build --preset <preset> --target crucible_lupdate
```

1. Run this command on Windows. The section [What the gate checks](#what-the-gate-checks) tells you why.
2. Find each entry with `<translation type="unfinished">`. These are the new and the changed strings. A changed string
   keeps its previous translation.
3. Write the translation in **Qt Linguist** or in the file. In the file, also remove the `type="unfinished"` attribute.
4. Build again. The build compiles the `.qm` files and puts them in the resources below `:/i18n`.

If a string is not in the source, `lupdate` removes it from the catalogue. The option `LUPDATE_OPTIONS -no-obsolete` in
`apps/crucible/CMakeLists.txt` causes this.

Each of the six files has 446 messages. None of them is `unfinished`, `vanished` or `obsolete`, and the six files have the
same set of (context, source) pairs. The tests fail if this is not correct. Thus a new string makes the tests fail until it
has a translation in each file.

A full catalogue is not a correct one. A machine made the translations, and there is no recorded review by a speaker of
the languages. The window also tells the user this.

`lupdate` groups the messages by component. There are seventeen contexts:

- `AboutDialog`, `AppRow`, `BedChip`, `FirstRunDialog`, `LicencesDialog`, `Main`, `OutputPage`, `QObject`
- `Room3DView`, `RoomKeys`, `RoomPage`, `RoomView`, `RoomWords`, `SettingsPage`, `SignalPath`
- `CrucibleController`, for the `tr()` calls in `crucible_controller.cpp`.
- `ProfilingSetting`, for those in `apps/shared/profiling/src/profiling_setting.cpp`.

The position phrases are in `RoomWords`. Their previous translations are in
`apps/crucible/translations/crucible_<code>.ts` at commit `c5c9df76`, in the context `RoomPage`.

## What the gate checks

`apps/crucible/ui/tests/test_translations.cpp` reads the six files. It is part of `iclforge-crucible-tests` and runs on each
platform. It has these rules:

- Each finished translation has text.
- Each placeholder of a source (`%1` to `%9`, and `%n`) is in its translation.
- Each brand name of a source is in its translation.
- The six files have the same set of (context, source) pairs.
- No entry is `type="unfinished"`.
- No entry is `type="vanished"` or `type="obsolete"`.

The constant `kCatalogueRefilled` at the start of the file sets the last two rules to on. The rules show that each entry has
a translation, and not that the translation is correct.

**Hearth has six catalogues** (`apps/hearth/ui/assets/translations/hearth_<code>.ts`), with the same rules in the same file.
The test cases have the tags `[hearth][translations]`. Hearth has its own list of names that you do not translate
(`kHearthBrandTerms`). The Linux job for Crucible runs only `[crucible],[seams]`, so these cases run with the full `ctest`,
or with `ctest -L hearth`. Hearth also has these rules:

- **Plural forms.** `%n` and `%Ln` are placeholders. A plural entry must have text in each form, with the other
  placeholders in each form. The number must be in a minimum of one form, because a form can say "one" in words. Ten
  messages of the window are plural. Arabic has six forms, and the other languages have two.
- **No placeholder for the end of a word**, such as `%1 entr%2`. Use a `%n` message.
- **The plural file for English.** `apps/hearth/ui/assets/translations/hearth_en.ts` has only the plural messages, with two
  forms each, because Qt gets a plural form from a catalogue. `PLURALS_TS_FILE` in `apps/hearth/ui/CMakeLists.txt` makes the
  file with `lconvert -pluralonly`. One test case compares it with the other six.
- **A minimum number of messages.** Each file must have more than 900 messages, so that the test finds a damaged file.

`.github/workflows/_ci-windows.yml` runs `crucible_lupdate` and then
`git diff --exit-code -- apps/crucible/ui/assets/translations`, as it does for `forge-gui`. This runs only in the
`windows-msvc` job. It fails if you changed a string and did not regenerate the catalogues.

!!! warning "Regenerate the catalogues on Windows"
    `lupdate` reads only the files of the platform on which it runs, and deletes the strings that it does not find. The
    files below `ui/src/platform/<os>/` are different on each platform, for example `tray_support.cpp`. The catalogues have
    the Windows string. On Linux or macOS, `lupdate` replaces it with a different string that has no translation, and shows
    no warning. If you must use a different platform, read the diff first. If it removes a `<source>` that you did not
    change, put that message back.

## Screenshots in one language

```sh
QT_QPA_PLATFORM=offscreen crucible --language ar --page settings --shot crucible-settings-ar.png
```

`--language` sets `ICLFORGE_GUI_LOCALE` for that run only. A capture uses a temporary settings store, so it does not read or
change your settings. `--app Name` adds a simulated application. You can use it more than one time. The capture then uses
one pair of simulated speakers and no silent device, and opens no device on the computer. Thus the picture is the same on
each computer.

The command lines for the pictures in this documentation are in `tools/pictures/pictures.json`. For example:

```sh
crucible --shot crucible-room-ar.png --page room --language ar --app Hearth --app "Microsoft Edge" \
         --place "Hearth=0.2,0.15,0.6" --place "Microsoft Edge=0.85,0.7,0.0"
```

Use a platform that has a font with the arrow of the combo box. The offscreen platform does not have one. Then examine the
picture:

- The title of the header is at the right edge.
- The page switch and the signal-path line are on the left.
- The arrows of the combo boxes are on the left of their controls.
- The L speaker of the plan is on the left.
- You can read the full headings of the endpoint table.
- There are no empty boxes in the Arabic or Hebrew text.

The other options are `--page`, `--place`, `--lyrics`, `--size` and `--setting`.
[The README of the pictures](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/pictures/README.md#crucible)
explains them.
