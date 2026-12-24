**The npm package carries the compiled decode, AC-4 and TrueHD modules, in `wasm/`.** Before, it
had only the JavaScript around them, and each user had to build them. It also has the licence and the
notices of what the modules contain. `npm run check-package` packs it, installs it in an empty
project and runs it, and `npm publish` does that first. The package is still not published.
