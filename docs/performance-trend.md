# Performance trend

This page shows the speed and the memory use of ICL Forge with time. Five tools measure them:

| Tool | What it does | When |
|---|---|---|
| `iclforge-perf` (`tests/performance/test_performance.cpp`) | It fails if a workload needs more than twice its real time (`kSlackFactor`). The factor of two is for slow runners. | In the checks of a pull request (`Performance` tests), in the merge queue and after a merge |
| The `compare` job (`_compare.yml`) | It compares a change to `src/` with the commit before it. A large loss of speed stops the merge, through the `performance-gate` job. | In the merge queue |
| `iclforge-bench` (`tests/performance/bench_encoder.cpp`) | It measures the time for each frame, over 200 frames. It finds a slow change that `iclforge-perf` does not see. | On `main` |
| `iclforge-kernelbench` (`tests/performance/kernel_bench.cpp`) | It measures each important function alone, in ns for each call. It shows which part of a frame became slower. | On `main` |
| `iclforge-membench` (`tests/performance/bench_memory.cpp`) | It counts the memory requests for each frame, the bytes that stay in use, and the maximum memory of the process | On `main` |

If a slower result is intentional, add the `perf-regression-approved` label to the pull request. The ASan and UBSan build does not run the speed tests, because its added code is slow.

The memory counts are almost the same for each run. Thus a mark in the memory tables shows a real change.

## What is measured, and on what

The names of the workloads start with the codec:

| Name | Codec |
|---|---|
| `plain_*`, `ac3_*` | AC-3. `plain_51` is the encoder at 5.1 and 448 kbit/s. |
| `eac3_*`, `ecpl_*` | E-AC-3. `ecpl` uses enhanced coupling. |
| `atmos_*` | Atmos objects in E-AC-3 |
| `ac4_*` | AC-4 |
| `truehd_*` | TrueHD |

| Codec | Encoders | Decoders |
|---|---|---|
| AC-3 | `plain_51`, `plain_51_fast_mdct` | `ac3_51_decode` |
| E-AC-3 | `eac3_51_auto`, `eac3_stereo_auto` | `eac3_51_decode` |
| Atmos | `atmos_4obj`, `atmos_4obj_fast_mdct`, `atmos_4obj_qmf_fast_mdct` | `atmos_4obj_decode` |
| AC-4 | `ac4_stereo_encode` (192 kbit/s), `ac4_51_encode` (448 kbit/s), `ac4_51_low_rate_encode` (128 kbit/s), `ac4_514_encode` (256 kbit/s), `ac4_16obj_encode` (16 objects, 512 kbit/s) | The same names with `_decode` |
| TrueHD | `truehd_stereo_encode`, `truehd_51_encode`, `truehd_71_encode`, `truehd_51_96k_encode`, `truehd_stereo_192k_encode` | The same names with `_decode` |

`plain_51` and `atmos_4obj` use the slow reference form of the MDCT, which an encode uses only if you select it. The other rows show the speed that you get.

The low rates of AC-4 are workloads of their own, because the encoder then uses advanced coupling, which is most of its work.

The memory series use names such as `ac3_51_encode` and `ecpl_51_encode`. Each decoder reads a stream that the encoder made in the same run.

**Frame length.** The real time is different for each codec:

| Codec | Samples in a frame | Time at 48 kHz |
|---|---:|---:|
| AC-3, E-AC-3 | 1,536 | 32 ms |
| AC-4 (`frame_rate_index` 13) | 2,048 | 42.67 ms |
| TrueHD | 40 | 0.83 ms |

**TrueHD.** The file has only 16 bits, so the low byte of the 24-bit source is a fixed random sequence. The 7.1 rows repeat two channels, and the rows at 96 and 192 kHz use the same samples at a higher rate. The encoder does most of its work one time for 128 units, so the maximum time is much higher than the mean.

For a comparison with other encoders, see [TrueHD against FFmpeg and DEE](truehd-comparison.md). `iclforge-bench --truehd-fixtures` measures the streams in `testdata/truehd`, but CI does not use it.

**Source.** All the workloads use `testdata/audio/reference_51.wav`. A single tone is not a correct test, because it does not use coupling, rematrixing or short blocks. The file has 78 frames, so the tools read it more than one time.

**Computers.** CI measures only `linux-gcc`. The whole-frame series also has `linux-gcc-arm64`. Do not compare these numbers with the numbers of your computer.

GitHub changes the CPU of the `linux-gcc` runner from run to run. The same code can be two times as fast on a different CPU:

| CPU model | `plain_51` |
|---|---:|
| EPYC 9V45 | 2.07 ms/frame |
| EPYC 9V74 | 3.74 ms/frame |
| EPYC 7763 | 4.38 ms/frame |

Thus the charts and the checks compare a result only with results from the same CPU model. The whole-frame records have the model since 2026-09-01, and the kernel records since 2026-10-13. The arm64 runner is a Neoverse-N2.

A small improvement can be too small for these series, because the results change from run to run. To see it, measure only that function.

## Profile by source line, not by symbol

A profile by function can show the wrong cause. The compiler puts small functions into their callers, so the time of a small function appears in the caller.

For example, `joc::reconstruct_mdct_band` used 62% of the time of an Atmos decode. But most of that time was in `FrameParameters::object_offset()`, which read a list for each coefficient. The correction made a decode with 12 objects 1.82 times as fast with the MDCT method, and 2.90 times as fast with the QMF method.

1. Build with `RelWithDebInfo` and `-O3 -g`. With GCC, also add `-Wno-error=null-dereference`.
2. Run `perf report --sort=srcline`.
3. Find the lines that use the time, and then plan the change.

## A bench that cannot see a bug class cannot gate it

Select the size of a workload carefully. The error in the section above increased with the square of the number of objects. With four objects, `iclforge-kernelbench` showed only 26%. With 12 objects, the real decode was 1.8 to 2.9 times as slow.

`joc_reconstruct_mdct_12obj` and `joc_reconstruct_qmf_12obj` now test 12 objects. TS 103 420 permits 15 objects and the LFE.

### How CI checks the series

Scripts in `tools/ci/` add the numbers of each `main` run to the `quality-history` branch. They compare each number with the mean of the last 10 records of the same series:

| Script | 20% worse | 100% worse |
|---|---|---|
| `append_performance_history.py` (time for each frame) | Warning | The `persist-performance-trend` job fails |
| `append_kernel_history.py` (time for each call) | Warning | Warning. The kernel times change too much to stop a build. |
| `append_memory_history.py` (allocations or bytes for each frame) | Warning | The job fails |

- The job records the numbers before it fails.
- The time scripts use only the records of the same CPU model. If there are none, they use the records of all the computers, and the message says so.
- `append_memory_history.py` also checks the bytes that stay in use. The count starts after the first 64 frames (256 units for TrueHD), because the buffers of a codec get their full size in that time. It gives a warning at 4 KiB, and fails at 1 MiB.
- A new workload or kernel starts a new series, and has no check in its first run. Do not use an old name for a different measurement.

The series of the old `develop` branch stopped on 2026-08-24. You can open them below each chart.

## Whole-frame trend

Each series has a chart and a table. The chart shows the time for each frame against the date of the commit:

| Mark | Meaning |
|---|---|
| A line with one colour | One CPU model. A step from one line to a different line is only a change of computer. |
| A dashed ring | A commit that has a release tag |
| A dashed horizontal line | The real-time limit. It appears only if the slowest point is near it. If not, the legend shows the number. |

Lower is better. Point at a mark to see the commit, the date, the time and the CPU model. The table shows the last 20 rows. The old `develop` branch is in **Show historical data (develop, pre-2026-08-25 GitFlow era)**.

<div id="performance-trend-app">
  <p class="performance-trend-status">Loading trend data…</p>
</div>

<style>
#performance-trend-app { margin: 1.5em 0; }
.performance-trend-status { color: var(--md-default-fg-color--light); font-style: italic; }
.performance-trend-chart-wrap { overflow-x: auto; margin-bottom: 0.5em; }
.performance-trend-chart { display: block; }
.performance-trend-legend { display: flex; gap: 1.5em; font-size: 0.8em; margin: 0.25em 0 1em; color: var(--md-default-fg-color--light); flex-wrap: wrap; }
.performance-trend-legend span { display: inline-flex; align-items: center; gap: 0.4em; }
.performance-trend-legend i { width: 0.9em; height: 0.9em; border-radius: 50%; display: inline-block; background: #7c4dff; }
/* One colour a CPU model, the same on every chart. Seven slots in a fixed order chosen so that
   neighbours stay apart for colour-blind readers, with their own steps for the dark scheme;
   red is left out, being this page's colour for a budget and a breach of one. Six colours on
   one chart are more than colour alone can keep apart for every reader, so the legend, a
   point's tooltip and the table's CPU column each name the model in words. A model past the
   seventh, and a record that names no model, is grey. */
#performance-trend-app {
  --perf-cpu-1: #2a78d6; --perf-cpu-2: #eb6834; --perf-cpu-3: #1baf7a; --perf-cpu-4: #eda100;
  --perf-cpu-5: #e87ba4; --perf-cpu-6: #4a3aa7; --perf-cpu-7: #008300; --perf-cpu-none: #9e9e9e;
}
[data-md-color-scheme="slate"] #performance-trend-app {
  --perf-cpu-1: #3987e5; --perf-cpu-2: #d95926; --perf-cpu-3: #199e70; --perf-cpu-4: #c98500;
  --perf-cpu-5: #d55181; --perf-cpu-6: #9085e9; --perf-cpu-7: #008300;
}
.performance-trend-cpu { display: inline-flex; align-items: center; gap: 0.4em; }
.performance-trend-cpu i { width: 0.7em; height: 0.7em; border-radius: 50%; display: inline-block; }
.performance-trend-table-wrap { overflow-x: auto; }
#performance-trend-app table { width: 100%; border-collapse: collapse; font-size: 0.85em; }
#performance-trend-app th, #performance-trend-app td { padding: 0.35em 0.6em; text-align: left; border-bottom: 1px solid var(--md-default-fg-color--lightest); white-space: nowrap; }
/* Red is this page's colour for a budget and for a breach of one, orange for a soft drift
   (.kernel-trend-soft below). Material's own variables cannot supply either: --md-typeset-mark-color
   is the <mark> highlight's background (pale yellow, translucent blue on the dark scheme) and
   --md-warning-fg-color is near-black on both schemes, so a fallback written after them never
   applied. Each colour is a pair, as performance-quality.md's .pq-watch is: a deep step on the
   light page and a pale one on the dark page. */
.performance-trend-over-budget { color: #c62828; font-weight: 600; }
.performance-trend-budget-line { stroke: #c62828; }
.performance-trend-legend i.performance-trend-budget-swatch { background: none; border: 1.5px dashed #c62828; border-radius: 0; }
[data-md-color-scheme="slate"] .performance-trend-over-budget { color: #e57373; }
[data-md-color-scheme="slate"] .performance-trend-budget-line { stroke: #e57373; }
[data-md-color-scheme="slate"] .performance-trend-legend i.performance-trend-budget-swatch { border-color: #e57373; }
.performance-trend-release-row { background: color-mix(in srgb, var(--md-accent-fg-color, #7c4dff) 8%, transparent); }
.performance-trend-release { text-decoration: none; font-weight: 600; }
.performance-trend-release:hover { text-decoration: underline; }
.performance-trend-historical { margin-top: 1.5em; border-top: 1px solid var(--md-default-fg-color--lightest); padding-top: 0.75em; }
.performance-trend-historical summary { cursor: pointer; font-weight: 600; color: var(--md-default-fg-color--light); }
.performance-trend-historical summary:hover { color: var(--md-default-fg-color); }
</style>

<script>
  // Shared by all three sections below (whole-frame, per-kernel, memory) so
  // the fetch/parse plumbing and the main-vs-historical split live in one
  // place instead of three near-identical copies - the three IIFEs used to
  // redefine rawUrl/parseJsonl/shortSha/groupBy identically. Deliberately
  // scoped to this one page, not a separate docs/javascripts asset: every
  // trend page here is self-contained by design (see the top of this repo's
  // docs/CONTRIBUTING notes on the CI-trend pages), and these three sections
  // are the only ones on the same page repeating each other - the sibling
  // pages' own near-duplication is across separate documents, not something
  // a page-local script can reach anyway.
  const PERF_TREND_REPO = "iainchesworthlabs/iclforge";
  const PERF_TREND_HISTORY_BRANCH = "quality-history";
  // main's track has a colour for each CPU model (--perf-cpu-N in the style block above).
  // Muted and dashed (see each section's buildChart) rather than a second
  // saturated colour - the historical track reads as archived, not as a
  // second live series. Matches the sibling trend pages' identical choice.
  const PERF_TREND_HISTORICAL_COLOR = "#9e9e9e";

  function perfTrendRawUrl(branch, file) {
    return `https://raw.githubusercontent.com/${PERF_TREND_REPO}/${branch}/${file}`;
  }

  function perfTrendParseJsonl(text) {
    return text.split("\n").filter((l) => l.trim().length > 0).map((l) => JSON.parse(l));
  }

  // Milliseconds a frame: three decimals from 1 ms up, three significant digits below it. A TrueHD
  // access unit is 0.83 ms and a decode of one takes microseconds, which three decimals show as 0.002.
  function perfTrendMs(ms) {
    return ms >= 1 ? ms.toFixed(3) : ms.toPrecision(3);
  }

  function perfTrendShortSha(sha) {
    return (sha || "").slice(0, 7);
  }

  function perfTrendGroupBy(records, keyFn) {
    const groups = new Map();
    for (const rec of records) {
      const key = keyFn(rec);
      if (!groups.has(key)) groups.set(key, []);
      groups.get(key).push(rec);
    }
    return groups;
  }

  function perfTrendEsc(text) {
    return String(text).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
  }

  // The CPU model a record was measured on, or "" for a record that names none: one written
  // before the model was recorded, or one whose runner gave the capture script no name
  // ("unknown"). The hosted x86 runner is one of several models from run to run and twice as
  // fast on one as on another, so this is what a figure is comparable by. Mirrors
  // UNNAMED_CPU_MODELS in tools/ci/append_performance_history.py.
  function perfTrendCpu(rec) {
    return rec.cpu_model && rec.cpu_model !== "unknown" ? rec.cpu_model : "";
  }

  // A model as a legend and a table show it: the vendor's string without its trademark marks,
  // core count and clock speed ("AMD EPYC 7763 64-Core Processor" is "AMD EPYC 7763"). Display
  // only - records are matched on the whole string.
  function perfTrendCpuLabel(model) {
    if (!model) return "CPU not recorded";
    return model.replace(/\((R|TM)\)/gi, "").replace(/\s+CPU\s+@.*$/i, "")
      .replace(/\s+\d+-Core Processor$/i, "").replace(/\s+/g, " ").trim();
  }

  // The rows a row's trailing mean is taken over, as the append scripts choose them
  // (like_for_like_baseline in tools/ci/append_performance_history.py, whose
  // MIN_SAME_CPU_RECORDS this mirrors; tools/ci/test_append_kernel_history.py runs this
  // function against the script's): the last `window` earlier rows from the row's own CPU
  // model, or, when the row names no model or has too few earlier rows from it, the last
  // `window` earlier rows of any.
  const PERF_TREND_MIN_SAME_CPU_RECORDS = 1;
  function perfTrendBaselineRows(rows, i, window) {
    const before = rows.slice(0, i);
    const cpu = perfTrendCpu(rows[i]);
    const same = cpu ? before.filter((p) => perfTrendCpu(p) === cpu) : [];
    return same.length >= PERF_TREND_MIN_SAME_CPU_RECORDS
      ? { rows: same.slice(-window), sameCpu: true }
      : { rows: before.slice(-window), sameCpu: false };
  }

  // When the newest figures below are from: the newest commit recorded on main, the day it was
  // made and how long ago that is. CI writes this history after merges or nightly, and when it
  // has written nothing for a while (main red, a failed nightly) the chart and the table still
  // end at the last record: this line is what says how old that is, and past `staleAfterDays`
  // it says nothing newer has been recorded. The date is the commit's own, which is all a record
  // carries; its figures were measured within hours of it. Empty with no record on main.
  function perfTrendAsOfLine(records, staleAfterDays) {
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
      `<a href="https://github.com/${PERF_TREND_REPO}/commit/${last.commit}"><code>main@${String(last.commit).slice(0, 8)}</code></a>, ` +
      `committed ${new Date(Date.parse(last.commit_date)).toISOString().slice(0, 10)} (${ago}).` +
      `${stale ? " Nothing newer has been recorded since." : ""}</p>`;
  }

  // Renders `sectionRenderer`'s output for main's records directly - no
  // heading, since main is the only ongoing track and this page no longer
  // presents it as one of two choices - then, only if this fetch actually
  // has develop rows, renders develop's output again inside a collapsed
  // <details>, explicitly labelled as frozen pre-2026-08-25 GitFlow-era
  // history rather than an ongoing parallel branch. `sectionRenderer`
  // receives (records, isHistorical); the whole-frame section uses
  // isHistorical to pick a chart colour, the kernel and memory sections
  // (table-only, no chart) ignore it.
  function perfTrendRenderMainAndHistorical(root, allRecords, sectionRenderer, noDataMessage) {
    const mainRecords = allRecords.filter((r) => r.branch === "main");
    const historicalRecords = allRecords.filter((r) => r.branch === "develop");
    if (mainRecords.length === 0 && historicalRecords.length === 0) {
      root.innerHTML = noDataMessage;
      return;
    }
    // Speed, kernels and memory are written by one job, after merges and nightly: two days
    // without a record is longer than they are normally left.
    const mainHtml = mainRecords.length
      ? perfTrendAsOfLine(mainRecords, 2) + sectionRenderer(mainRecords, false)
      : "<p><em>No data yet on main.</em></p>";
    const historicalHtml = historicalRecords.length
      ? `<details class="performance-trend-historical"><summary>Show historical data (develop, pre-2026-08-25 GitFlow era)</summary>${sectionRenderer(historicalRecords, true)}</details>`
      : "";
    root.innerHTML = mainHtml + historicalHtml;
  }
</script>

<script>
(function () {
  const REPO = PERF_TREND_REPO;
  // How many of each (leg, config) series' most recent rows to show in the
  // table - a trend readout, not a full audit log. Mirrors quality-trend.md's
  // own TABLE_ROWS in spirit, just scoped per-series instead of globally,
  // since performance-trend.md has two whole-frame legs rather than
  // quality-trend's five. The chart is not capped to this table limit; it
  // plots every row in the fetched recent window.
  const ROWS_PER_SERIES = 20;

  const root = document.getElementById("performance-trend-app");

  async function fetchBranch(branch) {
    for (const file of [`performance-${branch}.recent.jsonl`, `performance-${branch}.jsonl`]) {
      try {
        const resp = await fetch(perfTrendRawUrl(PERF_TREND_HISTORY_BRANCH, file));
        if (!resp.ok) continue;
        return perfTrendParseJsonl(await resp.text());
      } catch (e) {
        // fall through to the authoritative full history
      }
    }
    return [];
  }

  // Same best-effort tag->commit join quality-trend.md already relies on:
  // release.yml tags an existing main commit after the fact, so the tag
  // never appears in the performance-history record for that commit itself -
  // this is a client-side join against the GitHub API, not a second data
  // source. A rate-limited or offline response just means no release
  // markers, not a broken page.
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

  // How many CPU models have a colour of their own (--perf-cpu-1 to -7 in the style block above).
  const CPU_COLOR_SLOTS = 7;

  // model -> its colour, for every chart on the page: the models of the fetched records in
  // name order take the slots in order, so a model is one colour wherever it is drawn. The
  // colours move only when a model enters or leaves the fetched window. Sorted by code unit,
  // which is the same in every reader's locale.
  function cpuColors(records) {
    const models = [...new Set(records.map(perfTrendCpu).filter(Boolean))].sort();
    return (model) => {
      const slot = models.indexOf(model);
      return slot >= 0 && slot < CPU_COLOR_SLOTS ? `var(--perf-cpu-${slot + 1})` : "var(--perf-cpu-none)";
    };
  }

  // Whether the budget line belongs on a series' chart: where it is within twice the slowest
  // point. 24 of the 28 series run at a tenth of their budget or less (2026-10-13), and a
  // scale that reached up to it left their whole history in the bottom tenth of the chart,
  // one flat band in which the machines could not be told apart.
  function budgetIsOnChart(sortedRows, budget) {
    return budget !== null && budget <= 2 * Math.max(...sortedRows.map((r) => r.ms_per_frame));
  }

  // sortedRows: full series history, oldest to newest. Budget is read off
  // the most recent row, same as the table below - a config's budget
  // doesn't change often, but this always reflects the current one, not a
  // stale first-run value. colorOf gives a row's CPU model its colour; dashed
  // is the historical track's styling, where colorOf gives every row the one
  // muted colour - see perfTrendRenderMainAndHistorical above.
  function buildChart(sortedRows, releasesBySha, opts) {
    const { colorOf, dashed = false } = opts;
    const width = 720, height = 160, pad = { top: 10, right: 12, bottom: 22, left: 46 };
    const lastBudget = sortedRows.length ? sortedRows[sortedRows.length - 1].real_time_budget_ms_per_frame : null;
    const budget = budgetIsOnChart(sortedRows, lastBudget) ? lastBudget : null;
    const values = sortedRows.map((r) => r.ms_per_frame).concat(budget !== null ? [budget] : []);
    const minMs = Math.min(...values) * 0.95;
    const maxMs = Math.max(...values) * 1.05;
    const times = sortedRows.map((r) => Date.parse(r.commit_date));
    const minT = Math.min(...times);
    const maxT = Math.max(...times);

    const x = (t) => pad.left + (maxT === minT ? (width - pad.left - pad.right) / 2 : ((t - minT) / (maxT - minT)) * (width - pad.left - pad.right));
    const y = (ms) => height - pad.bottom - ((ms - minMs) / (maxMs - minMs)) * (height - pad.top - pad.bottom);

    let svg = `<svg class="performance-trend-chart" viewBox="0 0 ${width} ${height}" width="${width}" height="${height}" role="img" aria-label="ms per frame by commit date">`;
    for (let i = 0; i <= 3; i++) {
      const ms = minMs + ((maxMs - minMs) * i) / 3;
      const gy = y(ms);
      svg += `<line x1="${pad.left}" y1="${gy}" x2="${width - pad.right}" y2="${gy}" stroke="var(--md-default-fg-color--lightest)" stroke-width="1"/>`;
      svg += `<text x="${pad.left - 6}" y="${gy + 3}" text-anchor="end" font-size="10" fill="var(--md-default-fg-color--light)">${ms.toFixed(2)}</text>`;
    }
    if (budget !== null) {
      const by = y(budget);
      svg += `<line x1="${pad.left}" y1="${by}" x2="${width - pad.right}" y2="${by}" class="performance-trend-budget-line" stroke-width="1" stroke-dasharray="4,3"><title>Budget: ${budget.toFixed(3)} ms/frame</title></line>`;
    }
    svg += `<text x="${pad.left}" y="${height - 6}" text-anchor="start" font-size="10" fill="var(--md-default-fg-color--light)">${new Date(minT).toISOString().slice(0, 10)}</text>`;
    svg += `<text x="${width - pad.right}" y="${height - 6}" text-anchor="end" font-size="10" fill="var(--md-default-fg-color--light)">${new Date(maxT).toISOString().slice(0, 10)}</text>`;

    // One line a CPU model. The points of one machine are comparable with each other and with
    // no other machine's, so a line never joins two models: joined in date order they drew a
    // sawtooth between machines that a change in the code could not be told from.
    const dash = dashed ? ' stroke-dasharray="5,3"' : "";
    for (const [model, track] of perfTrendGroupBy(sortedRows, perfTrendCpu)) {
      if (track.length < 2) continue;
      const path = track.map((r, i) => `${i === 0 ? "M" : "L"}${x(Date.parse(r.commit_date)).toFixed(1)},${y(r.ms_per_frame).toFixed(1)}`).join(" ");
      svg += `<path d="${path}" fill="none" stroke="${colorOf(model)}" stroke-width="2"${dash}/>`;
    }
    sortedRows.forEach((r) => {
      const cx = x(Date.parse(r.commit_date)).toFixed(1);
      const cy = y(r.ms_per_frame).toFixed(1);
      const color = colorOf(perfTrendCpu(r));
      const release = releasesBySha[r.commit];
      const title = `${perfTrendShortSha(r.commit)} - ${perfTrendMs(r.ms_per_frame)} ms/frame on ${r.commit_date.slice(0, 10)}, ${perfTrendEsc(perfTrendCpuLabel(perfTrendCpu(r)))}${release ? ` - release ${release.name}` : ""}`;
      svg += `<circle cx="${cx}" cy="${cy}" r="3" fill="${color}"><title>${title}</title></circle>`;
      if (release) {
        svg += `<circle cx="${cx}" cy="${cy}" r="6.5" fill="none" stroke="${color}" stroke-width="1.5" stroke-dasharray="2,1.5"><title>${title}</title></circle>`;
      }
    });
    svg += "</svg>";
    return svg;
  }

  // The historical track is one muted colour and says only what it plots. main's names each
  // CPU model the chart has, in the colour order, with the records that name none last.
  function buildLegend(sortedRows, releasesBySha, opts) {
    const { colorOf, isHistorical } = opts;
    const anyRelease = sortedRows.some((r) => releasesBySha[r.commit]);
    const models = [...new Set(sortedRows.map(perfTrendCpu))].sort((a, b) => (a === "") - (b === "") || (a < b ? -1 : 1));
    const items = isHistorical
      ? [`<span><i style="background:${colorOf("")}"></i>ms/frame</span>`]
      : models.map((m) => `<span title="${perfTrendEsc(m)}"><i style="background:${colorOf(m)}"></i>${perfTrendEsc(perfTrendCpuLabel(m))}</span>`);
    const budget = sortedRows.length ? sortedRows[sortedRows.length - 1].real_time_budget_ms_per_frame : null;
    // A swatch for the line where the line is drawn; where it is not, the figure in words.
    if (budget !== null) {
      items.push(budgetIsOnChart(sortedRows, budget)
        ? '<span><i class="performance-trend-budget-swatch"></i>budget</span>'
        : `<span>Budget ${budget.toFixed(3)} ms/frame, above this scale</span>`);
    }
    if (anyRelease) {
      items.push('<span><i style="background:none;border:1.5px dashed var(--md-default-fg-color--light);"></i>tagged release</span>');
    }
    return `<div class="performance-trend-legend">${items.join("")}</div>`;
  }

  // The machine of a table row: its chart colour and its name. Empty for a record that names none.
  function cpuCell(model, colorOf) {
    if (!model) return "";
    return `<span class="performance-trend-cpu" title="${perfTrendEsc(model)}"><i style="background:${colorOf(model)}"></i>${perfTrendEsc(perfTrendCpuLabel(model))}</span>`;
  }

  function renderSeries(leg, config, rows, releasesBySha, isHistorical, mainColorOf) {
    const sorted = rows.slice().sort((a, b) => a.commit_date.localeCompare(b.commit_date));
    const recent = sorted.slice(-ROWS_PER_SERIES).reverse();
    const budget = sorted.length ? sorted[sorted.length - 1].real_time_budget_ms_per_frame : null;
    const colorOf = isHistorical ? () => PERF_TREND_HISTORICAL_COLOR : mainColorOf;
    const trs = recent.map((r) => {
      const overBudget = budget !== null && r.ms_per_frame > budget;
      const release = releasesBySha[r.commit];
      const classes = [overBudget ? "performance-trend-over-budget" : "", release ? "performance-trend-release-row" : ""].filter(Boolean).join(" ");
      const releaseBadge = release
        ? `<a class="performance-trend-release" href="${release.url}" title="${release.prerelease ? "Prerelease" : "Release"} tagged at this commit">🏷 ${release.name}</a>`
        : "";
      return `<tr${classes ? ` class="${classes}"` : ""}>
        <td>${r.commit_date ? r.commit_date.slice(0, 10) : ""}</td>
        <td><a href="https://github.com/${REPO}/commit/${r.commit}">${perfTrendShortSha(r.commit)}</a></td>
        <td>${perfTrendMs(r.ms_per_frame)}</td>
        <td>${cpuCell(perfTrendCpu(r), colorOf)}</td>
        <td>${budget !== null ? budget.toFixed(3) : ""}</td>
        <td>${r.frames}</td>
        <td>${releaseBadge}</td>
      </tr>`;
    }).join("");

    return `<h4>${leg} / ${config}</h4>
    <div class="performance-trend-chart-wrap">${buildChart(sorted, releasesBySha, { colorOf, dashed: isHistorical })}</div>
    ${buildLegend(sorted, releasesBySha, { colorOf, isHistorical })}
    <div class="performance-trend-table-wrap">
      <table>
        <thead><tr><th>Date</th><th>Commit</th><th>ms/frame</th><th>CPU</th><th>Budget (ms/frame)</th><th>Frames</th><th>Release</th></tr></thead>
        <tbody>${trs}</tbody>
      </table>
    </div>`;
  }

  async function render() {
    const [mainRecords, developRecords, releasesBySha] = await Promise.all([
      fetchBranch("main"),
      fetchBranch("develop"),
      fetchReleaseShaMap(),
    ]);
    const allRecords = [...mainRecords, ...developRecords];
    const mainColorOf = cpuColors(mainRecords);
    const sectionRenderer = (records, isHistorical) => {
      const groups = perfTrendGroupBy(records, (r) => `${r.leg} ${r.config}`);
      return [...groups.entries()]
        .sort((a, b) => a[0].localeCompare(b[0]))
        .map(([key, rows]) => {
          const [leg, config] = key.split(" ");
          return renderSeries(leg, config, rows, releasesBySha, isHistorical, mainColorOf);
        })
        .join("\n");
    };
    perfTrendRenderMainAndHistorical(root, allRecords, sectionRenderer,
      '<p class="performance-trend-status">No performance-trend data recorded yet - it appears after the first run of main that reaches the persist-performance-trend CI job.</p>');
  }

  render();
})();
</script>

## Per-kernel trend

These tables show the time for each call of each kernel, from `iclforge-kernelbench`. The transforms have two versions:

| Name | Version |
|---|---|
| `<name>_fast` | The fast version, which the encoder and the decoder use |
| `<name>` | The formula of the standard, which `mode=reference` uses ([Validation](verification.md#performance-and-reference-modes)) |

Some rows are not parts of a codec, but whole steps of the other modules:

| Rows | One call |
|---|---|
| `render_51_to_714`, `render_12obj_to_714` | 1,536 samples (32 ms) of a 5.1 bed, and of the bed with 12 objects, to 7.1.4 |
| `render_place_12obj_714` | New positions for the 12 objects |
| `iamf_write_714_1s`, `iamf_read_714_1s` | One second of 7.1.4 LPCM |
| `iab_frame_write`, `iab_frame_parse`, `iab_frame_decode_audio` | One frame at 24 fps (41.67 ms) with 10 bed channels and 32 objects |
| `iab_dlc_encode`, `iab_dlc_decode` | One channel of that frame |
| `adm_read_15obj_1s`, `adm_to_objects_15obj_1s` | One second of an ADM master with 15 objects. CI builds this tool without ADM, so you see these rows only in your own build with `ICLFORGE_BUILD_ADM=ON`. |

The Δ column compares the row with the mean of the 10 rows before it, from the same CPU model. A mark shows 20% and 100%. A mark here does not fail CI. If a Δ has *(mixed)*, it compares with all the computers. Then a change can be only a change of computer. All the rows before 2026-10-13 are of this type.

<div id="kernel-trend-app">
  <p class="performance-trend-status">Loading kernel trend data…</p>
</div>

<style>
#kernel-trend-app { margin: 1.5em 0; }
#kernel-trend-app table { width: 100%; border-collapse: collapse; font-size: 0.85em; }
#kernel-trend-app th, #kernel-trend-app td { padding: 0.35em 0.6em; text-align: left; border-bottom: 1px solid var(--md-default-fg-color--lightest); white-space: nowrap; }
/* The memory section's rows use these classes too. Colours as for .performance-trend-over-budget
   above; the soft tier is the 900 step of orange, not .pq-watch's 800, being small bold text. */
.kernel-trend-soft { color: #e65100; font-weight: 600; }
.kernel-trend-hard { color: #c62828; font-weight: 600; }
[data-md-color-scheme="slate"] .kernel-trend-soft { color: #ffb74d; }
[data-md-color-scheme="slate"] .kernel-trend-hard { color: #e57373; }
</style>

<script>
(function () {
  const REPO = PERF_TREND_REPO;
  // Fewer rows per series than the whole-frame tables' 20: there are a dozen-plus
  // kernel series to the whole-frame tables' handful of configs, and this page is
  // a trend readout, not an audit log - the JSONL keeps everything.
  const ROWS_PER_SERIES = 10;
  // Mirrors append_kernel_history.py's REGRESSION_TRAILING_WINDOW and its two
  // annotation tiers, so a flagged row here and a ::warning:: in the CI log are
  // the same statement about the same numbers.
  const TRAILING_WINDOW = 10;
  const SOFT_FRACTION = 0.20;
  const HARD_FRACTION = 1.0;

  const root = document.getElementById("kernel-trend-app");

  async function fetchBranch(branch) {
    for (const file of [`kernels-${branch}.recent.jsonl`, `kernels-${branch}.jsonl`]) {
      try {
        const resp = await fetch(perfTrendRawUrl(PERF_TREND_HISTORY_BRANCH, file));
        if (!resp.ok) continue;
        return perfTrendParseJsonl(await resp.text());
      } catch (e) {
        // fall through to the authoritative full history
      }
    }
    return [];
  }

  function formatNs(ns) {
    return ns >= 100 ? ns.toFixed(0) : ns.toFixed(1);
  }

  function renderSeries(leg, kernel, rows) {
    // Each row's baseline is the trailing mean of the rows BEFORE it - the
    // same the-append-script-saw-it semantics as the CI annotations, which
    // compute the baseline before appending the new record - and of the rows
    // from its own CPU model where it has any, as the script takes it.
    const annotated = rows.map((r, i) => {
      const basis = perfTrendBaselineRows(rows, i, TRAILING_WINDOW);
      const tail = basis.rows.map((p) => p.ns_per_call);
      const baseline = tail.length ? tail.reduce((a, b) => a + b, 0) / tail.length : null;
      const slowdown = baseline && baseline > 0 ? (r.ns_per_call - baseline) / baseline : null;
      return { ...r, slowdown, sameCpu: basis.sameCpu };
    });
    const recent = annotated.slice(-ROWS_PER_SERIES).reverse();
    const trs = recent.map((r) => {
      let cls = "";
      if (r.slowdown !== null && r.slowdown >= HARD_FRACTION) cls = ' class="kernel-trend-hard"';
      else if (r.slowdown !== null && r.slowdown >= SOFT_FRACTION) cls = ' class="kernel-trend-soft"';
      const delta = r.slowdown === null ? "" : `${r.slowdown >= 0 ? "+" : ""}${(r.slowdown * 100).toFixed(1)}%` +
        (r.sameCpu ? "" : ' <span title="Against the rows of every machine, not of one CPU model">(mixed)</span>');
      const cpu = perfTrendCpu(r);
      return `<tr${cls}>
        <td>${r.commit_date ? r.commit_date.slice(0, 10) : ""}</td>
        <td><a href="https://github.com/${REPO}/commit/${r.commit}">${perfTrendShortSha(r.commit)}</a></td>
        <td>${formatNs(r.ns_per_call)}</td>
        <td>${delta}</td>
        <td${cpu ? ` title="${perfTrendEsc(cpu)}"` : ""}>${cpu ? perfTrendEsc(perfTrendCpuLabel(cpu)) : ""}</td>
        <td>${r.iters}</td>
      </tr>`;
    }).join("");

    return `<h4>${leg} / ${kernel}</h4>
    <div class="performance-trend-table-wrap">
      <table>
        <thead><tr><th>Date</th><th>Commit</th><th>ns/call</th><th>Δ vs trailing mean</th><th>CPU</th><th>Iters</th></tr></thead>
        <tbody>${trs}</tbody>
      </table>
    </div>`;
  }

  async function render() {
    const [mainRecords, developRecords] = await Promise.all([fetchBranch("main"), fetchBranch("develop")]);
    const allRecords = [...mainRecords, ...developRecords];
    // Grouped per (leg, kernel), never merged across kernels - a series is
    // only meaningful against its own history.
    const sectionRenderer = (records) => {
      const groups = perfTrendGroupBy(records, (r) => `${r.leg} ${r.kernel}`);
      return [...groups.entries()]
        .sort((a, b) => a[0].localeCompare(b[0]))
        .map(([key, rows]) => {
          const [leg, kernel] = key.split(" ");
          return renderSeries(leg, kernel, rows);
        })
        .join("\n");
    };
    perfTrendRenderMainAndHistorical(root, allRecords, sectionRenderer,
      '<p class="performance-trend-status">No kernel-trend data recorded yet - it appears after the first run of main that reaches the persist-performance-trend CI job.</p>');
  }

  render();
})();
</script>

## Memory trend

These tables show the memory requests of each workload, from `iclforge-membench`:

| Column | Meaning |
|---|---|
| Allocation per frame | The number and the bytes of the heap requests in a frame. It is not the memory in use, because it counts a buffer again each time. |
| Δ | The bytes compared with the mean of the last 10 runs. The marks are at 20% and 100%. |
| **live growth** | The bytes that stay in use after many frames (199 of 200 for most workloads) |

**Before a merge.** The `compare` job in `_compare.yml` makes the same comparison in the merge queue (`tools/ci/compare_memory.py`). It measures the change and the commit before it, with the same limits. If a value is 100% worse, the `Memory gate` job stops the merge.

If the larger memory use is intentional, add the `memory-regression-approved` label before the pull request enters the queue. For **live growth**, the job looks only at what the change adds, because some workloads are already above 4 KiB.

**History.** If the file of a branch has fewer than three records, the check also uses the history of the other branch. If a workload has no history, a message says that there is no check.

These are the encoder values from 2026-09-12:

| Workload | Allocations in a frame | Bytes in a frame |
|---|---:|---:|
| AC-3 encode | 58.06 | 20,111 |
| E-AC-3 encode | 41.15 | 34,582 |
| Atmos encode | 81.14 | 32,980 |

The commands that write a file use the same memory for each length of audio. For example, a 5.1 encode of 3 minutes uses about 9.3 MiB, a decode uses 28.5 MiB, and `spdif` uses 18.0 MiB.

The fast inverse transform is the default. A decode of 180 s needs 0.79 s for AC-3 and 0.75 s for E-AC-3. With `mode=reference`, it needs about 3.5 s.

<div id="memory-trend-app">
  <p class="performance-trend-status">Loading memory trend data…</p>
</div>

## Minimum-footprint decoder

This section is not a trend. It has the measured size and speed of the smallest decoder build on a small processor:

| Item | Value |
|---|---|
| Processor | Cortex-M3 with no floating-point unit and no operating system, in QEMU (`mps2-an385`) |
| Options | `ICLFORGE_MINIMAL_DECODER=ON`, `CMAKE_BUILD_TYPE=MinSizeRel` |
| Tools | `arm-none-eabi` GCC 14.2.1, QEMU 10.2.1 |
| Date | 2026-09-11, if the table does not give a different date |

[Building](building.md#minimum-footprint-decoder-profile) describes this profile.

`firmware/baremetal/probe.cpp` decodes six frames of each fixture:

| Fixture | Stream |
|---|---|
| `ac3` 5.1 | AC-3, 448 kbit/s, with coupling |
| `ac3_stereo`, `ac3_mono` | AC-3, 192 and 128 kbit/s |
| `eac3` 5.1 | E-AC-3, 384 kbit/s, with AHT, spectral extension and coupling |
| `eac3_ecpl` | E-AC-3 5.1, 384 kbit/s, with enhanced coupling |
| `eac3_stereo` | E-AC-3, 192 kbit/s, with rematrixing |
| `eac3_714` | E-AC-3 7.1.4, 640 kbit/s, with two dependent substreams |
| `eac3_atmos_bed`, `eac3_atmos_objects` | Atmos, 448 kbit/s, with six objects: only the bed, and with the objects |
| `eac3_atmos_render` | Atmos with three objects at the ceiling, placed on 7.1.4 |
| `eac3_line` | The 5.1 stream with dynamic range words and dialnorm 24, in line mode |
| `ac3_fold`, `eac3_fold`, `eac3_714_fold` | The 5.1 and 7.1.4 streams, mixed to stereo in line mode |

To measure it on your computer, use `tools/checks/run_baremetal_probe.sh`. In CI, the `build-footprint` job runs it each night, and after a merge that changes the related files ([CI lane partitions](ci-lanes.md)). The script has limits a little above the values in these tables, and fails if a value is higher:

| Limit | Value |
|---|---:|
| Image | 465,000 bytes |
| Maximum heap | 300,000 bytes |
| Allocations in a frame | 100 |
| Bytes that stay after the test | 1,024 bytes |

### Static footprint

| | Bytes |
|---|---|
| `.text` (code + read-only data) | 289,484 |
| `.data` (initialised) | 400 |
| `.bss` (zero-initialised) | 62,217 |
| **Image total** | **352,101** (343.8 KiB) |

These are the columns of `arm-none-eabi-size`, which adds some small sections to them. About 60 KiB of `.text` is the test streams, not code.

This table shows the objects above 2 KiB. For the full list, run `tools/checks/footprint_report.py --map`.

| Object | `.text` | `.bss` |
|---|---|---|
| `probe.cpp.obj` (the test itself, with its streams) | 86.0 KiB | 809 B |
| `eac3_decoder.cpp.obj` (all of Annex E) | 37.5 KiB | 0 B |
| `eac3_tools.cpp.obj` (spectral extension and enhanced coupling) | 19.8 KiB | 11.2 KiB |
| `mdct.cpp.obj` (the fast inverse transform) | 15.9 KiB | 14.6 KiB |
| `decoder.cpp.obj` (AC-3) | 20.8 KiB | 0 B |
| `joc.cpp.obj` (the objects) | 14.0 KiB | 0 B |
| `qmf.cpp.obj` (the QMF method for objects) | 6.0 KiB | 4.2 KiB |
| `fft.cpp.obj` (the 512-point DFT for enhanced coupling) | 2.9 KiB | 5.0 KiB |
| `oamd.cpp.obj` (object metadata) | 6.8 KiB | 0 B |
| `output.cpp.obj` (the output stage of the two decoders) | 4.5 KiB | 16 B |
| `tls.cpp.obj` (the thread-local storage) | 8 B | 4.0 KiB |
| `bitalloc.cpp.obj` (bit allocation) | 3.9 KiB | 0 B |
| `transient_prenoise.cpp.obj` (transient pre-noise processing) | 744 B | 3.0 KiB |
| `libm_a-e_pow.o` (`pow` of newlib) | 2.9 KiB | 0 B |
| `stage_timers.cpp.obj` (the tables of the stage timers) | 918 B | 1.9 KiB |
| `arm_librdimon_a-syscalls.o` (system calls of newlib) | 2.5 KiB | 176 B |
| `libm_a-k_rem_pio2.o` (trigonometry of newlib) | 2.2 KiB | 0 B |
| All the others | 22.3 KiB | 769 B |

The library keeps no large buffer in thread-local storage. FreeRTOS puts that storage in the stack of each task, so a large buffer there would stop the program.

### Table ROM budget

The tables for `mode=reference` are not in this image. They would need more memory than the device has:

| Table | Bytes | Only needed by |
|---|---|---|
| `ForwardCosTable<512>` | 1,048,576 | Direct-form forward MDCT, long, only for an encoder |
| `ForwardCosTable<256>` × 2 | 524,288 | Direct-form forward MDCT, short, only for an encoder |
| `InnerSumTable` | 262,144 | Direct-form inverse, long |
| `InnerSumPairTable` | 65,536 | Direct-form inverse, short |
| **Total that is not in the image** | **1,900,544** (1.81 MiB) | |
| *Tables of the fast transform, which are in the image* | *~12,600* | |

If a program asks for `mode=reference` in this profile, the decoder returns `DecodeError::kNoReferenceTransform`.

### Runtime footprint

| | Value |
|---|---|
| Peak heap | 237,206 bytes (231.6 KiB), for `eac3_714_fold` |
| Bytes that stay after the test | 12 bytes. This is the record of one `thread_local` pointer, not a leak. |
| `sizeof(iclforge::ac3::FrameDecoder)` | 4 bytes (one `unique_ptr`) |
| `sizeof(iclforge::ac3::Eac3Decoder)` | 4 bytes (one `unique_ptr`) |
| PCM buffer of the caller | None. The `_by_block` functions give the blocks of the decoder. |

| Fixture | Peak heap | Allocations per frame |
|---|---:|---:|
| `ac3_mono` | 47,596 | 1 |
| `ac3_stereo` | 49,304 | 1 |
| `ac3` 5.1 | 56,421 | 3 |
| `ac3_fold` | 58,469 | 3 |
| `eac3_atmos_bed` | 124,903 | 20 |
| `eac3_stereo` | 141,702 | 10 |
| `eac3_ecpl` | 158,661 | 12 |
| `eac3` 5.1 | 168,210 | 12 |
| `eac3_line` | 168,286 | 12 |
| `eac3_fold` | 174,566 | 12 |
| `eac3_atmos_objects` | 211,371 | 31 |
| `eac3_atmos_render` | 211,741 | 36 |
| `eac3_714` | 230,798 | 35 |
| `eac3_714_fold` | 237,206 | 35 |

The target for allocations in a frame is zero ([Building](building.md#gaps)). The remaining ones are `std::vector` members of `DecodedFrame` and `DecodedSubstream`. To remove them, the public types must change.

The Cortex-M3 and the ESP32-S3 legs give the same counts and the same heap. [The ESP32-S3 page](platforms/bare-metal/esp32-s3.md#objects) compares them with the free memory of that device.

After enhanced coupling, call `iclforge::ac3::eac3::release_ecpl_scratch()` to release its buffer of 23,552 bytes. If you do not, a small device can have too little memory for the objects of the next stream.

### Instructions per frame

`tools/checks/run_baremetal_probe.sh --icount` counts the instructions in QEMU. The count is the same for each run, so it shows a change of 1%. These values are for `-Os` with software floating point:

| Fixture | Instructions per frame | Ceiling |
|---|---:|---:|
| `ac3_mono` | 1,626,000 | 2,000,000 |
| `ac3_stereo` | 3,550,000 | 4,500,000 |
| `eac3_stereo` | 4,858,000 | 6,000,000 |
| `eac3_atmos_bed` | 8,945,000 | 11,000,000 |
| `ac3` 5.1 | 10,228,000 | 13,000,000 |
| `ac3_fold` | 10,770,000 | 13,500,000 |
| `eac3` 5.1 | 12,965,000 | 16,000,000 |
| `eac3_line` | 13,595,000 | 17,000,000 |
| `eac3_fold` | 14,244,000 | 17,000,000 |
| `eac3_atmos_objects` | 28,218,000 | 35,000,000 |
| `eac3_atmos_render` | 28,941,000 | 36,000,000 |
| `eac3_ecpl` | 28,863,000 | 36,000,000 |
| `eac3_714` | 33,900,000 | 42,000,000 |
| `eac3_714_fold` | 36,040,000 | 45,000,000 |

This is not a number of cycles. A real Cortex-M3 needs more cycles, and an ESP32-S3 has a floating-point unit and needs far fewer. The [ESP32-C3 page](platforms/bare-metal/esp32-c3.md) uses this table.

The stereo mix adds 5% for AC-3 5.1, 10% for E-AC-3 5.1 and 6% for 7.1.4. The placement of the objects adds about 3%.

### Instructions per frame, fixed-point tier

This table is for the decoder with integer arithmetic (`tools/checks/run_baremetal_probe.sh --scalar=fixed --icount`):

| Fixture | Fixed tier | Float tier | Ratio | Ceiling |
|---|---:|---:|---:|---:|
| `ac3_mono` | 615,000 | 1,626,000 | 0.38x | 1,000,000 |
| `ac3_stereo` | 1,245,000 | 3,550,000 | 0.35x | 2,000,000 |
| `eac3_stereo` | 1,817,000 | 4,858,000 | 0.37x | 2,500,000 |
| `eac3_atmos_bed` | 3,538,000 | 8,945,000 | 0.40x | 4,500,000 |
| `ac3` 5.1 | 3,804,000 | 10,228,000 | 0.37x | 5,000,000 |
| `ac3_fold` | 5,301,000 | 10,770,000 | 0.49x | 7,000,000 |
| `eac3` 5.1 | 4,825,000 | 12,965,000 | 0.37x | 6,500,000 |
| `eac3_line` | 6,273,000 | 13,595,000 | 0.46x | 7,000,000 |
| `eac3_fold` | 7,985,000 | 14,244,000 | 0.56x | 10,500,000 |
| `eac3_atmos_objects` | 25,091,000 | 28,218,000 | 0.89x | 31,500,000 |
| `eac3_atmos_render` | 25,522,000 | 28,941,000 | 0.88x | 32,000,000 |
| `eac3_ecpl` | 10,086,000 | 28,863,000 | 0.35x | 13,000,000 |
| `eac3_714` | 12,087,000 | 33,900,000 | 0.36x | 15,500,000 |
| `eac3_714_fold` | 17,019,000 | 36,040,000 | 0.47x | 21,500,000 |

- The output stage gains less, because its samples are `float`. It is in the fold rows and in `eac3_line`.
- The object rows gain little, because the object code uses `float` in each build (`recon_scalar_t` in `iclforge/ac3/oba/joc.hpp`).
- The image is 364,685 bytes, and the maximum heap is 244,502 bytes.
- The PCM is the same on this processor and on x86-64. `tools/checks/check_probe_hashes.py` compares it with `testdata/fixed-probe-pcm-hashes.json`.

### Instructions per encoded frame

This table is for the encoders (`tools/checks/run_baremetal_probe.sh --encoder --icount`), measured on 2026-09-10:

| Row | Instructions per frame | Ceiling | Peak heap | Allocations per frame |
|---|---:|---:|---:|---:|
| `ac3_stereo` 2/0, 192 kbit/s | 9,136,000 | 16,000,000 | 52,707 | 34 |
| `eac3_stereo` 2/0, 192 kbit/s | 12,683,000 | 30,000,000 | 79,894 | 76 |
| `eac3_tools` 2/0, 192 kbit/s, cpl + spx + AHT | 16,920,000 | 31,000,000 | 143,037 | 47 |
| `ac3` 5.1, 448 kbit/s | 24,866,000 | 43,000,000 | 110,918 | 67 |
| `eac3` 5.1, 384 kbit/s | 33,207,000 | 78,000,000 | 158,602 | 173 |
| `eac3_ecpl` 2/0, 192 kbit/s, enhanced coupling | 48,217,000 | 104,000,000 | 130,887 | 87 |

An encoder needs 1.7 to 3 times the instructions of the decoder, because it tries many bit allocations for each frame. The image is 225,357 bytes. [Building](building.md#what-the-encode-direction-costs) tells you which encoders do not fit on an ESP32-S3.

### The AC-4 decoder

`tools/checks/run_baremetal_probe.sh --ac4` measures the AC-4 decoder in a separate build (`ICLFORGE_MINIMAL_AC4=ON`). The presets are `config-arm-none-eabi-minimal-ac4` and `config-linux-gcc-minimal-ac4`. `tools/generators/gen_baremetal_ac4_fixture.py` makes the six fixtures:

| Fixture | Stream |
|---|---|
| `ac4_20_music` | 2.0 from DEE, with A-SPX |
| `ac4_20_acpl` | 2.0 with A-CPL, which our tool made |
| `ac4_20_companding` | 2.0 from DEE at 48 kbit/s, with companding |
| `ac4_51_music` | 5.1 from DEE |
| `ac4_51_acpl` | 5.1 with A-CPL, which our tool made |
| `ac4_514_tones` | 5.1.4 tones from DEE |

These are the values from 2026-12-29, for the `float` decoder and the integer decoder:

| Fixture | `float` instructions per frame | Fixed instructions per frame | `float` peak heap | Fixed peak heap | Allocations per frame |
|---|---:|---:|---:|---:|---:|
| `ac4_20_music` | 25,204,000 | 6,734,000 | 241,399 | 241,399 | 44 |
| `ac4_20_acpl` | 34,627,000 | 10,366,000 | 362,444 | 371,484 | 47 |
| `ac4_51_music` | 84,521,000 | 23,155,000 | 660,186 | 668,698 | 105 |
| `ac4_51_acpl` | 99,034,000 | 28,246,000 | 712,017 | 721,774 | 78 |
| `ac4_514_tones` | 155,769,000 | 40,409,000 | 820,362 | 831,770 | 152 |
| `ac4_20_companding` | 28,568,000 | 8,030,000 | 310,921 | 319,305 | 59 |

The script has these limits. The instruction limits are in the script, and the heap and allocation limits are in `testdata/ac4-probe-ceilings.json`:

| Fixture | `float` instructions | Fixed instructions | Peak heap | Allocations per frame |
|---|---:|---:|---:|---:|
| `ac4_20_music` | 28,000,000 | 7,500,000 | 325,000 | 58 |
| `ac4_20_acpl` | 39,000,000 | 11,600,000 | 480,000 | 56 |
| `ac4_51_music` | 96,000,000 | 26,500,000 | 795,000 | 168 |
| `ac4_51_acpl` | 111,000,000 | 31,700,000 | 975,000 | 99 |
| `ac4_514_tones` | 178,000,000 | 47,500,000 | 1,680,000 | 210 |
| `ac4_20_companding` | 32,500,000 | 9,200,000 | 372,000 | 82 |

| Item | `float` | Fixed | Limit |
|---|---:|---:|---|
| Image, 2026-12-29 | 934,404 bytes | 1,011,924 bytes | 940,000 and 1,020,000 bytes |
| Stack | 17,684 bytes | 17,940 bytes | 21,500 and 24,500 bytes, and 28,500 bytes on x86-64 |
| Bytes that stay after the test | 0 | 0 | 1,024 bytes |

The image became about 97 KB larger between October and 2026-11-11. The cause is not known. The faster decoder of 2026-12-29 adds about 7 KB to the `float` image. Most of this is the assembly of A-SPX and the reconstruction of objects.

The PCM of each fixture is the same on the Cortex-M3 and on x86-64. The integer decoder also gives the same PCM on RV32IMC. The expected hashes are in `testdata/ac4-probe-pcm-hashes.json` and `testdata/ac4-fixed-probe-pcm-hashes.json`.

The first frame of a stream allocates the state of the decoder. This is about 240 KB for 2.0, 660 KB for 5.1 and 820 KB for 5.1.4. After that, each frame has 44 to 152 allocations, because the syntax code builds its vectors again. The ESP32-S3 has too little internal memory for this state, so it uses PSRAM ([ESP32-S3](platforms/bare-metal/esp32-s3.md#ac-4)).

<style>
#memory-trend-app { margin: 1.5em 0; }
#memory-trend-app table { width: 100%; border-collapse: collapse; font-size: 0.85em; }
#memory-trend-app th, #memory-trend-app td { padding: 0.35em 0.6em; text-align: left; border-bottom: 1px solid var(--md-default-fg-color--lightest); white-space: nowrap; }
</style>

<script>
(function () {
  const REPO = PERF_TREND_REPO;
  const ROWS_PER_SERIES = 10;
  // Mirrors append_memory_history.py's window and tiers, so a flagged row
  // here and an annotation in the CI log are the same statement about the
  // same numbers. The flag is on the WORSE of the two churn metrics.
  const TRAILING_WINDOW = 10;
  const SOFT_FRACTION = 0.20;
  const HARD_FRACTION = 1.0;

  const root = document.getElementById("memory-trend-app");

  async function fetchBranch(branch) {
    for (const file of [`memory-${branch}.recent.jsonl`, `memory-${branch}.jsonl`]) {
      try {
        const resp = await fetch(perfTrendRawUrl(PERF_TREND_HISTORY_BRANCH, file));
        if (!resp.ok) continue;
        return perfTrendParseJsonl(await resp.text());
      } catch (e) {
        // fall through to the authoritative full history
      }
    }
    return [];
  }

  function formatBytes(b) {
    if (b >= 1024 * 1024) return `${(b / (1024 * 1024)).toFixed(1)} MiB`;
    if (b >= 1024) return `${(b / 1024).toFixed(1)} KiB`;
    return `${Math.round(b)} B`;
  }

  function metricGrowth(rows, i, metric) {
    const tail = rows.slice(Math.max(0, i - TRAILING_WINDOW), i).map((p) => p[metric]);
    const baseline = tail.length ? tail.reduce((a, b) => a + b, 0) / tail.length : null;
    if (baseline === null || baseline <= 0) return null;
    return (rows[i][metric] - baseline) / baseline;
  }

  function renderSeries(leg, config, rows) {
    // Same the-append-script-saw-it semantics as the kernel tables: each
    // row's baseline is the trailing mean of the rows BEFORE it.
    const annotated = rows.map((r, i) => {
      const allocsGrowth = metricGrowth(rows, i, "allocs_per_frame");
      const bytesGrowth = metricGrowth(rows, i, "bytes_per_frame");
      const worst = [allocsGrowth, bytesGrowth].filter((g) => g !== null)
        .reduce((a, b) => Math.max(a, b), -Infinity);
      return { ...r, bytesGrowth, worst: worst === -Infinity ? null : worst };
    });
    const recent = annotated.slice(-ROWS_PER_SERIES).reverse();
    const trs = recent.map((r) => {
      let cls = "";
      if (r.worst !== null && r.worst >= HARD_FRACTION) cls = ' class="kernel-trend-hard"';
      else if (r.worst !== null && r.worst >= SOFT_FRACTION) cls = ' class="kernel-trend-soft"';
      const delta = r.bytesGrowth === null ? "" : `${r.bytesGrowth >= 0 ? "+" : ""}${(r.bytesGrowth * 100).toFixed(1)}%`;
      return `<tr${cls}>
        <td>${r.commit_date ? r.commit_date.slice(0, 10) : ""}</td>
        <td><a href="https://github.com/${REPO}/commit/${r.commit}">${perfTrendShortSha(r.commit)}</a></td>
        <td>${r.allocs_per_frame.toFixed(1)}</td>
        <td>${formatBytes(r.bytes_per_frame)}</td>
        <td>${r.steady_live_growth === 0 ? "0" : formatBytes(r.steady_live_growth)}</td>
        <td>${delta}</td>
        <td>${formatBytes(r.peak_rss_bytes)}</td>
      </tr>`;
    }).join("");

    return `<h4>${leg} / ${config}</h4>
    <div class="performance-trend-table-wrap">
      <table>
        <thead><tr><th>Date</th><th>Commit</th><th>Allocs/frame</th><th>Bytes/frame</th><th>Live growth</th><th>Δ bytes vs trailing mean</th><th>Peak RSS</th></tr></thead>
        <tbody>${trs}</tbody>
      </table>
    </div>`;
  }

  async function render() {
    const [mainRecords, developRecords] = await Promise.all([fetchBranch("main"), fetchBranch("develop")]);
    const allRecords = [...mainRecords, ...developRecords];
    const sectionRenderer = (records) => {
      const groups = perfTrendGroupBy(records, (r) => `${r.leg} ${r.config}`);
      return [...groups.entries()]
        .sort((a, b) => a[0].localeCompare(b[0]))
        .map(([key, rows]) => {
          const [leg, config] = key.split(" ");
          return renderSeries(leg, config, rows);
        })
        .join("\n");
    };
    perfTrendRenderMainAndHistorical(root, allRecords, sectionRenderer,
      '<p class="performance-trend-status">No memory-trend data recorded yet - it appears after the first run of main that reaches the persist-performance-trend CI job.</p>');
  }

  render();
})();
</script>
