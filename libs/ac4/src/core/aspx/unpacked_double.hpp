#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <utility>

// Double arithmetic on operands that stay unpacked between the steps, for a processor that has no
// double. Each function rounds as IEEE 754 does, to nearest and to even, so its value is the one
// that the double type gives. For values far from the ends of a double's range, and finite.

namespace iclforge::inline v1::ac4::detail::aspx {

// A finite double as its integer mantissa, in [2^52, 2^53) or 0, and the power of two it counts in.
struct UnpackedDouble {
    std::uint64_t mantissa = 0;
    std::int32_t exponent = 0;
    bool negative = false;
};

[[nodiscard]] inline UnpackedDouble unpack(double value) noexcept {
    if (value == 0.0) {
        return {};
    }
    int exponent = 0;
    const double fraction = std::frexp(std::abs(value), &exponent);  // in [0.5, 1)
    return {.mantissa = static_cast<std::uint64_t>(std::ldexp(fraction, 53)),
            .exponent = exponent - 53,
            .negative = value < 0.0};
}

// `mantissa`, rounded up if the bits below it, `rest` of 2^32, say so. `more` is whether there are
// others below those.
[[nodiscard]] inline UnpackedDouble rounded(std::uint64_t mantissa, std::uint32_t rest, bool more,
                                            std::int32_t exponent, bool negative) noexcept {
    constexpr std::uint32_t kHalf = 0x80000000U;
    if (rest > kHalf || (rest == kHalf && (more || (mantissa & 1U) != 0))) {
        ++mantissa;
        if (mantissa == std::uint64_t{1} << 53U) {
            mantissa >>= 1U;
            ++exponent;
        }
    }
    return {.mantissa = mantissa, .exponent = exponent, .negative = negative};
}

// a times y, where `bits` is the pattern of a normal float.
[[nodiscard]] inline UnpackedDouble times(const UnpackedDouble& a, std::uint32_t bits) noexcept {
    if (a.mantissa == 0) {
        return {};
    }
    const std::uint32_t y = (bits & 0x7FFFFFU) | 0x800000U;
    const std::int32_t y_exponent = static_cast<std::int32_t>((bits >> 23U) & 0xFFU) - 150;
    // 53 bits by 24: 76 or 77 bits, of which `top` has all but the lowest 32.
    const std::uint64_t low = (a.mantissa & 0xFFFFFFFFU) * y;
    const std::uint64_t top = (a.mantissa >> 32U) * y + (low >> 32U);
    const auto bottom = static_cast<std::uint32_t>(low);
    const unsigned up = (top >> 44U) != 0 ? 8U : 9U;
    return rounded((top << up) | (bottom >> (32U - up)), bottom << up, false,
                   a.exponent + y_exponent + 32 - static_cast<std::int32_t>(up),
                   a.negative != ((bits >> 31U) != 0));
}

[[nodiscard]] inline UnpackedDouble plus(UnpackedDouble a, UnpackedDouble b) noexcept {
    if (a.mantissa == 0) {
        return b;
    }
    if (b.mantissa == 0) {
        return a;
    }
    if (a.exponent < b.exponent || (a.exponent == b.exponent && a.mantissa < b.mantissa)) {
        std::swap(a, b);
    }
    // Ten bits below the mantissas, whose lowest also stands for all that the shift drops.
    constexpr unsigned kBelow = 10;
    const auto shift = static_cast<std::uint32_t>(a.exponent - b.exponent);
    const std::uint64_t larger = a.mantissa << kBelow;
    std::uint64_t smaller = b.mantissa << kBelow;
    if (shift >= 64) {
        smaller = 1;
    } else if (shift != 0) {
        const bool dropped = (smaller << (64U - shift)) != 0;
        smaller = (smaller >> shift) | (dropped ? 1U : 0U);
    }
    std::uint64_t sum = a.negative == b.negative ? larger + smaller : larger - smaller;
    if (sum == 0) {
        return {};
    }
    std::int32_t exponent = a.exponent;
    if ((sum >> 63U) != 0) {
        sum = (sum >> 1U) | (sum & 1U);
        ++exponent;
    } else {
        const int up = std::countl_zero(sum) - 1;
        sum <<= static_cast<unsigned>(up);
        exponent -= up;
    }
    return rounded(sum >> kBelow, static_cast<std::uint32_t>(sum) << (32U - kBelow), false,
                   exponent, a.negative);
}

// a times b as a double, and that as a float.
[[nodiscard]] inline float float_product(const UnpackedDouble& a,
                                         const UnpackedDouble& b) noexcept {
    if (a.mantissa == 0 || b.mantissa == 0) {
        return 0.0F;
    }
    const std::uint64_t a_low = a.mantissa & 0xFFFFFFFFU;
    const std::uint64_t a_high = a.mantissa >> 32U;
    const std::uint64_t b_low = b.mantissa & 0xFFFFFFFFU;
    const std::uint64_t b_high = b.mantissa >> 32U;
    // 105 or 106 bits: `top` has all but the lowest 64.
    const std::uint64_t low = a_low * b_low;
    const std::uint64_t middle = a_low * b_high + a_high * b_low + (low >> 32U);
    const std::uint64_t top = a_high * b_high + (middle >> 32U);
    const auto next = static_cast<std::uint32_t>(middle);
    const unsigned up = (top >> 41U) != 0 ? 11U : 12U;
    const UnpackedDouble product = rounded(
        (top << up) | (next >> (32U - up)), next << up, static_cast<std::uint32_t>(low) != 0,
        a.exponent + b.exponent + 64 - static_cast<std::int32_t>(up), a.negative != b.negative);
    // The float's 24 bits, and its exponent field where it is a normal one.
    constexpr unsigned kDropped = 53 - 24;
    const std::int32_t field = product.exponent + static_cast<std::int32_t>(kDropped) + 150;
    if (field < 1 || field > 253) {
        const double value = std::ldexp(static_cast<double>(product.mantissa), product.exponent);
        return static_cast<float>(product.negative ? -value : value);
    }
    auto mantissa = static_cast<std::uint32_t>(product.mantissa >> kDropped);
    const auto rest = static_cast<std::uint32_t>(product.mantissa) << (32U - kDropped);
    if (rest > 0x80000000U || (rest == 0x80000000U && (mantissa & 1U) != 0)) {
        ++mantissa;  // into the exponent field where it carries, as the format is made for
    }
    return std::bit_cast<float>((product.negative ? 0x80000000U : 0U) +
                                (static_cast<std::uint32_t>(field - 1) << 23U) + mantissa);
}

}  // namespace iclforge::ac4::detail::aspx
