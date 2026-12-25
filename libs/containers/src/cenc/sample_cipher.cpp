#include "cenc/sample_cipher.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "iclforge/base/crypto/aes.hpp"

namespace iclforge::containers::detail::cenc {

namespace {

using base::crypto::Aes128;
using base::crypto::Aes128Ctr;
using base::crypto::aes128_cbc_decrypt;
using base::crypto::AesBlock;
using base::crypto::kAesBlockBytes;

struct Subsample {
    std::size_t clear = 0;
    std::size_t encrypted = 0;
};

[[nodiscard]] Subsample read_subsample(std::span<const std::byte> map, std::size_t index) {
    const auto entry = map.subspan(index * kSubsampleBytes, kSubsampleBytes);
    const auto at = [&entry](std::size_t i) { return std::to_integer<std::size_t>(entry[i]); };
    return Subsample{.clear = (at(0) << 8U) | at(1),
                     .encrypted = (at(2) << 24U) | (at(3) << 16U) | (at(4) << 8U) | at(5)};
}

// Calls fn with each run of encrypted whole blocks in a protected range: the first `crypt` of every
// `crypt` + `skip` blocks. A last run that the range cuts short is still encrypted, as far as it
// has whole blocks. Without a pattern to follow, every whole block is one run.
template <typename Fn>
void for_each_encrypted_run(std::span<std::byte> range, Pattern pattern, const Fn& fn) {
    const std::size_t whole = range.size() / kAesBlockBytes * kAesBlockBytes;
    if (pattern.crypt == 0 || pattern.skip == 0) {
        fn(range.first(whole));
        return;
    }
    const std::size_t crypt = pattern.crypt * kAesBlockBytes;
    const std::size_t skip = pattern.skip * kAesBlockBytes;
    for (std::size_t at = 0; at < whole;) {
        const std::size_t run = std::min(crypt, whole - at);
        fn(range.subspan(at, run));
        at += run + std::min(skip, whole - at - run);
    }
}

// Calls fn with each protected range of the sample: the ones the map gives, or the whole sample.
template <typename Fn>
void for_each_range(std::span<const std::byte> map, std::span<std::byte> sample, const Fn& fn) {
    if (map.empty()) {
        fn(sample);
        return;
    }
    std::size_t at = 0;
    for (std::size_t i = 0; i < map.size() / kSubsampleBytes; ++i) {
        const Subsample part = read_subsample(map, i);
        fn(sample.subspan(at + part.clear, part.encrypted));
        at += part.clear + part.encrypted;
    }
}

[[nodiscard]] bool map_fits(std::span<const std::byte> map, std::size_t sample_bytes) {
    std::size_t left = sample_bytes;
    for (std::size_t i = 0; i < map.size() / kSubsampleBytes; ++i) {
        const Subsample part = read_subsample(map, i);
        if (part.clear > left || part.encrypted > left - part.clear) {
            return false;
        }
        left -= part.clear + part.encrypted;
    }
    return true;
}

}  // namespace

Scheme scheme_of(std::string_view scheme_type) {
    if (scheme_type == "cenc") {
        return Scheme::kCenc;
    }
    if (scheme_type == "cbc1") {
        return Scheme::kCbc1;
    }
    if (scheme_type == "cens") {
        return Scheme::kCens;
    }
    if (scheme_type == "cbcs") {
        return Scheme::kCbcs;
    }
    return Scheme::kUnknown;
}

bool decrypt_sample(Scheme scheme, const Aes128& key, const AesBlock& iv, Pattern pattern,
                    std::span<const std::byte> subsamples, std::span<std::byte> sample) {
    if (!map_fits(subsamples, sample.size())) {
        return false;
    }
    // A sample with no subsample map has every whole block encrypted, whatever pattern the track
    // states: the standard keeps patterns for the ranges of subsamples (its clauses "whole-block
    // full sample encryption" and "pattern encryption" are separate), and GPAC and FFmpeg read it
    // so. Shaka Packager applies the pattern.
    const Pattern used = subsamples.empty() ? Pattern{} : pattern;
    switch (scheme) {
        case Scheme::kCenc: {
            // The key stream runs through the protected ranges as if they were one, in the middle
            // of a block if a range ends there.
            Aes128Ctr stream{key, iv};
            for_each_range(subsamples, sample,
                           [&stream](std::span<std::byte> range) { stream.apply(range); });
            return true;
        }
        case Scheme::kCens: {
            // Only encrypted blocks count, through all the ranges of the sample.
            Aes128Ctr stream{key, iv};
            for_each_range(subsamples, sample, [&stream, used](std::span<std::byte> range) {
                for_each_encrypted_run(range, used, [&stream](std::span<std::byte> run) {
                    stream.apply(run);
                });
            });
            return true;
        }
        case Scheme::kCbc1: {
            AesBlock chain = iv;
            for_each_range(subsamples, sample, [&key, &chain](std::span<std::byte> range) {
                aes128_cbc_decrypt(key, chain, range);
            });
            return true;
        }
        case Scheme::kCbcs:
            for_each_range(subsamples, sample, [&key, &iv, used](std::span<std::byte> range) {
                AesBlock chain = iv;
                for_each_encrypted_run(range, used, [&key, &chain](std::span<std::byte> run) {
                    aes128_cbc_decrypt(key, chain, run);
                });
            });
            return true;
        case Scheme::kUnknown:
            break;
    }
    return false;
}

}  // namespace iclforge::containers::detail::cenc
