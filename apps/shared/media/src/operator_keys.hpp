#pragma once

#include <memory>
#include <mutex>
#include <utility>

#include "iclforge/base/crypto/decryption_keys.hpp"

// The decryption keys that the person at this program has given it, for every protected file it
// opens: one set for the process, as a file can be opened from any command, page or queue. The
// container input (container_input.hpp, container_stream.hpp) asks here, so that no caller of it
// has to carry keys, and none can forget to.

namespace iclforge::inline v1::apps {

namespace detail {

struct OperatorKeys {
    std::mutex mutex;
    std::shared_ptr<const base::crypto::DecryptionKeys> keys;
};

inline OperatorKeys& operator_keys_store() {
    static OperatorKeys store;
    return store;
}

}  // namespace detail

// Null when none were given: a protected file is then refused with an error that says so.
[[nodiscard]] inline std::shared_ptr<const base::crypto::DecryptionKeys> operator_keys() {
    detail::OperatorKeys& store = detail::operator_keys_store();
    const std::scoped_lock lock{store.mutex};
    return store.keys;
}

// Replaces the set. A file that is being read goes on with the keys it was opened with.
inline void set_operator_keys(std::shared_ptr<const base::crypto::DecryptionKeys> keys) {
    detail::OperatorKeys& store = detail::operator_keys_store();
    const std::scoped_lock lock{store.mutex};
    store.keys = std::move(keys);
}

}  // namespace iclforge::apps
