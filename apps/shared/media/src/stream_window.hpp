#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "byte_source.hpp"

// A ByteSource read a window at a time, for a stream whose units are taken one after the other.

namespace iclforge::inline v1::apps {

// Where one unit lies in its stream.
struct CodedUnit {
    std::uint64_t offset = 0;
    std::uint32_t size = 0;

    [[nodiscard]] std::uint64_t end() const { return offset + size; }
};

// Bytes of a source, read a window at a time.
class StreamWindow {
   public:
    static constexpr std::size_t kDefaultWindowBytes = 256 * 1024;

    explicit StreamWindow(std::shared_ptr<ByteSource> source,
                          std::size_t window_bytes = kDefaultWindowBytes)
        : source_(std::move(source)), window_bytes_(window_bytes), size_(source_->size()) {}

    [[nodiscard]] std::uint64_t size() const { return size_; }

    // The `count` bytes at `offset`: fewer only at the end of the source, or where it cannot be
    // read. Valid until the next call. A count larger than the window makes the window that large.
    [[nodiscard]] std::span<const std::byte> view(std::uint64_t offset, std::size_t count);
    [[nodiscard]] std::span<const std::byte> view(const CodedUnit& unit) {
        return view(unit.offset, unit.size);
    }

   private:
    std::shared_ptr<ByteSource> source_;
    std::size_t window_bytes_;
    std::uint64_t size_;
    std::vector<std::byte> held_;
    std::uint64_t held_at_ = 0;
    std::size_t held_size_ = 0;
};

// A part of another source.
class SliceSource final : public ByteSource {
   public:
    SliceSource(std::shared_ptr<ByteSource> source, std::uint64_t offset, std::uint64_t size)
        : source_(std::move(source)), offset_(offset), size_(size) {}

    [[nodiscard]] std::uint64_t size() const override { return size_; }
    [[nodiscard]] std::size_t read(std::uint64_t offset, std::span<std::byte> out) override;

   private:
    std::shared_ptr<ByteSource> source_;
    std::uint64_t offset_;
    std::uint64_t size_;
};

// All of a source, in memory. For one that is known to be small.
[[nodiscard]] std::vector<std::byte> read_whole(ByteSource& source);

inline std::span<const std::byte> StreamWindow::view(std::uint64_t offset, std::size_t count) {
    if (offset >= size_) {
        return {};
    }
    count = static_cast<std::size_t>(std::min<std::uint64_t>(count, size_ - offset));
    if (offset < held_at_ || offset + count > held_at_ + held_size_) {
        const auto wanted = static_cast<std::size_t>(
            std::min<std::uint64_t>(std::max(window_bytes_, count), size_ - offset));
        if (held_.size() < wanted) {
            held_.resize(wanted);
        }
        held_at_ = offset;
        held_size_ = source_->read(offset, std::span<std::byte>(held_).first(wanted));
        count = std::min(count, held_size_);
    }
    return std::span<const std::byte>(held_).subspan(static_cast<std::size_t>(offset - held_at_),
                                                     count);
}

inline std::size_t SliceSource::read(std::uint64_t offset, std::span<std::byte> out) {
    if (offset >= size_) {
        return 0;
    }
    const auto count =
        static_cast<std::size_t>(std::min<std::uint64_t>(out.size(), size_ - offset));
    return source_->read(offset_ + offset, out.first(count));
}

inline std::vector<std::byte> read_whole(ByteSource& source) {
    std::vector<std::byte> bytes(static_cast<std::size_t>(source.size()));
    bytes.resize(source.read(0, bytes));
    return bytes;
}

}  // namespace iclforge::apps
