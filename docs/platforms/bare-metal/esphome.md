# ESPHome

`firmware/esphome/components/iclforge/` is an external component for ESPHome. `IclForgeComponent` takes bytes and gives planar float PCM. It contains an `iclforge::ac3::Eac3Decoder` and an `iclforge::ac3::io::AccessUnitAccumulator`.

The platform `media_source: - platform: iclforge` plays an `http` or `https` address of an `.ac3`, `.ec3` or `.eac3` file through the `speaker_source` media player of ESPHome. It folds the stream to stereo or mono. [`firmware/esphome/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/esphome/README.md) has an example.

These are its limits:

- It plays an Atmos stream as its bed.
- It has no AC-4.
- The tests use an ESP32-S3 board configuration only. It compiles for that part, with ESP-IDF 5.5.6 (the default of ESPHome) and 6.1.1. There is no recorded play on a board.

**The decoder.** `iclforge:` gives another component an `IclForgeComponent`, which takes bytes and hands back
planar float PCM, one access unit at a time.

There is no AC-4 or TrueHD. The configuration, the options and an example are in
[`firmware/esphome/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/esphome/README.md).

iclforge:
  version: main   # a git ref of iclforge itself that has firmware/esp-idf/iclforge
  buffer_size: 16384
```

**Two versions.** The `ref` of `external_components` selects the version of the ESPHome component. The `version:` of `iclforge:` selects the version of the library. Set the two of them to a fixed version for a device that must continue to work. `version:` must name v0.11.0-beta.1 or later, or `main`. Older tags have the ESP-IDF component in a different directory (`esp-idf/iclforge`).

**`buffer_size`** is the size of the input buffer. The minimum is 4,160 bytes, which is one syncframe and the next header. 16 KB holds the largest Atmos access unit.

**How it gets the library.** `add_idf_component` writes `git:`, `version:` and `path:` into the generated `idf_component.yml`. The component does not need the [ESP-IDF registry](esp32-s3.md#the-esp-idf-component).

**CI.** The `esp-component` job runs `esphome config` on the configurations in `firmware/esphome/tests/`, with the component from the working tree. It checks the schema and `to_code`, and makes sure that a `buffer_size` that is too small gives an error. It does **not** compile the firmware, because that build gets the library from Git and not from the change. The job runs each night, and after a merge that changes the ESP32 code ([lane table](../../ci-lanes.md#lane-table), [CI for many agents](../../ci-agentic.md#the-tiers)).

[`firmware/esphome/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/esphome/README.md) has more information, for example why PSRAM is useful on a board that also uses Wi-Fi.

## Where to go next

- [ESP32-S3](esp32-s3.md) has the ESP-IDF component that this one uses, and the default board.
- [Bare metal overview](index.md) shows how the pages in this section relate.
