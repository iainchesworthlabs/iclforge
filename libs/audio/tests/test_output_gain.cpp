#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

#include "iclforge/audio/output_gain.hpp"

// iclforge::audio::OutputGain (libs/audio/include/iclforge/audio/output_gain.hpp), which every
// monitor backend applies to what it takes from its queue.

using iclforge::audio::OutputGain;

TEST_CASE("output gain: unity leaves the samples as they are", "[audio][gain]") {
    OutputGain gain;
    const std::vector<float> samples{0.1F, -0.7F, 1.5F, 0.0F};
    std::vector<float> block = samples;
    gain.apply(block, 2);
    CHECK(block == samples);
}

TEST_CASE("output gain: a new gain is reached within one block, without a step", "[audio][gain]") {
    OutputGain gain;
    constexpr std::size_t kFrames = 100;
    gain.set(0.0F);
    std::vector<float> block(kFrames * 2, 1.0F);
    gain.apply(block, 2);
    float last = 1.0F;
    for (std::size_t frame = 0; frame < kFrames; ++frame) {
        // Both channels of a frame get one gain, and no frame moves more than its share.
        REQUIRE(block[frame * 2] == block[(frame * 2) + 1]);
        REQUIRE(std::abs(last - block[frame * 2]) < 0.011F);
        last = block[frame * 2];
    }
    CHECK(last == 0.0F);

    // From there on it is constant, and the way back starts where it stands.
    std::vector<float> after(kFrames * 2, 1.0F);
    gain.apply(after, 2);
    CHECK(after == std::vector<float>(kFrames * 2, 0.0F));
    gain.set(0.5F);
    std::vector<float> up(kFrames * 2, 1.0F);
    gain.apply(up, 2);
    CHECK(up.front() < 0.006F);
    CHECK(up.back() == 0.5F);
}

TEST_CASE("output gain: a stream that starts has its gain from the first frame", "[audio][gain]") {
    OutputGain gain;
    gain.set(0.25F);
    gain.settle();
    std::vector<float> block(8, 1.0F);
    gain.apply(block, 2);
    CHECK(block == std::vector<float>(8, 0.25F));
    // Nothing to apply it to is nothing done.
    gain.set(1.0F);
    gain.apply({}, 2);
    gain.apply(block, 0);
    CHECK(block == std::vector<float>(8, 0.25F));
}
