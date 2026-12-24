#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <span>
#include <vector>

#include "iclforge/objects/motion.hpp"
#include "iclforge/objects/reduce.hpp"

// iclforge/objects/reduce.hpp: more sources than objects, mixed into the ones that are nearest.

namespace oba = iclforge::objects::oba;
using Catch::Matchers::WithinAbs;

namespace {

constexpr std::size_t kBlock = 1536;
constexpr std::uint32_t kRate = 48000;

struct Scene {
    std::vector<oba::ObjectPath> paths;
    std::vector<std::vector<float>> audio;
    std::vector<bool> is_bed;

    void add(std::vector<oba::Keyframe> keyframes, std::vector<float> pcm, bool bed = false) {
        auto path = oba::KeyframePath::create(std::move(keyframes));
        REQUIRE(path.has_value());
        paths.emplace_back(std::move(*path));
        audio.push_back(std::move(pcm));
        is_bed.push_back(bed);
    }

    [[nodiscard]] std::vector<std::span<const float>> pcm() const {
        return {audio.begin(), audio.end()};
    }

    [[nodiscard]] oba::ReducedObjects reduce(std::size_t most) const {
        const auto spans = pcm();
        auto out = oba::reduce_objects(paths, spans, is_bed, {.max_objects = most});
        REQUIRE(out.has_value());
        return std::move(*out);
    }
};

std::vector<float> tone(double hz, double level, std::size_t blocks = 8) {
    std::vector<float> out(blocks * kBlock);
    for (std::size_t n = 0; n < out.size(); ++n) {
        out[n] = static_cast<float>(
            level * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(n) / kRate));
    }
    return out;
}

double magnitude(std::span<const float> pcm, double hz) {
    double re = 0.0;
    double im = 0.0;
    for (std::size_t n = 0; n < pcm.size(); ++n) {
        const double phase = 2.0 * std::numbers::pi * hz * static_cast<double>(n) / kRate;
        re += static_cast<double>(pcm[n]) * std::cos(phase);
        im += static_cast<double>(pcm[n]) * std::sin(phase);
    }
    return 2.0 * std::hypot(re, im) / static_cast<double>(pcm.size());
}

// The object that carries most of a tone.
std::size_t carrier(const oba::ReducedObjects& out, double hz, std::size_t from = 0,
                    std::size_t count = std::numeric_limits<std::size_t>::max()) {
    std::size_t best = 0;
    double loudest = -1.0;
    for (std::size_t c = 0; c < out.pcm.size(); ++c) {
        const auto all = std::span<const float>{out.pcm[c]};
        const double level = magnitude(all.subspan(from, std::min(count, all.size() - from)), hz);
        if (level > loudest) {
            loudest = level;
            best = c;
        }
    }
    return best;
}

double distance(const oba::Position& a, const oba::Position& b) {
    return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
}

double block_time(std::size_t blocks) {
    return static_cast<double>(blocks * kBlock) / kRate;
}

}  // namespace

TEST_CASE("sources that fit come back unchanged", "[objects][reduce]") {
    Scene scene;
    scene.add({{.position = {.x = 0.2, .y = 0.3, .z = 0.4}, .gain = 0.5}}, tone(440.0, 0.3));
    scene.add({{.position = {.x = 0.8}}}, tone(660.0, 0.3, 4));
    const auto out = scene.reduce(2);
    REQUIRE(out.paths.size() == 2);
    CHECK(out.pcm[0] == scene.audio[0]);
    CHECK(out.paths[0].evaluate(0.0).gain == 0.5);
    CHECK(out.paths[0].evaluate(0.0).position.z == 0.4);
    // The shorter source is silent past its end, so that every object is of one length.
    CHECK(out.pcm[1].size() == out.pcm[0].size());
    CHECK(out.sources == std::vector<std::vector<std::size_t>>{{0}, {1}});
    CHECK(out.mean_displacement == 0.0);
}

TEST_CASE("the reduced objects sum to the sources at their own gains", "[objects][reduce]") {
    // Twenty sources that cross the room at different speeds and gains, so that they regroup.
    Scene scene;
    for (std::size_t i = 0; i < 20; ++i) {
        const double phase = static_cast<double>(i) / 20.0;
        scene.add({{.time_s = 0.0, .position = {.x = phase, .y = 1.0 - phase}, .gain = 0.2 + phase},
                   {.time_s = 0.3 + 0.1 * phase,
                    .position = {.x = 1.0 - phase, .y = std::fmod(phase * 7.0, 1.0), .z = phase},
                    .gain = 1.0 - 0.5 * phase}},
                  tone(200.0 + 91.0 * static_cast<double>(i), 0.1, 20), i < 5);
    }
    const auto out = scene.reduce(6);
    REQUIRE(out.paths.size() == 6);

    std::size_t regroups = 0;
    for (std::size_t i = 0; i < 20; ++i) {
        std::size_t homes = 0;
        for (const auto& sources : out.sources) {
            homes += static_cast<std::size_t>(std::ranges::count(sources, i));
        }
        CHECK(homes >= 1);
        regroups += homes - 1;
    }
    CHECK(regroups > 0);  // or this says nothing about the cross-fade

    double worst = 0.0;
    std::vector<double> gain_start(20);
    for (std::size_t i = 0; i < 20; ++i) {
        gain_start[i] = scene.paths[i].evaluate(0.0).gain;
    }
    for (std::size_t k = 0; k < 20; ++k) {
        std::vector<double> gain_end(20);
        for (std::size_t i = 0; i < 20; ++i) {
            gain_end[i] = scene.paths[i].evaluate(block_time(k + 1)).gain;
        }
        for (std::size_t n = 0; n < kBlock; ++n) {
            const double f = static_cast<double>(n + 1) / static_cast<double>(kBlock);
            double wanted = 0.0;
            double got = 0.0;
            for (std::size_t i = 0; i < 20; ++i) {
                wanted += std::lerp(gain_start[i], gain_end[i], f) *
                          static_cast<double>(scene.audio[i][k * kBlock + n]);
            }
            for (std::size_t c = 0; c < out.pcm.size(); ++c) {
                got += out.paths[c].evaluate(0.0).gain *
                       static_cast<double>(out.pcm[c][k * kBlock + n]);
            }
            worst = std::max(worst, std::abs(wanted - got));
        }
        gain_start = gain_end;
    }
    CHECK(worst < 1.0e-5);
}

TEST_CASE("sources in the same place share an object and the others keep their own",
          "[objects][reduce]") {
    Scene scene;
    const std::array<oba::Position, 4> places{{{.x = 0.0, .y = 0.0, .z = 0.0},
                                               {.x = 1.0, .y = 0.0, .z = 0.0},
                                               {.x = 0.5, .y = 1.0, .z = 0.0},
                                               {.x = 0.5, .y = 0.5, .z = 1.0}}};
    for (std::size_t i = 0; i < 12; ++i) {
        scene.add({{.position = places[i % 4]}},
                  tone(300.0 + 100.0 * static_cast<double>(i), 0.05));
    }
    const auto out = scene.reduce(4);
    REQUIRE(out.paths.size() == 4);
    for (const auto& sources : out.sources) {
        REQUIRE(sources.size() == 3);
        CHECK(sources[1] == sources[0] + 4);
        CHECK(sources[2] == sources[0] + 8);
    }
    for (std::size_t i = 0; i < 4; ++i) {
        const auto c = carrier(out, 300.0 + 100.0 * static_cast<double>(i));
        CHECK(distance(out.paths[c].evaluate(0.1).position, places[i]) < 1.0e-9);
    }
    CHECK_THAT(out.mean_displacement, WithinAbs(0.0, 1.0e-9));
}

TEST_CASE("a shared object sits nearer its louder source, and nearer a bed channel",
          "[objects][reduce]") {
    const auto shared_x = [](double left_level, double right_level, bool left_is_bed) {
        Scene scene;
        scene.add({{.position = {.x = 0.4, .y = 0.0}}}, tone(300.0, left_level), left_is_bed);
        scene.add({{.position = {.x = 0.6, .y = 0.0}}}, tone(500.0, right_level));
        scene.add({{.position = {.x = 0.5, .y = 1.0}}}, tone(700.0, 0.2));
        const auto out = scene.reduce(2);
        return out.paths[carrier(out, 300.0)].evaluate(0.1).position.x;
    };
    CHECK_THAT(shared_x(0.2, 0.2, false), WithinAbs(0.5, 1.0e-3));
    CHECK(shared_x(0.4, 0.02, false) < 0.45);
    CHECK(shared_x(0.02, 0.4, false) > 0.55);
    CHECK(shared_x(0.2, 0.2, true) < 0.45);
}

TEST_CASE("a silent source does not pull the object it shares", "[objects][reduce]") {
    Scene scene;
    scene.add({{.position = {.x = 0.3, .y = 0.0}}}, tone(300.0, 0.2));
    scene.add(
        {{.position = {.x = 0.6, .y = 0.0}, .size = {.width = 1.0, .depth = 1.0, .height = 1.0}}},
        std::vector<float>(8 * kBlock, 0.0F));
    scene.add({{.position = {.x = 0.5, .y = 1.0}}}, tone(700.0, 0.2));
    const auto out = scene.reduce(2);
    const auto placed = out.paths[carrier(out, 300.0)].evaluate(0.1);
    CHECK_THAT(placed.position.x, WithinAbs(0.3, 1.0e-3));
    // Exactly a point: any other size costs the metadata 15 bits a block to say nothing.
    CHECK(placed.size.is_point());
}

TEST_CASE("a source that starts later has its object in place before it sounds",
          "[objects][reduce]") {
    // Three objects, three sources from the start; a fourth far from them all starts at block 4.
    Scene scene;
    scene.add({{.position = {.x = 0.0, .y = 0.0}}}, tone(300.0, 0.2, 10));
    scene.add({{.position = {.x = 0.1, .y = 0.0}}}, tone(500.0, 0.2, 10));
    scene.add({{.position = {.x = 1.0, .y = 0.0}}}, tone(700.0, 0.2, 10));
    auto late = tone(900.0, 0.2, 10);
    std::fill_n(late.begin(), 4 * kBlock, 0.0F);
    scene.add({{.position = {.x = 0.5, .y = 1.0, .z = 1.0}}}, std::move(late));
    const auto out = scene.reduce(3);
    const auto c = carrier(out, 900.0);
    const oba::Position place{.x = 0.5, .y = 1.0, .z = 1.0};
    CHECK(distance(out.paths[c].evaluate(block_time(4)).position, place) < 1.0e-3);
    CHECK(distance(out.paths[c].evaluate(block_time(8)).position, place) < 1.0e-3);
    // And from its first sample it is whole in that one object.
    const auto first = std::span<const float>{out.pcm[c]}.subspan(4 * kBlock, kBlock);
    CHECK_THAT(magnitude(first, 900.0), WithinAbs(0.2, 0.01));
}

TEST_CASE("a source that changes object is faded across", "[objects][reduce]") {
    // Constant samples, so that any step in an object's signal is the reduction's own.
    Scene scene;
    const std::vector<float> steady(20 * kBlock, 0.2F);
    scene.add({{.position = {.x = 0.0, .y = 0.0}}}, steady);
    scene.add({{.position = {.x = 1.0, .y = 0.0}}}, steady);
    scene.add({{.time_s = 0.0, .position = {.x = 0.0, .y = 0.0}},
               {.time_s = block_time(20), .position = {.x = 1.0, .y = 0.0}}},
              steady);
    const auto out = scene.reduce(2);
    for (std::size_t c = 0; c < 2; ++c) {
        REQUIRE(std::ranges::count(out.sources[c], std::size_t{2}) == 1);  // it did change
        float step = 0.0F;
        for (std::size_t n = 1; n < out.pcm[c].size(); ++n) {
            step = std::max(step, std::abs(out.pcm[c][n] - out.pcm[c][n - 1]));
        }
        CHECK(static_cast<double>(step) < 1.01 * 0.2 / static_cast<double>(kBlock) + 1.0e-6);
    }
}

TEST_CASE("sources between two objects do not hop from one to the other", "[objects][reduce]") {
    // The middle source sways about the midpoint of the two others by less than the threshold.
    Scene scene;
    scene.add({{.position = {.x = 0.2, .y = 0.0}}}, tone(300.0, 0.2, 40));
    scene.add({{.position = {.x = 0.8, .y = 0.0}}}, tone(500.0, 0.2, 40));
    std::vector<oba::Keyframe> sway;
    for (std::size_t k = 0; k <= 40; ++k) {
        sway.push_back({.time_s = block_time(k),
                        .position = {.x = 0.5 + (k % 2 == 0 ? 0.005 : -0.005), .y = 0.0}});
    }
    scene.add(std::move(sway), tone(700.0, 0.2, 40));
    const auto out = scene.reduce(2);
    std::size_t homes = 0;
    for (const auto& sources : out.sources) {
        homes += static_cast<std::size_t>(std::ranges::count(sources, std::size_t{2}));
    }
    CHECK(homes == 1);
}

TEST_CASE("sources that a renderer treats differently are kept apart first", "[objects][reduce]") {
    // All four in one place: what separates them is that two are held to the screen speakers.
    Scene scene;
    for (std::size_t i = 0; i < 4; ++i) {
        oba::Keyframe k{.position = {.x = 0.5, .y = 0.0}};
        k.zone = i % 2 == 0 ? oba::ZoneConstraint::kScreenOnly : oba::ZoneConstraint::kNone;
        scene.add({k}, tone(300.0 + 200.0 * static_cast<double>(i), 0.1));
    }
    const auto out = scene.reduce(2);
    const auto screen = carrier(out, 300.0);
    CHECK(out.sources[screen] == std::vector<std::size_t>{0, 2});
    CHECK(out.paths[screen].evaluate(0.1).zone == oba::ZoneConstraint::kScreenOnly);
    CHECK(out.paths[1 - screen].evaluate(0.1).zone == oba::ZoneConstraint::kNone);
}

TEST_CASE("a mix past full scale is brought under it and the gain says by how much",
          "[objects][reduce]") {
    Scene scene;
    for (std::size_t i = 0; i < 4; ++i) {
        scene.add({{.position = {.x = 0.5, .y = 0.0}}}, tone(300.0, 0.8));
    }
    const auto out = scene.reduce(1);
    const auto peak = std::ranges::max(out.pcm[0]);
    CHECK(peak <= 1.0F);
    const double gain = out.paths[0].evaluate(0.1).gain;
    const double db = 20.0 * std::log10(gain);
    CHECK_THAT(db, WithinAbs(std::round(db), 1.0e-9));
    CHECK_THAT(magnitude(out.pcm[0], 300.0) * gain, WithinAbs(3.2, 0.01));
}

TEST_CASE("a damaged source does not reach the others", "[objects][reduce]") {
    constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
    Scene scene;
    scene.add({{.position = {.x = 0.0, .y = 0.0}}}, tone(300.0, 0.2));
    scene.add({{.position = {.x = 1.0, .y = 0.0}}}, tone(500.0, 0.2));
    scene.add({{.position = {.x = kNan, .y = kNan, .z = kNan}, .gain = kNan}}, tone(700.0, 0.2));
    const auto out = scene.reduce(2);
    for (std::size_t c = 0; c < 2; ++c) {
        const auto place = out.paths[c].evaluate(0.1).position;
        CHECK(std::isfinite(place.x));
        CHECK(std::isfinite(place.y));
        CHECK(std::ranges::all_of(out.pcm[c], [](float s) { return std::isfinite(s); }));
    }
}

TEST_CASE("reduce_objects refuses what it cannot answer for", "[objects][reduce]") {
    Scene scene;
    scene.add({{}}, tone(300.0, 0.2));
    const auto spans = scene.pcm();
    CHECK(oba::reduce_objects({}, {}, {}).error() == oba::ReduceError::kNoObjects);
    CHECK(oba::reduce_objects(scene.paths, {}, {false}).error() == oba::ReduceError::kSizeMismatch);
    CHECK(oba::reduce_objects(scene.paths, spans, {}).error() == oba::ReduceError::kSizeMismatch);
    CHECK(oba::reduce_objects(scene.paths, spans, {false}, {.max_objects = 0}).error() ==
          oba::ReduceError::kBadOptions);
    CHECK(oba::reduce_objects(scene.paths, spans, {false}, {.block_samples = 0}).error() ==
          oba::ReduceError::kBadOptions);
}

TEST_CASE("more sources than objects and no audio at all still gives objects that hold still",
          "[objects][reduce]") {
    Scene scene;
    for (std::size_t i = 0; i < 3; ++i) {
        scene.add({{}}, {});
    }
    const auto out = scene.reduce(2);
    CHECK(out.paths.size() == 2);
    CHECK(out.pcm[0].empty());
    CHECK(out.mean_displacement == 0.0);
}
