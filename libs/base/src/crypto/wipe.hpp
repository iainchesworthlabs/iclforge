#pragma once

#include <cstddef>
#include <vector>

// Overwriting a key before its memory is given back. A plain fill of a buffer that is about to be
// freed is a store the compiler may leave out; a write through a volatile pointer is not.

namespace iclforge::inline v1::base::crypto {

inline void wipe(void* memory, std::size_t bytes) noexcept {
    volatile auto* p = static_cast<volatile unsigned char*>(memory);
    for (std::size_t i = 0; i < bytes; ++i) {
        p[i] = 0;
    }
}

inline void wipe(std::vector<std::byte>& bytes) noexcept {
    wipe(bytes.data(), bytes.size());
}

}  // namespace iclforge::base::crypto
