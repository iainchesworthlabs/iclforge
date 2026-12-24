**`forge decode` and `probe` read HLS packed audio.** The ID3v2 tag at the head of each segment of
an AC-3, E-AC-3 or AC-4 file was read as damaged audio. It is now set aside, and a note gives the
number of tags and the first segment's timestamp.
