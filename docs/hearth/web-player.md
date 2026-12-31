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

The page gets PCM: stereo, 16 bits. Hearth decodes and renders each format for it, as for each other standard Sendspin player.

The page adjusts its speed by a maximum of 0.5% to stay in time with the group. It uses the output delay that the browser reports. If a loudspeaker has more delay, for example a Bluetooth loudspeaker, increase **Delay of the loudspeaker** until the sound agrees with the other players.

## Languages

The page has the languages of Hearth: English, French, German, Spanish, Arabic, Hebrew and Yiddish. It uses the first of the languages of the browser that it has. To use a different one, select it at the bottom of the page, and the browser keeps your selection.

A machine made the translations, and no speaker of the six languages read them. The page tells you this. They use [the words and the forms of address of Hearth's window](index.md#languages).

If you add or change text on the page, write the six translations in `languages.js` in the same pull request. The test in CI fails if a language has no translation for a sentence.

## Limits

- **Keep the page open and the screen on.** Many phones stop the sound of a page when the screen locks or a different application opens. A page through HTTP cannot keep the screen on.
- **You must open the page.** Hearth cannot find or start a browser, because a page cannot listen on the network or use mDNS.
- **The page is HTTP, not HTTPS.** A browser does not let an HTTPS page connect to a computer on the local network that has no certificate. The audio is encrypted, but the page is not. See [the threat model](../threat-model.md#sendspin-hearths-server-and-its-sinks).
- **One player for each browser.** If you start the page in a second tab, the first tab stops.

## Tests

CI plays to the page in Chromium with `hearth-testserver --web`. The test pairs, and compares the time of the sound with the clock of the server. It then starts the server again and makes sure that the page connects without a code. A second test examines the languages (`apps/demos/wasm/tests/hearth-player/`). The time is the time that the browser reports, not a measurement with a microphone. There is no recorded run on a phone, or in Safari or Firefox.

## The parts

| Part | What it has |
|---|---|
| `apps/hearth/web/page/` | The page |
| `external/sendspin-js/` | The Sendspin player that the page uses: [sendspin-js](https://github.com/Sendspin/sendspin-js), as one file |
| `NetworkSinks::let_browsers_play()` | The switch for the page and its port |

The page does not use the WebAssembly modules of this project. The official player already has the encryption, the pairing and the clock of the protocol. With PCM, the browser has nothing to decode.
