#pragma once

// objects' names were iclforge::oba and iclforge::emdf until the consolidation;
// they are iclforge::objects::oba and iclforge::objects::emdf, and the old names stay as aliases
// without a promise (docs/library/api-stability.md). Every header of the library includes this one.

namespace iclforge::inline v1::objects::oba {}
namespace iclforge::inline v1::objects::emdf {}

namespace iclforge::inline v1 {

namespace oba = objects::oba;
namespace emdf = objects::emdf;

}  // namespace iclforge
