// The switch in a build without Tracy's client (ICLFORGE_ENABLE_TRACY off): there is nothing to
// turn on, and the program can say so.
#include "profiling.hpp"

namespace iclforge::profiling {

void prepare() noexcept {}

Status status() noexcept { return {.state = State::kNotBuilt}; }

std::expected<Status, Error> turn_on(const Options& /*options*/) {
    return std::unexpected{Error::kNotBuilt};
}

void turn_off() noexcept {}

void finish() noexcept {}

}  // namespace iclforge::profiling
