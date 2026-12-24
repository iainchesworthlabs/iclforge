# Recorded `GET /status` payloads

These files are the answers of the firmware to `GET /status`, without changes. `rendering.spec.js` sends them to the page. We recorded them on 2026-09-11 from `firmware/hearth-sink` in QEMU. The stream came from port 18100 of the host.

The files are older than #638. After that change, a new play starts with empty values, and the state is `opening` while the source opens. `rendering.spec.js` also tests that format.

**The first set** has the settings `sdkconfig.defaults;sdkconfig.ci-http`:

| File | What the device did before |
|---|---|
| `finished-eac3.json` | It played the demo of the WASM page (`apps/demos/wasm/assets/demo.ec3`, E-AC-3 5.1 with objects) to its end, 250 access units. |
| `finished-ac3.json` | It played its own sample (`stream/sample.ac3`, AC-3 5.1, no objects) to its end. |
| `refused.json` | It got a `POST /play` with an `ftp://` address and refused it. The answer is `202`, the state is `stopped`, and the address does not change. |
| `playing-eac3.json` | It was in the middle of the demo, with eight copies in one file. |
| `stopped.json` | It got `POST /stop` during a play. The values are those of the play before. |
| `failed-decode.json` | It played the demo with errors in the access units 100 to 109. The decoder stopped with error 2. |
| `failed-open.json` | It got an address with no server. The state is `failed`, and `failed` is false. |

**The second set** is from the same day, with the fields `sink_slots`, `stream.layout`, `render`, `coded` and `silent`. The settings are `sdkconfig.ci-http714` (twelve slots), and `sdkconfig.ci-http` (two slots) for the last file. The streams are in `firmware/hearth-sink/www/`, on port 18300.

| File | What the device did before |
|---|---|
| `finished-714.json` | It played `714-walk.ec3` to its end, 7.1.4 on 7.1.4. |
| `playing-714.json` | It was in the middle of the same stream. |
| `finished-51-on-714.json` | It played `layout-51.ec3` on 7.1.4. The rear and the height channels are silent. |
| `next-51.json` | It then got `PUT /layout` with `5.1`. `layout` is for the next play, and `stream.layout` is for the last one. |
| `finished-714-on-51.json` | It played `layout-714.ec3` on 5.1. The rear and the height channels go to the other speakers. |
| `finished-51-on-20.json` | It played `layout-51.ec3` on 2.0, with the Lo/Ro downmix. |
| `finished-dualmono-on-714.json` | It played `eac3-dualmono.ec3` on 7.1.4: two mono programmes on L and R. |
| `finished-objects-as-bed.json` | It played `demo.ec3` on 7.1.4, with the objects as their bed. |
| `failed-sample-rate.json` | It refused `ac3-51-44k.ac3`, because the output operates at 48 kHz. |
| `finished-20.json` | It played the demo on 2.0, with two slots. |

QEMU does not have sufficient memory for objects on a layout with height channels. For that condition, `rendering.spec.js` changes the related fields of these files.
