# Listening test apparatus

These tools make the audio for a listening test, and calculate the results. [Listening test](../../docs/landscape.md#listening-test) has the method and the results. There is no recorded listening test. All the quality values of the project are calculated, and the MOS-LQO of ViSQOL is also only a prediction.

| File | What it does |
|---|---|
| `gen_listening_stimuli.py` | It makes the audio for each item of `testdata/external-baseline/manifest.json`. It encodes with `forge`, decodes all the streams with FFmpeg, aligns them and gives them blind names. It needs numpy and `ffmpeg`. |
| `score_listening_test.py` | It reads the key and one CSV file for each listener, and prints the table with the confidence intervals. It needs only Python. |
| `responses/` | The answers. Its README has the format. |

The docstring of each script has the reasons for its method.

## Running a session

**1. Build `forge`**, and then make the audio:

```bash
ICLFORGE_CLI=build/config-linux-llvm/bin/forge python3 tools/listening/gen_listening_stimuli.py --out listening-session
```

Read the messages of the script. Two of them change how you can use the results:

- **The anchors.** MUSHRA uses two low-pass anchors, at 3.5 and 7 kHz. A listener hears them only if the reference has sufficient energy above that frequency. The script needs at least 1%.
- **The decoder messages.** FFmpeg reports two incorrect exponents in the stereo stream of DEE. You can hear this. It is a problem of the decoder, and does not show that DEE is worse. The results table has a mark for it.

| Reference | Energy above 3.5 kHz | Energy above 7 kHz | Anchors |
|---|---|---|---|
| `reference_51.wav` | 0.059% | - | The two fail |
| `reference_stereo.wav` | 27% | 5.9% | The two pass |
| The music programme | 0.50% | 0.019% | The two fail |
| The speech programme | 2.4% | 0.28% | Only 3.5 kHz passes |

Use MUSHRA for an item whose anchors pass, and ABX for the others.

| Option | Use |
|---|---|
| `--method mushra` (default) | For a group of listeners |
| `--method abx` | For one listener or more |
| `--render native` | 5.1 speakers |
| `--render stereo` | Headphones. FFmpeg makes the same downmix for all the conditions. |

**2. Listen.** For MUSHRA, `webmushra_config.yaml` is a start for [webMUSHRA](https://github.com/audiolabs/webMUSHRA). You can also play the WAV files with a different player. For ABX, `trials.csv` tells you which file is A, B and X. Do not let the listener see it.

Copy `responses_template.csv` for each listener. Write the name in the `listener` column, add the answers, and put the copies into a `responses/` directory.

**3. Score:**

```bash
python3 tools/listening/score_listening_test.py --key listening-session/trials.csv --responses listening-session/responses/ --markdown-out results.md
```

For MUSHRA, the tool removes a listener who gave the hidden reference less than 90 in more than 15% of the trials (BS.1534-3). It shows the name and the values. For ABX, it calculates an exact one-sided p-value against a guess rate of 0.5.

**4. Publish the results.** Put them in the listening test section of `docs/landscape.md`, and commit the CSV files to `responses/`. Then change the sentences in `docs/verification.md` and `docs/landscape.md` that say that there is no listening test.

## What a session needs from a person

- **Listeners.** MUSHRA needs a group of experienced listeners, for 20 to 30 minutes with training. With one listener, use ABX. It answers only "can this listener hear a difference?".
- **Speakers or headphones.** `session.json` contains the `--render` mode. Put it into the results table, because the two modes are different tests.
- **A quiet room.** Set the level one time, and do not change it. The tools do not change the level of the audio, because a listener would hear that as an error of the encoder.
