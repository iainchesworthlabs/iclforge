// Puts the compiled modules into the package: `npm run embed-wasm -- <build>/bin` copies the
// decode, AC-3, AC-4 and TrueHD modules that apps/demos/wasm builds into wasm/, with the licence texts of
// what is linked into them. The tree has none of it (.gitignore), so a package made without this step
// has no codec in it: check-package.mjs refuses one, and `npm publish` runs that first.

import { copyFileSync, mkdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const root = join(dirname(fileURLToPath(import.meta.url)), "..");
const repository = join(root, "..", "..");

const [bin] = process.argv.slice(2);
if (!bin) {
  console.error("usage: npm run embed-wasm -- <the build's bin directory>");
  process.exit(2);
}

const out = join(root, "wasm");
rmSync(out, { recursive: true, force: true });
mkdirSync(out);
const directories = { decode: "wasm_decode_demo", ac3: "wasm_ac3_module", ac4: "wasm_ac4_demo", truehd: "wasm_truehd_demo" };
for (const [name, directory] of Object.entries(directories)) {
  for (const suffix of ["js", "wasm"]) {
    const file = `iclforge_${name}.${suffix}`;
    copyFileSync(join(resolve(bin), directory, file), join(out, file));
  }
}
// Emscripten's glue is a classic script that Node reads as CommonJS, in a package of ES modules.
writeFileSync(join(out, "package.json"), `${JSON.stringify({ type: "commonjs" }, null, 2)}\n`);

copyFileSync(join(repository, "LICENSE"), join(root, "LICENSE"));

// The toolchain file needs EMSDK too, so what built the modules had it.
if (!process.env.EMSDK) {
  throw new Error("EMSDK is not set: activate the Emscripten SDK the modules were built with (emsdk_env)");
}
const emscripten = join(process.env.EMSDK, "upstream", "emscripten");
const library = join(emscripten, "system", "lib");
// compiler-rt, libc++, libc++abi and libunwind carry the same LLVM licence text.
const notices = [
  ["The Emscripten runtime and JavaScript glue (all modules)", join(emscripten, "LICENSE")],
  ["musl, the C library (all modules)", join(library, "libc", "musl", "COPYRIGHT")],
  ["LLVM libc++, libc++abi, libunwind and compiler-rt (all modules)", join(library, "libcxx", "LICENSE.TXT")],
  ["{fmt} (iclforge_decode.wasm)", join(repository, "notices", "licences", "MIT-fmt.txt")],
];
writeFileSync(
  join(root, "THIRD-PARTY-NOTICES.txt"),
  [
    "iclforge-wasm-decoder is licensed under GPL-3.0-or-later (LICENSE). The compiled modules in wasm/",
    "also contain the components below, each under its own licence.",
    ...notices.map(([what, file]) => `\n${"=".repeat(78)}\n${what}\n${"=".repeat(78)}\n\n${readFileSync(file, "utf8").trim()}`),
    "",
  ].join("\n"),
);
console.log(`embedded the modules of ${resolve(bin)}`);
