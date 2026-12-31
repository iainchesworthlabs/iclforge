#include "sample_aes.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>

#include "cenc/plausible.hpp"
#include "iclforge/base/crc16.hpp"
#include "iclforge/base/crypto/aes.hpp"
#include "iclforge/base/crypto/decryption_keys.hpp"

namespace iclforge::inline v1::containers::mpegts::detail {

namespace {

constexpr std::size_t kClearBytes = 16;
constexpr int kFramesToJudge = 3;
constexpr int kBlocksPerAudioFrame = 6;
// As far as the size and the block count go: the syncword to the first byte of fscod.
constexpr std::size_t kHeaderBytes = 6;

struct Syncframe {
    std::size_t bytes = 0;
    int blocks = 0;
    // Independent substream 0 (or AC-3), which is what the audio frames are counted by.
    bool leads = false;
};

[[nodiscard]] unsigned byte_at(std::span<const std::byte> data, std::size_t at) {
    return std::to_integer<unsigned>(data[at]);
}

// TS 102 366 Table 5.18: the size of an AC-3 syncframe.
[[nodiscard]] std::optional<std::size_t> ac3_frame_bytes(unsigned fscod, unsigned frmsizecod) {
    constexpr std::array<unsigned, 19> kKbps{32,  40,  48,  56,  64,  80,  96,  112, 128, 160,
                                             192, 224, 256, 320, 384, 448, 512, 576, 640};
    const std::size_t row = frmsizecod / 2;
    if (row >= kKbps.size()) {
        return std::nullopt;
    }
    // 1536 samples at the bit rate, in 16-bit words. At 44.1 kHz that is not a whole number, and
    // the low bit of frmsizecod says when the word above it is used.
    const std::size_t kbps = kKbps[row];
    switch (fscod) {
        case 0:
            return 2 * (2 * kbps);
        case 1:
            return 2 * ((kbps * 96'000 / 44'100) + (frmsizecod & 1U));
        case 2:
            return 2 * (3 * kbps);
        default:
            return std::nullopt;
    }
}

// The syncframe that starts at the first of `bytes`, which are at least kHeaderBytes.
[[nodiscard]] std::optional<Syncframe> read_syncframe(std::span<const std::byte> bytes) {
    constexpr unsigned kLastAc3Bsid = 10;
    constexpr unsigned kLastEac3Bsid = 16;
    constexpr unsigned kDependent = 1;
    constexpr std::array<int, 4> kBlocks{1, 2, 3, kBlocksPerAudioFrame};
    if (!containers::detail::starts_with_ac3_syncword(bytes)) {
        return std::nullopt;
    }
    const unsigned bsid = byte_at(bytes, 5) >> 3U;
    const unsigned fscod = byte_at(bytes, 4) >> 6U;
    if (bsid <= kLastAc3Bsid) {
        const auto size = ac3_frame_bytes(fscod, byte_at(bytes, 4) & 0x3FU);
        if (!size.has_value()) {
            return std::nullopt;
        }
        return Syncframe{.bytes = *size, .blocks = kBlocksPerAudioFrame, .leads = true};
    }
    if (bsid > kLastEac3Bsid) {
        return std::nullopt;
    }
    // TS 102 366 section E.1.2.2: strmtyp(2), substreamid(3), frmsiz(11), fscod(2), then fscod2 or
    // numblkscd(2). A reduced sample rate always has six blocks.
    const std::size_t words = (((byte_at(bytes, 2) & 0x07U) << 8U) | byte_at(bytes, 3)) + 1U;
    const unsigned numblkscd = (byte_at(bytes, 4) >> 4U) & 0x03U;
    if (2 * words < kHeaderBytes) {
        return std::nullopt;
    }
    return Syncframe{.bytes = 2 * words,
                     .blocks = fscod == 3 ? kBlocksPerAudioFrame : kBlocks[numblkscd],
                     .leads = (byte_at(bytes, 2) >> 6U) != kDependent &&
                              ((byte_at(bytes, 2) >> 3U) & 0x07U) == 0};
}

}  // namespace

SampleAesDecryptor::SampleAesDecryptor(const base::crypto::DecryptionKeys::SampleAes& keys)
    : keys_{keys}, chain_{keys.iv} {}

void SampleAesDecryptor::decrypt(std::span<std::byte> bytes, std::size_t size) {
    const auto frame = bytes.first(std::min(bytes.size(), size));
    // A frame that the IV starts shows whether the key and the IV are the right ones. The others
    // only show the key: a wrong IV spoils one block, in the first frame of its chain.
    bool starts_chain = false;
    if (const auto header = read_syncframe(frame); header.has_value() && header->leads) {
        if (blocks_ >= kBlocksPerAudioFrame) {
            blocks_ = 0;
        }
        if (blocks_ == 0) {
            chain_ = keys_.iv;
            starts_chain = true;
        }
        blocks_ += header->blocks;
    }
    if (frame.size() <= kClearBytes) {
        return;
    }
    base::crypto::aes128_cbc_decrypt(keys_.cipher, chain_, frame.subspan(kClearBytes));
    if (starts_chain && frame.size() == size && size >= 2 * kClearBytes) {
        // Over all of a syncframe but its syncword the CRC comes to zero (A/52 section 7.10.1).
        constexpr std::size_t kSyncwordBytes = 2;
        const bool good = base::crc16(frame.subspan(kSyncwordBytes)) == 0;
        failures_in_a_row_ = good ? 0 : failures_in_a_row_ + 1;
        passed_ = passed_ || good;
    }
}

void SampleAesDecryptor::give_out(std::span<const std::byte> frames, const PayloadFn& on_payload) {
    if (!passed_) {
        held_.insert(held_.end(), frames.begin(), frames.end());
        return;
    }
    if (!held_.empty()) {
        on_payload(std::exchange(held_, {}));
    }
    on_payload(frames);
}

void SampleAesDecryptor::payload(std::span<const std::byte> bytes, const PayloadFn& on_payload) {
    if (lost_ && !containers::detail::starts_with_ac3_syncword(bytes)) {
        return;
    }
    if (lost_) {
        lost_ = false;
        blocks_ = 0;
    }
    pending_.insert(pending_.end(), bytes.begin(), bytes.end());
    std::size_t at = 0;
    const std::span<std::byte> all{pending_};
    while (all.size() - at >= kHeaderBytes) {
        const auto header = read_syncframe(all.subspan(at));
        if (!header.has_value()) {
            lost_ = true;  // bytes went missing before this
            break;
        }
        if (all.size() - at < header->bytes) {
            break;
        }
        decrypt(all.subspan(at), header->bytes);
        at += header->bytes;
    }
    if (at != 0) {
        give_out(all.first(at), on_payload);
    }
    pending_.erase(pending_.begin(),
                   lost_ ? pending_.end() : pending_.begin() + static_cast<std::ptrdiff_t>(at));
}

void SampleAesDecryptor::finish(const PayloadFn& on_payload) {
    auto rest = std::exchange(pending_, {});
    if (lost_ || rest.empty()) {
        return;
    }
    if (rest.size() >= kHeaderBytes) {
        // More than `rest` has: payload() took every whole frame.
        const auto header = read_syncframe(rest);
        decrypt(rest, header.has_value() ? header->bytes : rest.size());
    }
    if (failures_in_a_row_ == 0 || passed_) {
        on_payload(rest);
    }
}

bool SampleAesDecryptor::wrong_key(bool at_end) const {
    return failures_in_a_row_ >= kFramesToJudge || (at_end && failures_in_a_row_ > 0 && !passed_);
}

}  // namespace iclforge::containers::mpegts::detail
