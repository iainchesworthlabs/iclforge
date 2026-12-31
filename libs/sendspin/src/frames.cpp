#include "iclforge/sendspin/frames.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

namespace iclforge::inline v1::sendspin {

namespace {

constexpr std::uint8_t kFlagLast = 0x01;
constexpr std::uint8_t kFlagFirst = 0x02;
constexpr std::uint8_t kReservedFlagBits = 0xFC;

// Data bytes the first and the later frames hold.
constexpr std::size_t kFirstCapacity = kMaxFramePlaintext - 3;
constexpr std::size_t kLaterCapacity = kMaxFramePlaintext - 2;

}  // namespace

std::size_t frame_count(std::size_t message_bytes) {
    if (message_bytes <= kMaxFramePlaintext) {
        return 1;
    }
    const std::size_t data = message_bytes - 1;
    return 1 + ((data - kFirstCapacity) + kLaterCapacity - 1) / kLaterCapacity;
}

std::size_t write_frame(std::span<const std::uint8_t> message, std::size_t index,
                        std::span<std::uint8_t> frame) {
    if (message.empty() || frame.size() < kMaxFramePlaintext) {
        return 0;
    }
    const std::size_t frames = frame_count(message.size());
    if (index >= frames) {
        return 0;
    }
    if (frames == 1) {
        std::memcpy(frame.data(), message.data(), message.size());
        return message.size();
    }
    const std::span<const std::uint8_t> data = message.subspan(1);
    const bool first = index == 0;
    const bool last = index + 1 == frames;
    const std::size_t start = first ? 0 : kFirstCapacity + ((index - 1) * kLaterCapacity);
    const std::size_t length = std::min(first ? kFirstCapacity : kLaterCapacity, data.size() - start);

    std::size_t header = 0;
    frame[header++] = message_id::kFragment;
    frame[header++] = static_cast<std::uint8_t>((first ? kFlagFirst : 0U) | (last ? kFlagLast : 0U));
    if (first) {
        frame[header++] = message.front();
    }
    std::memcpy(frame.data() + header, data.data() + start, length);
    return header + length;
}

bool is_large_document(std::span<const std::uint8_t> message) {
    return message.size() > kRetainedMessageBytes && message.front() == message_id::kJson;
}

std::string_view describe(FrameError error) {
    switch (error) {
        case FrameError::kNone:
            return "no error";
        case FrameError::kEmpty:
            return "a frame with no plaintext";
        case FrameError::kTruncatedFragment:
            return "a fragment too short for its header";
        case FrameError::kReservedFlags:
            return "a fragment with reserved flag bits set";
        case FrameError::kFirstWhileInFlight:
            return "a new fragmented message while another is in flight";
        case FrameError::kContinuationWithNone:
            return "a later fragment with no fragmented message in flight";
        case FrameError::kInterleaved:
            return "an unfragmented message while a fragmented one is in flight";
        case FrameError::kBadOriginalId:
            return "a fragment whose original message ID is the fragment ID";
        case FrameError::kTooLarge:
            return "a reassembled message larger than the receiver allows";
    }
    return "unknown error";
}

void Reassembler::reset() {
    if (buffer_.capacity() > kRetainedMessageBytes) {
        // Whatever it held, the caller is dropping it: an error closes the connection.
        std::vector<std::uint8_t>().swap(buffer_);
    } else {
        buffer_.clear();
    }
    in_flight_ = false;
    delivered_ = false;
}

void Reassembler::recycle() {
    // buffer_ still holds the message that was delivered from it, ID first.
    if (is_large_document(buffer_)) {
        std::vector<std::uint8_t>().swap(buffer_);
    } else {
        buffer_.clear();
    }
}

Reassembler::Result Reassembler::fail(FrameError error) {
    reset();
    return {.error = error, .message = {}};
}

Reassembler::Result Reassembler::append(std::span<const std::uint8_t> data, bool last) {
    if (data.size() > max_ || buffer_.size() > max_ - data.size()) {
        return fail(FrameError::kTooLarge);
    }
    buffer_.insert(buffer_.end(), data.begin(), data.end());
    if (!last) {
        return {};
    }
    in_flight_ = false;
    delivered_ = true;
    return {.error = FrameError::kNone, .message = buffer_};
}

Reassembler::Result Reassembler::push(std::span<const std::uint8_t> frame) {
    if (delivered_) {
        recycle();
        delivered_ = false;
    }
    if (frame.empty()) {
        return fail(FrameError::kEmpty);
    }
    const std::uint8_t id = frame.front();

    if (id == message_id::kFragment) {
        if (frame.size() < 2) {
            return fail(FrameError::kTruncatedFragment);
        }
        const std::uint8_t flags = frame[1];
        if ((flags & kReservedFlagBits) != 0) {
            return fail(FrameError::kReservedFlags);
        }
        const bool last = (flags & kFlagLast) != 0;
        if ((flags & kFlagFirst) != 0) {
            if (in_flight()) {
                return fail(FrameError::kFirstWhileInFlight);
            }
            if (frame.size() < 3) {
                return fail(FrameError::kTruncatedFragment);
            }
            if (frame[2] == message_id::kFragment) {
                return fail(FrameError::kBadOriginalId);
            }
            in_flight_ = true;
            return append(frame.subspan(2), last);
        }
        if (!in_flight()) {
            return fail(FrameError::kContinuationWithNone);
        }
        return append(frame.subspan(2), last);
    }

    if (in_flight()) {
        return fail(FrameError::kInterleaved);
    }
    if (frame.size() > max_) {
        return fail(FrameError::kTooLarge);
    }
    return {.error = FrameError::kNone, .message = frame};
}

}  // namespace iclforge::sendspin
