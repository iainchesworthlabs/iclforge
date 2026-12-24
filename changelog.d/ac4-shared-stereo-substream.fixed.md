**An AC-4 stream whose stereo substream is shared with an immersive stereo presentation now decodes.** Where one substream group gave a substream as
stereo and another gave the same substream the code 0b1111001, the decoder read it as 7.1 and the decode of every presentation over it stopped in the
first frames. FFmpeg's FATE sample `ac4/presentations.ac4` now decodes in full.
