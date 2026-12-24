# Quality trend

This page has three series:

| Series | What it compares |
|---|---|
| Decode accuracy of AC-3 and E-AC-3 | The decoder of ICL Forge and the decoder of FFmpeg, for the same stream |
| [AC-4 decode quality](#ac-4-decode-quality) | Dolby's AC-4 streams, decoded here, and their sources |
| [AC-4 encode quality](#ac-4-encode-quality) | The streams of our AC-4 encoder, decoded here, and their sources |

The first series comes from the [reference check](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/checks/verify_gold_reference.sh). The check does these steps:

1. Encode the 5.1 reference file.
2. Decode the stream with FFmpeg in strict mode, and with the `forge` decoder.
3. Align the two results, and calculate the SNR between them for each channel.

The check runs for each pull request. The history records only the runs on `main`: after a merge, and each night. One run can include more than one merge, so some commits have no record ([CI for many agents](ci-agentic.md#after-the-merge)).

Three limits apply to each channel:

| Limit | Result |
|---|---|
| The floor of the channel ([how CI calculates it](verification.md#one-floor-per-channel-not-one-per-file)) | The check fails |
| 0.5 dB below the mean of its last 10 runs | A mark in the table |
| 10 dB below that mean | The `Publish quality trend` job in `_build.yml` fails, after it records the numbers |

If a check has no floors for each channel, it uses `MIN_SNR_DB` in `verify_gold_reference.sh`. The other limits are in `tools/ci/append_quality_history.py`.

The chart uses only `testdata/audio/reference_51.wav`. It is 2.5 s of synthetic tones and noise. This is correct for a trend, because the source is always the same. Do not use it to set the options of an encoder, because real audio does not have flat noise at high frequencies. For real speech and music, see [Landscape](landscape.md) and [the generators README](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/generators/README.md).

<div id="quality-trend-app">
  <p class="quality-trend-status">Loading trend data…</p>
</div>

<style>
#quality-trend-app, #ac4-quality-trend-app, #ac4-encode-quality-trend-app { margin: 1.5em 0; }
.quality-trend-status { color: var(--md-default-fg-color--light); font-style: italic; }
.quality-trend-controls { display: flex; gap: 1.25em; align-items: center; margin-bottom: 0.75em; flex-wrap: wrap; }
.quality-trend-controls label { font-size: 0.85em; color: var(--md-default-fg-color--light); display: inline-flex; align-items: center; gap: 0.35em; white-space: nowrap; }
.quality-trend-controls select {
  font: inherit; padding: 0.2em 0.5em; border-radius: 0.2em;
  border: 1px solid var(--md-default-fg-color--lightest);
  background: var(--md-default-bg-color); color: var(--md-default-fg-color);
}
.quality-trend-chart-wrap { overflow-x: auto; margin-bottom: 1em; }
.quality-trend-chart { display: block; }
.quality-trend-legend { display: flex; gap: 1.5em; font-size: 0.85em; margin: 0.5em 0 1em; flex-wrap: wrap; }
.quality-trend-legend span { display: inline-flex; align-items: center; gap: 0.4em; }
.quality-trend-legend i { width: 0.9em; height: 0.9em; border-radius: 50%; display: inline-block; }
.quality-trend-table-wrap { overflow-x: auto; }
#quality-trend-app table, #ac4-quality-trend-app table, #ac4-encode-quality-trend-app table { width: 100%; border-collapse: collapse; font-size: 0.85em; }
#quality-trend-app th, #quality-trend-app td, #ac4-quality-trend-app th, #ac4-quality-trend-app td, #ac4-encode-quality-trend-app th, #ac4-encode-quality-trend-app td { padding: 0.35em 0.6em; text-align: left; border-bottom: 1px solid var(--md-default-fg-color--lightest); white-space: nowrap; }
/* Red, as performance-trend.md's breach colour is: --md-typeset-mark-color is the <mark> highlight's
   background, not a red, so a fallback after it never applied. A deep step on the light page and a
   pale one on the dark page, as performance-quality.md's .pq-watch is. */
.quality-trend-regression { color: #c62828; font-weight: 600; }
[data-md-color-scheme="slate"] .quality-trend-regression { color: #e57373; }
.quality-trend-secondary-check { color: var(--md-default-fg-color--light); cursor: help; }
.quality-trend-release-row { background: color-mix(in srgb, var(--md-accent-fg-color, #7c4dff) 8%, transparent); }
.quality-trend-release { text-decoration: none; font-weight: 600; }
.quality-trend-release:hover { text-decoration: underline; }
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
  const MAIN_COLOR = "#00acc1";
  // Muted and dashed (see buildChart) rather than a third saturated colour -
  // the historical track is deliberately styled to read as archived, not as
  // a second live series competing with main.
  const HISTORICAL_COLOR = "#9e9e9e";
  // Mirrors tools/ci/append_quality_history.py's own constants - keep these two in
  // sync if that script's thresholds change; this is a display-only echo of the
  // same judgment call, not a second source of truth for it. Only the soft
  // (non-failing) tier is displayed here - a hard regression fails its own CI
  // run directly (see _build.yml), so it doesn't need a table annotation to
  // be noticed too.
  const REGRESSION_WINDOW = 10;
  const REGRESSION_DROP_DB = 0.5;
  const TABLE_ROWS = 40;
  // WAV channel order iclforge::ac3::io::ac3_layout_for(6) expects - see
  // tools/generators/gen_gold_reference_wav.py - and so the order compare_wav.py's
  // channels_db is written in. Only meaningful for the current 6-channel 5.1
  // golden reference; anything else (e.g. a future Atmos-bed layout with a
  // different channel count) falls back to a plain index label rather than
  // guessing at a mapping.
  const CHANNEL_LABELS_51 = ["L", "R", "C", "LFE", "Ls", "Rs"];
  // Mirrors the gold_reference legs of .github/ci/legs.jsonc - the same 9 legs
  // tools/ci/append_quality_history.py strips the "gold-reference-" artifact
  // prefix down to. The run after a merge covers the first six; the nightly
  // run adds the last three (the deep-tier arm64 and macOS x64 legs). Fixed
  // order/colors so a leg's line keeps the same color across renders instead
  // of shuffling with whichever legs happen to have data in the current view.
  const LEGS = [
    { leg: "windows-msvc", color: "#7c4dff" },
    { leg: "windows-llvm", color: "#00acc1" },
    { leg: "linux-gcc", color: "#43a047" },
    { leg: "linux-llvm", color: "#fb8c00" },
    { leg: "macos-llvm", color: "#e53935" },
    { leg: "linux-gcc-arm64", color: "#1e88e5" },
    { leg: "windows-msvc-arm64", color: "#8e24aa" },
    { leg: "linux-llvm-arm64", color: "#6d4c41" },
    { leg: "macos-llvm-x64", color: "#d81b60" },
  ];

  const root = document.getElementById("quality-trend-app");

  // Filter/display state, mutated by the controls and re-read on every
  // render() - kept outside render() so a control change doesn't need to
  // thread its way back in as a parameter.
  const state = {
    codec: "ac3",
    // "branch": one line for main, worst-of-legs per commit (the
    // original view - good for "did anything regress"), plus an optional
    // second line for develop's frozen history. "leg": one line per CI leg
    // for a single track, un-folded (good for "is one platform drifting
    // relative to the others over time") - see LEGS above. Never both
    // branch and leg as line dimensions at once: up to 9 legs x 2 tracks =
    // 18 lines was exactly the "unreadable" case worstPerCommit was written
    // to avoid, so leg view picks one track instead of folding it away.
    view: "branch",
    // develop stopped moving on 2026-08-25's move to trunk-based
    // development (see "Where the data lives" below) - its history is real
    // and kept, but it is no longer an ongoing parallel track, so it starts
    // hidden rather than shown by default alongside main.
    showHistorical: false,
    // Which track's per-leg lines are drawn in "leg" view. main by default,
    // now that it is the only track still gaining commits; develop's frozen
    // history is still selectable for the platforms it covered.
    legBranch: "main",
  };

  function rawUrl(branch, file) {
    return `https://raw.githubusercontent.com/${REPO}/${branch}/${file}`;
  }

  function parseJsonl(text) {
    return text.split("\n").filter((l) => l.trim().length > 0).map((l) => JSON.parse(l));
  }

  // The trailing window first, the full history only if it is not there.
  //
  // The history files on quality-history are append-only and unbounded -
  // main.jsonl passed 1.7 MB and develop.jsonl 1.8 MB by September 2026 - and
  // this page was fetching BOTH in full to render TABLE_ROWS entries per
  // series. 3.5 MB of download to display fifty commits' worth of it, growing
  // with every merge.
  //
  // The window is produced by tools/ci/append_quality_history.py rather than
  // requested here, because requesting it does not work: an HTTP suffix Range
  // is the natural fix and `Range` is not a CORS-safelisted request header, so
  // a cross-origin fetch preflights and raw.githubusercontent.com answers
  // OPTIONS with a 403. Verified from this very origin - the plain fetch
  // returns 1789155 bytes, the ranged one fails outright.
  //
  // Falling back rather than assuming: a page served before that script first
  // ran, or a branch whose window has not been generated, still renders from
  // the full file exactly as it always did.
  async function fetchTrack(branch) {
    for (const file of [`${branch}.recent.jsonl`, `${branch}.jsonl`]) {
      try {
        const resp = await fetch(rawUrl(HISTORY_BRANCH, file));
        if (!resp.ok) continue;
        return parseJsonl(await resp.text());
      } catch (e) {
        // Try the next candidate; only a total failure of both yields [].
      }
    }
    return [];
  }

  // Maps a commit SHA to the release tagged at it, keyed off the GitHub
  // REST API rather than anything in quality-history itself - release.yml
  // tags an existing main commit after the fact, so the tag never appears in
  // the quality-history record for that commit. Client-side and
  // best-effort, same as fetchTrack above: a rate-limited or offline
  // response just means no release markers, not a broken page.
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

  function channelLabel(idx, total) {
    return total === CHANNEL_LABELS_51.length ? CHANNEL_LABELS_51[idx] : `ch${idx}`;
  }

  function worstChannelLabel(r) {
    return channelLabel(r.channels_db.indexOf(r.worst_db), r.channels_db.length);
  }

  function channelBreakdownText(r) {
    return r.channels_db.map((v, i) => `${channelLabel(i, r.channels_db.length)} ${v.toFixed(2)} dB`).join(" · ");
  }

  // --- Per-channel floors ---------------------------------------------------
  // Each channel is gated against its own floor, so the channel closest to
  // FAILING is not generally the channel with the lowest number - on these
  // 5.1 fixtures the surrounds are always lowest and are also, by design, the
  // furthest above their own (much lower) floors. A table that shows only the
  // worst dB therefore shows the same two channels forever and never the one
  // actually at risk.
  //
  // Records written before per-channel floors carry no thresholds_db. They
  // render "-" rather than a computed-from-a-scalar number: the old rows were
  // gated on one floor for all channels, and inventing a per-channel
  // margin for them would make history look like it had a gate it did not.
  function hasPerChannelFloors(r) {
    return Array.isArray(r.thresholds_db) && r.thresholds_db.length === r.channels_db.length;
  }

  function tightestIndex(r) {
    if (typeof r.tightest_channel === "number") return r.tightest_channel;
    let best = 0;
    for (let i = 1; i < r.channels_db.length; i++) {
      if (r.channels_db[i] - r.thresholds_db[i] < r.channels_db[best] - r.thresholds_db[best]) best = i;
    }
    return best;
  }

  function tightestMarginText(r) {
    if (!hasPerChannelFloors(r)) return "—";
    const i = tightestIndex(r);
    const margin = r.channels_db[i] - r.thresholds_db[i];
    return `${channelLabel(i, r.channels_db.length)} +${margin.toFixed(2)} dB`;
  }

  function marginBreakdownText(r) {
    if (!hasPerChannelFloors(r)) {
      return "Gated on a single floor for every channel - this row predates per-channel floors.";
    }
    return r.channels_db.map((v, i) =>
      `${channelLabel(i, r.channels_db.length)} ${(v - r.thresholds_db[i]).toFixed(2)} dB over ${r.thresholds_db[i]}`
    ).join(" · ");
  }

  // The records currently in scope given the historical toggle - both the
  // chart and the table are built from this, not from the raw fetch, so
  // they always agree with what the control says should be visible. main is
  // always in scope; develop's frozen history joins it only when asked for,
  // and always in full (nothing to collapse - it is a fixed, finite series
  // now, not an ever-growing one crowding main's rows out of the table).
  function visibleRecords(allRecords) {
    return allRecords.filter((r) => r.branch === "main" || (state.showHistorical && r.branch === "develop"));
  }

  // verify_gold_reference.sh runs more than one check per codec now - e.g.
  // eac3's tools=none baseline, its tools=cpl variant, and the unrelated
  // eac3_cplbndstrce0 third-party-bitstream interop fixture all share
  // codec:"eac3" but compare fundamentally different things at deliberately
  // different SNR floors (see tools/ci/append_quality_history.py's own
  // "check" field, added for the same reason). This page's chart has only
  // ever shown one line per codec, so it sticks to each codec's original,
  // continuous baseline check (check === codec) rather than folding in the
  // newer variants - a record with no "check" at all is older history
  // written before that field existed, and was always that baseline check
  // by construction, so it counts too.
  function isPrimaryCheck(r) {
    return !r.check || r.check === r.codec;
  }

  // One point per commit per branch: the worst worst_db across every leg for
  // the selected codec, since a per-leg-and-codec chart (up to 9 legs x 2
  // codecs x 2 branches) would be unreadable as lines. Leg-level detail is
  // still in the table below, just not the chart.
  function worstPerCommit(records, codec) {
    const byCommit = new Map();
    for (const r of records) {
      if (r.codec !== codec || !isPrimaryCheck(r)) continue;
      const cur = byCommit.get(r.commit);
      if (!cur || r.worst_db < cur.worst_db) {
        byCommit.set(r.commit, r);
      }
    }
    return Array.from(byCommit.values()).sort((a, b) => a.commit_date.localeCompare(b.commit_date));
  }

  // The un-folded counterpart to worstPerCommit above: every (leg, codec,
  // branch) record, one series per leg, nothing dropped. This is what "leg"
  // view charts - the same per-leg detail worstPerCommit discards, just kept
  // instead of collapsed to a single worst-of-legs point.
  function perLegSeries(records, codec, branch) {
    const byLeg = {};
    for (const legDef of LEGS) byLeg[legDef.leg] = [];
    for (const r of records) {
      if (r.codec !== codec || r.branch !== branch || !isPrimaryCheck(r)) continue;
      if (byLeg[r.leg]) byLeg[r.leg].push(r);
    }
    for (const leg of Object.keys(byLeg)) {
      byLeg[leg].sort((a, b) => a.commit_date.localeCompare(b.commit_date));
    }
    return byLeg;
  }

  // Always computed against the full, unfiltered history for the (leg,
  // codec, check, branch) - collapsing develop's *display* to its latest
  // commit shouldn't change what counts as a regression against its own
  // trailing average. "check" (falling back to codec for pre-"check" history,
  // same reasoning as isPrimaryCheck above) keeps this matched to the same
  // check the row itself came from, instead of averaging across unrelated
  // checks that happen to share a codec.
  function regressionBaseline(allRecords, leg, codec, check, branch, beforeCommitDate) {
    const trail = allRecords
      .filter((r) => r.leg === leg && r.codec === codec && (r.check || r.codec) === check &&
                     r.branch === branch && r.commit_date < beforeCommitDate)
      .sort((a, b) => a.commit_date.localeCompare(b.commit_date))
      .slice(-REGRESSION_WINDOW);
    if (trail.length === 0) return null;
    return trail.reduce((sum, r) => sum + r.worst_db, 0) / trail.length;
  }

  // Shared, calendar-time x-axis (not a per-track point index) - required
  // once tracks can carry very different point counts, e.g. develop's full
  // history against main's single latest entry: an index-based axis would
  // stack main's one point at the start of the line instead of at its actual
  // (recent) date.
  //
  // Generic over what a "track" is: branch view passes one track per branch
  // (worst-of-legs points), leg view passes one track per CI leg for a
  // single branch (un-folded points) - same x/y math and SVG either way,
  // only the line count and labels differ. Each track is
  // { key, label, color, points }.
  function buildChart(tracks, codec, releasesBySha) {
    const width = 760, height = 220, pad = { top: 12, right: 12, bottom: 32, left: 42 };
    const allPoints = tracks.flatMap((t) => t.points);
    if (allPoints.length === 0) {
      return `<p class="quality-trend-status">No ${codec} history in the current view.</p>`;
    }
    const dbValues = allPoints.map((p) => p.worst_db);
    const minDb = Math.min(...dbValues, 20);
    const maxDb = Math.max(...dbValues) + 2;
    const times = allPoints.map((p) => Date.parse(p.commit_date));
    const minT = Math.min(...times);
    const maxT = Math.max(...times);

    const x = (t) => pad.left + (maxT === minT ? (width - pad.left - pad.right) / 2 : ((t - minT) / (maxT - minT)) * (width - pad.left - pad.right));
    const y = (db) => height - pad.bottom - ((db - minDb) / (maxDb - minDb)) * (height - pad.top - pad.bottom);

    let svg = `<svg class="quality-trend-chart" viewBox="0 0 ${width} ${height}" width="${width}" height="${height}" role="img" aria-label="Worst-channel SNR by commit date, ${codec}">`;
    for (let i = 0; i <= 4; i++) {
      const db = minDb + ((maxDb - minDb) * i) / 4;
      const gy = y(db);
      svg += `<line x1="${pad.left}" y1="${gy}" x2="${width - pad.right}" y2="${gy}" stroke="var(--md-default-fg-color--lightest)" stroke-width="1"/>`;
      svg += `<text x="${pad.left - 6}" y="${gy + 3}" text-anchor="end" font-size="10" fill="var(--md-default-fg-color--light)">${db.toFixed(0)}</text>`;
    }
    svg += `<text x="${pad.left}" y="${height - 8}" text-anchor="start" font-size="10" fill="var(--md-default-fg-color--light)">${new Date(minT).toISOString().slice(0, 10)}</text>`;
    svg += `<text x="${width - pad.right}" y="${height - 8}" text-anchor="end" font-size="10" fill="var(--md-default-fg-color--light)">${new Date(maxT).toISOString().slice(0, 10)}</text>`;

    for (const track of tracks) {
      const pts = track.points;
      if (pts.length === 0) continue;
      if (pts.length > 1) {
        const path = pts.map((p, i) => `${i === 0 ? "M" : "L"}${x(Date.parse(p.commit_date)).toFixed(1)},${y(p.worst_db).toFixed(1)}`).join(" ");
        const dash = track.dashed ? ' stroke-dasharray="5,3"' : "";
        svg += `<path d="${path}" fill="none" stroke="${track.color}" stroke-width="2"${dash}/>`;
      }
      pts.forEach((p) => {
        const cx = x(Date.parse(p.commit_date)).toFixed(1);
        const cy = y(p.worst_db).toFixed(1);
        const release = releasesBySha[p.commit];
        const title = `${track.label} ${shortSha(p.commit)} - ${p.worst_db.toFixed(2)} dB (${worstChannelLabel(p)}, worst of ${channelBreakdownText(p)}) on ${p.commit_date.slice(0, 10)}${release ? ` - release ${release.name}` : ""}`;
        svg += `<circle cx="${cx}" cy="${cy}" r="3" fill="${track.color}"><title>${title}</title></circle>`;
        if (release) {
          svg += `<circle cx="${cx}" cy="${cy}" r="6.5" fill="none" stroke="${track.color}" stroke-width="1.5" stroke-dasharray="2,1.5"><title>${title}</title></circle>`;
        }
      });
    }
    svg += "</svg>";
    return svg;
  }

  function buildLegend(tracks, releasesBySha) {
    const items = tracks.map((t) => `<span><i style="background:${t.color}"></i>${t.label}</span>`);
    const anyRelease = tracks.some((t) => t.points.some((p) => releasesBySha[p.commit]));
    if (anyRelease) {
      items.push('<span><i style="background:none;border:1.5px dashed var(--md-default-fg-color--light);"></i>tagged release</span>');
    }
    return `<div class="quality-trend-legend">${items.join("")}</div>`;
  }

  // Every check for the row's codec, in a single dedicated column, so two
  // checks that share a codec (and can carry very different SNR floors -
  // see isPrimaryCheck above) are never left to be told apart only by
  // eyeballing the bitrate or the worst-dB number. checkLabel falls back to
  // the codec name for pre-"check" history, same reasoning as isPrimaryCheck.
  function checkLabel(r) {
    return r.check || r.codec;
  }

  function buildTable(rows, allRecords, releasesBySha) {
    const trs = rows
      .slice()
      .sort((a, b) => b.commit_date.localeCompare(a.commit_date))
      .slice(0, TABLE_ROWS)
      .map((r) => {
        const baseline = regressionBaseline(allRecords, r.leg, r.codec, r.check || r.codec, r.branch, r.commit_date);
        const regressed = baseline !== null && baseline - r.worst_db >= REGRESSION_DROP_DB;
        const flag = regressed
          ? `<span class="quality-trend-regression" title="${(baseline - r.worst_db).toFixed(2)} dB below the trailing ${REGRESSION_WINDOW}-run mean (${baseline.toFixed(2)} dB)">▼ regression</span>`
          : "";
        const release = releasesBySha[r.commit];
        const releaseBadge = release
          ? `<a class="quality-trend-release" href="${release.url}" title="${release.prerelease ? "Prerelease" : "Release"} tagged at this commit">🏷 ${release.name}</a>`
          : "";
        const check = isPrimaryCheck(r)
          ? checkLabel(r)
          : `${checkLabel(r)} <span class="quality-trend-secondary-check" title="Not ${r.codec}'s primary round-trip check - a separate fixture with its own SNR floor and its own trailing baseline, not comparable to the ${r.codec} row above it">†</span>`;
        return `<tr${release ? ' class="quality-trend-release-row"' : ""}>
          <td>${r.commit_date.slice(0, 10)}</td>
          <td>${r.branch}</td>
          <td><a href="${commitUrl(r.commit)}">${shortSha(r.commit)}</a></td>
          <td>${r.leg}</td>
          <td>${r.codec} @ ${r.bitrate_kbps} kbps</td>
          <td>${check}</td>
          <td title="${channelBreakdownText(r)}">${worstChannelLabel(r)} ${r.worst_db.toFixed(2)} dB</td>
          <td title="${marginBreakdownText(r)}">${tightestMarginText(r)}</td>
          <td>${releaseBadge}</td>
          <td>${flag}</td>
        </tr>`;
      })
      .join("");
    if (trs === "") {
      return '<p class="quality-trend-status">No rows in the current view - try a different branch/codec combination.</p>';
    }
    return `<div class="quality-trend-table-wrap"><table>
      <thead><tr><th>Date</th><th>Branch</th><th>Commit</th><th>Leg</th><th>Codec</th><th>Check</th><th>Worst channel</th><th>Tightest margin</th><th>Release</th><th></th></tr></thead>
      <tbody>${trs}</tbody>
    </table></div>`;
  }

  function buildControls() {
    const legView = state.view === "leg";
    return `
      <div class="quality-trend-controls">
        <label for="quality-trend-codec">Codec
          <select id="quality-trend-codec">
            <option value="ac3" ${state.codec === "ac3" ? "selected" : ""}>AC-3</option>
            <option value="eac3" ${state.codec === "eac3" ? "selected" : ""}>E-AC-3</option>
          </select>
        </label>
        <label for="quality-trend-view">Chart
          <select id="quality-trend-view">
            <option value="branch" ${!legView ? "selected" : ""}>Worst of legs</option>
            <option value="leg" ${legView ? "selected" : ""}>By platform leg</option>
          </select>
        </label>
        ${legView ? `
          <label for="quality-trend-leg-branch">Track
            <select id="quality-trend-leg-branch">
              <option value="main" ${state.legBranch === "main" ? "selected" : ""}>main</option>
              <option value="develop" ${state.legBranch === "develop" ? "selected" : ""}>develop (historical, pre-2026-08-25)</option>
            </select>
          </label>
        ` : `
          <label><input type="checkbox" id="quality-trend-show-historical" ${state.showHistorical ? "checked" : ""}/> Show historical (develop, pre-2026-08-25)</label>
        `}
      </div>
    `;
  }

  function attachControlListeners(allRecords, releasesBySha) {
    document.getElementById("quality-trend-codec").addEventListener("change", (e) => {
      state.codec = e.target.value;
      render(allRecords, releasesBySha);
    });
    document.getElementById("quality-trend-view").addEventListener("change", (e) => {
      state.view = e.target.value;
      render(allRecords, releasesBySha);
    });
    const legBranchSelect = document.getElementById("quality-trend-leg-branch");
    if (legBranchSelect) {
      legBranchSelect.addEventListener("change", (e) => {
        state.legBranch = e.target.value;
        render(allRecords, releasesBySha);
      });
    }
    const historicalToggle = document.getElementById("quality-trend-show-historical");
    if (historicalToggle) {
      historicalToggle.addEventListener("change", (e) => {
        state.showHistorical = e.target.checked;
        render(allRecords, releasesBySha);
      });
    }
  }

  // Builds this render's tracks per state.view - branch view folds main
  // (and, if asked for, develop's frozen history) down to a worst-of-legs
  // line each (worstPerCommit); leg view un-folds a single track into one
  // line per CI leg (perLegSeries). Kept out of render() itself so render()
  // stays about assembling the page, not about which view is active.
  function buildTracks(visible) {
    if (state.view === "leg") {
      const byLeg = perLegSeries(visible, state.codec, state.legBranch);
      return LEGS.map((legDef) => ({
        key: legDef.leg,
        label: legDef.leg,
        color: legDef.color,
        points: byLeg[legDef.leg] || [],
      }));
    }
    const tracks = [{
      key: "main",
      label: "main",
      color: MAIN_COLOR,
      points: worstPerCommit(visible.filter((r) => r.branch === "main"), state.codec),
    }];
    if (state.showHistorical) {
      tracks.push({
        key: "develop",
        label: "develop (historical, pre-2026-08-25)",
        color: HISTORICAL_COLOR,
        dashed: true,
        points: worstPerCommit(visible.filter((r) => r.branch === "develop"), state.codec),
      });
    }
    return tracks;
  }

  function render(allRecords, releasesBySha) {
    // Leg view looks at one branch's fetched history window - the whole point
    // is seeing a per-leg trend over many commits, so the develop-collapse
    // and other-branch filters that branch view uses don't apply here.
    const visible = state.view === "leg"
      ? allRecords.filter((r) => r.branch === state.legBranch)
      : visibleRecords(allRecords);
    const tracks = buildTracks(visible);
    // The table used to get the same `visible` list the chart starts from -
    // every codec and every check, unfiltered - while only the chart applied
    // state.codec and isPrimaryCheck. That let the table interleave rows the
    // Codec control claimed to be scoping (even a different codec entirely)
    // with no per-row way to tell them apart, which is exactly the
    // conflation isPrimaryCheck exists to prevent in the chart. Scoping the
    // table to the selected codec too - while still showing every check
    // within it, distinguished by the Check column above - keeps secondary
    // checks visible instead of hidden, but never unlabelled next to a
    // codec's primary series.
    const tableRows = visible.filter((r) => r.codec === state.codec);
    // The gate's figures are recorded after merges and nightly: two days is longer than usual.
    root.innerHTML = `
      ${asOfLine(allRecords, 2)}
      ${buildControls()}
      <div class="quality-trend-chart-wrap">${buildChart(tracks, state.codec, releasesBySha)}</div>
      ${buildLegend(tracks, releasesBySha)}
      ${buildTable(tableRows, allRecords, releasesBySha)}
    `;
    attachControlListeners(allRecords, releasesBySha);
  }

  // When the newest figures below are from: the newest commit recorded on main, the day it was
  // made and how long ago that is. CI writes this history after merges or nightly, and when it
  // has written nothing for a while (main red, a failed nightly) the chart and the table still
  // end at the last record: this line is what says how old that is, and past `staleAfterDays`
  // it says nothing newer has been recorded. The date is the commit's own, which is all a record
  // carries; its figures were measured within hours of it. Empty with no record on main.
  function asOfLine(records, staleAfterDays) {
    let last = null;
    for (const r of records) {
      if (r.branch !== "main" || Number.isNaN(Date.parse(r.commit_date))) continue;
      if (!last || Date.parse(r.commit_date) >= Date.parse(last.commit_date)) last = r;
    }
    if (!last) return "";
    const hours = Math.max(0, Math.floor((Date.now() - Date.parse(last.commit_date)) / 3600000));
    // Hours up to two days, days after.
    const ago = hours < 1 ? "within the last hour" : hours === 1 ? "1 hour ago"
      : hours < 48 ? `${hours} hours ago` : `${Math.floor(hours / 24)} days ago`;
    const stale = hours > staleAfterDays * 24;
    return `<p class="trend-asof${stale ? " trend-asof-stale" : ""}">Newest record: ` +
      `<a href="https://github.com/${REPO}/commit/${last.commit}"><code>main@${String(last.commit).slice(0, 8)}</code></a>, ` +
      `committed ${new Date(Date.parse(last.commit_date)).toISOString().slice(0, 10)} (${ago}).` +
      `${stale ? " Nothing newer has been recorded since." : ""}</p>`;
  }

  // Both files are always fetched - main to render, develop so the
  // historical toggle above has something to show the instant it is
  // checked, with no second round-trip.
  Promise.all([fetchTrack("main"), fetchTrack("develop"), fetchReleaseShaMap()]).then(([mainRecords, developRecords, releasesBySha]) => {
    const allRecords = [...mainRecords, ...developRecords];
    if (allRecords.length === 0) {
      root.innerHTML = '<p class="quality-trend-status">No quality-trend history yet - the first run on main after this page landed writes it.</p>';
      return;
    }
    render(allRecords, releasesBySha);
  });
})();
</script>

## Reading it

Each row is the result of one check on one CI leg, for one commit. The check runs on these legs:

| Run | Legs |
|---|---|
| After a merge | `windows-msvc`, `windows-llvm`, `linux-gcc`, `linux-gcc-arm64`, `linux-llvm`, `macos-llvm` |
| Nightly | The legs above, and `windows-msvc-arm64`, `linux-llvm-arm64`, `macos-llvm-x64` |

The **Chart** control has two modes:

| Mode | Lines | Use |
|---|---|---|
| **Worst of legs** (default) | The worst leg of each commit | To see if something became worse |
| **By platform leg** | One line for each leg | To see which platform became worse |

The arm64 legs have lower values than the x86-64 legs. That is usual, and [Validation](verification.md#why-arm64-and-x86-64-disagree) tells you more.

`main` is the default view. Before 2026-08-25, most commits went to a `develop` branch. To see its history as a dashed line, set **Show historical (develop, pre-2026-08-25)**. In the **By platform leg** mode, use the **Track** control.

The **Codec** control applies to the chart and to the table. A codec can have more than one check in the table. For example, `eac3_cplbndstrce0` decodes a stream that FFmpeg made. A `†` shows a check that is not the primary check of the codec. Its values can be much lower, so do not compare two checks. CI compares each check only with its own history.

| Column | Meaning |
|---|---|
| **Worst channel** | The channel with the lowest SNR. It is almost always `Ls` or `Rs`, 15 to 20 dB below the front channels. The order is `L R C LFE Ls Rs`. |
| **Tightest margin** | The channel that is nearest to its floor. Look at this column first. It is usually not the worst channel, because the surround channels also have lower floors. |

Point at a value to see all the channels. Old rows show `—` for the margin, because they had one floor for all the channels.

A 🏷 badge shows a commit that has a release tag. The page gets the tags from the GitHub API. If GitHub does not answer, there are no badges.

## The fixed-point decode has its own series too

Checks with the suffix `_fixed` use a decoder that has integer arithmetic (`-DICLFORGE_DECODE_SCALAR=fixed`). It is for a processor that has no floating-point unit. Its result agrees with the `double` decoder to 121 dB or better on the reference streams. `tools/checks/check_decode_scalar_snr.py` needs at least 110 dB.

The difference is much smaller than the coding noise, so the series must agree with the primary series. It is part of `scalar_variants` of the `linux-gcc` leg in `.github/ci/legs.jsonc`, and runs only at night.

## The float32 decode has its own series

Checks with the suffix `_float32` use a decoder that has `float` arithmetic (`-DICLFORGE_DECODE_SCALAR=float`). The minimum-footprint profile and the bare-metal devices use it.

The results are the same as for the `double` decoder, to the resolution of this check. The two decoders agree to about 139 dB. The coding noise is about 80 dB above that. If a change breaks the `float` decoder, this series becomes different from the primary series. It also runs only at night. The chart does not show it.

## The direct-form transforms and the float32 encoder have series too

| Suffix | What it checks | Runs |
|---|---|---|
| `_reference` | `mode=reference`, which uses the transforms exactly as the standard gives them ([Validation](verification.md#performance-and-reference-modes)) | After a merge and nightly |
| `_encfloat` | An encoder with `float` arithmetic (`-DICLFORGE_ENCODE_SCALAR=float`), as on the ESP32-S3 | Nightly |

A `float` encoder makes different decisions, so its stream is different but also correct. It has the same floors as the `double` encoder. `tools/checks/check_encode_scalar_quality.py` checks that its worst channel is not more than 0.5 dB lower. The chart does not show these checks.

## Where the data lives

The history is in `main.jsonl` on the `quality-history` branch. The page reads the newest part (`main.recent.jsonl`) from `raw.githubusercontent.com`, and uses the full file if there is no such part. Thus the page shows new results without a new build of the site.

The branch is separate from `gh-pages`, because each build of the site replaces all of `gh-pages`. `develop.jsonl` has the old `develop` branch, up to 2026-08-24.

The `Publish quality trend` job in `_build.yml` writes the history when the build legs of a run on `main` pass. It uses the numbers that the check calculated. If a leg fails, the job does not run. If a newer run replaces a leg, only that leg has a gap. The job does not run for a pull request.

Two runs can write at the same time, and then the second push fails. [`tools/ci/resolve_history_conflict.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/ci/resolve_history_conflict.py) keeps the records of the two runs. If it finds a conflict that it does not know, the job fails.

## AC-4 decode quality

FFmpeg does not decode AC-4, so this series compares with the source. [`tools/checks/score_ac4_decode.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/checks/score_ac4_decode.py) decodes the AC-4 streams of the Dolby Encoding Engine (DEE), and compares each channel with the source of the stream. [Validation](verification.md#ac-4) describes the method.

The script runs each night in FFmpeg Validate, on the `linux-llvm` build. Its floors fail that run. Then the `Publish external-encoder landscape trend` job adds one row for each stream to `ac4-quality-main.jsonl`, with [`tools/ci/append_ac4_quality_history.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/ci/append_ac4_quality_history.py).

<div id="ac4-quality-trend-app">
  <p class="quality-trend-status">Loading AC-4 decode quality…</p>
</div>

Each row is one DEE stream for one commit. The series has 10 of the 15 streams in the repository: SIMPLE and A-SPX at 2.0 and 5.1, and immersive stereo. The A-CPL and 5.1.4 streams have floors in FFmpeg Validate, but no series.

| Measure | Meaning |
|---|---|
| **Minimum SNR** | The lowest SNR of the full-band channels. It does not include the LFE, which has its own floor. |
| **LSD** | The difference of the spectrum |
| **MOS-LQO** | The listening quality that ViSQOL predicts |

The chart shows the worst stream of each commit. The checks compare each value with the mean of the last ten runs of the same stream:

| Change | Result |
|---|---|
| SNR lower by 0.5 dB, or LSD higher by 0.5 dB | A mark in the table |
| SNR lower by 3 dB, or LSD higher by 2 dB | The job fails, after it records the numbers |

## AC-4 encode quality

This series measures the AC-4 encoder of ICL Forge. [`tools/checks/score_ac4_encode.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/checks/score_ac4_encode.py) encodes speech, music and film audio with `forge ac4-encode`. It decodes the streams with our decoder, and compares the results with the sources. [Validation](verification.md#ac-4) describes the checks.

The script runs each night in FFmpeg Validate, on the `linux-llvm` build. Its floors fail that run. Then the `Publish external-encoder landscape trend` job adds one row for each leg to `ac4-encode-quality-main.jsonl`, with [`tools/ci/append_ac4_encode_quality_history.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/ci/append_ac4_encode_quality_history.py). The Listening quality card on the [home page](index.md) and on [Performance & quality](performance-quality.md) uses this series for AC-4.

<div id="ac4-encode-quality-trend-app">
  <p class="quality-trend-status">Loading AC-4 encode quality…</p>
</div>

Each row is one leg for one commit. The series has 24 of the 72 legs that the script scores. In these legs, only the bit rate is set, and the encoder selects the coding mode:

| Layout | Bit rates |
|---|---|
| Mono and stereo | 24 to 256 kbps |
| 5.0 and 5.1 | 96 to 384 kbps |
| 5.1.4, decoded fully | 192 to 768 kbps |

The other legs have floors but no series. They use synthetic signals, a fixed coding mode or a different frame rate. A ViSQOL score of a tone or of noise does not predict the answer of a listener.

| Measure | Meaning |
|---|---|
| **MOS-LQO** | The listening quality that ViSQOL predicts, from 1 to 5. A lower bit rate gives a lower score, so compare a leg only with itself. |
| **Minimum SNR** | The lowest SNR of the full-band channels, below the frequency where A-SPX starts. It does not include the LFE. An A-CPL leg has no value. |
| **LSD** | The difference of the spectrum |

The chart shows the worst leg of each commit. If the MOS is 0.1 below the mean of the last ten runs of the leg, the table shows a mark. This check does not fail a run. The floors of the script do that.

<script>
(function () {
  // The site is served under the repository's name, so the repository is read off the address:
  // it is right before and after the repository is renamed. A local preview, and the stub
  // tools/ci/render_measurement_tiles.js runs the scripts in, have no such address.
  const REPO = typeof location !== "undefined" && location.hostname.endsWith(".github.io")
    ? location.hostname.split(".")[0] + "/" + location.pathname.split("/")[1]
    : "iainchesworthlabs/iclforge";
  const HISTORY_BRANCH = "quality-history";
  const REGRESSION_WINDOW = 10;
  const TABLE_ROWS = 40;
  const COLOR = "#fb8c00";
  // Which way is worse, per measure: each chart plots a commit's worst row, so a drop in any one
  // stream or leg shows.
  const METRICS = {
    min_snr_db: { label: "Minimum SNR (dB)", worse: (a, b) => a < b },
    lsd_db: { label: "LSD (dB)", worse: (a, b) => a > b },
    mos_lqo: { label: "MOS-LQO", worse: (a, b) => a < b },
  };

  // The two AC-4 series on this page, drawn by the same code. `flags` mirror each appender's soft
  // tier - a display echo of that script's judgment, not a second source of truth for it:
  // tools/ci/append_ac4_quality_history.py's SNR_DROP_DB and LSD_RISE_DB for the decode series,
  // tools/ci/append_ac4_encode_quality_history.py's MOS_REGRESSION_DROP for the encode series.
  const SERIES = [
    {
      root: "ac4-quality-trend-app",
      select: "ac4-quality-metric",
      file: "ac4-quality-main",
      title: "AC-4 decode quality",
      noun: "stream",
      metric: "min_snr_db",
      flags: [
        { key: "min_snr_db", label: "SNR", unit: " dB", threshold: 0.5, rising: false },
        { key: "lsd_db", label: "LSD", unit: " dB", threshold: 0.5, rising: true },
      ],
    },
    {
      root: "ac4-encode-quality-trend-app",
      select: "ac4-encode-quality-metric",
      file: "ac4-encode-quality-main",
      title: "AC-4 encode quality",
      noun: "leg",
      metric: "mos_lqo",
      flags: [
        { key: "mos_lqo", label: "MOS-LQO", unit: "", threshold: 0.1, rising: false },
      ],
    },
  ];

  function rawUrl(file) {
    return `https://raw.githubusercontent.com/${REPO}/${HISTORY_BRANCH}/${file}`;
  }

  // The generated window first, the full file if there is none - the same
  // fallback the AC-3 series above uses.
  async function fetchHistory(series) {
    for (const file of [`${series}.recent.jsonl`, `${series}.jsonl`]) {
      try {
        const resp = await fetch(rawUrl(file));
        if (!resp.ok) continue;
        const text = await resp.text();
        // A leg is one row per commit: a run repeated on one commit recorded it again, to the
        // last digits of the MOS, and the history still holds those copies.
        const seen = new Set();
        return text.split("\n").filter((l) => l.trim()).map((l) => JSON.parse(l)).filter((r) => {
          const identity = `${r.commit}\u0000${r.leg}`;
          if (seen.has(identity)) return false;
          seen.add(identity);
          return true;
        });
      } catch (e) {
        // Try the next candidate.
      }
    }
    return [];
  }

  function value(r, key) {
    return typeof r[key] === "number" ? r[key] : null;
  }

  function worstPerCommit(records, key) {
    const byCommit = new Map();
    for (const r of records) {
      const v = value(r, key);
      if (v === null) continue;
      const cur = byCommit.get(r.commit);
      if (!cur || METRICS[key].worse(v, value(cur, key))) byCommit.set(r.commit, r);
    }
    return Array.from(byCommit.values()).sort((a, b) => a.commit_date.localeCompare(b.commit_date));
  }

  function baseline(records, leg, key, beforeDate) {
    const trail = records
      .filter((r) => r.leg === leg && r.commit_date < beforeDate && value(r, key) !== null)
      .sort((a, b) => a.commit_date.localeCompare(b.commit_date))
      .slice(-REGRESSION_WINDOW);
    if (!trail.length) return null;
    return trail.reduce((s, r) => s + value(r, key), 0) / trail.length;
  }

  // Only the soft tier is shown: a hard regression fails its own CI run.
  function flag(cfg, r, records) {
    const notes = [];
    for (const f of cfg.flags) {
      const v = value(r, f.key);
      const base = baseline(records, r.leg, f.key, r.commit_date);
      if (v === null || base === null) continue;
      const worse = f.rising ? v - base : base - v;
      if (worse >= f.threshold) {
        notes.push(`${f.label} ${worse.toFixed(2)}${f.unit} ${f.rising ? "above" : "below"} the trailing mean`);
      }
    }
    return notes.length
      ? `<span class="quality-trend-regression" title="${notes.join("; ")}">▼ regression</span>`
      : "";
  }

  function buildChart(cfg, points, key) {
    if (!points.length) {
      return `<p class="quality-trend-status">No ${METRICS[key].label} history yet.</p>`;
    }
    const width = 760, height = 200, pad = { top: 12, right: 12, bottom: 32, left: 48 };
    const values = points.map((p) => value(p, key));
    const span = Math.max(...values) - Math.min(...values);
    const lo = Math.min(...values) - (span * 0.1 || 1);
    const hi = Math.max(...values) + (span * 0.1 || 1);
    const times = points.map((p) => Date.parse(p.commit_date));
    const minT = Math.min(...times);
    const maxT = Math.max(...times);
    const x = (t) => pad.left + (maxT === minT ? (width - pad.left - pad.right) / 2
      : ((t - minT) / (maxT - minT)) * (width - pad.left - pad.right));
    const y = (v) => height - pad.bottom - ((v - lo) / (hi - lo)) * (height - pad.top - pad.bottom);
    let svg = `<svg class="quality-trend-chart" viewBox="0 0 ${width} ${height}" width="${width}" height="${height}" role="img" aria-label="${cfg.title}, ${METRICS[key].label}, worst ${cfg.noun} per commit">`;
    for (let i = 0; i <= 4; i++) {
      const v = lo + ((hi - lo) * i) / 4;
      svg += `<line x1="${pad.left}" y1="${y(v)}" x2="${width - pad.right}" y2="${y(v)}" stroke="var(--md-default-fg-color--lightest)" stroke-width="1"/>`;
      svg += `<text x="${pad.left - 6}" y="${y(v) + 3}" text-anchor="end" font-size="10" fill="var(--md-default-fg-color--light)">${v.toFixed(1)}</text>`;
    }
    if (points.length > 1) {
      const path = points.map((p, i) =>
        `${i === 0 ? "M" : "L"}${x(Date.parse(p.commit_date)).toFixed(1)},${y(value(p, key)).toFixed(1)}`).join(" ");
      svg += `<path d="${path}" fill="none" stroke="${COLOR}" stroke-width="2"/>`;
    }
    for (const p of points) {
      svg += `<circle cx="${x(Date.parse(p.commit_date)).toFixed(1)}" cy="${y(value(p, key)).toFixed(1)}" r="3" fill="${COLOR}"><title>${p.commit.slice(0, 8)}: ${value(p, key).toFixed(2)}, ${p.leg}, on ${p.commit_date.slice(0, 10)}</title></circle>`;
    }
    return svg + "</svg>";
  }

  function cell(v) {
    return v === null ? "—" : v.toFixed(2);
  }

  function buildTable(cfg, records) {
    const rows = records.slice()
      .sort((a, b) => b.commit_date.localeCompare(a.commit_date) || a.leg.localeCompare(b.leg))
      .slice(0, TABLE_ROWS)
      .map((r) => `<tr>
        <td>${r.commit_date.slice(0, 10)}</td>
        <td><a href="https://github.com/${REPO}/commit/${r.commit}">${r.commit.slice(0, 8)}</a></td>
        <td>${r.leg}</td>
        <td>${cell(value(r, "min_snr_db"))}</td>
        <td>${cell(value(r, "lsd_db"))}</td>
        <td>${cell(value(r, "mos_lqo"))}</td>
        <td>${flag(cfg, r, records)}</td>
      </tr>`).join("");
    const heading = cfg.noun.charAt(0).toUpperCase() + cfg.noun.slice(1);
    return `<div class="quality-trend-table-wrap"><table>
      <thead><tr><th>Date</th><th>Commit</th><th>${heading}</th><th>Minimum SNR</th><th>LSD</th><th>MOS-LQO</th><th></th></tr></thead>
      <tbody>${rows}</tbody>
    </table></div>`;
  }

  // When the newest figures below are from: the newest commit recorded on main, the day it was
  // made and how long ago that is. CI writes this history after merges or nightly, and when it
  // has written nothing for a while (main red, a failed nightly) the chart and the table still
  // end at the last record: this line is what says how old that is, and past `staleAfterDays`
  // it says nothing newer has been recorded. The date is the commit's own, which is all a record
  // carries; its figures were measured within hours of it. Empty with no record on main.
  function asOfLine(records, staleAfterDays) {
    let last = null;
    for (const r of records) {
      if (r.branch !== "main" || Number.isNaN(Date.parse(r.commit_date))) continue;
      if (!last || Date.parse(r.commit_date) >= Date.parse(last.commit_date)) last = r;
    }
    if (!last) return "";
    const hours = Math.max(0, Math.floor((Date.now() - Date.parse(last.commit_date)) / 3600000));
    // Hours up to two days, days after.
    const ago = hours < 1 ? "within the last hour" : hours === 1 ? "1 hour ago"
      : hours < 48 ? `${hours} hours ago` : `${Math.floor(hours / 24)} days ago`;
    const stale = hours > staleAfterDays * 24;
    return `<p class="trend-asof${stale ? " trend-asof-stale" : ""}">Newest record: ` +
      `<a href="https://github.com/${REPO}/commit/${last.commit}"><code>main@${String(last.commit).slice(0, 8)}</code></a>, ` +
      `committed ${new Date(Date.parse(last.commit_date)).toISOString().slice(0, 10)} (${ago}).` +
      `${stale ? " Nothing newer has been recorded since." : ""}</p>`;
  }

  function render(cfg, root, records, state) {
    const options = Object.entries(METRICS).map(([key, m]) =>
      `<option value="${key}" ${state.metric === key ? "selected" : ""}>${m.label}</option>`).join("");
    // These scores come from the nightly scoring run: three days is longer than usual.
    root.innerHTML = `
      ${asOfLine(records, 3)}
      <div class="quality-trend-controls">
        <label for="${cfg.select}">Measure <select id="${cfg.select}">${options}</select></label>
      </div>
      <div class="quality-trend-chart-wrap">${buildChart(cfg, worstPerCommit(records, state.metric), state.metric)}</div>
      <div class="quality-trend-legend"><span><i style="background:${COLOR}"></i>worst ${cfg.noun} per commit</span></div>
      ${buildTable(cfg, records)}
    `;
    document.getElementById(cfg.select).addEventListener("change", (e) => {
      state.metric = e.target.value;
      render(cfg, root, records, state);
    });
  }

  for (const cfg of SERIES) {
    const root = document.getElementById(cfg.root);
    if (!root) continue;
    fetchHistory(cfg.file).then((records) => {
      if (!records.length) {
        root.innerHTML = `<p class="quality-trend-status">No ${cfg.title} history yet - the nightly run writes it.</p>`;
        return;
      }
      render(cfg, root, records, { metric: cfg.metric });
    });
  }
})();
</script>
