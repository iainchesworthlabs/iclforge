# ESPHome

`firmware/esphome/components/iclforge/` is an external component for ESPHome. `IclForgeComponent` takes bytes and gives planar float PCM. It contains an `iclforge::ac3::Eac3Decoder` and an `iclforge::ac3::io::AccessUnitAccumulator`.

The platform `media_source: - platform: iclforge` plays an `http` or `https` address of an `.ac3`, `.ec3` or `.eac3` file through the `speaker_source` media player of ESPHome. It folds the stream to stereo or mono. [`firmware/esphome/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/esphome/README.md) has an example.

These are its limits:

- It plays an Atmos stream as its bed.
- It has no AC-4.
- On an ESP32-C6, it is for stereo files only, and the speaker must have `buffer_duration: 100ms`. AC-3 2.0 and E-AC-3 2.0 played on one board. 5.1 and Atmos files are too slow to decode there, and a play stops with an error. The README has [the errors and their causes](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/esphome/README.md#when-a-play-stops-with-an-error).
- On an ESP32-S3, it compiles, but there is no recorded play on a board.

**The decoder.** `iclforge:` gives another component an `IclForgeComponent`:

```yaml
iclforge:
  buffer_size: 16384
```

**The version.** The `ref` of `external_components` selects the version of the component and of the library. Set it to a tag for a device that must continue to work. v0.12.0-beta.1 and older versions do not compile in ESPHome.

**`buffer_size`** is the size of the input buffer. The minimum is 4,160 bytes, which is one syncframe and the next header. 16 KB holds the largest Atmos access unit.

**How it gets the library.** ESPHome clones the full repository, and the build uses `firmware/esp-idf/iclforge` of that clone. The component does not need the [ESP-IDF registry](esp32-s3.md#the-esp-idf-component).

**CI.** The `esp-component` job runs `esphome config` on the configurations in `firmware/esphome/tests/`, with the component from the working tree. It checks the schema and `to_code`, and makes sure that a `buffer_size` that is too small gives an error. It also compiles the setup of the README, with the component from GitHub at the commit of the run. The job runs each night, and after a merge that changes the ESP32 code ([lane table](../../ci-lanes.md#lane-table), [CI for many agents](../../ci-agentic.md#the-tiers)).

[`firmware/esphome/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/esphome/README.md) has more information, for example why PSRAM is useful on a board that also uses Wi-Fi.

## Where to go next

- [ESP32-S3](esp32-s3.md) has the ESP-IDF component that this one uses, and the default board.
- [Bare metal overview](index.md) shows how the pages in this section relate.
