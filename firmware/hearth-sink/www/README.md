# The stream set

These streams are for the `http` source of the Hearth sink. Some are 7.1.4 streams that use all the twelve slots of a 7.1.4 output. The others have different layouts, codecs, substreams, programmes and coding tools. Some are from other encoders, and some have objects.

`streams.json` describes each stream. It also gives the level that each slot of a 7.1.4 output must have.

## Serving it

From the root of the repository:

```bash
python3 -m http.server 8000 --bind 0.0.0.0 --directory firmware/hearth-sink/www
```

Then play `http://<host>:8000/714-walk.ec3` with `POST /play`. For a board, the host is the address of the computer on the network. For QEMU, it is `10.0.2.2`.

## What plays where

A 7.1.4 output needs a sink with twelve slots or more:

| Sink | 7.1.4 |
|---|---|
| `capture` | Yes, with `CONFIG_ICLFORGE_EXAMPLE_CAPTURE_TDM=1`. It has no peripheral. CI plays the set on it on QEMU (`sdkconfig.ci-http714`). |
| `i2s` on an ESP32-S3 | Only with 16-bit slots and a second I2S line. One line has a maximum of 128 bits in a frame. |
| `i2s_wide` on an ESP32-P4 | Yes, on chip revision v3.x. TDM does not start on revision v1.x. |

- A sink with two slots plays each stream, folded to 2.0.
- `streams.json` has `"psram": true` for the streams that need a board with PSRAM (`sdkconfig.psram`). These are 7.1.4 with enhanced coupling or with transient pre-noise processing.
- The firmware places objects when the layout has height loudspeakers (`CONFIG_ICLFORGE_EXAMPLE_OBJECTS`).
- `objects-mdct.ec3` and `height.ec3` are in the MDCT-band domain (`CONFIG_ICLFORGE_EXAMPLE_JOC_DOMAIN=1`).
- `demo.ec3` and `514-joc-dee.ec3` are in the QMF domain, which needs PSRAM.
- The player refuses `ac3-51-44k.ac3`, because it is at 44.1 kHz and the sink runs at 48 kHz.

## Making it again

```bash
python tools/generators/gen_device_streams.py --forge <a host build's forge>
```

This command writes each stream and `streams.json` again. The levels are from the decoder of the host at that time. CI compares the emulated board with them (`tools/checks/check_stream_set.py`). If you change the output of the decoder, CI fails until you make the set again.
