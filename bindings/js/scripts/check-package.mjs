// What `npm publish` would send, held to what the package says it is: packs it, installs the tarball
// in an empty project, and there encodes and decodes with the modules it carries, through the
// package's own name. `npm publish` runs this first (prepublishOnly).

import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const root = join(dirname(fileURLToPath(import.meta.url)), "..");
// The npm that runs this script, by its path: a search of PATH could find another one.
const npmCli = process.env.npm_execpath;
if (!npmCli) {
  console.error("check-package: start this with `npm run check-package`");
  process.exit(2);
}
const npm = (args, cwd) => execFileSync(process.execPath, [npmCli, ...args], { cwd, encoding: "utf8" });

const project = mkdtempSync(join(tmpdir(), "iclforge-package-"));
try {
  // npm publish --dry-run sets npm_config_dry_run, which would make these two do nothing.
  delete process.env.npm_config_dry_run;
  const [packed] = JSON.parse(npm(["pack", "--json", "--ignore-scripts", "--pack-destination", project], root));
  const files = new Set(packed.files.map(({ path }) => path));
  const pkg = JSON.parse(readFileSync(join(root, "package.json"), "utf8"));
  const exported = Object.values(pkg.exports)
    .flatMap((target) => (typeof target === "string" ? [target] : Object.values(target)))
    .filter((path) => !path.includes("*"))
    .map((path) => path.replace(/^\.\//, ""));
  const modules = ["decode", "ac3", "ac4", "truehd"].flatMap((name) => [
    `wasm/iclforge_${name}.js`,
    `wasm/iclforge_${name}.wasm`,
  ]);
  const missing = ["README.md", "LICENSE", "THIRD-PARTY-NOTICES.txt", "wasm/package.json", ...exported, ...modules].filter(
    (path) => !files.has(path),
  );
  if (missing.length > 0) {
    throw new Error(`the package lacks ${missing.join(", ")}: build it, and run embed-wasm (README.md, "Install")`);
  }

  writeFileSync(join(project, "package.json"), JSON.stringify({ name: "consumer", private: true, type: "module" }));
  npm(["install", "--no-audit", "--no-fund", "--offline", join(project, packed.filename)], project);
  writeFileSync(
    join(project, "consume.js"),
    `
import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { ac3ReadFrameMetadata, Ac3Encoder } from "${pkg.name}/ac3";
import { Ac4Decoder, Ac4Encoder } from "${pkg.name}/ac4";
import { TruehdDecoder, TruehdEncoder } from "${pkg.name}/truehd";

const require = createRequire(import.meta.url);
const tone = Float32Array.from({ length: 8192 }, (_, n) => 0.25 * Math.sin(n * 0.05));

const ac3 = await require("${pkg.name}/wasm/iclforge_ac3.js")();
const plus = new Ac3Encoder(ac3, { eac3: true, dialnorm: 24 });
assert.equal(ac3ReadFrameMetadata(ac3, plus.encodeFrame([tone.slice(0, 1536), tone.slice(0, 1536)])).dialnorm, 24);

const ac4 = await require("${pkg.name}/wasm/iclforge_ac4.js")();
const lossy = new Ac4Encoder(ac4, { channels: 1, bitrateKbps: 96 });
assert.equal(lossy.constructionError, "");
const frames = [...lossy.encode([tone]), ...lossy.flush()];
const player = new Ac4Decoder(ac4);
const levels = frames.map(({ data }) => Math.max(...player.decodeFrame(data).channels[0]));
assert.ok(Math.max(...levels) > 0.2, "AC-4 decodes to a silent stream");

const truehd = await require("${pkg.name}/wasm/iclforge_truehd.js")();
const pcm = Int32Array.from(tone, (sample) => Math.round(sample * 2 ** 23));
const lossless = new TruehdEncoder(truehd, { channels: 1 });
const units = [...lossless.encode(pcm), ...lossless.flush()];
const reader = new TruehdDecoder(truehd);
assert.deepEqual(units.flatMap(({ data }) => [...reader.decode(data).pcm]), [...pcm]);
`,
  );
  execFileSync(process.execPath, ["consume.js"], { cwd: project, stdio: "inherit" });
  console.log(`${packed.filename}: ${packed.files.length} files, ${packed.size} bytes packed; installs and runs`);
} finally {
  rmSync(project, { recursive: true, force: true });
}
