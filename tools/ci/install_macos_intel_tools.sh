#!/usr/bin/env bash
# Installs LLVM, ffmpeg, Ninja and ccache on an Intel Mac runner.
#
# Homebrew makes no binary packages for Intel Macs any more, so `brew install llvm` compiles LLVM,
# which takes longer than the limit of the job. This takes:
#   - LLVM from the last Intel package that Homebrew made, which its registry still has. It is
#     installed as `brew install llvm` installs it, because cmake/toolchains/
#     macos.llvm.toolchain.cmake looks for it there.
#   - ffmpeg, Ninja and ccache from conda-forge. Only these programs go on the PATH, and not the
#     other libraries and programs of their environment, which a build could find by mistake.
#
# LLVM thus stays at this version here, while the Apple Silicon job takes the current one. When the
# code needs a later LLVM, conda-forge has one, or the x86_64 half can be built on Apple Silicon.
set -euo pipefail

LLVM_VERSION=23.1.0
LLVM_SHA256=0b0168dc611a9d77aaa62d094178297f8a861d647cc59c43a5dc3f76bd6eb7b2
# The version that this LLVM links.
Z3_VERSION=5.1.0
Z3_SHA256=c425f32bab80691b5f38e709fbe2c66de6cec21c393128829eab1b80bd0d98c1
MICROMAMBA=micromamba-2.10.0-1.tar.bz2
MICROMAMBA_SHA256=535116f6c9ef426f43ca9500615954951fc6f0664f98d43f0d20bc02d6ee8acf

work="$RUNNER_TEMP/intel-tools"
bin="$work/bin"
mkdir -p "$bin"

fetch() { # fetch <url> <sha256> <file> [curl arguments]
  local url="$1" sha256="$2" file="$3"
  shift 3
  curl -fsSL --proto '=https' --retry 5 --retry-all-errors "$@" -o "$file" "$url"
  echo "$sha256  $file" | shasum -a 256 -c -
}

export HOMEBREW_NO_AUTO_UPDATE=1 HOMEBREW_NO_INSTALL_CLEANUP=1 HOMEBREW_NO_INSTALLED_DEPENDENTS_CHECK=1
install_bottle() { # install_bottle <formula> <version> <sha256>
  local formula="$1" version="$2" sha256="$3" bottle token
  bottle="$work/$formula--$version.sonoma.bottle.tar.gz"
  # Anyone gets this token: the registry asks for one also where a package is public.
  curl -fsSL --proto '=https' --retry 5 -o "$work/token.json" \
    "https://ghcr.io/token?service=ghcr.io&scope=repository:homebrew/core/$formula:pull"
  token="$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["token"])' "$work/token.json")"
  fetch "https://ghcr.io/v2/homebrew/core/$formula/blobs/sha256:$sha256" "$sha256" "$bottle" \
    -H "Authorization: Bearer $token"
  # Homebrew would compile the dependencies. The runner image has them, all but Z3.
  brew install --ignore-dependencies "$bottle"
  rm "$bottle"
}
install_bottle z3 "$Z3_VERSION" "$Z3_SHA256"
install_bottle llvm "$LLVM_VERSION" "$LLVM_SHA256"
llvm_prefix="$(brew --prefix llvm)"
"$llvm_prefix/bin/clang++" --version

fetch "https://conda.anaconda.org/conda-forge/osx-64/$MICROMAMBA" "$MICROMAMBA_SHA256" "$work/micromamba.tar.bz2"
tar -xjf "$work/micromamba.tar.bz2" -C "$work" bin/micromamba
mv "$bin/micromamba" "$work/micromamba"
"$work/micromamba" create --yes --quiet --root-prefix "$work/mamba" --name tools \
  --override-channels --channel conda-forge "ffmpeg=9.1.*" "ninja=1.13.*" "ccache=4.*"
for tool in ffmpeg ffprobe ninja ccache; do
  # A script and not a link, so that the program finds its libraries from its own directory.
  printf '#!/bin/sh\nexec "%s" "$@"\n' "$work/mamba/envs/tools/bin/$tool" > "$bin/$tool"
  chmod +x "$bin/$tool"
done
"$bin/ffmpeg" -version | head -1
"$bin/ninja" --version
"$bin/ccache" --version | head -1

printf '%s\n' "$llvm_prefix/bin" "$bin" >> "$GITHUB_PATH"
