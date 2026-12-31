# Play in a web browser

A phone, a tablet or a computer can play in a Hearth group with only its browser. Hearth serves a page on your network, and the page is a Sendspin player.

## Set it up

1. In Hearth, open **Settings** and select **Let web browsers on this network play**. Hearth shows one address for each network of the computer, for example `http://192.168.1.20:8927`.
2. On the other device, open the address. Type a name for the player, and select **Start**.
3. In Hearth, open the **Network** page and select the new player. Select **Pair with this computer**.
4. The page shows a code of six digits. Type it in Hearth.
5. Add the player to a group, and play to the group.

The browser keeps the pairing. The next time, open the page and select **Start**. If Hearth stops and starts again, an open page connects by itself. If you forget the web player in Hearth, an open page connects again and you can pair it with a new code.

On Windows, the firewall can ask for permission for Hearth when you select the setting. Permit the private network.

## What it plays

The page gets 16-bit PCM in stereo, 5.1 or 7.1. Hearth decodes and renders each format for it, as for each other standard Sendspin player.

If the browser tells the page that the output has six channels or more, the page shows **Speakers**. The page first selects the largest number of speakers that the output has. **Test the speakers** plays a tone from each speaker in turn, and shows its name. If a tone comes from the wrong speaker, select 5.1 or stereo. The browser keeps your selection.

The number of channels comes from the sound settings of the computer. If the page does not show **Speakers**, set the output to 5.1 or 7.1 in the operating system, and load the page again. On Linux, Chromium reads the default number of channels of the audio server (`default-sample-channels` in PulseAudio), and not that of the device.

The page adjusts its speed by a maximum of 0.5% to stay in time with the group. It uses the output delay that the browser reports. If a loudspeaker has more delay, for example a Bluetooth loudspeaker, increase **Delay of the loudspeaker** until the sound agrees with the other players.

## Languages

The page has the languages of Hearth: English, French, German, Spanish, Arabic, Hebrew and Yiddish. It uses the first of the languages of the browser that it has. To use a different one, select it at the bottom of the page, and the browser keeps your selection.

A machine made the translations, and no speaker of the six languages read them. The page tells you this. They use [the words and the forms of address of Hearth's window](index.md#languages).

If you add or change text on the page, write the six translations in `languages.js` in the same pull request. The test in CI fails if a language has no translation for a sentence.

## Limits

- **Keep the page open and the screen on.** Many phones stop the sound of a page when the screen locks or a different application opens. A page through HTTP cannot keep the screen on.
- **You must open the page.** Hearth cannot find or start a browser, because a page cannot listen on the network or use mDNS.
- **The page is HTTP, not HTTPS.** A browser does not let an HTTPS page connect to a computer on the local network that has no certificate. The audio is encrypted, but the page is not. See [the threat model](../threat-model.md#sendspin-hearths-server-and-its-sinks).
- **7.1 is the maximum.** A browser has no channels for height speakers. It also cannot pass a coded stream, such as E-AC-3, to a receiver in time with the group. If the layout of Hearth has eight speakers and some are height speakers, the page gets 5.1.
- **An iPhone or an iPad plays stereo.** The player sends the sound through a media stream there. Most Android phones also have only two channels.
- **A new number of speakers can wait for the next item.** If you change **Speakers** while the group plays, the page can stay silent until the next item starts.
- **One player for each browser.** If you start the page in a second tab, the first tab stops.

## Tests

CI plays to the page in Chromium with `hearth-testserver --web`. The test pairs, and compares the time of the sound with the clock of the server. It then starts the server again and makes sure that the page connects without a code. Other tests examine the languages, and the channel that each tone of a 5.1 or 7.1 programme goes to (`apps/demos/wasm/tests/hearth-player/`). The time is the time that the browser reports, not a measurement with a microphone. There is no recorded run on a phone, or in Safari or Firefox.

CI has no surround output, so its page gets a simulated one. On 2026-12-31, Chromium 159 on Linux played 7.1 from Hearth's server to a virtual PulseAudio device with eight channels. A recording had each tone at its own speaker. The speaker test did the same at 5.1 and 7.1.

Real loudspeakers, Windows and macOS are not tested. The Web Audio standard gives no channel order for 7.1, so a different browser can exchange the side and the rear speakers. The speaker test shows this.

## The parts

| Part | What it has |
|---|---|
| `apps/hearth/web/page/` | The page |
| `external/sendspin-js/` | The Sendspin player that the page uses: [sendspin-js](https://github.com/Sendspin/sendspin-js), as one file |
| `NetworkSinks::let_browsers_play()` | The switch for the page and its port |

The page does not use the WebAssembly modules of this project. The official player already has the encryption, the pairing and the clock of the protocol. With PCM, the browser has nothing to decode.
