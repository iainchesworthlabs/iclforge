#include <catch2/catch_test_macros.hpp>

#include <array>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

#include "iclforge/base/boxed_optional.hpp"

namespace {

using iclforge::base::BoxedOptional;

struct Small {
    int a = 1;
};
struct Large {
    std::array<int, 100> a{};
    std::vector<int> b{};
};
struct Holder {
    int before = 0;
    BoxedOptional<Large> value{};
    int after = 0;
};

static_assert(sizeof(BoxedOptional<Small>) == sizeof(BoxedOptional<Large>));
static_assert(std::is_nothrow_move_constructible_v<BoxedOptional<Large>>);

}  // namespace

TEST_CASE("a BoxedOptional starts empty and takes and gives up a value", "[base][boxed]") {
    BoxedOptional<Small> value;
    CHECK_FALSE(value.has_value());
    CHECK_FALSE(static_cast<bool>(value));
    value = Small{.a = 4};
    REQUIRE(value.has_value());
    CHECK(value->a == 4);
    value.emplace().a = 5;
    CHECK((*value).a == 5);
    value = std::nullopt;
    CHECK_FALSE(value.has_value());
    value.emplace();
    CHECK(value->a == 1);
    value.reset();
    CHECK_FALSE(value.has_value());
}

TEST_CASE("a copy of a BoxedOptional has a value of its own", "[base][boxed]") {
    Holder first{.before = 1, .value = Large{.a = {}, .b = {1, 2}}, .after = 2};
    Holder second = first;
    second.value->b.push_back(3);
    CHECK(first.value->b == std::vector{1, 2});
    CHECK(second.value->b == std::vector{1, 2, 3});

    first = second;
    CHECK(first.value->b == std::vector{1, 2, 3});
    const Holder& same = first;
    first = same;
    REQUIRE(first.value.has_value());
    CHECK(first.value->b == std::vector{1, 2, 3});

    const Holder moved = std::move(first);
    CHECK(moved.value->b == std::vector{1, 2, 3});
    second = Holder{};
    CHECK_FALSE(second.value.has_value());
}
