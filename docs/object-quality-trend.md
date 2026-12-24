# Object quality trend

This page shows how correctly ICL Forge recovers the objects of an Atmos stream, for each nightly run on `main`. The run encodes one scene of five objects with `atmos-encode`, decodes it with `decode`, and compares each object with its source.

The scene uses joint object coding (JOC) in an E-AC-3 stream, the same as Dolby Atmos. The objects of AC-4 have no trend. [Validation](verification.md#the-decoders-objects) describes their checks.

**This series compares the project only with itself.** There is no external decoder to compare with:

- FFmpeg does not recover objects. It decodes these streams as 5.1.
- The decoder of Dolby needs a [signature](concepts/atmos-joc.md#two-limitations), and this project has no key. It also plays the stream as 5.1.

The numbers show if the encoder and the decoder continue to agree. If one of them becomes worse, the numbers fall. If the two have the same error, the numbers do not show it. Thus the series is not a conformance result.

## The scene

`testdata/audio/reference_objects.wav` has the five mono objects in its five channels. `reference_objects.paths` gives the position of each object. [`tools/generators/gen_object_scene_wav.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/generators/gen_object_scene_wav.py) makes the two files.

| Object | What it is | Where it sits |
|---|---|---|
| `broadcast` | Radio music with chords | Front centre, static |
| `comet` | Noise with a slow change of level | Moves from left to right. It tests the interpolation of the matrix in each frame. |
| `engine` | A low rumble | Rear right, static |
| `pod-hi` | A high whine | Rear left, ceiling |
| `pod-lo` | Narrow-band chatter | Rear left, floor |

`pod-hi` and `pod-lo` have the same direction and a different height. The bed has no height channels, so the two objects go into the same bed channels. JOC can separate them only because they have different frequencies. If the frequency resolution of JOC becomes worse, only these two rows fall. See [`iclforge/ac3/oba/atmos.hpp`](https://github.com/iainchesworthlabs/iclforge/blob/main/libs/ac3/include/iclforge/ac3/oba/atmos.hpp).

There are two bit rates:

| Rate | What limits the quality |
|---|---|
| 256 kbit/s | The bits of the bed. An error in the bit allocation changes this rate most. |
| 448 kbit/s (default) | The recovery of the objects. An error in the JOC matrix changes the two rates. |

## Regression checks

The checks compare each SNR value with the mean of the last 10 runs of the same leg, object and branch:

| Level | Decrease | Result |
|---|---|---|
| Soft | 0.5 dB | A mark in the table |
| Hard | 5 dB | The CI run fails, after it records the numbers |

The hard limit of the other series is 10 dB. These rows have lower values, so their limit is lower. The limits are in [`tools/ci/append_object_quality_history.py`](https://github.com/iainchesworthlabs/iclforge/blob/main/tools/ci/append_object_quality_history.py).

<div id="object-trend-app">
  <p class="object-trend-status">Loading object-quality data…</p>
</div>

<style>
#object-trend-app { margin: 1.5em 0; }
.object-trend-status { color: var(--md-default-fg-color--light); font-style: italic; }
.object-trend-controls { display: flex; gap: 1.25em; align-items: center; margin-bottom: 0.75em; flex-wrap: wrap; }
.object-trend-controls label { font-size: 0.85em; color: var(--md-default-fg-color--light); display: inline-flex; align-items: center; gap: 0.35em; white-space: nowrap; }
.object-trend-controls select {
  font: inherit; padding: 0.2em 0.5em; border-radius: 0.2em;
  border: 1px solid var(--md-default-fg-color--lightest);
  background: var(--md-default-bg-color); color: var(--md-default-fg-color);
}
.object-trend-object-filter { display: flex; gap: 0.75em; flex-wrap: wrap; font-size: 0.85em; margin-bottom: 0.75em; }
.object-trend-object-filter label { color: var(--md-default-fg-color--light); display: inline-flex; align-items: center; gap: 0.3em; }
.object-trend-chart-wrap { overflow-x: auto; margin-bottom: 1em; }
.object-trend-chart { display: block; }
.object-trend-legend { display: flex; gap: 1.5em; font-size: 0.85em; margin: 0.5em 0 1em; flex-wrap: wrap; }
.object-trend-legend span { display: inline-flex; align-items: center; gap: 0.4em; }
.object-trend-legend i { width: 0.9em; height: 0.9em; border-radius: 50%; display: inline-block; }
.object-trend-table-wrap { overflow-x: auto; }
#object-trend-app table { width: 100%; border-collapse: collapse; font-size: 0.85em; }
#object-trend-app th, #object-trend-app td { padding: 0.35em 0.6em; text-align: left; border-bottom: 1px solid var(--md-default-fg-color--lightest); white-space: nowrap; }
/* Red, as performance-trend.md's breach colour is: --md-typeset-mark-color is the <mark> highlight's
   background, not a red, so a fallback after it never applied. A deep step on the light page and a
   pale one on the dark page, as performance-quality.md's .pq-watch is. */
.object-trend-regression { color: #c62828; font-weight: 600; }
[data-md-color-scheme="slate"] .object-trend-regression { color: #e57373; }
.object-trend-release-row { background: color-mix(in srgb, var(--md-accent-fg-color, #7c4dff) 8%, transparent); }
.object-trend-release { text-decoration: none; font-weight: 600; }
.object-trend-release:hover { text-decoration: underline; }
.object-trend-na { color: var(--md-default-fg-color--light); font-style: italic; }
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
  // the historical track reads as archived, not as a second live series.
  const HISTORICAL_COLOR = "#9e9e9e";
  // Mirrors tools/ci/append_object_quality_history.py's own constants - keep
  // these in sync if that script's thresholds change; this is a display-only
  // echo, not a second source of truth. Only the soft (non-failing) tier is
  // shown here - a hard regression fails its own CI run directly, so it does
  // not need a table annotation to be noticed too.
  const REGRESSION_WINDOW = 10;
  const REGRESSION_DROP_DB = 0.5;
  const TABLE_ROWS = 40;
  const LEGS = ["atmos-objects-256", "atmos-objects-448"];
  // "scene" is the mean of the five objects, not a sixth object - see
  // race_objects() in tools/ci/quality_race.py. It leads the list because it
  // is the default chart line: one number per commit for "did the object
  // layer move", with the five that make it up available beside it.
  const ALL_OBJECTS = ["scene", "broadcast", "comet", "engine", "pod-hi", "pod-lo"];
  // Fixed color per object, same reasoning as the sibling trend pages': a
  // line keeps its color across renders rather than shuffling with whichever
  // rows happen to be selected.
  const OBJECT_COLORS = {
    scene: "#7c4dff",
    broadcast: "#00acc1",
    comet: "#43a047",
    engine: "#fb8c00",
    "pod-hi": "#e53935",
    "pod-lo": "#3949ab",
  };
  const DEFAULT_TABLE_OBJECTS = ["scene", "comet"];

  const root = document.getElementById("object-trend-app");

  const state = {
    leg: "atmos-objects-448",
    // "branch": one line for main's focus object, plus an optional second
    // line for develop's frozen history (the default). "object": one line
    // per object for a single track, un-folded. Never both as line
    // dimensions at once - the same tradeoff the sibling trend pages make,
    // for the same readability reason.
    chartMode: "branch",
    chartObject: "scene",
    // Which track's per-object lines are drawn in "object" mode. main by
    // default, now that it is the only track still gaining commits.
    chartBranch: "main",
    tableObjects: Object.fromEntries(ALL_OBJECTS.map((o) => [o, DEFAULT_TABLE_OBJECTS.includes(o)])),
    // develop stopped moving on 2026-08-25's move to trunk-based
    // development (see "Where the data lives" below) - kept, but no longer
    // shown by default alongside main. Same reasoning as quality-trend.md's
    // identical flag.
    showHistorical: false,
  };

  function rawUrl(branch, file) {
    return `https://raw.githubusercontent.com/${REPO}/${branch}/${file}`;
  }

  function parseJsonl(text) {
    return text.split("\n").filter((l) => l.trim().length > 0).map((l) => JSON.parse(l));
  }

  async function fetchTrack(branch) {
    for (const file of [`object-quality-${branch}.recent.jsonl`, `object-quality-${branch}.jsonl`]) {
      try {
        const resp = await fetch(rawUrl(HISTORY_BRANCH, file));
        if (!resp.ok) continue;
        return parseJsonl(await resp.text());
      } catch (e) {
        // fall through to the authoritative full history
      }
    }
    return [];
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

  // "object" mode always looks at one track's full leg history - the point
  // is a per-object trend over many commits. "branch" mode scopes to main,
  // plus develop's frozen history (in full - nothing to collapse) if asked
  // for.
  function visibleRecords(allRecords) {
    const legRecords = allRecords.filter((r) => r.leg === state.leg);
    if (state.chartMode === "object") {
      return legRecords.filter((r) => r.branch === state.chartBranch);
    }
    return legRecords.filter((r) => r.branch === "main" || (state.showHistorical && r.branch === "develop"));
  }

  function chartSeries(records, object) {
    return records
      .filter((r) => r.variant === object)
      .slice()
      .sort((a, b) => a.commit_date.localeCompare(b.commit_date));
  }

  // Always against the full, unfiltered leg history - the display collapse
  // should not change what counts as a regression.
  function regressionBaseline(allLegRecords, object, branch, beforeCommitDate) {
    const trail = allLegRecords
      .filter((r) => r.variant === object && r.branch === branch && r.commit_date < beforeCommitDate)
      .sort((a, b) => a.commit_date.localeCompare(b.commit_date))
      .slice(-REGRESSION_WINDOW);
    if (trail.length === 0) return null;
    return trail.reduce((sum, r) => sum + r.snr_db, 0) / trail.length;
  }

  function buildChart(tracks, releasesBySha) {
    const width = 760, height = 220, pad = { top: 12, right: 12, bottom: 32, left: 42 };
    const allPoints = tracks.flatMap((t) => t.points);
    if (allPoints.length === 0) {
      return state.chartMode === "object"
        ? `<p class="object-trend-status">No history for ${state.leg} on ${state.chartBranch} in the current view.</p>`
        : `<p class="object-trend-status">No "${state.chartObject}" history for ${state.leg} in the current view.</p>`;
    }
    const dbValues = allPoints.map((p) => p.snr_db);
    const minDb = Math.min(...dbValues) - 2;
    const maxDb = Math.max(...dbValues) + 2;
    const times = allPoints.map((p) => Date.parse(p.commit_date));
    const minT = Math.min(...times);
    const maxT = Math.max(...times);

    const x = (t) => pad.left + (maxT === minT ? (width - pad.left - pad.right) / 2 : ((t - minT) / (maxT - minT)) * (width - pad.left - pad.right));
    const y = (db) => height - pad.bottom - ((db - minDb) / (maxDb - minDb)) * (height - pad.top - pad.bottom);

    const chartLabel = state.chartMode === "object"
      ? `Object SNR by commit date, ${state.leg} on ${state.chartBranch}, by object`
      : `Object SNR by commit date, ${state.leg} ${state.chartObject}`;
    let svg = `<svg class="object-trend-chart" viewBox="0 0 ${width} ${height}" width="${width}" height="${height}" role="img" aria-label="${chartLabel}">`;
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
        const path = pts.map((p, i) => `${i === 0 ? "M" : "L"}${x(Date.parse(p.commit_date)).toFixed(1)},${y(p.snr_db).toFixed(1)}`).join(" ");
        const dash = track.dashed ? ' stroke-dasharray="5,3"' : "";
        svg += `<path d="${path}" fill="none" stroke="${track.color}" stroke-width="2"${dash}/>`;
      }
      pts.forEach((p) => {
        const cx = x(Date.parse(p.commit_date)).toFixed(1);
        const cy = y(p.snr_db).toFixed(1);
        const release = releasesBySha[p.commit];
        const title = `${track.label} ${shortSha(p.commit)} - ${p.snr_db.toFixed(2)} dB on ${p.commit_date.slice(0, 10)}${release ? ` - release ${release.name}` : ""}`;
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
    const items = tracks.filter((t) => t.points.length > 0).map((t) => `<span><i style="background:${t.color}"></i>${t.label}</span>`);
    const anyRelease = tracks.some((t) => t.points.some((p) => releasesBySha[p.commit]));
    if (anyRelease) {
      items.push('<span><i style="background:none;border:1.5px dashed var(--md-default-fg-color--light);"></i>tagged release</span>');
    }
    return `<div class="object-trend-legend">${items.join("")}</div>`;
  }

  function buildTable(visible, allLegRecords, releasesBySha) {
    const rows = visible.filter((r) => state.tableObjects[r.variant]);
    const trs = rows
      .slice()
      .sort((a, b) => b.commit_date.localeCompare(a.commit_date))
      .slice(0, TABLE_ROWS)
      .map((r) => {
        const baseline = regressionBaseline(allLegRecords, r.variant, r.branch, r.commit_date);
        const regressed = baseline !== null && baseline - r.snr_db >= REGRESSION_DROP_DB;
        const flag = regressed
          ? `<span class="object-trend-regression" title="${(baseline - r.snr_db).toFixed(2)} dB below the trailing ${REGRESSION_WINDOW}-run mean (${baseline.toFixed(2)} dB)">▼ regression</span>`
          : "";
        const release = releasesBySha[r.commit];
        const releaseBadge = release
          ? `<a class="object-trend-release" href="${release.url}" title="${release.prerelease ? "Prerelease" : "Release"} tagged at this commit">🏷 ${release.name}</a>`
          : "";
        const leak = r.leak_db == null
          ? '<span class="object-trend-na" title="This object occupies every band, so there is nowhere outside it for anything to leak into and no measurement to report">n/a</span>'
          : `${r.leak_db.toFixed(1)} dB`;
        return `<tr${release ? ' class="object-trend-release-row"' : ""}>
          <td>${r.commit_date.slice(0, 10)}</td>
          <td>${r.branch}</td>
          <td><a href="${commitUrl(r.commit)}">${shortSha(r.commit)}</a></td>
          <td>${r.variant}</td>
          <td>${r.snr_db.toFixed(2)} dB</td>
          <td>${r.lsd_db == null ? "-" : r.lsd_db.toFixed(2) + " dB"}</td>
          <td>${leak}</td>
          <td>${r.mos_lqo == null ? "-" : r.mos_lqo.toFixed(2)}</td>
          <td>${releaseBadge}</td>
          <td>${flag}</td>
        </tr>`;
      })
      .join("");
    if (trs === "") {
      return '<p class="object-trend-status">No rows in the current view - try a different leg/branch/object combination.</p>';
    }
    return `<div class="object-trend-table-wrap"><table>
      <thead><tr><th>Date</th><th>Branch</th><th>Commit</th><th>Object</th><th>SNR</th><th>LSD</th><th>Leakage</th><th>MOS</th><th>Release</th><th></th></tr></thead>
      <tbody>${trs}</tbody>
    </table></div>`;
  }

  function buildControls() {
    const objectMode = state.chartMode === "object";
    return `
      <div class="object-trend-controls">
        <label for="object-trend-leg">Leg
          <select id="object-trend-leg">
            ${LEGS.map((l) => `<option value="${l}" ${state.leg === l ? "selected" : ""}>${l}</option>`).join("")}
          </select>
        </label>
        <label for="object-trend-chart-mode">Chart
          <select id="object-trend-chart-mode">
            <option value="branch" ${!objectMode ? "selected" : ""}>By branch</option>
            <option value="object" ${objectMode ? "selected" : ""}>By object</option>
          </select>
        </label>
        ${objectMode ? `
          <label for="object-trend-chart-branch">Track
            <select id="object-trend-chart-branch">
              <option value="main" ${state.chartBranch === "main" ? "selected" : ""}>main</option>
              <option value="develop" ${state.chartBranch === "develop" ? "selected" : ""}>develop (historical, pre-2026-08-25)</option>
            </select>
          </label>
        ` : `
          <label for="object-trend-chart-object">Chart line
            <select id="object-trend-chart-object">
              ${ALL_OBJECTS.map((o) => `<option value="${o}" ${state.chartObject === o ? "selected" : ""}>${o}</option>`).join("")}
            </select>
          </label>
          <label><input type="checkbox" id="object-trend-show-historical" ${state.showHistorical ? "checked" : ""}/> Show historical (develop, pre-2026-08-25)</label>
        `}
      </div>
      <div class="object-trend-object-filter">
        <span>Table rows:</span>
        ${ALL_OBJECTS.map((o) => `<label><input type="checkbox" class="object-trend-object-checkbox" data-object="${o}" ${state.tableObjects[o] ? "checked" : ""}/> ${o}</label>`).join("")}
      </div>
    `;
  }

  function attachControlListeners(allRecords, releasesBySha) {
    document.getElementById("object-trend-leg").addEventListener("change", (e) => {
      state.leg = e.target.value;
      render(allRecords, releasesBySha);
    });
    document.getElementById("object-trend-chart-mode").addEventListener("change", (e) => {
      state.chartMode = e.target.value;
      render(allRecords, releasesBySha);
    });
    const chartBranchSelect = document.getElementById("object-trend-chart-branch");
    if (chartBranchSelect) {
      chartBranchSelect.addEventListener("change", (e) => {
        state.chartBranch = e.target.value;
        render(allRecords, releasesBySha);
      });
    }
    const chartObjectSelect = document.getElementById("object-trend-chart-object");
    if (chartObjectSelect) {
      chartObjectSelect.addEventListener("change", (e) => {
        state.chartObject = e.target.value;
        render(allRecords, releasesBySha);
      });
    }
    const historicalToggle = document.getElementById("object-trend-show-historical");
    if (historicalToggle) {
      historicalToggle.addEventListener("change", (e) => {
        state.showHistorical = e.target.checked;
        render(allRecords, releasesBySha);
      });
    }
    document.querySelectorAll(".object-trend-object-checkbox").forEach((cb) => {
      cb.addEventListener("change", (e) => {
        state.tableObjects[e.target.dataset.object] = e.target.checked;
        render(allRecords, releasesBySha);
      });
    });
  }

  // Mirrors tool-comparison-trend.md's identical buildTracks: one track for
  // main's focus object, plus develop's frozen history if asked for; object
  // mode un-folds the single chartBranch into one track per object instead.
  function buildTracks(visible) {
    if (state.chartMode === "object") {
      return ALL_OBJECTS.map((o) => ({
        key: o,
        label: o,
        color: OBJECT_COLORS[o],
        points: chartSeries(visible, o),
      }));
    }
    const tracks = [{
      key: "main",
      label: "main",
      color: MAIN_COLOR,
      points: chartSeries(visible.filter((r) => r.branch === "main"), state.chartObject),
    }];
    if (state.showHistorical) {
      tracks.push({
        key: "develop",
        label: "develop (historical, pre-2026-08-25)",
        color: HISTORICAL_COLOR,
        dashed: true,
        points: chartSeries(visible.filter((r) => r.branch === "develop"), state.chartObject),
      });
    }
    return tracks;
  }

  function render(allRecords, releasesBySha) {
    const allLegRecords = allRecords.filter((r) => r.leg === state.leg);
    const visible = visibleRecords(allRecords);
    const tracks = buildTracks(visible);
    // These scores come from the nightly scoring run: three days is longer than usual.
    root.innerHTML = `
      ${asOfLine(allRecords, 3)}
      ${buildControls()}
      <div class="object-trend-chart-wrap">${buildChart(tracks, releasesBySha)}</div>
      ${buildLegend(tracks, releasesBySha)}
      ${buildTable(visible, allLegRecords, releasesBySha)}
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
      root.innerHTML = '<p class="object-trend-status">No object-quality history yet - the first run on main after this page landed writes it.</p>';
      return;
    }
    render(allRecords, releasesBySha);
  });
})();
</script>

## Reading it

Each row is the result of one object in one leg, for one commit. The **Chart** control has two modes:

| Mode | Lines |
|---|---|
| **By branch** (default) | One object, which you select with **Chart line**. The default is `scene`. |
| **By object** | One line for each object. Use it to see if one object becomes worse than the others. |

A 🏷 badge shows a commit that has a release tag. The **Show historical** control has no effect on this page, because the series started on 2026-08-26, after the `develop` branch stopped.

**`scene`** is the mean of the five objects. If only one object becomes worse, the mean changes only a little. Thus also look at the rows of the objects.

There are four measures. The regression checks use only the SNR.

| Measure | Better | Meaning |
|---|---|---|
| **SNR** | Higher | The recovered object against its source |
| **LSD** | Lower | The difference of the spectrum, only in the frequency bands that the object uses |
| **Leakage** | Lower | The energy outside the bands of the object, against the reference energy inside them. It shows the sound of other objects in this one. |
| **MOS** | Higher | The MOS-LQO of [ViSQOL](https://github.com/google/visqol), a prediction of the listening quality |

- **Delay.** The SNR uses a fixed delay of 832 samples: 256 from the bed, and 576 from the QMF filter bank. `iclforge::joc::reconstruction_delay(domain)` calculates it. The script does not search for the delay, because a search would hide a timing error.
- **LSD bands.** Most objects use only a few of the 24 bands. In the other bands there is only the numerical noise of the reference. See `object_spectral_scores` in `tools/ci/quality_race.py`.
- **Leakage of `comet`.** It is **n/a**, because this object uses all the bands.
- **MOS.** A `-` means that the run did not have `visqol-python`. [Tool comparison trend](tool-comparison-trend.md#reading-it) tells you about ViSQOL.

## Where the data lives

The data is in `object-quality-main.jsonl` on the `quality-history` branch, the same as [Quality trend](quality-trend.md#where-the-data-lives). The job `persist-object-quality-trend` in `_ci-core.yml` writes it after the `objects` step of FFmpeg Validate. That job runs each night on `main`, and not after a merge.

To make a row on your computer, build `forge` and then run:

```bash
ICLFORGE_CLI=build/config-linux-llvm/bin/forge python3 tools/ci/quality_race.py objects
```
