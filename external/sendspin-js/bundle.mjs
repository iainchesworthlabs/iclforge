// Makes sendspin.js: @sendspin/sendspin-js and the @noble packages it uses, as one ES module that a
// page can import with no other request. With --check, compares it with the file in the repository.
import { readFile, writeFile } from "node:fs/promises";
import { fileURLToPath } from "node:url";
import { build } from "esbuild";

const target = fileURLToPath(new URL("sendspin.js", import.meta.url));

// The software Opus decoder is five megabytes, and the player page asks for PCM only.
const withoutOpus = {
  name: "without-opus",
  setup(builder) {
    builder.onResolve({ filter: /^opus-encdec\// }, (args) => ({ path: args.path, namespace: "without-opus" }));
    builder.onLoad({ filter: /.*/, namespace: "without-opus" }, () => ({
      contents: 'throw new Error("This build of sendspin-js has no Opus decoder.");',
    }));
  },
};

const result = await build({
  stdin: {
    contents: 'export { SendspinPlayer } from "@sendspin/sendspin-js";',
    resolveDir: fileURLToPath(new URL(".", import.meta.url)),
  },
  bundle: true,
  format: "esm",
  target: "es2020",
  minify: true,
  charset: "ascii",
  legalComments: "none",
  banner: {
    js: "/* @sendspin/sendspin-js (Apache-2.0) with @noble/ciphers, curves and hashes (MIT). See external/sendspin-js/VENDORED.md. */",
  },
  plugins: [withoutOpus],
  write: false,
});
const bundled = result.outputFiles[0].text;

if (process.argv.includes("--check")) {
  if ((await readFile(target, "utf8")) !== bundled) {
    console.error("sendspin.js is not what the packages in package-lock.json make: run npm run bundle");
    process.exit(1);
  }
} else {
  await writeFile(target, bundled);
  console.log(`sendspin.js: ${bundled.length} bytes`);
}
