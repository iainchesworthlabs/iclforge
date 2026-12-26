#include "iclforge/decode_heap.hpp"

#include <catch2/catch_test_macros.hpp>

namespace {

using iclforge::CodedShape;
using iclforge::decode_heap_bytes;
using iclforge::DecodeHeapCheck;

constexpr CodedShape kAc3Wide{.eac3 = false, .channels = 6};
constexpr CodedShape kStereo{.eac3 = true, .channels = 2};
constexpr CodedShape kWide{.eac3 = true, .channels = 6};
constexpr CodedShape kSevenOne{.eac3 = true, .channels = 6, .dependents = 1};

}  // namespace

TEST_CASE("a wider E-AC-3 stream asks for more heap", "[device][decode-heap]") {
    CHECK(decode_heap_bytes(kAc3Wide) < decode_heap_bytes(kStereo));
    CHECK(decode_heap_bytes(kStereo) < decode_heap_bytes(kWide));
    CHECK(decode_heap_bytes(kWide) < decode_heap_bytes(kSevenOne));
}

TEST_CASE("a stream is refused when its decode does not fit", "[device][decode-heap]") {
    DecodeHeapCheck check;
    CHECK_FALSE(check.admits(kWide, decode_heap_bytes(kWide) - 1));
    CHECK(check.admits(kWide, decode_heap_bytes(kWide)));
}

TEST_CASE("an admitted stream is not measured again while it plays", "[device][decode-heap]") {
    DecodeHeapCheck check;
    REQUIRE(check.admits(kWide, 200000));
    // The decoder has its memory now, so little is free.
    CHECK(check.admits(kWide, 10000));
    CHECK(check.admits(kStereo, 10000));
}

TEST_CASE("a wider unit later asks only for the difference", "[device][decode-heap]") {
    DecodeHeapCheck check;
    REQUIRE(check.admits(kStereo, 120000));
    const std::size_t more = decode_heap_bytes(kWide) - decode_heap_bytes(kStereo);
    CHECK_FALSE(check.admits(kWide, more - 1));
    CHECK(check.admits(kWide, more));
}
