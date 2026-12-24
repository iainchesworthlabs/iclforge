# Listening test responses

**There is no recorded listening test.** Put the answers of a test in this directory. See [the instructions](../README.md) and [the method](../../../docs/landscape.md#listening-test).

Commit one CSV file for each listener, in a directory with the name of the session, for example `2026-09-mushra-stereo/alice.csv`. Also commit `trials.csv` and `session.json` of that session. `trials.csv` is the key that the score needs. `session.json` has the render mode, the seed and the version.

## Schema

`gen_listening_stimuli.py` writes `responses_template.csv` with the correct columns. Copy that file for each listener.

**MUSHRA**: one row for each trial and label.

```csv
listener,trial,leg,label,score
alice,1,ac3-51-448,A,100
alice,1,ac3-51-448,B,42
```

`score` is a quality from 0 to 100 (BS.1534-3). `label` is the blind label from `trials.csv`. The listener does not see the condition.

**ABX**: one row for each trial.

```csv
listener,trial,answer
solo,1,a
solo,2,b
```

`answer` is `a` or `b`: the one that the listener thinks is the same as X. The score tool gets the correct answer from `trials.csv`.

The `listener` column identifies one person in a session. It does not have to be a real name, but two persons must not have the same one.
