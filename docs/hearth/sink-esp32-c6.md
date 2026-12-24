# An ESP32-C6 sink

`hearth_sink` operates on the ESP32-C6 as a stereo Sendspin player. It decodes AC-3 and E-AC-3 streams with a maximum of two coded channels. It refuses a wider stream before a decoder opens, and the console shows the reason one time for each stream.

The limit is memory, and not decode speed. The C6 has no PSRAM, and thus the buffers of the player and of Wi-Fi are together in the internal RAM. A test on a board on 2026-09-22 played AC-3 and E-AC-3 5.1. Each stopped in about 12 seconds, because the decoder could not get its memory. The chip decodes 5.1 in real time with Wi-Fi on ([ESP32-C6 platform page](../platforms/bare-metal/esp32-c6.md)).

The E-AC-3 decoder now uses less memory: its 5.1 peak in the fixed tier was 164,066 bytes, and is now 109,806 bytes. There is no recorded test on a board that shows if the limit changed.

The C6 also accepts PCM and Opus. Opus uses much less data, and helps on a busy Wi-Fi network ([What a network sink gets](index.md#what-a-network-sink-gets)).

## Karaoke streams

A karaoke stream (`bsmod` 7, wider than 1/0) at 3/2 has five coded channels and an LFE. This is more than the two channels that this board decodes. Thus Hearth decodes the stream, applies the reproduction, and sends stereo PCM to the C6. This is the same for AC-3 and E-AC-3. The board lists `eac3` in its karaoke codecs, but the channel limit still applies.

On 2026-10-12, Hearth showed this text for a C6: "This sink decodes AC-3 up to 2 channels, and this stream has 6, so it is decoded here and folded to 2.0 PCM". It showed the same for E-AC-3. The live karaoke tests compare the outputs of a board with a decode on the host. Thus they do not run for a board like this, and tell you why. The sound from a C6 is the same reproduction as on the other members of the group ([Karaoke](../karaoke/index.md)).

**The C6 build does not decode AC-4.** `CONFIG_ICLFORGE_AC4` builds the decoder for this chip in the fixed-point tier, but there is not sufficient memory for it and Wi-Fi together:

| | Bytes |
|---|---|
| Peak of the AC-4 decoder at 2.0 | 286,365 |
| Free with Wi-Fi on | About 236,000 |
| Free with the sink and its player on | 117 KB |

If an AC-4 stream comes to such a build, the board refuses it (`why: "memory"`) and continues to operate ([ESP32-C6](../platforms/bare-metal/esp32-c6.md#ac-4)). Hearth sends AC-4 programmes to a C6 as PCM. The ESP32-P4 and the ESP32-S3 decode AC-4 from a Sendspin group ([ESP32-P4](../platforms/bare-metal/esp32-p4.md#ac-4-from-a-server)).

A stereo group of a C6 and an S3 played for ten minutes without an underrun on the two boards ([example README](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md#on-the-esp32-c6)). CI builds the C6 image but cannot run it, because `idf.py qemu` does not have the C6.

Pairing, groups and firmware updates are the same as on the S3. See [An ESP32-S3 sink](sink-esp32-s3.md) and [Sink firmware](sink-firmware.md). This page tells you what is different on the C6.

## Which image

CI builds two C6 images, and a release has the two:

| Image | For |
|---|---|
| `hearth-sink-esp32c6` | A C6 module with 4 MB of flash, which is the minimum |
| `hearth-sink-esp32c6-16mb` | A C6 module with 16 MB of flash |

[Which image](sink-firmware.md#which-image) tells you how to find the size of the flash of a board, and how to install from a release.

## Build and flash

Use an ESP-IDF terminal in `firmware/hearth-sink`:

```bash
idf.py set-target esp32c6
idf.py "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.hw;sdkconfig.sendspin;sdkconfig.c6;sdkconfig.sendspin-c6" build
idf.py -p PORT flash monitor
```

For a module with 16 MB of flash, add `;sdkconfig.flash16mb` at the end of the list. The build then uses the larger partition table.

`sdkconfig.c6` and `sdkconfig.sendspin-c6` give the reason for each value, from measurements on a board. The values include the size of the ring, the DMA queue and the Wi-Fi code in flash. The [README](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md#on-the-esp32-c6) of the example tells you how to operate it on a C6.

## Related pages

- [ESP32-C6 platform](../platforms/bare-metal/esp32-c6.md): the decode time and memory, with and without Wi-Fi
- [ESP-IDF component README](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/esp-idf/iclforge/README.md)
