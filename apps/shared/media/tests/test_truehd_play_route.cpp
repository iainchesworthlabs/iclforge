#include <catch2/catch_test_macros.hpp>

#include "truehd_play_route.hpp"

// How `forge play` sends a TrueHD stream to an output (truehd_play_route.hpp), held without one.

using iclforge::apps::truehd_play_route;
using iclforge::apps::truehd_presentation_for_output;
using iclforge::apps::TruehdPlayFacts;
using iclforge::apps::TruehdPlayRoute;

namespace {

// A 5.1 TrueHD stream at 48 kHz on an HDMI receiver that takes everything.
constexpr TruehdPlayFacts kReceiver{.mat_carriage = true,
                                    .channels = 6,
                                    .sample_rate = 48000,
                                    .takes_mat = true,
                                    .takes_ac3 = true,
                                    .takes_pcm = true,
                                    .pcm_channels = 8,
                                    .follow = true};

}  // namespace

TEST_CASE("a TrueHD stream is passed through where the output opens the link", "[truehd][play]") {
    CHECK(truehd_play_route(kReceiver) == TruehdPlayRoute::kPassthrough);
    auto facts = kReceiver;
    facts.follow = false;
    CHECK(truehd_play_route(facts) == TruehdPlayRoute::kPassthrough);
}

TEST_CASE("MLP has no MAT carriage and is decoded", "[truehd][play]") {
    auto facts = kReceiver;
    facts.mat_carriage = false;
    CHECK(truehd_play_route(facts) == TruehdPlayRoute::kDecodePcm);
}

TEST_CASE("without passthrough the stream stays lossless where PCM has the channels",
          "[truehd][play]") {
    auto facts = kReceiver;
    facts.takes_mat = false;
    CHECK(truehd_play_route(facts) == TruehdPlayRoute::kDecodePcm);
    SECTION("an output that does not state its channels is given PCM") {
        facts.pcm_channels = 0;
        CHECK(truehd_play_route(facts) == TruehdPlayRoute::kDecodePcm);
    }
    SECTION("a stereo stream loses nothing on a stereo link") {
        facts.channels = 2;
        facts.pcm_channels = 2;
        CHECK(truehd_play_route(facts) == TruehdPlayRoute::kDecodePcm);
    }
}

TEST_CASE("AC-3 carries a surround programme over a link whose PCM is stereo", "[truehd][play]") {
    auto facts = kReceiver;
    facts.takes_mat = false;
    facts.pcm_channels = 2;
    CHECK(truehd_play_route(facts) == TruehdPlayRoute::kTranscodeAc3);
    SECTION("but not above 48 kHz, which AC-3 has no rate for") {
        facts.sample_rate = 96000;
        CHECK(truehd_play_route(facts) == TruehdPlayRoute::kDecodePcm);
    }
    SECTION("and it is the last route on an output with no PCM") {
        facts.channels = 2;
        facts.takes_pcm = false;
        CHECK(truehd_play_route(facts) == TruehdPlayRoute::kTranscodeAc3);
        facts.takes_ac3 = false;
        CHECK(truehd_play_route(facts) == TruehdPlayRoute::kUnavailable);
    }
}

TEST_CASE("follow=off allows passthrough and nothing else", "[truehd][play]") {
    auto facts = kReceiver;
    facts.takes_mat = false;
    facts.follow = false;
    CHECK(truehd_play_route(facts) == TruehdPlayRoute::kUnavailable);
}

TEST_CASE("an output with fewer channels is given the stream's own downmix", "[truehd][play]") {
    // 7.1 with its 5.1 and stereo presentations.
    CHECK(truehd_presentation_for_output(2, 6, 8, 8) == 0);
    CHECK(truehd_presentation_for_output(2, 6, 8, 6) == 6);
    CHECK(truehd_presentation_for_output(2, 6, 8, 2) == 2);
    CHECK(truehd_presentation_for_output(2, 6, 8, 4) == 2);
    // 5.1.
    CHECK(truehd_presentation_for_output(2, 6, 0, 6) == 0);
    CHECK(truehd_presentation_for_output(2, 6, 0, 2) == 2);
    // Stereo: nothing smaller to choose.
    CHECK(truehd_presentation_for_output(2, 0, 0, 1) == 0);
    // An output that does not say.
    CHECK(truehd_presentation_for_output(2, 6, 8, 0) == 0);
}
