# File I/O: `iclforge::ac3::io::wav`

`iclforge/ac3/io/wav.hpp` reads and writes WAV files. The CLI and the GUI use the same code. The reader and the writers are in `iclforge::base` (`iclforge/base/wav.hpp`), and this header also has their names. It adds the functions that change the channel sequence.

The other examples in this section keep the PCM in memory. If your program reads and writes files, it must change the channel sequence two times: at the input and at the output. The sequence in a `WAVE_FORMAT_EXTENSIBLE` file is FL, FR, FC, LFE, BL, BR. In A/52 Table 5.8, it is L, C, R, SL, SR, LFE.

This header is for WAV only. The readers for AC-3 and E-AC-3 streams are in `iclforge/ac3/io/elementary.hpp`. AC-4 has its own library ([AC-4 decoding](ac4.md)).

## What reads

| `<fmt >` tag | Widths | Notes |
|---|---|---|
| `WAVE_FORMAT_PCM` (1) | 8, 16, 24, 32 bits | 8 bits is unsigned, with an offset of 128. The others are two's complement. |
| `WAVE_FORMAT_IEEE_FLOAT` (3) | 32, 64 bits | The reader converts 64 bits to `float` |
| `WAVE_FORMAT_EXTENSIBLE` (0xFFFE) | All of the above | The first two bytes of the SubFormat GUID are the tag. The reader does not use `wValidBitsPerSample`, because 20 bits in 24 reads in the same way. |

**Containers.** The reader accepts `RIFF`. For files of more than 4 GB, it also accepts `RF64` (EBU Tech 3306) and `BW64` (ITU-R BS.2088-1). In these, the size of the `data` chunk is `0xFFFFFFFF`, and the length is in `ds64`.

**How it finds the chunks.** It follows the list of RIFF chunks. Thus the bytes `data` in a `bext` or `iXML` chunk do not cause an error. If the list has no such chunk, the reader looks for the four characters in the file. It can then read a file with one incorrect chunk length before `fmt ` or `data`. If a `data` chunk is shorter than its header says, the reader uses the length in the file.

All the formats become `float` samples from -1 to 1.

**Files and streams.** `read_wav` and `write_wav_f32` take a path, or a `std::istream` or `std::ostream` for stdin and stdout (`-` in the CLI). The reader for a full file reads all of it into memory first, and the stream writer does not go back to change a header. Thus the two also operate on a pipe.

**Writers.** There are only two formats, because this project makes only two types of data:

| Format | Functions | For |
|---|---|---|
| 32-bit float | `write_wav_f32`, `WavStreamWriter` | Decoded audio |
| Raw PCM16 | `write_wav_pcm16_raw`, `WavPcm16StreamWriter` | IEC 61937 bursts |

The writers make RIFF files with 32-bit sizes, and do not write RF64. If a file has more than 4 GiB of audio, its sizes are incorrect (modulo 2^32). Six channels of 48 kHz float reach this limit after about one hour.

## Round-tripping channel order

```cpp
// Synthesize 5.1 in AC-3 order and write it out in WAV order -
// wav_channel_order says where each AC-3 channel belongs in the interleave.
const auto write_order = iclforge::ac3::io::wav_channel_order(kAcmod, kLfe);
iclforge::ac3::io::write_wav_f32(source_path, ac3_order, 48000, write_order);
```

```cpp
// Read it back - read_wav hands the samples back in WAV order, so
// ac3_layout_for's wav_index permutes them onto AC-3 channel k.
const auto read = iclforge::ac3::io::read_wav(source_path);
const auto layout = iclforge::ac3::io::ac3_layout_for(read->channels.size());
std::vector<std::vector<float>> from_wav(layout->wav_index.size());
for (std::size_t k = 0; k < layout->wav_index.size(); ++k) {
    from_wav[k] = read->channels[layout->wav_index[k]];
}
```

Full program: [`examples/wav_roundtrip.cpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/examples/wav_roundtrip.cpp). It writes a 5.1 WAV file, reads it, encodes and decodes it, and writes the result as a second WAV file.

**The two functions:**

| Function | Input | Result |
|---|---|---|
| `ac3_layout_for(wav_channels)` | 1 to 6 channels | Mono, stereo, 3/0, 2/2, 3/2, or 3/2 with LFE. It returns nothing for 0, or for 7 and more. |
| `wav_channel_order(acmod, lfe)` | Each `acmod` | The sequence by the speaker positions of `WAVE_FORMAT_EXTENSIBLE` |

In `wav_channel_order`, the LFE goes from last to fourth, and the centre changes place with the right. The one surround of 2/1 and 3/1 is the back centre, and thus 3/1 is L R C S. In 1+1, two independent programmes have no speaker positions, and keep the sequence of the codec.

For 1 to 6 channels, one function is the inverse of the other, with one exception. A 2/1 or 3/1 file becomes 3/0 or 2/2, because the number of channels does not show the difference.

**The speaker mask shows the difference.** `WavData::channel_mask` and `WavStreamReader::channel_mask()` give the `dwChannelMask` of the file, or 0 if it has none. `write_wav_f32` and `WavStreamWriter::open` can write a mask. If the mask has one bit for each channel, the header becomes extensible. If not, it is the usual header of 44 bytes.

These four functions use the mask, and Forge and Forge GUI use the same ones:

- `iclforge::ac3::plan::wav_mask_locations(mask, channels)` changes a mask into Table E2.5 locations, in the sequence of the file. The back pair is the surrounds of a 5.1 ring. If the file also has the sides, the back pair is the rear surrounds.
- `plan::wav_channel_mask(locations)` is the inverse, for a file that you write.
- `plan::source_layout(codec, locations)` gives a layout.
- The `plan::route()` overload with locations gives the routing.

`forge decode` writes the mask for three channels or more. Thus an encode of its output gives the same mode again.

**What you get.** `WavData::channels` has one `std::vector<float>` for each channel, in the sequence of the file. `read_wav` does not change this sequence. The errors in `WavError` are:

| Error | Cause |
|---|---|
| `kCannotOpen` | The file does not open |
| `kNotRiffWave` | It is not a WAV file |
| `kUnsupportedFormat` | A compressed codec, an integer width that is not a full number of bytes, or no channels |
| `kTruncated` | The file ends too early |

## Streaming

**`WavStreamWriter`** is for a recording that is too long for the memory. It opens one time and takes interleaved samples. Call `flush_header()` regularly. If the process then stops suddenly, the header of the file still shows the audio that it contains. `WavPcm16StreamWriter` does the same for raw PCM16. After `close()`, its file is the same as that of `write_wav_pcm16_raw`.

**`WavStreamReader`** uses the same code as `read_wav`, and gives the same samples in blocks. After `open(path)`:

- `channels()`, `sample_rate()` and `frame_count()` describe the file.
- `read_planar(spans, frames)` puts a maximum of `frames` frames into one span for each channel. It returns the number of frames, which is 0 at the end of the data.

This is the only reader for an RF64 file that is larger than the memory. It needs a file in which it can seek, and does not operate on a pipe. The headers of the `fmt ` and `data` chunks must be in the first 64 KiB. If they are not, `open` refuses the file with `kNotRiffWave`, but `read_wav` can still read it.

The test is `libs/ac3/tests/io/test_wav_stream_reader.cpp`.

---

See also: [Encoding AC-3](encoding-ac3.md) for the next step with the samples, and [Decoding](decoding.md) for the other direction.
