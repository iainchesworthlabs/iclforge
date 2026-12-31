#pragma once

#include <pybind11/pybind11.h>

// The extension's four optional submodules, behind declarations so the one
// PYBIND11_MODULE body can register them without knowing whether they have
// anything to register.
//
// `ac3.signing`, `ac3.containers`, `ac3.ac4` and `ac3.lyrics` exist only when the configure
// that built this extension also built the libraries behind them - iclforge::ac3::signing,
// the matroska/mp4/mpegts trio, iclforge::ac4 and iclforge::lyrics (see
// bindings/python/CMakeLists.txt, and the options' comments in the root CMakeLists.txt).
// A trimmed developer build - codec only - still produces a working extension
// without them; the wheel build (bindings/python/pyproject.toml) turns every one of
// those targets ON, so a published wheel always carries the full surface.
//
// That used to be two `#ifdef ICLFORGE_PY_HAVE_*` blocks, about three hundred
// lines of them, inside bindings.cpp's module body. Each is now its own
// translation unit in a {present,absent} directory pair, selected by CMake on
// exactly the same condition that decides the compile definition did - which
// is how every other either/or in this repository is answered (see
// src/core/transform/{reference,stub}/, src/internal/avx2/none/,
// libs/ac3/tests/core/avx2/{present,absent}/ and tools/checks/check_platform_macros.ps1
// for the rule itself).
//
// `register_metadata` is the exception: it is not optional. It is here because it is also a
// translation unit of its own.
//
// The absent variants are not empty files: each registers nothing and says so.
// A caller reaching for ac3.signing in a build without it gets Python's own
// AttributeError on the missing submodule, exactly as before.

namespace iclforge::inline v1::python {

// Adds the bitstream metadata (bsi, mixing), the output stage's configuration, the concealment
// types, the variable-rate configuration and the metadata edits. The configuration classes of `m`
// refer to these types, so call this before them and after the enums and the exceptions.
void register_metadata(pybind11::module_& m);

// Adds the `signing` submodule to `m`, or does nothing in a build with no
// iclforge::ac3::signing behind it.
void register_signing(pybind11::module_& m);

// Adds the `containers` submodule to `m`, or does nothing in a build with no
// matroska/mp4/mpegts behind it.
void register_containers(pybind11::module_& m);

// Adds the `ac4` submodule to `m`, or does nothing in a build with no
// iclforge::ac4 behind it.
void register_ac4(pybind11::module_& m);

// Adds the `lyrics` submodule to `m`, or does nothing in a build with no
// iclforge::lyrics behind it (the minimum-footprint profiles leave it out).
void register_lyrics(pybind11::module_& m);

// Adds the `truehd` submodule to `m`, or does nothing in a build with no
// iclforge::truehd behind it (ICLFORGE_BUILD_TRUEHD off).
void register_truehd(pybind11::module_& m);

}  // namespace iclforge::python
