#pragma once

#include <cstddef>
#include <type_traits>

#include "iclforge/ac4/decoder/executor.hpp"

// fn(index, lane) for each index below `count`: through the executor
// (iclforge/ac4/decoder/executor.hpp) where it has a second lane to give, and in order on the
// calling thread, as lane 0, where not. The iterations must not touch each other's data: the
// decoded PCM is the same either way, bit for bit.

namespace iclforge::inline v1::ac4::detail {

// The loop of run_lanes(), one copy for all callers. The body of a caller's loop is thus in the
// image once, for one lane and for more.
void run_indices(Executor* executor, std::size_t count, Executor::Task body, void* context);

template <typename Fn>
void run_lanes(Executor* executor, std::size_t count, Fn&& fn) {
    using F = std::remove_reference_t<Fn>;
    run_indices(
        executor, count,
        [](void* context, std::size_t index, std::size_t lane) {
            (*static_cast<F*>(context))(index, lane);
        },
        &fn);
}

}  // namespace iclforge::ac4::detail
