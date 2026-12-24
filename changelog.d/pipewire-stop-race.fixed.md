**Stopping PipeWire capture, monitor or passthrough can no longer race the audio thread.** The
stream was forgotten just before it was destroyed, and a callback in between used a null stream.
