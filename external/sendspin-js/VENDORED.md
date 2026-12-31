# Vendored: sendspin-js

- Source: the npm package `@sendspin/sendspin-js` 6.1.0 (`github.com/Sendspin/sendspin-js`), with
  the packages it uses: `@noble/ciphers` 2.5.0, `@noble/curves` 2.5.2 and `@noble/hashes` 2.5.1.
- Licences: Apache-2.0 for sendspin-js, in `LICENSE` beside this file. MIT for the `@noble`
  packages, in `notices/licences/`.
- File: `sendspin.js`, made by `bundle.mjs` with esbuild. It has the player and all that it uses in
  one ES module. The software Opus decoder (`opus-encdec`) is not in it.

Hearth's player page (`apps/hearth/web`) loads this file. The build of Hearth compiles it in, so the
build does not need Node.

To update:

1. Change the version in `package.json`, and run `npm install`.
2. Run `npm run bundle`. Then examine `widen()` in `apps/hearth/web/page/speakers.js`, which uses
   parts of the player that are not in its interface.
3. Change the versions in this file. The notices of Hearth read them from `package-lock.json`.

CI runs `npm ci` and `npm run check`, which fails if `sendspin.js` is not what these packages make.
