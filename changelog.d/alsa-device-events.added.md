**The ALSA backend reports sound cards that arrive and leave.** `DeviceWatcher` works on ALSA, so
Hearth's output list shows a USB sound card as soon as it is plugged in, and
`audio_backend().device_watch` says yes. A display or receiver plugged into an HDMI output is still
found by the timer, because its card does not change.
