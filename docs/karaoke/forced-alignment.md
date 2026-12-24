# Timing a song with a forced aligner

In the [timing window](../hearth/index.md#timing-the-lyrics) of Hearth, you set the times of the words with the keyboard. A **forced aligner** finds them from the sound. Its input is a recording and the words of the song, and its output is a start and an end for each word. This page shows you how to use an aligner, write its output as an enhanced `.lrc` file ([the file](index.md#the-file)), and examine that file in Hearth.

iclforge does not contain an aligner and does not need one. The repository has no model, and the script below is on this page only.

!!! note "What we ran"
    We ran this procedure on 2026-10-12 on Windows 11 with Python 3.13.14, on the CPU. The tools were **WhisperX 3.8.6** (alignment) and **Demucs 4.1.0** (vocal separation), with one recording. All the numbers in [What one run produced](#what-one-run-produced) are from that run.

    We did not install the other tools in [the table](#the-tools). Their data is from their README or package page on the same day. There is no recorded test on macOS or Linux. We did not listen to the result, and there is no reference timing for the recording. Thus this page does not say that the times are correct.

## What an aligner does, and what it cannot tell you

- **It uses the words that you give, in their sequence.** It puts them on the audio, and gives times for all audio. If the singer sings a different verse, or the text does not have a line, the times look the same as correct ones.
- **The models learned from speech.** A singer holds vowels for the length of a note, and there is music below the voice. An aligner is least reliable in these conditions.
- **A score is the confidence of the model, and not the accuracy of the time.** In the run on the full song, the first word has a score of 0.75. But it starts 2.9 seconds before the first word of the vocal stem, in a quiet part.
- **To examine the times, you must listen.** Use the timing window of Hearth.

## Where the vocal comes from

An aligner operates best on the voice only. How you get the voice depends on what you have:

| You have | What to do |
|---|---|
| A recording of the full song | Separate the vocal with Demucs ([step 2](#2-separate-the-vocal)) |
| The parts of a karaoke stream that you make in the Forge GUI | Use the **Vocal 1** file. It has no music. |
| A karaoke stream, without its parts | Decode the stream **as coded** and use the V1 channel (below) |

A 3/2 stream has a backing, a melody guide and two vocals. `forge decode` without `karaoke` writes five channels in the WAV sequence, L R C Ls Rs. V1 is the fourth:

```text
forge decode song.ac3 parts.wav
ffmpeg -i parts.wav -af "pan=mono|c0=c3" vocal1.wav
```

`c4` is V2. We ran this on `examples/karaoke/auld-lang-syne/auld-lang-syne.ac3` in the repository. The channel levels agreed with the levels that `forge decode` shows for the centre and the left surround. We did not align this example, because its vocals are tones.

[The Forge GUI guide](../forge/gui/karaoke.md#the-four-steps) gives the channels of the other coding modes (`L R S`, `L R C S`, `L R Ls Rs`). There is no recorded test of them.

## The tools

| Tool | Licence | Installation | Languages | Output | Run here |
|---|---|---|---|---|---|
| **WhisperX 3.8.6** | Code: BSD-2-Clause. The alignment model has its own licence. The English one is wav2vec 2.0 base, MIT. | `pip`, with Python 3.10 to 3.13 (not 3.14) and `ffmpeg` on the path. A GPU needs CUDA 12.8. | 41 with a default model: English, French, German, Spanish and Italian from torchaudio, and 36 from Hugging Face. These include Hebrew but not Yiddish. You can also name a wav2vec 2.0 CTC model. | Python lists of words with a start, an end and a score | **Yes** |
| **Demucs 4.1.0** | Code: MIT. The weights are on Hugging Face, and their page gives no licence. | `pip`, with Python 3.10 or later | All | `vocals.wav` and `no_vocals.wav` (or four stems) | **Yes** |
| syncalong 2.0.1 | MIT | `pip install "syncalong[whisper]"`, and the `vocal-separation` extra for Demucs | The languages of Whisper | `.lrc` with times for lines only. Its documentation has no word tags. | No |
| Montreal Forced Aligner 3.4.3 | MIT. The models are separate. | conda-forge (Miniforge). Get the acoustic models with `mfa model download acoustic <name>`. It also needs a pronunciation dictionary. | Many. The models learned from speech. | Not examined | No |
| ctc-forced-aligner | Code: BSD-2-Clause. The default model is **CC-BY-NC 4.0** (not for commercial use). | `pip` from GitHub | More than 1,100 (from its README), with the text in Roman letters | JSON with a start and an end for each word | No |
| stable-ts | MIT. The repository went to an archive on 2026-05-30. | `pip` | The languages of Whisper | SRT, VTT, ASS, TSV and JSON, but not LRC | No |

Of these pages, only the one for syncalong tells you about music. It sets the conditioning on the previous text to off, to prevent loops in songs with a repeated chorus. The README of WhisperX lists what the tool cannot time: words with characters that the model does not know, and overlapping speech. It does not tell you about singing or music.

## The recipe

### 1. Install

```text
python -m venv aligner
aligner\Scripts\activate
pip install whisperx==3.8.6 demucs==4.1.0
```

On macOS and Linux, the second line is `source aligner/bin/activate`.

On our computer, pip took about 35 minutes. WhisperX needs `huggingface-hub` below 1.0, and pip examined the 5.x releases of `transformers` before it selected 4.57.6. We did not try `transformers<5` in the command. The environment used 2.2 GB. For Windows, the `torch` on PyPI is the CPU build (2.8.0). The GPU build is in the index of PyTorch, and we did not use it.

Each tool gets its data at the first run, and thus the computer needs a network:

| Data | Size | From | Tool |
|---|---|---|---|
| wav2vec 2.0 base, trained on 960 hours of LibriSpeech (`wav2vec2_fairseq_base_ls960_asr_ls960.pth`) | 360 MB | `download.pytorch.org` | WhisperX, through torchaudio |
| `punkt_tab`, which NLTK uses to find sentences | 4.3 MB | `raw.githubusercontent.com` (the `nltk_data` repository) | WhisperX, at the first alignment |
| `htdemucs`, the separation weights (`955717e8.safetensors`) | 80 MB | `huggingface.co`, repository `adefossez/HTDemucs` | Demucs |

### 2. Separate the vocal

If you have the voice only, go to step 3. We gave Demucs a 44.1 kHz stereo WAV file:

```text
ffmpeg -i song.ogg -ar 44100 -ac 2 song.wav
python -m demucs.separate --two-stems=vocals -d cpu -o separated song.wav
```

It writes `separated/htdemucs/song/vocals.wav` and `no_vocals.wav`. For 87.5 seconds of audio, it took 109 seconds on a CPU with 16 cores (a Ryzen 9, which also did other work). This includes the download of the weights.

### 3. The words

Write a UTF-8 text file with one lyric line on each line. You can put blank lines between verses. The script divides the words at the spaces, and keeps the punctuation.

### 4. Align, and write the `.lrc`

Save this script as `align_lyrics.py`:

```python
"""Align a plain lyrics file to a vocal recording and write an enhanced LRC file.

    python align_lyrics.py vocals.wav lyrics.txt song.lrc [words.json] [language]

vocals.wav  the singing, with as little else in it as possible
lyrics.txt  the words, one lyric line to a line (blank lines are ignored)
song.lrc    what is written: [mm:ss.xx]<mm:ss.xx>word <mm:ss.xx>word ...<mm:ss.xx>
words.json  optional: every word with the start, end and score the aligner gave it
language    a two-letter code, "en" when omitted
"""
import json
import sys

import whisperx

SAMPLE_RATE = 16000  # what whisperx.load_audio returns


def stamp(seconds):
    hundredths = round(seconds * 100)
    return f"{hundredths // 6000:02d}:{hundredths // 100 % 60:02d}.{hundredths % 100:02d}"


def main():
    args = sys.argv[1:]
    if len(args) < 3:
        sys.exit(__doc__)
    audio_path, text_path, lrc_path = args[:3]
    words_path = args[3] if len(args) > 3 and args[3].endswith(".json") else None
    language = args[-1] if len(args) > 3 and not args[-1].endswith(".json") else "en"

    with open(text_path, encoding="utf-8-sig") as f:
        lines = [line.split() for line in f if line.strip()]
    tokens = [word for line in lines for word in line]

    audio = whisperx.load_audio(audio_path)
    seconds = len(audio) / SAMPLE_RATE
    model, metadata = whisperx.load_align_model(language_code=language, device="cpu")
    # One segment holding the whole text over the whole recording: the aligner finds the lines.
    result = whisperx.align(
        [{"text": " ".join(tokens), "start": 0.0, "end": seconds}],
        model, metadata, audio, "cpu",
    )
    # The aligner splits the text into sentences itself, so the words come back as one flat list.
    aligned = result["word_segments"]
    if len(aligned) != len(tokens):
        sys.exit(f"{len(tokens)} words in the lyrics, {len(aligned)} back from the aligner")

    missing = [tokens[i] for i, w in enumerate(aligned) if "start" not in w or "end" not in w]
    if missing:
        sys.exit("the aligner gave no time to: " + ", ".join(missing))
    starts = [w["start"] for w in aligned]
    ends = [w["end"] for w in aligned]

    out = []
    at = 0
    for line in lines:
        first, last = at, at + len(line) - 1
        text = " ".join(f"<{stamp(starts[i])}>{tokens[i]}" for i in range(first, last + 1))
        out.append(f"[{stamp(starts[first])}]{text}<{stamp(ends[last])}>")
        at = last + 1
    with open(lrc_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")

    if words_path:
        rows = [
            {"word": tokens[i], "start": starts[i], "end": ends[i], "score": aligned[i].get("score")}
            for i in range(len(tokens))
        ]
        with open(words_path, "w", encoding="utf-8") as f:
            json.dump(rows, f, indent=1)


if __name__ == "__main__":
    main()
```

Then run it:

```text
python align_lyrics.py separated/htdemucs/song/vocals.wav lyrics.txt song.lrc words.json
```

Each line of the `.lrc` file starts with the time of its first word. There is a `<mm:ss.xx>` tag before each word, and a last tag without text, which gives the end of the last word. The script gives all the text to the aligner as one segment. Thus the aligner finds the lines, and does not need times for them.

### 5. Open it in Hearth

1. Put the file adjacent to the stream, with the same name (`song.ac3` and `song.lrc`).
2. Open the stream and select the Karaoke page. The Lyrics card shows `song.lrc, word-timed`, and the words fill in time with the song.
3. Click **Time the lyrics…** to open the timing window. The words from the aligner show as solid, and not as estimates.

**To correct a line,** select it, and listen from there. Press **Stamp again** when its first word starts, or move it with **-10 ms** and **+10 ms**. The words of the line move with it.

**To correct a word,** click it. The window shows its name and its start, and the item goes to 1.5 s before it. Then do one of these:

- Play the item and press `Space` when the word starts, in the **Words** pass. Hearth subtracts the reaction time.
- Press **Stamp again** when the word starts.
- Move it with **-10 ms** and **+10 ms**.

The line and its other words do not move. A word stays between the words before and after it. To move it past the next word, move the next word first. Click the line to use the buttons for the line again.

**These points are different for a file from an aligner:**

- The Words pass goes past each word that has a time, which is all the words here. Thus `Space` has no function until you select a word.
- To time all the words yourself, move the `.lrc` file to a different folder and open the stream again. The window then asks for a text file.
- You can also change a `<mm:ss.xx>` tag in a text editor.
- **Save** writes the starts of the words and keeps the initial file as `song.lrc.bak`. It does not write the tag after the last word of a line. Thus that word then continues to the next line.

[Timing the lyrics](../hearth/index.md#timing-the-lyrics) gives all the steps of the window.

## What one run produced

**The recording** is *Over The River And Through The Wood*, <!-- ste-off -->arranged and performed<!-- ste-on --> by Grant Raymond Barrett (Wikimedia Commons user Grantyny), February 2006. Its licence is [CC BY 3.0](https://creativecommons.org/licenses/by/3.0). The poem is by Lydia Maria Child, 1845.

The file is [`File:Over The River And Through The Wood.ogg`](https://commons.wikimedia.org/wiki/File:Over_The_River_And_Through_The_Wood.ogg) on Wikimedia Commons: Vorbis, 44.1 kHz, 87.5 s, 1,186,146 bytes, SHA-1 `ddb6810814ec00ee7bdbb43c2e10f431a12b66fe`. The words are from its description page: 9 stanzas, 43 lines and 210 words. The recording is not in this repository.

**We aligned the same lyrics two times:** on the vocal stem from Demucs, and on the full song. The times are from the file of the aligner.

| | On the vocal stem | On the full song |
|---|---|---|
| Start of the first word, end of the last word | 9.58 s, 85.08 s | 6.66 s, 82.94 s |
| Score, median (10th percentile) | 0.85 (0.65) | 0.47 (0.27) |
| Words with a score below 0.30 | 2 | 26 |
| Length of a word: shortest, median, longest | 40 ms, 180 ms, 1,520 ms | 60 ms, 200 ms, 2,361 ms |
| Words in a part where the stem is more than 30 dB below its median | 0 | 1 (the first word) |
| Time on the CPU | 98 s, with the downloads | 40 s |

The computer also did other work, and thus the run times are not a benchmark. A second run on the stem took 141 s without downloads, and wrote the same file, byte for byte.

These are the first lines of the file from the stem:

```text
[00:09.58]<00:09.58>Over <00:09.80>the <00:09.96>river, <00:10.36>and <00:10.50>through <00:10.94>the <00:11.10>wood,<00:11.34>
[00:11.42]<00:11.42>To <00:11.60>grandfather's <00:12.12>house <00:12.52>we <00:12.70>go;<00:13.08>
[00:13.62]<00:13.62>The <00:13.78>horse <00:14.02>knows <00:14.20>the <00:14.34>way<00:14.66>
```

**The difference between the two runs.** The median difference in the start of a word is 20 ms, and the 90th percentile is 320 ms. 37 words have a difference of more than 100 ms. 29 have a difference of more than 250 ms, in ten groups of one to six words. In the run on the song, 15 of these are earlier and 14 are later. The largest differences are:

- the first word, which is 2.92 s early in the run on the song, in a quiet part of the stem (its score is 0.75)
- the last word, which is 1.12 s early.

**The least reliable words in the run on the stem.** The two lowest scores are in the line "Through the white and drifted snow." at 15.8 s: 0.27 for "Through", and 0.00 for "the", which is 60 ms long.

The line comes again at 68 s, and there "Through" has 0.45, the fourth lowest score. The run on the song puts these words 0.4 to 0.8 s later the first time, and 0.3 to 0.5 s later the second time. The four shortest words are all "a" (40 to 50 ms). The last two words are the longest (1.3 and 1.5 s).

**What these numbers show.** They do not show that the times from the stem are correct. They show these points:

- The aligner had more confidence on the stem.
- No word from the stem run is in a part where the stem is more than 30 dB below its median.
- The one word that we could compare with the stem (the first) was very wrong in the run on the song.

The scores on the full song are lower because the model did not learn from music. This is so whether the times are better or worse. No stanza had scores that show a difference between the singer and the text, but we did not listen to it.

**What Hearth read.** We read the file with `iclforge::lyrics::read_lyrics`, which Hearth uses. It found 43 lines with word times and 210 words. No word went back in time or had no length. `find_lyrics_file` found the file for a stream with the same name. `write_lrc`, which **Save** uses, kept each word and its start, and removed the tag after the last word of each line.

We did not open the timing window with this file. Its functions on this page are from the code of its controller and from two tests:

- `a file that is timed opens as given`
- `tst_karaoke_timing.qml`, which opens an enhanced `.lrc` of three lines and selects a word. It examines the effect of a press, a new stamp and a move on that word and on the others. It runs offscreen, and not on a display.

## Limits

- **We used one song, one language and one model.** The English model learned from persons who read a text. WhisperX 3.8.6 has a default model for Hebrew but not for Yiddish. There is no recorded test of Hebrew.
- **Music decreases the accuracy.** On this song, the separation moved 29 of 210 words by a quarter of a second or more, and one by almost three seconds. We did not test whether separation always helps. It can also remove or change a part of a vocal. The page of the Demucs model gives no licence for its weights.
- **The text must be the same as the song.** If the singer repeats a part that the text does not have, or the opposite, all the words after it move. Compare the text with the recording first.
- **A long note is one long word.** The word includes the full note (1.5 s for the last word of this song), and the aligner estimates its end.
- **The installation is large and slow.** A new release of one of its parts can change the result. This page gives the versions that we used.
- **You correct the file by ear, one line or one word at a time.** The window does not align a part again. If a full line is early or late, move the line. See [step 5](#5-open-it-in-hearth).
