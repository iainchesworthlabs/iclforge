# Hearth window: feature coverage from the UI

Every user-facing feature of `apps/hearth/ui/assets/qml` and the
`HearthController`/`NetworkController` surface it drives, mapped to the Qt
Quick Test cases (`apps/hearth/ui/tests/qml/tst_*.qml`) that exercise it.
Case names are `Suite::test_function` (the suite is the TestCase `name`).

Status:

- **UI**: driven from the UI (click, key, typed text, drop, dialog) against the real controller, with the outcome asserted.
- **logic**: exercised only by calling the controller, or by rendering a page without driving it.
- The four defects this work found are fixed; each now has a normal regression case. See "UI bugs found (fixed)".
- **none**: not exercised.

## How the suites stand in for hardware

- **Audio device**: `TestServices.useFakeRoom()` (`tests/test_room.cpp`) gives `HearthController` a fake room through `HearthController::set_test_outputs()`. The room has "Test speakers" (6 channels, the default), "Test headphones" (2 channels) and "Test receiver" (8 channels, with AC-3 and E-AC-3 passthrough). The real engine decodes real streams into it. The AC-4 suite plays tones from `TestServices.writeAc4Stream()`.
  - The fake device has its own clock. It records the frames, the peak level, and which endpoint opened. Thus "it plays" is a check of what the device received.
  - The receiver has a link (`TestServices.link()`), which reads each IEC 61937 burst and keeps the stream. Thus "it is sent as a bitstream" is a check of the bytes (`TestServices.linkCarried()`).
- **Network sink**: `TestServices.startTestSink()` runs the real `Sink` of `apps/hearth/testsink` in the same process. It gives it to `NetworkController` as a service that mDNS found (`NetworkController::sinks_for_test()` and `NetworkSinks::on_found()`). After that it is real: WebSocket dial, pairing with the code the sink prints, groups, player commands.
- **File dialogs**: under `-platform offscreen`, QtQuick.Dialogs shows its non-native dialog. The suites click the page's own button, which opens it, and then `accept()` it. The file is set as the dialog's selection before it opens, because the non-native dialog ignores a later selection.
- **Drag and drop**: `TestServices.dropFiles()` sends real DragEnter/DragMove/Drop events that carry file URLs to the window, so the page's own DropArea receives them.
- **Keys into Main.qml's window**: `TestServices.keyClick()` (`QTest::keyClick` on that `QWindow`). `TestCase.keyClick()` only ever reaches the test case's own window.
- **A restart**: a suite has one `HearthController` for its process. `TestServices.startAnotherWindow()` makes a second one with the same settings file, as a restart does. It has its own room: `without` removes an endpoint, and `otherReceiver` adds one that takes a bitstream. A case reads it through the controller's own properties and ends it with `closeWindow()`.

## Coverage

| # | Area | Feature | Before | After | Cases (after) |
|---|------|---------|--------|-------|---------------|
| 1 | Shell | Page switch (Play/Media/Speakers/Decoder/Network/Settings) | none | UI | Shell::test_headerPageSwitchShowsEachPage |
| 2 | Shell | Ctrl+1..Ctrl+6 page shortcuts | none | UI | Shell::test_ctrlDigitShortcutsSwitchPages |
| 3 | Shell | F1 opens Keyboard shortcuts | none | UI | Shell::test_f1AndTheHelpButtonOpenKeyboardShortcuts |
| 4 | Shell | `?` header button opens Keyboard shortcuts | none | UI | Shell::test_f1AndTheHelpButton..., Dialogs::test_shortcutsAboutLicencesChain |
| 5 | Shell | Escape stops the identify tone | none | UI | Shell::test_escapeStopsTheIdentifyTone |
| 6 | Shell | Header output summary (click / Space) opens the output picker | none | UI | OutputPicker::test_headerSummary..., Shell::test_outputSummaryOpensThePickerFromTheKeyboard |
| 7 | Shell | Header summary shows the output decision's reason | none | UI | OutputPicker::test_headerSummaryShowsTheOutputDecisionAndOpensThePicker |
| 8 | Shell | Theme/palette/text size applied at start and on change | none | UI | Shell::test_themePaletteAndTextSizeFollowTheSettings, SettingsPage::test_appearanceThemePaletteAndTextSize |
| 9 | Play | Add files... button (file dialog) queues files | logic | UI | Playback::test_addFilesDialogQueuesTheChosenFileWithItsProbedFacts |
| 10 | Play | Add folder... button (folder dialog) queues a folder | none | UI | Playback::test_addFolderDialogQueuesEveryStreamInTheFolder |
| 11 | Play | Drop files on the page | none | UI | Playback::test_droppedFilesAreQueuedAndAnUnplayableOneIsSkipped (and most Playback cases) |
| 12 | Play | Queue list reflects the queue, with probed facts per row | logic | UI | Playback::test_addFilesDialog... |
| 13 | Play | Click a queue row to play it | logic | UI | Playback::test_clickingAQueueRowPlaysThatItem |
| 14 | Play | Unplayable item: "not playable" pill + reason, skipped | none | UI | Playback::test_droppedFilesAreQueuedAndAnUnplayableOneIsSkipped |
| 15 | Play | Remove an item from the queue, by the row's own control | logic | UI | PlayQueue::test_rowRemoveControlTakesTheItemOut |
| 16 | Play | Now playing card (title, "next: ..." hint) | none | UI | Playback::test_playButtonPlaysIntoTheDeviceAndTheMonitorFollows |
| 17 | Play | Levels meters at play time | none | UI | Playback::test_playButton... (one meter per slot, off the floor) |
| 18 | Play | Loudness card | none | UI | Playback::test_playButton... (momentary LUFS present while playing) |
| 19 | Play | This frame card | none | UI | Playback::test_playButton... ("access unit" shown) |
| 20 | Play | Objects card (E-AC-3 objects; an AC-4 item's objects are rendered but not listed) | none | UI | MediaPage::test_objectMetadataShowsOnTheMediaPageAndWhilePlaying (skips when `objects-mdct.ec3` carries no object metadata in this build's reading) |
| 21 | Play | Signal path card (you hear it on: the device) | none | UI | Playback::test_playButton... |
| 22 | Play | Signal path "Choose..." opens the output picker | none | UI | OutputPicker::test_signalPathChooseOpensThePicker |
| 23 | Transport | Play / Pause | none | UI | Playback::test_playButton..., Playback::test_pauseButtonPausesTheDeviceAndPlayResumesIt |
| 24 | Transport | Stop | none | UI | Playback::test_nextPreviousAndStopButtons |
| 25 | Transport | Next / Previous (and their enabled states) | none | UI | Playback::test_nextPreviousAndStopButtons |
| 26 | Transport | Position scrubber seeks (press pauses, release seeks and resumes) | none | UI | Playback::test_scrubberSeeksToWhereItIsReleased |
| 27 | Transport | Elapsed / duration readouts | none | UI | Playback::test_playButton... |
| 28 | Transport | Gapless toggle (click, Space) | none | UI | Playback::test_gaplessToggleInTheTransportBar |
| 29 | Transport | Volume slider and dB readout | none | UI | Playback::test_volumeSliderTurnsTheDeviceDown (device peak drops >26 dB) |
| 30 | Transport | Note / error text | none | UI | Playback::test_droppedFilesAreQueuedAndAnUnplayableOneIsSkipped |
| 31 | Engine | Item plays: device opened at the item's rate, frames heard, non-silent | none | UI | Playback::test_playButton..., OutputPicker::test_playHere... |
| 32 | Engine | Queue advances by itself at the end of an item, gaplessly (one output open) | none | UI | Playback::test_theQueueAdvancesByItselfAtTheEndOfAnItem |
| 33 | Output picker | Lists this computer's endpoints (default marked, summary line) | none | UI | OutputPicker::test_headerSummary... |
| 34 | Output picker | Select a row + Play here moves playback there | none | UI | OutputPicker::test_playHereMovesPlaybackToThePickedEndpoint |
| 35 | Output picker | Passthrough section lists passthrough-capable endpoints, and a row there + Play here sends the item to the receiver as IEC 61937 bursts | none | UI | OutputPicker::test_headerSummary..., OutputPicker::test_passthroughRowSendsTheItemToTheReceiverAsABitstream (the link opens on the receiver, the bursts read back as E-AC-3, the PCM device closes; a PCM row moves it back) |
| 36 | Output picker | "playing here" pill on the open endpoint: its passthrough row while a bitstream goes out, its PCM row during a decode | none | UI | OutputPicker::test_headerSummary..., test_playHere..., test_passthroughRow..., test_receiverGetsADecodeOfWhatItDoesNotTake |
| 37 | Output picker | Cancel closes without changing the output | none | UI | OutputPicker::test_cancelLeavesTheOutputWhereItWas |
| 38 | Output picker | Network page... switches to Network | none | UI | OutputPicker::test_networkPageButtonSwitchesToTheNetworkPage |
| 39 | Media | Showing picker inspects another queue item | none | UI | MediaPage::test_showingPickerInspectsAnotherItem |
| 40 | Media | Stream / bitstream / objects cards show the file | none | UI | MediaPage::test_showingPicker..., test_objectMetadata... |
| 41 | Media | Copy JSON | none | UI | MediaPage::test_copyAndExportJson (clipboard read back) |
| 42 | Media | Export JSON... writes the file | none | UI | MediaPage::test_copyAndExportJson (file parsed) |
| 43 | Speakers | Layout presets | none | UI | SpeakersPage::test_layoutPresetsAndTheAsTextField |
| 44 | Speakers | Layout "as text" field (and refusal of a bad one) | none | UI | SpeakersPage::test_layoutPresetsAndTheAsTextField |
| 45 | Speakers | Height speaker realisation | none | UI | SpeakersPage::test_heightsRealizationNeedsAHeightLayout |
| 46 | Speakers | Routing grid: arrow keys, Space commits | UI | UI | SpeakersRouting::test_arrowKeys..., test_spaceCommits... |
| 47 | Speakers | Routing grid: click a cell to patch (6 real output columns) | logic | UI | SpeakersPage::test_routingGridClicksPatchSpeakersToDeviceOutputs |
| 48 | Speakers | "Use the device's order" / "Clear" buttons | logic | UI | SpeakersPage::test_routingGridClicksPatchSpeakersToDeviceOutputs, SpeakersPage::test_clearRoutingButtonUnpatchesEverySlot |
| 49 | Speakers | Size large / small per speaker | none | UI | SpeakersPage::test_sizeTrimAndDelayPerSpeaker |
| 50 | Speakers | Trim / delay fields: a refused value reverts to the one in effect | none | UI | SpeakersPage::test_sizeTrimAndDelayPerSpeaker |
| 51 | Speakers | Delay field | none | UI | SpeakersPage::test_sizeTrimAndDelayPerSpeaker |
| 52 | Speakers | Identify button per speaker (Identify / Stop) | none | UI | SpeakersPage::test_identifyButtonAndLevel, Shell::test_escapeStops... |
| 53 | Speakers | Crossover presets and exact field | none | UI | SpeakersPage::test_crossoverPresetAndExactField |
| 54 | Speakers | Identify level | none | UI | SpeakersPage::test_identifyButtonAndLevel |
| 55 | Decoder | E-AC-3 / AC-4 sub-page switch | UI | UI | DecoderSettings::test_formatSwitch..., DecoderApplied::test_ac4SubPageSharesTheDownmixAndNotTheMode, DecoderAc4::test_presentationDialogue... (the page turns to AC-4 when an AC-4 item plays) |
| 56 | Decoder | Dynamic range mode | UI | UI | DecoderSettings::test_modeSegmentedControl..., DecoderApplied::* |
| 57 | Decoder | DRC cut / boost sliders | logic | UI | DecoderApplied::test_customModeSlidersAndCheckboxes |
| 58 | Decoder | Heavy compression / dialogue normalisation checkboxes | logic | UI | DecoderApplied::test_customModeSlidersAndCheckboxes |
| 59 | Decoder | RF ceiling field | logic | UI | DecoderApplied::test_rfCeilingFieldTakesATypedValueInRfMode |
| 60 | Decoder | Stereo fold (Lo/Ro, Lt/Rt) | UI | UI | DecoderSettings::test_stereoFold... |
| 61 | Decoder | Lt/Rt phase shift / mix LFE checkboxes | logic | UI | DecoderApplied::test_stereoAndTransformCheckboxes |
| 62 | Decoder | Dual mono, objects, JOC domain, concealment | UI | UI | DecoderSettings::test_dualMono... |
| 63 | Decoder | Fast inverse transform checkbox | logic | UI | DecoderApplied::test_stereoAndTransformCheckboxes |
| 64 | Decoder | This stream / Programme cards show the playing stream | none | UI | DecoderApplied::test_settingsReachWhatIsPlaying |
| 65 | Decoder | AC-4 sub-page's shared downmix / bad-frame controls (no operating mode: decision 12) | none | UI | DecoderApplied::test_ac4SubPageSharesTheDownmixAndNotTheMode, DecoderAc4::test_eachControlWritesItsSetting |
| 66 | Decoder | Settings apply to the current item | none | UI | DecoderApplied::test_settingsReachWhatIsPlaying (RF is louder than Line at the device) |
| 67 | Network | Sink list shows a discovered sink | none | UI | NetworkPairing::test_discoveredSinkIsListedAndPairsWithTheCodeItShows (discovery injected, not mDNS) |
| 68 | Network | Look again (rescan) | none | UI | NetworkPairing::test_discoveredSink... (clicked; mDNS itself not exercised) |
| 69 | Network | Select a sink: pairing view; "Pair with this computer" starts the pairing (a selection alone does not) | none | UI | NetworkPairing::test_discoveredSink..., NetworkPairing::test_cancelEndsThePairingAttempt |
| 70 | Network | Type the sink's code, Pair: sink becomes paired | none | UI | NetworkPairing::test_discoveredSink... (the sink logs "paired with server") |
| 71 | Network | Cancel pairing | none | UI | NetworkPairing::test_cancelEndsThePairingAttempt |
| 72 | Network | Paired Hearth sink settings view (its outputs, crossover range) | logic | UI | NetworkPairing::test_pairedSinkSpeakersTabIsDisabledWhenTheSinkTakesNoSettings (the test sink's six outputs and its 40 to 250 Hz crossover range) |
| 73 | Network | Sink Speakers tab: disabled with the reason when the sink takes no settings; an edit reaches a sink that does | logic | UI | NetworkPairing::test_pairedSinkSpeakersTabIsDisabledWhenTheSinkTakesNoSettings, NetworkPairing::test_sinkThatTakesSettingsAppliesAnEditFromTheSpeakersTab (report shows "revision N · applied") |
| 74 | Network | Sink Decoder tab offers only what the sink lists | logic | UI | NetworkPairing::test_pairedSinkDecoderTabFollowsWhatTheSinkAccepts (test sink lists none, so all disabled) |
| 75 | Network | Sink report panel | logic | UI | NetworkPairing::test_pairedSinkDecoderTab... ("Nothing playing.", "0 bursts") |
| 76 | Network | New group, rename, delete | none | UI | NetworkPairing::test_groupsCreateRenameAddMemberAndDelete |
| 77 | Network | Group member: add, volume (heard by the sink), remove | none | UI | NetworkPairing::test_groupsCreateRenameAddMemberAndDelete |
| 78 | Settings | Gapless checkbox | none | UI | SettingsPage::test_playbackCheckboxesAndFailurePolicy |
| 79 | Settings | Resume queue checkbox | none | UI | SettingsPage::test_playbackCheckboxesAndFailurePolicy |
| 80 | Settings | When an item fails (skip / stop) | none | UI | SettingsPage::test_playbackCheckboxesAndFailurePolicy |
| 81 | Settings | Network name field | none | UI | SettingsPage::test_networkNameAndDiscovery |
| 82 | Settings | Look for Sendspin players checkbox | none | UI | SettingsPage::test_theSearchForPlayersFollowsItsSetting |
| 83 | Settings | Pairing records list and Forget | none | UI | NetworkPairing::test_pairingRecordShowsInSettingsAndForgetRemovesIt (after a real pairing) |
| 84 | Settings | Theme / palette / text size | none | UI | SettingsPage::test_appearanceThemePaletteAndTextSize |
| 84a | Settings | Motion (System / Reduced / Full): stored, an unknown value reads as System, applied to Theme at start and on change | none | UI | SettingsPage::test_appearanceMotion, Shell::test_motionFollowsTheSetting |
| 85 | Settings | Language | none | UI | SettingsPage::test_languageChoice |
| 85a | Media, Decoder | Right to left: a negative level that the page calculates ("-3.0 dB") is in a left-to-right isolate, so its sign stays before its digits. A left-to-right window has no isolate. | none | UI | MediaPage::test_mixLevelsKeepTheirSignInARightToLeftWindow, DecoderApplied::test_mixLevelsKeepTheirSignInARightToLeftWindow, Shell::test_ltrIsolatesANumberOnlyInAWindowThatReadsRightToLeft |
| 85b | Decoder | Right to left: in a number field (RF ceiling, "dBFS"), the number is at the start and the unit is at the end. They do not overlap. | none | UI | DecoderApplied::test_theUnitInTheRfCeilingFieldNeverCoversTheNumber |
| 85c | Play, Karaoke | Right to left: the first strong letter of a lyric line sets its direction. This applies to the strip, the singer's view and the timing dialog. The sung part grows from the start of the word. | none | UI | KaraokeLyrics::test_aLineIsSetOutInItsOwnDirectionWhateverWayTheWindowReads, KaraokeTiming::test_theWordsOfAnEnglishLineRunLeftToRightInAMirroredWindow, KaraokeTiming::test_theWordsOfAHebrewLineRunRightToLeftInAWindowReadLeftToRight |
| 86 | Settings | Save diagnostics.../Copy diagnostics | none | UI | SettingsPage::test_saveDiagnosticsWritesTheReport (file read back), SettingsPage::test_copyDiagnosticsPutsTheReportOnTheClipboard |
| 87 | Dialogs | Keyboard shortcuts dialog, About... chain, Close | none | UI | Dialogs::test_shortcutsAboutLicencesChain |
| 88 | Dialogs | About: version, Licences... chain, Close | none | UI | Dialogs::test_shortcutsAboutLicencesChain |
| 89 | Dialogs | Licences: notices text, Close | none | UI | Dialogs::test_shortcutsAboutLicencesChain |
| 90 | Dialogs | First run shows once; Not now / Open Speakers | none | UI | Dialogs::test_firstRunShowsOnceAndNotNowRemembersIt, test_firstRunOpenSpeakersGoesToTheSpeakersPage |
| 90a | Dialogs | At the largest text size, or with a taller font, Keyboard shortcuts, About and First run stay inside the window. The body scrolls, and the buttons stay visible. Page Up, Page Down, Home and End scroll it. A dialog that fits does not scroll. | none | UI | Dialogs::test_theDialogsOfTheChainAreCappedAtTheWindowAndScrollAtTheLargestTextSize, Dialogs::test_firstRunIsCappedAtTheWindowAndScrollsAtTheLargestTextSize, Dialogs::test_aDialogThatFitsDoesNotScroll |
| 91 | Output | Play to a network group (`selectOutputGroup`) | none | UI | OutputPicker::test_groupRowPinsPlaybackToTheGroup (the picker's group row, Play here, then a device row moves it back) |
| 92 | Network | Sink Firmware tab: asks the sink's own web server only while open, says when it does not answer, and offers nothing it could not do | none | UI | NetworkPairing::test_pairedSinkFirmwareTabAsksTheSinksOwnServerWhileOpen |
| 93 | Network | Firmware tab with no sink: renders and asks nothing; every firmware action is a safe no-op; an unreadable file is refused with why | none | logic | NetworkSinkSettings::test_firmwareTabAsksNothingWithNoSinkSelected, NetworkSinkSettings::test_everyFirmwareActionIsASafeNoOpWithNoSinkSelected |
| 94 | Decoder | AC-4 presentation picker and table (the one playing in bold) | none | UI | DecoderAc4::test_presentationDialogueAndDescriptionAreHeard (by keyboard: Down from Automatic selects presentation 1, which has no description. Presentation 2 has one. The test reads the text of the table, but does not check the bold row.) |
| 95 | Decoder | AC-4 dialogue enhancement slider | none | UI | DecoderAc4::test_eachControlWritesItsSetting, DecoderAc4::test_levelAndEnhancementAreHeardAsTheirFormulasSay (C up by the gain, to the stream's 9 dB cap, measured at the device) |
| 96 | Decoder | AC-4 dialogue level slider | none | UI | DecoderAc4::test_eachControlWritesItsSetting, DecoderAc4::test_presentationDialogue... (the dialogue alone, to the stream's 6 dB maximum) |
| 97 | Decoder | AC-4 audio description checkbox and its level | none | UI | DecoderAc4::test_eachControlWritesItsSetting, DecoderAc4::test_presentationDialogue... (the presentation carrying it plays; its level heard) |
| 98 | Decoder | AC-4 device list (the DRC decoder mode) | none | UI | DecoderAc4::test_eachControlWritesItsSetting (all six by keyboard; each mode's compression is held against the decoder's own by the [hearth][ac4] cases) |
| 99 | Decoder | AC-4 output level slider and dialogue normalisation checkbox | none | UI | DecoderAc4::test_eachControlWritesItsSetting, DecoderAc4::test_levelAndEnhancement... (2^((Lout - dialnorm) / 6) at -31 and -17 dBFS) |
| 100 | Decoder | AC-4 downmix, LFE in the fold, and the stream's preferred downmix | none | UI | DecoderAc4::test_downmixIsHeardWithTheStreamsGains (Lo/Ro, Lt/Rt and the LFE at the stream's gains, each tone against its coded level) |
| 101 | Decoder | AC-4 page readouts (dB values beside the sliders, "No AC-4 stream plays now.") | none | UI | DecoderAc4::test_aTheBannerIsGoneAndEveryCardIsLive, DecoderAc4::test_eachControlWritesItsSetting |
| 102 | Media | AC-4 item: Stream, Presentations and Metadata cards, and it plays | none | UI | MediaPage::test_ac4ItemIsDescribedAndPlays |
| 103 | Play | Signal-path hint when a sink is paired but no group is chosen as the output (with or without a group existing yet) | none | UI | NetworkPairing::test_playPageHintsAboutAPairedSinkNotInThePlayingGroup |
| 104 | Network | Post-pairing group prompt: make a group (with the name of the sink) or add to a group. The prompt goes away when the sink is a member, or with "Not now". | none | UI | NetworkPairing::test_networkPageOffersToGroupAJustPairedSink |
| 105 | Decoder | AC-4 Immersive and objects card: Layout (As coded, 5.1, 5.1.2, 5.1.4, 7.1, 7.1.2, 7.1.4) and Core decoding | none | none | No QML case drives the card. The settings reach the decoder in `[hearth][decoder-settings]` (`apps/hearth/engine/tests/test_decoder_settings.cpp`) and the layout fold in `[hearth][ac4]` (`apps/hearth/engine/tests/test_ac4_engine.cpp`), and neither goes through the page. `HearthController`'s map round-trip case does not carry these two keys, and its name mapping has none for the 5.1 segment |
| 106 | Settings | Diagnostics "View live…" dialog (the report, refreshed every 500 ms while open) | none | none | Not opened by any case. The report it shows is the one the Copy case reads back |
| 107 | Settings | Diagnostics HTTP endpoint (`ICLFORGE_HEARTH_DIAGNOSTICS_PORT`) | none | none | Not a window feature, so no QML case. `DiagnosticsHttpServer` is tested over a real loopback socket by `apps/hearth/engine/tests/test_diagnostics_server.cpp` (`[hearth][diagnostics]`, in `iclforge_tests_diagnostics_server`); the controller reading the variable is not tested |
| 108 | Network | Sink Decoder tab: choose Opus in place of PCM for audio Hearth decodes for the sink (offered only where the sink lists Opus) | logic | UI | NetworkPairing::test_pairedSinkDecoderTabOffersOpusForADecodedStream (the choice reaches `NetworkSinks`; that the group is then sent Opus is the engine case `a sink set to Opus is sent the decoded programme as Opus`) |
| 109 | Output | To a receiver, a queue of AC-3 items is sent byte for byte and the second joins the first on the one link | none | UI | OutputPicker::test_receiverIsSentTheFilesOwnBytesAndTheNextItemJoins (what the link carried is both files whole; it opened once) |
| 110 | Output | If the receiver does not take an item (AC-4), the engine decodes it to the same endpoint. The selection stays, and the next AC-3 item goes to the link again. | none | UI | OutputPicker::test_receiverGetsADecodeOfWhatItDoesNotTake |
| 111 | Output | To a receiver, a karaoke item with a reproduction chosen is decoded; "As coded" sends it, and changing the choice while it plays moves it | none | UI | OutputPicker::test_receiverGetsADecodeOfAKaraokeReproduction (the choice is written through the controller, not clicked on the Karaoke page) |
| 112 | Play, Decoder, Speakers | While a bitstream goes out, the window says that the receiver decodes it. The test checks the header, the three stages of the signal path, the closed volume control, the Decoder page and the Speakers page. | none | UI | OutputPicker::test_passthroughRowSendsTheItemToTheReceiverAsABitstream (the transcode's wording, E-AC-3 sent as AC-3, is not reached: the room's receiver takes both formats) |
| 113 | Output picker | When the picker opens, the engine reads the outputs again. If a selected receiver is off, the engine decodes. If a receiver came on, it is in the list, and gets the stream when selected. | none | UI | OutputPicker::test_receiverSwitchedOnIsSeenWhenThePickerOpens (`TestServices.setEndpointPassthrough()` switches the receiver. `keep_held_link_marks` in `hearth_controller_tests` covers the row of an open link.) |
| 114 | Output picker | Play here keeps the kind of row (this computer's output, a passthrough output, a group) and its id; giving a group up keeps the default | none | UI | OutputPicker::test_playHereKeepsTheKindOfRowAndItsId (from the settings file. The `kept output:` cases in `hearth_controller_tests` cover the keys and a damaged value.) |
| 115 | Output picker | The next start plays to the receiver of the last time, from the first item: it goes out as a bitstream | none | UI | OutputPicker::test_theNextStartPlaysToTheReceiverChosenLastTime (a second controller over the same settings, `TestServices.startAnotherWindow()`) |
| 116 | Output picker | The next start decodes to the device of the last time. If the device is not there, the default output plays, and the saved selection does not change. | none | UI | OutputPicker::test_theNextStartDecodesToTheDeviceChosenLastTime |
| 117 | Output picker | If the saved receiver is not there at a start, no other receiver replaces it. The engine decodes to the default output. When the receiver is there again, it is the selection again. | none | UI | OutputPicker::test_aReceiverThatIsNotThereIsNotReplacedByAnotherThatTakesABitstream (the second window's room has "Other receiver", which takes one) |
| 118 | Output picker | A group of the last time is selected again. Until it is ready, the engine refuses the item with the reason, and does not play it on this computer. If you click play, the item waits for the group, and plays when it is ready. | none | UI | OutputPicker::test_theNextStartKeepsTheGroupAndRefusesItemsUntilItIsReady, OutputPicker::test_playWaitsForTheKeptGroupToBeReady |
| 119 | Settings | About card: "About Hearth…" opens About, whose Licences… opens the notices; the keyboard reference is not opened on the way | none | UI | SettingsPage::test_aboutCardAsksForTheAboutDialog; Dialogs::test_settingsAboutOpensAboutAndItsLicences |
| 120 | Decoder | E-AC-3 associated service to mix in, and its level | none | UI | DecoderApplied::test_anAssociatedServiceChosenIsHeard (audio description chosen by keyboard is heard at the device, its slider's left end is 12 dB down, and a service the stream does not carry changes nothing) |
| 121 | Output picker | A receiver that comes on while Hearth runs is seen with no click, and the kept one is selected again | none | UI | OutputPicker::test_aChosenReceiverSwitchedOnIsSeenWithThePickerShut (the `[output-watch]` cases in `iclforge-hearth-tests` cover the watch) |
| 122 | Media | Audio track of a file with more than one | none | UI | MediaPage::test_trackPickerChoosesTheTrackThatPlays |
| 123 | Karaoke, Play | The words of a text track in the item. A lyrics file adjacent to the item goes first. | none | UI | KaraokeLyrics::test_the_words_inside_the_item_are_shown_and_a_file_beside_it_goes_first |
| 124 | Karaoke | Save a take as a karaoke stream: the reason if it cannot, the progress, Cancel, Play it | none | UI | MicrophoneCard::test_a_take_is_saved_as_a_karaoke_stream_in_one_press |
| 125 | Network | Pairing waits, with the sink's own words, until a person allows it on the sink | none | UI | NetworkPairing::test_aSinkWaitsUntilPairingIsAllowedOnIt |
| 126 | Network | Paired sink's Name field: a new name reaches the sink and comes back; an empty field changes nothing | none | UI | NetworkPairing::test_pairedSinkIsRenamedFromItsPage |
| 127 | Settings | Let web browsers on this network play: the address of the page, which answers only while the setting is on | none | UI | SettingsPage::test_webBrowsersMayPlayOnlyWhileTheSettingIsOn (`apps/demos/wasm/tests/hearth-player/` plays through the page) |

### Totals

| | Before (4 suites, 18 cases) | After (23 suites, 239 cases) |
|---|---|---|
| UI | 5 | 128 |
| logic only | 16 | 1 (row 93: nothing to select) |
| none | 110 | 3 (rows 105 to 107) |

### Cases without a feature row of their own

These cases call a controller surface directly, or guard a regression, and belong to no single row
above.

| Case | What it checks |
|---|---|
| DecoderAc4::test_twoChangesInOneTurnBothLand | Two AC-4 page controls changed in one turn of the event loop both land. Each page write used to copy the settings it last read, so the second put the first back |
| DecoderSettings::test_emptyMapChangesNothing | `setDecoderSettings({})` leaves every setting as it was, and does not reset them to their defaults |
| DecoderSettings::test_twoWritesInOneTurnBothLand | Two keys written in one turn, each alone, both show at once and still show once the engine's status has caught up |
| DecoderSettings::test_slidersCheckboxesAndTextFieldsRoundTripThroughTheController | Cut, boost, heavy compression, dialogue normalisation, RF ceiling, phase shift, LFE and fast inverse transform each read back what was written |
| NetworkPairing::test_codeTypedWrongSaysSoAndTheRightOnePairs | A wrong code is reported and empties the boxes, and the right one then pairs the sink |
| NetworkSinkSettings::test_nothingSelectedLeavesEveryPropertyAtItsEmptyDefault | Every sink property is empty while no sink is selected |
| NetworkSinkSettings::test_everySetterIsASafeNoOpWithNoSinkSelected | Every sink setter and identify call does nothing, without an error, while no sink is selected |
| NetworkSinkSettings::test_everyPageRendersSafelyWithNoSinkSelected | The sink's Speakers, Decoder, Report and Only-on-sink pages render against empty data |
| Playback::test_aFileHandedAtLaunchGoesBehindTheQueueAndPlays | `main()` calls `openAndPlay` for a file on the command line. It adds the file at the end of the queue and starts that file, not the next item of the queue. |
| PlayQueue::test_urlToLocalFileConvertsAUrlWithoutThrowing | `urlToLocalFile` converts a `url` value as a file dialog hands it over. Its failure was the crash the Add files and Add folder dialogs and the drop area hit |
| PlayQueue::test_addFilesAppendsRowsWithTitleFromTheFileName | `addFiles` appends rows titled by file name |
| PlayQueue::test_addFilesReflectedInThePageQueueList | The page's queue list follows additions and removals |
| PlayQueue::test_playItemChangesCurrentIndex | `playItem` moves the current index and marks that row current |
| PlayQueue::test_emptyQueueHintWrapsInsideTheQueueColumn | An empty queue's hint wraps inside the queue column, at 100% and 175% text size, left to right and mirrored. It used to keep its own width, with both ends of its second line cut off |
| SpeakersRouting::test_setRoutingAssignmentRoundTripsThroughTheController | `setRoutingAssignment` patches one slot and unassigns it again |
| SpeakersRouting::test_clearRoutingAndUseDeviceOrderRoundTripThroughTheController | `clearRouting` unassigns every slot and `useDeviceOrder` patches them in the device's order |

Gaps that remain inside covered rows:

- There is no test of the trim, delay, routing and identify edits of a sink. The test sink does not support them (`management.routing` false, trim range 0..0, `identify` false). Only the layout edit goes to a sink.
- The group volume slider and each member's mute checkbox are not driven. Only a member's volume slider is (row 77).
- A stream whose object metadata is not read makes row 20's case skip, and no case plays an AC-4 item with objects through the window.
- The Only-on-sink panel is rendered but its text is not read.
- The Firmware tab's Update, Roll back and Restart are not driven: the test sink serves no firmware routes. The client behind them (`apps/hearth/engine/src/sink_firmware.hpp`) has tests in `iclforge-hearth-tests` with a simulated board (`[sink-firmware]`). A hidden live case tests a real board: `apps/hearth/engine/tests/test_sink_firmware_board.cpp`.

## UI bugs found (fixed)

Each was first shown failing on the unfixed code, then fixed.

1. **hearth segfaulted on start (Qt 6.9.3, qmlcachegen-compiled QML).**
   - Cause: `Network.qml`'s `Loader.sourceComponent` read members off a local (`const group = NetworkController.selectedGroup; if (group && group.id ...)`). qmlcachegen compiled that as a value-type lookup on QVariant, passing `QMetaType::fromName("QVariant").metaObject()` (null) to `AOTCompiledContext::initGetValueLookup()`, which dereferenced it.
   - Fix: the binding reads `NetworkController.selectedGroup.id`, `.selectedSink.id` and `.selectedSink.badge` straight off the singleton. The generated `Network_qml.cpp` now has no QVariant value lookups. The behaviour is unchanged, because an empty map's `.id` is undefined. A comment at the binding says why it must not be "simplified" back.
   - Check: `QT_QPA_PLATFORM=offscreen build/gui-cov/bin/hearth` under `timeout 5` now exits 124 (still running); before the fix it exited 139.
   - The `QML_DISABLE_DISK_CACHE=1` workaround is gone from `apps/hearth/ui/tests/CMakeLists.txt`, so every suite runs the compiled QML.
   - Regression: `NetworkPageAot::test_networkPageBuildsWithNothingSelected` and `test_networkPageBuildsWithAGroupSelected` (unskipped; both segfaulted before the fix, as did `shell`).
2. **Speakers "Clear" did nothing while a device was open.**
   - Cause: `HearthController::clearRouting()` posted a patch sized for zero outputs, which `PcmOutput::set_routing()` refuses.
   - Fix: it now posts every slot unassigned for the open device's own output count (`Routing::from_outputs(all -1, routingOutputs)`).
   - Regression: `SpeakersPage::test_clearRoutingButtonUnpatchesEverySlot`.
3. **The sink Speakers tab offered edits that were silently dropped.**
   - Cause: the sink's state did not list the Settings command, but the controls were enabled anyway.
   - Fix, in NetworkController:
     - `sinkSpeakerSettings.settingsAccepted` says whether the sink's `iclforge_state` lists the Settings command.
     - The report says "The sink does not take settings from Hearth." instead of "Nothing sent yet.".
     - A push that is refused anyway is recorded (`note_push()`) and reported as "not sent: ...".
   - Fix, in QML: `NetworkSinkSpeakers.qml` disables every control and shows the reason (`networkSinkSettingsBlocked`). `NetworkSinkDecoder.qml`'s `accepts()` also needs the command.
   - The test sink gained `SinkOptions::accept_settings` (off by default), so a sink that does take settings can be shown receiving an edit.
   - Regressions: `NetworkPairing::test_pairedSinkSpeakersTabIsDisabledWhenTheSinkTakesNoSettings` and `NetworkPairing::test_sinkThatTakesSettingsAppliesAnEditFromTheSpeakersTab`.
4. **A refused trim or delay value stayed displayed after focus left.**
   - Fix: both fields now carry the same `Binding on text { when: !activeFocus }` restore as the page's layout and crossover fields. The page restores the old value and does not clamp, so this agrees with it.
   - Regression: `SpeakersPage::test_sizeTrimAndDelayPerSpeaker`.

Not bugs, but worth knowing:

- An item's facts (codec, channels, duration) are read when the engine opens it, not when it is added. A new row shows only its file name until the engine opens it.
- In the non-native dialog, `FileDialog.accept()` keeps only a selection that was made before `open()`.

## C++ coverage (secondary measure)

These are line figures from `build/gui-cov`, with the Hearth `.gcda` files cleared before each run.
They were measured with fourteen suites, before the AC-4 engine, the diagnostics endpoint and the
fifteenth suite, and there is no newer measurement:

| | Before | After |
|---|---|---|
| `apps/hearth/engine` | 835 / 5184 lines, 16.1% (4 original suites) | 3105 / 5184 lines, 59.9% (14 suites) |

- `apps/hearth/ui/*.cpp` (the controllers) is not instrumented in this tree, because `iclforge::coverage` is not applied to the Qt app or test targets. So the controllers have no gcov figure.
- `/opt/gui-cov.sh` searches the whole repository for `.gcda` files, including other build trees. Its figure for `apps/hearth` (80%+) mostly comes from `iclforge-hearth-tests` runs elsewhere. To count only these suites, add `build/gui-cov/apps/hearth` as gcovr's search path.

## Running

```
cmake --build <build dir> --target hearth_qmltests
ctest --test-dir <build dir> -L hearth-ui --output-on-failure
```

`ctest` runs each `tst_*.qml` file as its own process (`hearth_qml_tests_<suite>`, with a 300 s
limit), under `QT_QPA_PLATFORM=offscreen` and `QT_QUICK_BACKEND=software`. `-R
hearth_qml_tests_` selects the same set by name, and `-j2` runs two suites at a time.
