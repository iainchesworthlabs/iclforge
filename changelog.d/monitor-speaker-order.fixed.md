**Multichannel PCM reaches the right speakers on ALSA, PipeWire and macOS.** The monitor output wrote
channels in the order of the channel mask, whatever order the device had. On ALSA it now follows the
device's channel map, on PipeWire it names each channel's position, and on macOS it follows the
device's preferred channel layout.
