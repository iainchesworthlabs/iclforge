# ESPHome

`firmware/esphome/components/iclforge/` is an ESPHome external component. It plays AC-3 and E-AC-3 through
ESPHome's own media player, and lends its decoder to other components.

**The media source.** `media_source: - platform: iclforge` takes an `http://` or `https://` address of a
`.ac3`, `.ec3` or `.eac3` file and feeds the `speaker_source` media player with stereo or mono PCM. It runs
`iclforge::Player`, the player the [ESP32-S3 page](esp32-s3.md) describes: one task fetches, one decodes, and
the speaker's own buffer paces both. A wider stream is folded by the decoder, and an Atmos stream plays as
its bed. The media player's pipeline needs `format: NONE`, or Home Assistant converts the file before the
board sees it.

**The decoder.** `iclforge:` gives another component an `IclForgeComponent`, which takes bytes and hands back
planar float PCM, one access unit at a time.

There is no AC-4 or TrueHD. The configuration, the options and an example are in
[`firmware/esphome/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/esphome/README.md).

The component reaches the library by git reference and not from the registry:
`add_idf_component` writes `git:`, `version:` and `path:` into the generated
`idf_component.yml`, which is the form the IDF component manager wants for a component in a
subdirectory. Nothing here is blocked on [publishing](esp32-s3.md#the-esp-idf-component). It also sets the
project's C++ standard to C++23, which the library's headers need.

It has been compiled for the ESP32-S3 and has not been played on a board.

CI runs `esphome config` over `firmware/esphome/tests/` against a local source pointing
at the working tree, which exercises the schema and `to_code` including the `add_idf_component`
call, and asserts that a `buffer_size` no access unit fits in is rejected. It does **not** compile
the firmware: that would clone ICL Forge at the configured ref and build the whole IDF project,
which says nothing about the code under review, since the ref it fetched is not that code. The
job is the `esp-component` call in the `esp` lane of `ci.yml`, which runs after a merge to main that
changes the ESP32 trees or a tree its component ships, and nightly ([the lane table](../../ci-lanes.md#lane-table),
[CI for many agents](../../ci-agentic.md#the-tiers)).

## Where to go next

- [ESP32-S3](esp32-s3.md) — the component this wraps, and the board it targets by default.
- [Bare metal overview](index.md) — how the pages in this section relate.
