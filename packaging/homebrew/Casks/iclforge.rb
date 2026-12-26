# Homebrew Cask for forge-gui, iclforge's Qt6 GUI front end.
#
# A Cask, not a Formula, is the right shape here: forge-gui ships as a prebuilt
# .app bundle inside each release's DragNDrop .dmg (cmake/Packaging.cmake),
# not as something a user builds from source - the same reasoning
# Formula/iclforge.rb's own header comment and packaging/homebrew/README.md
# already gave for deferring this file. Formula/iclforge.rb stays the
# CLI-only, build-from-source package (ICLFORGE_BUILD_CLI=ON); this Cask is
# the GUI-only, prebuilt-binary package - two independent installs, matching
# Homebrew's own Formula-vs-Cask split (build-from-source end-user tool vs.
# bundled .app), not a replacement for the Formula.
#
# Staged here (packaging/homebrew/Casks/iclforge.rb), the same way the Formula
# was, for validation against a real release, and copied into the live
# personal tap (iainchesworthlabs/homebrew-iclforge) as Casks/iclforge.rb after
# each bump - see packaging/homebrew/README.md.
#
# v0.8.0-beta.2 was the first tagged release whose macos-llvm leg builds
# ICLFORGE_BUILD_GUI=ON (see docs/platforms/macos.md#gui-on-macos), so it was
# the first release whose iclforge-*-Darwin.dmg actually contained
# forge-gui.app. **Every release tag** needs the same follow-up update "Every
# release tag" in docs/releasing.md#homebrew-formula-and-cask already
# documents for the sibling Formula: bump version, recompute sha256 from
# that release's own iclforge-*-Darwin.dmg, validate locally, then copy into
# the tap.
#
# DR8: the .dmg this Cask installs is universal (arm64 + x86_64) as of the
# release that added .github/workflows/_build.yml's package-macos-universal
# job - arm64-macos-llvm was the only vcpkg triplet macOS CI built against
# before that; x64-macos-llvm is now its sibling, built for real on GitHub's
# macos-15-intel runner (native Intel hardware, not Rosetta) and lipo-merged
# with the arm64 build's own install tree rather than either one shipping
# alone. No `depends_on arch:` line any more for exactly that reason - the
# same .dmg installs on both architectures.
cask "iclforge" do
  version "0.14.0-beta.1"
  # Pinned from the release's actual .dmg asset (GitHub's own reported digest
  # for iclforge-<MAJOR.MINOR.PATCH>-Darwin.dmg - the same CPACK_PACKAGE_CHECKSUM
  # SHA512 cmake/Packaging.cmake also computes and publishes alongside it,
  # just a different digest algorithm; Homebrew Casks pin sha256). If
  # `brew install` reports a mismatch, trust brew's reported hash over this
  # one and update it here.
  sha256 "9efd2df44216b12d0a0d5ad96beb265378f5cf4cabbb9b3c2b8f6ee2417e6b2f"

  # CPack's dmg filename carries only MAJOR.MINOR.PATCH
  # (cmake/Packaging.cmake's CPACK_PACKAGE_FILE_NAME), dropping any
  # "-beta.N" pre-release suffix the git tag itself carries - the same split
  # Formula/iclforge.rb's install block works around for the source tarball
  # (there via DERIVED_VERSION_OVERRIDE=v#{version}), just read the other
  # way here since the Cask consumes a prebuilt filename instead of naming
  # its own.
  #
  # Not version.major_minor_patch: that keeps the pre-release word and gives "0.11.0-beta".
  dmg_version = version.to_s.split("-").first

  url "https://github.com/iainchesworthlabs/iclforge/releases/download/v#{version}/iclforge-#{dmg_version}-Darwin.dmg"
  name "forge-gui"
  desc "GUI to encode, decode, play and check AC-3, E-AC-3 and AC-4 streams"
  homepage "https://github.com/iainchesworthlabs/iclforge"

  # No `depends_on arch:` restriction (DR8): the .dmg is a universal binary,
  # lipo-merged from a real arm64 build (macos-llvm, Apple Silicon) and a
  # real x86_64 build (macos-llvm-x64, GitHub's native-Intel macos-15-intel
  # runner) by .github/workflows/_build.yml's package-macos-universal job -
  # see that job's own header for how, and docs/platforms/macos.md for the
  # verified-in-CI-only caveat that still applies to both architectures now.
  #
  # cmake/toolchains/macos.llvm.toolchain.cmake pins CMAKE_OSX_DEPLOYMENT_TARGET
  # to 14.4 (Sonoma), the floor of the Qt 6.12 the apps are built against -
  # see that file's own comment. A cask can only name a macOS release, not a
  # point release, so 14.0-14.3 pass this check and then meet macOS's own
  # "requires macOS 14.4 or later" at launch.
  depends_on macos: :sonoma

  app "forge-gui.app"

  caveats <<~EOS
    Apple did not sign or notarize forge-gui. The release files have a GPG
    signature and Sigstore provenance, but macOS does not use these. macOS
    blocks the app when you open it for the first time. To open it, go to
    System Settings > Privacy & Security and select "Open Anyway", or run:
      xattr -dr com.apple.quarantine "#{appdir}/forge-gui.app"
    An automatic test installs and starts this app on a Mac. There is no
    recorded test of its sound on a Mac.
    See docs/platforms/macos.md in the iclforge repository.
  EOS
end
