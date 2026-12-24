**A per-application tap on PipeWire no longer records the microphone when the application stops
playing.** The session manager connected a tap whose stream had closed to the default input, so a
placed application in Crucible became the microphone between two tracks. The tap now delivers
silence, and picks the application up again when it plays.
