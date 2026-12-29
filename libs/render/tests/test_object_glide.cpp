// ObjectGlide (render/object_glide.hpp) and LayoutRenderer::render_with(): the gains of an object
// that moves inside a block, and a block whose objects are heard beside its bed.

#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <span>
#include <vector>

#include "iclforge/objects/oamd.hpp"
#include "iclforge/render/layout.hpp"
#include "iclforge/render/object_glide.hpp"
#include "iclforge/render/render.hpp"

namespace {

using Catch::Approx;
using iclforge::render::LayoutRenderer;
using iclforge::render::ObjectGlide;
using iclforge::render::OutputLayout;
using Location = iclforge::base::Location;

// `slots` slots of `samples` samples at `value`, and the spans a mix takes.
struct Slots {
    Slots(std::size_t slots, std::size_t samples, float value = 0.0F)
        : data(slots, std::vector<float>(samples, value)) {
        for (std::vector<float>& slot : data) {
            spans.emplace_back(slot);
        }
    }
    std::vector<std::vector<float>> data;
    std::vector<std::span<float>> spans;
};

ObjectGlide::Gains gains(float first, float second) {
    ObjectGlide::Gains out{};
    out[0] = first;
    out[1] = second;
    return out;
}

}  // namespace

TEST_CASE("an object's gains move in a straight line and stay where the ramp ends",
          "[render][glide]") {
    const std::vector<float> ones(8, 1.0F);
    Slots out(3, 8);
    ObjectGlide glide;
    glide.set(gains(1.0F, 0.0F));
    glide.mix(std::span(ones).first(2), out.spans, 0);
    glide.move_to(gains(0.0F, 0.5F), 4);
    glide.mix(std::span(ones).subspan(2), out.spans, 2);
    const std::array<float, 8> first{1.0F, 1.0F, 0.75F, 0.5F, 0.25F, 0.0F, 0.0F, 0.0F};
    const std::array<float, 8> second{0.0F, 0.0F, 0.125F, 0.25F, 0.375F, 0.5F, 0.5F, 0.5F};
    for (std::size_t k = 0; k < 8; ++k) {
        CAPTURE(k);
        CHECK(out.data[0][k] == first[k]);
        CHECK(out.data[1][k] == second[k]);
        CHECK(out.data[2][k] == 0.0F);
    }
}

TEST_CASE("a ramp of no samples takes effect at once, and one cut short goes on from where it was",
          "[render][glide]") {
    const std::vector<float> ones(4, 1.0F);
    Slots out(2, 4);
    ObjectGlide glide;
    glide.move_to(gains(0.5F, 0.0F), 0);
    glide.mix(std::span(ones).first(1), out.spans, 0);
    CHECK(out.data[0][0] == 0.5F);
    glide.move_to(gains(1.0F, 0.0F), 4);
    glide.mix(std::span(ones).first(2), out.spans, 1);
    CHECK(out.data[0][2] == 0.75F);
    glide.move_to(gains(0.75F, 1.0F), 1);
    glide.mix(std::span(ones).first(1), out.spans, 3);
    CHECK(out.data[0][3] == 0.75F);
    CHECK(out.data[1][3] == 1.0F);
}

TEST_CASE("the blocks a ramp is mixed in do not change its samples", "[render][glide]") {
    std::vector<float> signal(512);
    for (std::size_t k = 0; k < signal.size(); ++k) {
        signal[k] = static_cast<float>(static_cast<int>(k * 37 % 101) - 50) / 50.0F;
    }
    const auto play = [&](std::size_t block) {
        Slots out(2, signal.size());
        ObjectGlide glide;
        glide.set(gains(0.3F, 0.9F));
        glide.move_to(gains(0.8F, 0.1F), 301);
        for (std::size_t at = 0; at < signal.size(); at += block) {
            glide.mix(std::span(signal).subspan(at, block), out.spans, at);
        }
        return out.data;
    };
    const auto whole = play(512);
    CHECK(play(256) == whole);
    CHECK(play(32) == whole);
    CHECK(play(1) == whole);
}

TEST_CASE("a gain asked for alone is the gain the renderer sets", "[render][glide]") {
    const OutputLayout layout = *OutputLayout::parse("5.1.4");
    LayoutRenderer renderer{layout};
    iclforge::objects::oba::DisplayObject object;
    object.position = {.x = 0.2, .y = 0.7, .z = 0.4};
    object.gain_db = -3.0;
    const LayoutRenderer::SlotGains alone = renderer.gains_of(object);
    renderer.set_objects(std::span(&object, 1));
    for (std::size_t slot = 0; slot < layout.slots(); ++slot) {
        CHECK(alone[slot] == renderer.object_gain(0, slot));
    }
    object.active = false;
    CHECK(renderer.gains_of(object) == LayoutRenderer::SlotGains{});

    for (const Location where : {Location::kLeft, Location::kLfe, Location::kLw, Location::kLrs}) {
        iclforge::base::Layout bed;
        bed.items[0] = where;
        bed.count = 1;
        renderer.set_bed(bed);
        const LayoutRenderer::SlotGains at = renderer.gains_at(where);
        for (std::size_t slot = 0; slot < layout.slots(); ++slot) {
            CHECK(at[slot] == renderer.bed_gain(0, slot));
        }
    }
}

TEST_CASE("objects beside a bed are summed with it, before the small speakers' bass is moved",
          "[render][glide]") {
    const std::vector<float> bed_audio(256, 0.25F);
    const std::vector<float> object_audio(256, 0.5F);
    const std::array<std::span<const float>, 1> channels{std::span(bed_audio)};
    iclforge::base::Layout bed;
    bed.items[0] = Location::kLeft;
    bed.count = 1;
    const iclforge::render::PcmBlock block{.index = 0,
                                           .blocks = 0,
                                           .channels = channels,
                                           .objects = {},
                                           .object_indices = {},
                                           .object_metadata = nullptr};
    const auto add = [&](std::size_t n, std::span<const std::span<float>> slots) {
        REQUIRE(n == 256);
        for (std::size_t k = 0; k < n; ++k) {
            slots[0][k] += object_audio[k];
        }
    };

    const OutputLayout large = *OutputLayout::parse("5.1");
    LayoutRenderer plain{large};
    plain.set_bed(bed);
    Slots out(large.slots(), 256, 9.0F);  // the mix replaces what is there
    plain.render_with(block, 256, 0.5F, out.spans, add);
    CHECK(out.data[0][100] == Approx(0.375F));
    CHECK(out.data[1][100] == 0.0F);

    // No channels at all: objects alone.
    const iclforge::render::PcmBlock empty{.index = 0,
                                           .blocks = 0,
                                           .channels = {},
                                           .objects = {},
                                           .object_indices = {},
                                           .object_metadata = nullptr};
    plain.set_bed({});
    plain.render_with(empty, 256, 1.0F, out.spans, add);
    CHECK(out.data[0][100] == Approx(0.5F));

    // A constant is bass: the small speaker keeps ever less of it and the LFE gets the rest.
    const OutputLayout small = *OutputLayout::parse("L:small,R,C,LFE");
    LayoutRenderer managed{small};
    managed.set_bed(bed);
    Slots room(small.slots(), 256);
    for (int i = 0; i < 40; ++i) {
        managed.render_with(block, 256, 1.0F, room.spans, add);
    }
    CHECK(room.data[0][255] == Approx(0.0F).margin(1e-3));
    CHECK(room.data[3][255] == Approx(0.75F).margin(5e-3));
}
