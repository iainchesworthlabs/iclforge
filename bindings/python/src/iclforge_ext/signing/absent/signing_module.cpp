#include "optional_modules.hpp"

// The variant of the `ac3.signing` submodule compiled when this configure did
// not build iclforge::ac3::signing - see optional_modules.hpp for the pair, and
// bindings/python/CMakeLists.txt for the selection.
//
// Registers nothing, deliberately. `ac3.signing` is simply absent from the
// module, so a caller reaching for it gets Python's own AttributeError, which
// is what the `#ifdef ICLFORGE_PY_HAVE_SIGNING` this replaced also produced -
// the behaviour is unchanged, only where the decision is written down.

namespace iclforge::inline v1::python {

void register_signing(pybind11::module_& /*m*/) {}

}  // namespace iclforge::python
