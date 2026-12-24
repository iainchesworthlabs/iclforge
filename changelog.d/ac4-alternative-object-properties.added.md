**The AC-4 decoder uses the alternative object properties of an alternative presentation.** The stream
gives targets for types of device, and the decoder selects the target for the output or for
`OutputConfig::target_device`. The objects then get the gains and positions that the stream has for that
target. A substream that the target does not use is silent. Before, the decoder read these values and
ignored them.
