#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

#include "iclforge/truehd/core/format.hpp"
#include "truehd_wav_layout.hpp"

using iclforge::apps::truehd_wav_layout;
using iclforge::truehd::Channel;

using Layout = std::vector<Channel>;
using Order = std::vector<std::size_t>;

TEST_CASE("the WAV of a TrueHD stream has its channels in the order of the mask's bits",
          "[truehd][wav]") {
    const auto five_one = truehd_wav_layout(
        Layout{Channel::kL, Channel::kR, Channel::kC, Channel::kLfe, Channel::kLs, Channel::kRs},
        6);
    CHECK(five_one.mask == 0x60F);
    CHECK(five_one.order == Order{0, 1, 2, 3, 4, 5});

    // The stream has the side pair before the back pair; a 7.1 WAV has them the other way about.
    const auto seven_one =
        truehd_wav_layout(Layout{Channel::kL, Channel::kR, Channel::kC, Channel::kLfe, Channel::kLs,
                                 Channel::kRs, Channel::kLrs, Channel::kRrs},
                          8);
    CHECK(seven_one.mask == 0x63F);
    CHECK(seven_one.order == Order{0, 1, 2, 3, 6, 7, 4, 5});

    const auto seven = truehd_wav_layout(Layout{Channel::kL, Channel::kR, Channel::kC, Channel::kLs,
                                                Channel::kRs, Channel::kLrs, Channel::kRrs},
                                         7);
    CHECK(seven.mask == 0x637);
    CHECK(seven.order == Order{0, 1, 2, 5, 6, 3, 4});

    const auto rear_centre =
        truehd_wav_layout(Layout{Channel::kL, Channel::kR, Channel::kC, Channel::kLfe, Channel::kLs,
                                 Channel::kRs, Channel::kCs},
                          7);
    CHECK(rear_centre.mask == 0x70F);
    CHECK(rear_centre.order == Order{0, 1, 2, 3, 6, 4, 5});
}

TEST_CASE("a TrueHD layout that a channel mask cannot say keeps the stream's order",
          "[truehd][wav]") {
    // The wide pair has no bit.
    const auto wide =
        truehd_wav_layout(Layout{Channel::kL, Channel::kR, Channel::kC, Channel::kLfe, Channel::kLs,
                                 Channel::kRs, Channel::kLw, Channel::kRw},
                          8);
    CHECK(wide.mask == 0);
    CHECK(wide.order == Order{0, 1, 2, 3, 4, 5, 6, 7});

    // Object channels have no speakers.
    const auto objects = truehd_wav_layout(Layout{}, 3);
    CHECK(objects.mask == 0);
    CHECK(objects.order == Order{0, 1, 2});
}
