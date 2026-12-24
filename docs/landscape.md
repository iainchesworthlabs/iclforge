# Landscape

This page compares the encoder of ICL Forge with the encoders of FFmpeg and Dolby, at the same bit rates, for each release. DEE is the Dolby Encoding Engine. For each commit and each E-AC-3 tool, see [Tool comparison trend](tool-comparison-trend.md).

The page compares complete encoders, not tools. FFmpeg and DEE do not show which tools they use. For E-AC-3, ICL Forge uses its `auto` tools, which it selects from the bit rate for each channel and the audio. For AC-3, all its tools are automatic. A user gets the same results.

The page has no AC-4 and no TrueHD:

| Codec | Where to look |
|---|---|
| AC-4 | [AC-4 encode quality](quality-trend.md#ac-4-encode-quality) has the scores from CI. The comparison with DEE runs only on the computer of a maintainer. See [Validation](verification.md#the-encoder). |
| TrueHD | It is lossless, so only the size is different. See [TrueHD against FFmpeg and DEE](truehd-comparison.md) and [Validation](verification.md#truehd-and-mlp). |

<div id="landscape-app">
  <p class="landscape-status">Loading landscape data…</p>
</div>

<style>
#landscape-app { margin: 1.5em 0; }
.landscape-status { color: var(--md-default-fg-color--light); font-style: italic; }
.landscape-baseline { font-size: 0.85em; color: var(--md-default-fg-color--light); margin-bottom: 1em; }
.landscape-table-wrap { overflow-x: auto; }
#landscape-app table { width: 100%; border-collapse: collapse; font-size: 0.9em; }
#landscape-app th, #landscape-app td { padding: 0.4em 0.7em; text-align: left; border-bottom: 1px solid var(--md-default-fg-color--lightest); white-space: nowrap; }
#landscape-app th { vertical-align: bottom; }
/* One rule per metric group, so the three blocks read as blocks rather than
   as nine loose columns. */
.landscape-group-start { border-left: 1px solid var(--md-default-fg-color--lighter); }
.landscape-release { text-decoration: none; font-weight: 600; }
.landscape-release:hover { text-decoration: underline; }
.landscape-prerelease { font-weight: 400; font-style: italic; color: var(--md-default-fg-color--light); }
.landscape-delta-up { color: #2e7d32; font-weight: 600; }
.landscape-delta-down { color: #c62828; font-weight: 600; }
.landscape-na { color: var(--md-default-fg-color--light); font-style: italic; }
/* Alternated per release (not per row) so a release's 1-3 leg rows read as
   one band, and skimming down the table shows release boundaries at a
   glance rather than a flat wall of same-looking rows. */
.landscape-stripe-b { background: color-mix(in srgb, var(--md-default-fg-color) 6%, transparent); }
</style>

<script>
(function () {
  // The site is served under the repository's name, so the repository is read off the address:
  // it is right before and after the repository is renamed. A local preview, and the stub
  // tools/ci/render_measurement_tiles.js runs the scripts in, have no such address.
  const REPO = typeof location !== "undefined" && location.hostname.endsWith(".github.io")
    ? location.hostname.split(".")[0] + "/" + location.pathname.split("/")[1]
    : "iainchesworthlabs/iclforge";
  const HISTORY_BRANCH = "quality-history";
  // Releases only ever happen on main, which since the 2026-08 move to
  // trunk-based development is the only branch there is - tagging IS the
  // release decision (releasing.md). One track to fetch here, not two.
  const BRANCH = "main";

  const root = document.getElementById("landscape-app");

  function rawUrl(branch, file) {
    return `https://raw.githubusercontent.com/${REPO}/${branch}/${file}`;
  }

  function parseJsonl(text) {
    return text.split("\n").filter((l) => l.trim().length > 0).map((l) => JSON.parse(l));
  }

  async function fetchTrack() {
    try {
      const resp = await fetch(rawUrl(HISTORY_BRANCH, `external-comparison-${BRANCH}.jsonl`));
      if (!resp.ok) return [];
      return parseJsonl(await resp.text());
    } catch (e) {
      return [];
    }
  }

  async function fetchManifest() {
    try {
      const resp = await fetch(rawUrl(BRANCH, "testdata/external-baseline/manifest.json"));
      if (!resp.ok) return null;
      return await resp.json();
    } catch (e) {
      return null;
    }
  }

  // Same client-side, best-effort tag->release join as quality-trend.md -
  // see that page's identical function for the full reasoning.
  async function fetchReleaseShaMap() {
    let shaMap = {};
    try {
      const resp = await fetch(`https://api.github.com/repos/${REPO}/tags?per_page=100`);
      if (!resp.ok) return shaMap;
      const tags = await resp.json();
      for (const t of tags) {
        if (t.commit && t.commit.sha) shaMap[t.commit.sha] = { tag: t.name, name: t.name, url: `https://github.com/${REPO}/releases/tag/${t.name}` };
      }
    } catch (e) {
      return shaMap;
    }
    try {
      const resp = await fetch(`https://api.github.com/repos/${REPO}/releases?per_page=100`);
      if (resp.ok) {
        const releases = await resp.json();
        const byTag = {};
        for (const rel of releases) byTag[rel.tag_name] = rel;
        for (const sha of Object.keys(shaMap)) {
          const rel = byTag[shaMap[sha].tag];
          if (rel) {
            shaMap[sha].name = rel.name || shaMap[sha].tag;
            shaMap[sha].prerelease = !!rel.prerelease;
            shaMap[sha].url = rel.html_url || shaMap[sha].url;
            shaMap[sha].date = rel.published_at || null;
          }
        }
      }
    } catch (e) {
      // Tag->sha map still usable without release metadata.
    }
    return shaMap;
  }

  function shortSha(sha) {
    return sha.slice(0, 8);
  }

  function commitUrl(sha) {
    return `https://github.com/${REPO}/commit/${sha}`;
  }

  // Every vs_* value in the history file is ours-minus-theirs. For SNR and
  // MOS that means higher is better; for LSD - a distance - it is the other
  // way round, so the colour is chosen here rather than baked into the sign.
  function deltaCell(value, opts) {
    const { lowerIsBetter = false, unit = " dB", digits = 2 } = opts || {};
    if (value === undefined || value === null) return '<span class="landscape-na">n/a</span>';
    const better = lowerIsBetter ? value <= 0 : value >= 0;
    const cls = better ? "landscape-delta-up" : "landscape-delta-down";
    return `<span class="${cls}">${value >= 0 ? "+" : ""}${value.toFixed(digits)}${unit}</span>`;
  }

  function valueCell(value, unit, digits) {
    if (value === undefined || value === null) return '<span class="landscape-na">-</span>';
    return `${value.toFixed(digits)}${unit}`;
  }

  function buildBaselineInfo(manifest) {
    if (!manifest) {
      return '<p class="landscape-baseline">Current baseline metadata unavailable (manifest fetch failed or rate-limited).</p>';
    }
    return `<p class="landscape-baseline">Current baseline (v${manifest.baseline_version}, generated ${manifest.generated_date}):
      FFmpeg <code>${manifest.tools.ffmpeg.version}</code> ·
      DEE <code>${manifest.tools.dee.version}</code> —
      regenerated locally and reviewed by hand, see
      <a href="https://github.com/${REPO}/blob/main/tools/generators/gen_external_baseline.py">tools/generators/gen_external_baseline.py</a>.</p>`;
  }

  function buildTable(records, releasesBySha) {
    // Only landscape rows, and only commits carrying a release tag - this
    // page's entire reason for existing is the release-over-release view,
    // not a running commit-by-commit line (that's tool-comparison-trend.md).
    const rows = records.filter((r) => r.variant === "landscape" && releasesBySha[r.commit]);
    if (rows.length === 0) {
      return '<p class="landscape-status">No tagged-release rows yet - this fills in as releases are cut on main after this page landed.</p>';
    }
    let prevTag = null;
    let groupIndex = -1;
    const trs = rows
      .slice()
      .sort((a, b) => {
        const ra = releasesBySha[a.commit], rb = releasesBySha[b.commit];
        const da = ra.date || a.commit_date, db = rb.date || b.commit_date;
        if (da !== db) return db.localeCompare(da);
        return a.leg.localeCompare(b.leg);
      })
      .map((r) => {
        const release = releasesBySha[r.commit];
        if (release.tag !== prevTag) {
          groupIndex++;
          prevTag = release.tag;
        }
        const stripeCls = groupIndex % 2 === 1 ? " class=\"landscape-stripe-b\"" : "";
        return `<tr${stripeCls}>
          <td><a class="landscape-release" href="${release.url}">🏷 ${release.name}</a>${release.prerelease ? ' <span class="landscape-prerelease">(prerelease)</span>' : ""}</td>
          <td>${(release.date || r.commit_date).slice(0, 10)}</td>
          <td><a href="${commitUrl(r.commit)}">${shortSha(r.commit)}</a></td>
          <td>${r.leg}</td>
          <td class="landscape-group-start">${valueCell(r.snr_db, " dB", 2)}</td>
          <td>${deltaCell(r.vs_ffmpeg_snr_db)}</td>
          <td>${deltaCell(r.vs_dee_snr_db)}</td>
          <td class="landscape-group-start">${valueCell(r.lsd_db, " dB", 2)}</td>
          <td>${deltaCell(r.vs_ffmpeg_lsd_db, { lowerIsBetter: true })}</td>
          <td>${deltaCell(r.vs_dee_lsd_db, { lowerIsBetter: true })}</td>
          <td class="landscape-group-start">${valueCell(r.mos_lqo, "", 2)}</td>
          <td>${deltaCell(r.vs_ffmpeg_mos_lqo, { unit: "" })}</td>
          <td>${deltaCell(r.vs_dee_mos_lqo, { unit: "" })}</td>
          <td class="landscape-group-start">${r.baseline_version !== undefined ? "v" + r.baseline_version : "-"}</td>
        </tr>`;
      })
      .join("");
    return `<div class="landscape-table-wrap"><table>
      <thead>
        <tr>
          <th rowspan="2">Release</th><th rowspan="2">Date</th><th rowspan="2">Commit</th><th rowspan="2">Leg</th>
          <th colspan="3" class="landscape-group-start">SNR — waveform (higher better)</th>
          <th colspan="3" class="landscape-group-start">LSD — envelope (lower better)</th>
          <th colspan="3" class="landscape-group-start">MOS — perceptual (higher better)</th>
          <th rowspan="2" class="landscape-group-start">Baseline</th>
        </tr>
        <tr>
          <th class="landscape-group-start">ICL Forge</th><th>vs FFmpeg</th><th>vs DEE</th>
          <th class="landscape-group-start">ICL Forge</th><th>vs FFmpeg</th><th>vs DEE</th>
          <th class="landscape-group-start">ICL Forge</th><th>vs FFmpeg</th><th>vs DEE</th>
        </tr>
      </thead>
      <tbody>${trs}</tbody>
    </table></div>`;
  }

  Promise.all([fetchTrack(), fetchReleaseShaMap(), fetchManifest()]).then(([records, releasesBySha, manifest]) => {
    root.innerHTML = `
      ${buildBaselineInfo(manifest)}
      ${buildTable(records, releasesBySha)}
    `;
  });
})();
</script>

## Spectrograms

Each image shows one leg. It has the source, and the decoded audio of ICL Forge, FFmpeg and DEE at the same bit rate. The two 64 kbit/s legs have no DEE panel, because DEE has no stereo rate below 96 kbit/s.

<div class="landscape-spectrograms">
  <figure>
    <img src="https://raw.githubusercontent.com/iainchesworthlabs/iclforge/quality-history/spectrograms/ac3-51-448.png" alt="ac3-51-448 spectrogram: original vs ICL Forge vs FFmpeg vs DEE" loading="lazy">
    <figcaption>ac3-51-448. AC-3, 5.1, 448 kbit/s, synthetic source.</figcaption>
  </figure>

  <figure>
    <img src="https://raw.githubusercontent.com/iainchesworthlabs/iclforge/quality-history/spectrograms/eac3-stereo-192.png" alt="eac3-stereo-192 spectrogram: original vs ICL Forge vs FFmpeg vs DEE" loading="lazy">
    <figcaption>eac3-stereo-192. E-AC-3, stereo, 192 kbit/s, synthetic source.</figcaption>
  </figure>

  <figure>
    <img src="https://raw.githubusercontent.com/iainchesworthlabs/iclforge/quality-history/spectrograms/eac3-51-256.png" alt="eac3-51-256 spectrogram: original vs ICL Forge vs FFmpeg vs DEE" loading="lazy">
    <figcaption>eac3-51-256. E-AC-3, 5.1, 256 kbit/s, synthetic source.</figcaption>
  </figure>

  <figure>
    <img src="https://raw.githubusercontent.com/iainchesworthlabs/iclforge/quality-history/spectrograms/eac3-stereo-96.png" alt="eac3-stereo-96 spectrogram: original vs ICL Forge vs FFmpeg vs DEE" loading="lazy">
    <figcaption>eac3-stereo-96. E-AC-3, stereo, 96 kbit/s, synthetic source. Spectral extension is on in each block.</figcaption>
  </figure>

  <figure>
    <img src="https://raw.githubusercontent.com/iainchesworthlabs/iclforge/quality-history/spectrograms/eac3-stereo-64.png" alt="eac3-stereo-64 spectrogram: original vs ICL Forge vs FFmpeg vs DEE" loading="lazy">
    <figcaption>eac3-stereo-64. E-AC-3, stereo, 64 kbit/s, synthetic source. Spectral extension is on in each block.</figcaption>
  </figure>

  <figure>
    <img src="https://raw.githubusercontent.com/iainchesworthlabs/iclforge/quality-history/spectrograms/ac3-music-stereo-192.png" alt="ac3-music-stereo-192 spectrogram: original vs ICL Forge vs FFmpeg vs DEE" loading="lazy">
    <figcaption>ac3-music-stereo-192. AC-3, stereo, 192 kbit/s, 30 s of real orchestral music. The level goes down at the highest frequencies. The synthetic sources do not do this.</figcaption>
  </figure>

  <figure>
    <img src="https://raw.githubusercontent.com/iainchesworthlabs/iclforge/quality-history/spectrograms/eac3-music-stereo-96.png" alt="eac3-music-stereo-96 spectrogram: original vs ICL Forge vs FFmpeg vs DEE" loading="lazy">
    <figcaption>eac3-music-stereo-96. E-AC-3, stereo, 96 kbit/s, 30 s of real music.</figcaption>
  </figure>

  <figure>
    <img src="https://raw.githubusercontent.com/iainchesworthlabs/iclforge/quality-history/spectrograms/eac3-speech-stereo-64.png" alt="eac3-speech-stereo-64 spectrogram: original vs ICL Forge vs FFmpeg vs DEE" loading="lazy">
    <figcaption>eac3-speech-stereo-64. E-AC-3, stereo, 64 kbit/s, 30 s of real speech.</figcaption>
  </figure>
</div>

<style>
.landscape-spectrograms { display: flex; flex-direction: column; gap: 1.5em; margin: 1.5em 0; }
.landscape-spectrograms figure { margin: 0; }
.landscape-spectrograms img { width: 100%; height: auto; border: 1px solid var(--md-default-fg-color--lightest); border-radius: 0.2em; }
.landscape-spectrograms figcaption { font-size: 0.85em; color: var(--md-default-fg-color--light); margin-top: 0.4em; }
</style>

The images show the newest nightly run on `main`, not a release. There are no older images. FFmpeg Validate makes them ([CI for many agents](ci-agentic.md)) with `render_spectrograms()` in `tools/ci/quality_race.py`. It uses a new encode from ICL Forge, and the FFmpeg and DEE streams in `testdata/external-baseline/`. CI does not run the encoders of FFmpeg or DEE.

## Reading it

Each row is the result of one leg for one release. The rows of one release have the same background.

There are eight legs. The first three are in all the releases. Baseline version 2 added the other five.

| Leg | Codec | Layout | Rate | Material |
| --- | --- | --- | --- | --- |
| `ac3-51-448` | AC-3 | 5.1 | 448 kbit/s | synthetic |
| `eac3-stereo-192` | E-AC-3 | stereo | 192 kbit/s | synthetic |
| `eac3-51-256` | E-AC-3 | 5.1 | 256 kbit/s | synthetic |
| `eac3-stereo-96` | E-AC-3 | stereo | 96 kbit/s | synthetic |
| `eac3-stereo-64` | E-AC-3 | stereo | 64 kbit/s | synthetic |
| `ac3-music-stereo-192` | AC-3 | stereo | 192 kbit/s | music |
| `eac3-music-stereo-96` | E-AC-3 | stereo | 96 kbit/s | music |
| `eac3-speech-stereo-64` | E-AC-3 | stereo | 64 kbit/s | speech |

**Low rates.** The `auto` tools of ICL Forge change with the bit rate and the audio (`libs/ac3/src/encoder/eac3_frame.cpp`):

| Tool | When `auto` uses it |
|---|---|
| Coupling | Below about 12 + 14n kbit/s for each channel, for n channels |
| Spectral extension | Below a limit of 55 to 110 kbit/s for each channel. The limit is higher if the high frequencies are almost empty. |

The synthetic legs at 96 and 64 kbit/s use spectral extension in each block.

**Synthetic and real audio.** The synthetic sources are 2.5 to 3 s of tones and noise. Their high frequencies contain flat noise, which real audio does not have. Do not use them to set the options of an encoder. The other three legs use 30 s of real speech and music with a CC0 licence. [The generators README](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/generators/README.md) has the sources and the licences.

There are three measures. Each has a **vs FFmpeg** column and a **vs DEE** column, which show the ICL Forge value minus the other value. Green always means that ICL Forge is better.

| Measure | Better | What it compares |
|---|---|---|
| SNR | Higher | The waveform |
| LSD | Lower | The spectrum |
| MOS | Higher | A prediction of what a listener thinks, from [ViSQOL](https://github.com/google/visqol). The range is 1 to about 4.75. |

Read the three measures together. Coupling and spectral extension keep the spectrum but change the waveform, so SNR alone shows them as a loss. LSD alone ignores errors of the waveform. [Tool comparison trend](tool-comparison-trend.md#reading-it) has the results for each tool.

A cell can have no value:

| Cell | Meaning |
|---|---|
| **n/a** in a **vs** column | There is no value to compare with. It does not mean that the two are equal. |
| **-** in an ICL Forge column | There is no score. LSD has scores only for E-AC-3. |

Releases before baseline version 2 have **n/a** for MOS and for DEE at 5.1, because CI did not measure them then.

The baseline contains the streams that FFmpeg and DEE made. A maintainer makes it on a local computer with `tools/generators/gen_external_baseline.py`, and reviews it in a pull request. CI never makes it. The **Baseline** column shows the version. If that number changes, the values of FFmpeg and DEE changed.

ViSQOL scores only the middle 4 s of each source (`MOS_WINDOW_S` in `tools/ci/quality_race.py`), because long audio takes too much time. The part is always the same, so you can compare the releases. The result is different by about 0.02 from the result of a much longer part.

## Listening test

All the values above are calculated. MOS-LQO is a prediction from a model, not the answer of a listener. This section is for the results of a real listening test.

**There is no recorded listening test.** The tools are ready in [`tools/listening/`](https://github.com/iainchesworthlabs/iclforge/tree/main/tools/listening), but a test needs people and time.

### Protocol

**What the test compares.** The script makes the audio for each leg in the table above. Each leg has:

- ICL Forge
- FFmpeg
- DEE, except for the two 64 kbit/s legs
- The reference, with a hidden name
- Two low-pass anchors from BS.1534-3: 3.5 kHz (mandatory) and 7 kHz (recommended)

**One decoder.** FFmpeg decodes all the streams, and also the stream of ICL Forge. The test compares encoders, so the decoder must be the same. The test does not run the encoders of FFmpeg or DEE. It uses the streams in `testdata/external-baseline/`.

**Alignment and level.** The script removes the delay of each codec and gives all the files the same length. It does not change the levels, because a listener would hear that as an error of the encoder.

**Method.** There are two methods:

| Method | Listeners | Result |
|---|---|---|
| MUSHRA (BS.1534-3) | A group | A score of 0 to 100 for each condition, against a reference with a label |
| ABX | One or more | If the listener can hear a difference. It gives an exact p-value against a guess rate of 0.5. |

For MUSHRA, the results do not include a listener who gave the hidden reference less than 90 in more than 15% of the trials. The report shows the name and the values. For ABX, use 24 trials for each pair. Then 17 correct answers give p &lt; 0.05.

**Limits of the sources.** The script finds these limits and reports them:

- **The anchors do not work for some sources.** An anchor is useful only if the source has sufficient energy above its frequency. `reference_51.wav` has only 0.059% above 3.5 kHz, so its anchors sound the same as the reference. Use ABX for such a source. [The README of the tools](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/listening/README.md) has the values for each source.
- **The synthetic sources are short.** They are 1.9 s long after alignment. BS.1534-3 asks for about 10 s. The speech and music sources are 30 s long.

`session.json` records these limits, the seed, the render mode and the baseline version.

**Speakers or headphones.** `--render native` plays 5.1 and needs 5.1 speakers. `--render stereo` uses the downmix of FFmpeg, for headphones. Record the mode with the results, because the two are different tests.

**Decoder messages.** FFmpeg reports two incorrect exponents in the stereo stream of DEE. A listener can hear this. The table marks the result, because it does not show that the DEE encoder is worse.

### Results

There are no results. After a test, `score_listening_test.py --markdown-out` makes the table for this section:

| Method | Row | Values |
|---|---|---|
| MUSHRA | Each leg and condition | The mean score and a 95% confidence interval |
| ABX | Each leg and encoder | The part of correct answers, a 95% Wilson interval and an exact p-value |

### Reproducing the stimulus set

Build `forge`, and then run:

```bash
ICLFORGE_CLI=build/config-linux-llvm/bin/forge python3 tools/listening/gen_listening_stimuli.py --out listening-session
```

[`tools/listening/README.md`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/listening/README.md) has all the steps of a session.

## Where the data lives

This page reads `external-comparison-main.jsonl` from the `quality-history` branch. It shows only the commits that have a release tag in the GitHub API. [Quality trend](quality-trend.md#where-the-data-lives) and [Tool comparison trend](tool-comparison-trend.md#where-the-data-lives) use the same branch.
