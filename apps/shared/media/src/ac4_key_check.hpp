#pragma once

#include <cstddef>
#include <span>
#include <string>

#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/containers/mp4/reader.hpp"

namespace iclforge::inline v1::apps {

// Watches the samples of a protected AC-4 track as they are decrypted. Nothing in a raw AC-4 frame
// is fixed, so the MP4 reader cannot tell that a key is wrong, as it can for the other codecs: the
// frames' tables of contents show it. The reader knows no codec, so the check is here.
class Ac4KeyCheck {
public:
    void add(std::span<const std::byte> sample) {
        const bool good = iclforge::ac4::parse_raw_frame(sample).has_value();
        failures_in_a_row_ = good ? 0 : failures_in_a_row_ + 1;
        passed_ = passed_ || good;
        failed_ = failed_ || failures_in_a_row_ >= kFramesToJudge;
    }

    // To ask once the last sample is in.
    [[nodiscard]] bool failed() const { return failed_ || (failures_in_a_row_ > 0 && !passed_); }

private:
    static constexpr int kFramesToJudge = 3;
    int failures_in_a_row_ = 0;
    bool passed_ = false;
    bool failed_ = false;
};

// What a person is told when it failed.
[[nodiscard]] inline std::string ac4_key_error(const containers::mp4::Protection& protection) {
    return "the AC-4 track is protected (" + containers::mp4::describe(protection) +
           "), and the decryption key given for it is not the right one";
}

}  // namespace iclforge::apps
