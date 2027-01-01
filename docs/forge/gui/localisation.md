# Localisation

Qt Linguist translates the text of the application. This page is for translators and developers. It explains the catalogues, how to change them,
and the pseudo-locale for the tests.

## How it fits together

There is one translation file for each language, in `apps/forge/gui/assets/translations/`:

| Code | Language | File |
| --- | --- | --- |
| `fr` | Français | `forge_gui_fr.ts` |
| `de` | Deutsch | `forge_gui_de.ts` |
| `es` | Español | `forge_gui_es.ts` |
| `ar` | العربية | `forge_gui_ar.ts` |
| `he` | עברית | `forge_gui_he.ts` |
| `yi` | יידיש | `forge_gui_yi.ts` |

English has no `.ts` file, because the `qsTr()` text in the source is English.

1. `qt_add_translations()` in `apps/forge/gui/CMakeLists.txt` reads the strings from the source. It reads the QML files in
   `ICLFORGE_QML_FILES`, and the `tr()` calls in the C++ files.
2. The build compiles each `.ts` file to a `.qm` file and puts it in the resources below `:/i18n`.
3. `LanguageManager` (`apps/shared/preferences/src/language_manager.{hpp,cpp}`) loads the `.qm` file of the language.

For Arabic, Hebrew and Yiddish, `LanguageManager` also mirrors the layout (`LayoutMirroring` in `Main.qml`) and selects a Noto Sans font. Archivo, the usual
font, does not have these letters.

**Settings > Appearance > Language** changes the language immediately. `main.cpp` gives the `languageManager` object to QML as a context property. It is not a
`QML_SINGLETON`, because its constructor needs the application and the engine.

## What's translated today

Each of the six catalogues is complete. No entry is `type="unfinished"`, so no text appears in English because a translation is missing. The catalogues include
the names and descriptions for screen readers.

A complete catalogue is not a correct one. A machine made the translations, and there is no recorded review by a speaker of the languages. The note below the
language setting tells the user this. The [languages page of Crucible](../../crucible/localisation.md) has the glossary for the six languages, and the problems
that an audit found.

Two checks run in CI:

- **The catalogues are complete.** The `[gui][translations]` case in `apps/crucible/ui/tests/test_translations.cpp` reads the six catalogues and the pseudo-locale.
  It fails if an entry is `unfinished`, `vanished` or `obsolete`. It runs on each platform.
- **The catalogues agree with the source.** CI runs `forge-gui_lupdate` and fails if a file changes. This runs in `pr-gate.yml` if the pull request changes the GUI,
  and in the Linux GCC job of `_ci-linux.yml`.

## Crucible shares this pipeline

[Crucible](../../crucible/index.md) also uses `LanguageManager`. The class gets a base name for the `.qm` files: `"forge-gui"` is the default, and Crucible uses
`"crucible"`. `useSystemLanguage()` removes a saved selection, so that the application uses the locale of the system again.

Crucible has the same six languages (`apps/crucible/ui/assets/translations/`), its own `crucible_lupdate` target, and the same `ICLFORGE_GUI_LOCALE` variable. See the
[languages page of Crucible](../../crucible/localisation.md).

## Updating an existing translation

1. Read the strings from the source again:

   ```sh
   cmake --build --preset <preset> --target forge-gui_lupdate
   ```

2. Find the entries with `<translation type="unfinished">`. These are the new and the changed strings.
3. Write each translation in **Qt Linguist** or in the `.ts` file. In the file, also remove the `type="unfinished"` attribute.
4. Build again.
5. Commit the `.ts` files. If you do not, the check in CI fails.

### Finding a string

`lupdate` puts the messages in groups (`<context><name>`). The name is the component that has the string:

- **The window:** `Main`, `AssignmentPanel`, `ChannelMeter`, `SoundfieldView`, `VbrPanel`, `LoudnessGroup`, `Ac4Panel`
- **The tiers:** `FirstRunScreen`, `GuidedWizard`, `KaraokeFlow`
- **The dialogs:** `AboutDialog`, `LicencesDialog`, `ObjectInspectorDialog`, `PreferencesDialog`, `QcDialog`, `QcGateMeter`, `StreamPlayerDialog`, `TruehdEncodeDialog`
- **The C++ files:** `EncoderController`, `LyricsEncoding`, `ProfilingSetting`.

## Adding a new language

1. Add `forge_gui_<code>.ts` to `ICLFORGE_TS_FILES` in `apps/forge/gui/CMakeLists.txt`.
2. Run `forge-gui_lupdate` to make the file, and translate it.
3. Add `{code, "Native name"}` to the `kLanguages` array in `apps/shared/preferences/src/language_manager.cpp`. If you do not, `LanguageManager::setLanguage()` refuses the
   code, and the language is not in the list.
4. If Archivo does not have the letters of the language, add a font. Add it to `rtlFonts` in `Theme.qml` and to `font_family_for()` in `language_manager.cpp`. The two must
   agree. `font_family_for()` sets the font, and `Theme.rtlFonts` is its documentation.

`LanguageManager` gets the direction of the layout from `QLocale(code).textDirection()`, so a right-to-left language needs no more code.

## The pseudo-locale QA fixture

`forge_gui_xx.ts` is not a language, and it is not in the Settings list. It is for tests only. Each of its texts has accents, brackets and more length, for example
`[Àccéntéd téxt ~~~~]`. If you see text without these in the pseudo-locale, there are two possible causes:

- The text does not go through `qsTr()`.
- The text is newer than the pseudo-locale file.

`tools/generators/gen_pseudo_locale.py` makes the file from the messages in `forge_gui_fr.ts`. The file is not in `ICLFORGE_TS_FILES`, so `forge-gui_lupdate` does not
update it, and CI does not tell you when it is old. It has the same 1203 messages as the six languages, and the `[gui][translations]` test makes sure that none is unfinished. When the messages change, run these commands:

```sh
cmake --build --preset <preset> --target forge-gui_lupdate
python tools/generators/gen_pseudo_locale.py
```

Only `ICLFORGE_GUI_LOCALE=xx` loads the pseudo-locale (`LanguageManager::applyInitialLanguage()`). This variable has priority over the setting and the locale of the system.
`apps/forge/gui/tests/qml.cmake` sets it for `tst_localisation_pipeline.qml` only. The file is in `forge_gui_qmltests`, and not in the `forge-gui` program.
