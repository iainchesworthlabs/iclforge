#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

#include "iclforge/containers/iec61937/mat.hpp"

// iclforge::containers::iec61937::unwrap_mat_stream and MatPacker
// (libs/containers/src/iec61937/mat.cpp).
//
// The carrier is, by definition, something that came off a wire: an HDMI capture or a file somebody
// saved from one. Everything the unwrap acts on is self-declared: the preamble that picks the word
// order, the three code words, and the 12-bit length at the head of each access unit, which is
// the number a naive parser would hand to a copy. A unit may run over a code word or a burst's end,
// so that number is not bounded by where the unit starts.
//
// Three things are driven. The unwrap itself. The units it returns, wrapped again: each is a unit
// by the packer's own test, whatever its timing says, so the second wrap has to succeed and its
// unwrap has to return the same units. And the packer fed the input as a single access unit, which
// it must either refuse or hold.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    namespace mat = iclforge::containers::iec61937;
    const std::span<const std::byte> carrier{reinterpret_cast<const std::byte*>(data), size};

    const auto units = mat::unwrap_mat_stream(carrier);
    if (units && !units->empty()) {
        std::vector<std::span<const std::byte>> views;
        views.reserve(units->size());
        for (const auto& unit : *units) {
            views.emplace_back(unit);
        }
        const auto again = mat::wrap_mat_stream(views);
        if (!again) {
            std::abort();
        }
        const auto back = mat::unwrap_mat_stream(*again);
        if (!back || *back != *units) {
            std::abort();
        }
    }

    mat::MatPacker packer;
    if (packer.push(carrier) && packer.pending() != 1) {
        std::abort();
    }
    (void)packer.flush();
    return 0;
}
