# Coding tools

This tab is in the Expert tier. You see it if the codec is AC-3 or E-AC-3. If the codec is AC-4, the
[AC-4 tab](format-and-channels.md#ac-4) replaces it.

The tools are part of the E-AC-3 syntax only. In these conditions, a card replaces the controls and tells you what to do:

- **The codec is AC-3.** Change the codec to Dolby Digital Plus on the Format tab.
- **Object mode is on.** The encoder uses its own fixed tools for the JOC bed. To use the controls, set object mode to off
  on the Objects tab.

With E-AC-3, there are three checkboxes. The default of each one is off:

![Coding tools tab, nothing enabled](screenshots/coding-tools-off.png)

Each tool saves bits in one place and decreases the quality in a different place. To find out if a tool helps, encode the same
material with it and without it.

When you set a checkbox to on, a number box appears. Its lowest value is **auto**, and the encoder then selects the band edge.
You can also set a band edge:

![Channel coupling and spectral extension both on, band edges on auto, seam attenuation checkbox revealed](screenshots/coding-tools-enabled.png)

| Tool | What its number box sets |
|---|---|
| **Channel coupling** | the first band, automatic or fixed (§7.4 / §E3.3) |
| **Spectral extension** | the first band, automatic or fixed (§E3.6). A second checkbox also appears: **Attenuate the spectral-extension seam** |
| **Adaptive hybrid transform** | the GAQ mode, 0 to 3. Mode 0 is AHT without gain-adaptive quantization, so you can measure the effect of GAQ (§E3.4) |

The `forge tools token` line at the bottom of the card (`cpl+spx`, `cpl+spx+aht`, …) gives the same configuration for the command
line. For the full `tools:` grammar, with the fixed values `cpl:N`, `spx:N` and `aht:N`, see
[CLI, options and grammars](../cli/metadata-options.md).

## Next

[Metadata](metadata.md): loudness, downmix and heavy compression.
