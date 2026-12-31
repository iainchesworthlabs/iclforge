#include "file_source.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>

// Last, as in native_log_sink.cpp.
#include <windows.h>

namespace iclforge::inline v1::hearth {

namespace {

// Not a std::ifstream: the runtime opens one without FILE_SHARE_DELETE, and Windows then refuses to
// delete or rename the file until it is closed.
class FileSource final : public apps::ByteSource {
public:
    FileSource(const std::string& path, std::uint64_t size)
        : file_(CreateFileW(std::filesystem::path(path).c_str(), GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)),
          size_(size) {}

    ~FileSource() override {
        if (ok()) {
            CloseHandle(file_);
        }
    }

    [[nodiscard]] bool ok() const { return file_ != INVALID_HANDLE_VALUE; }

    [[nodiscard]] std::uint64_t size() const override { return size_; }

    [[nodiscard]] std::size_t read(std::uint64_t offset, std::span<std::byte> out) override {
        if (offset >= size_) {
            return 0;
        }
        // One ReadFile takes a 32-bit count, and may give fewer bytes than asked.
        constexpr std::size_t kMostAtOnce = std::size_t{1} << 30;
        std::size_t done = 0;
        while (done < out.size()) {
            const std::uint64_t at = offset + done;
            OVERLAPPED where{};
            where.Offset = static_cast<DWORD>(at & 0xFFFF'FFFFU);
            where.OffsetHigh = static_cast<DWORD>(at >> 32U);
            DWORD got = 0;
            // The end of the file is a failure too, ERROR_HANDLE_EOF.
            if (ReadFile(file_, out.data() + done,
                         static_cast<DWORD>(std::min(out.size() - done, kMostAtOnce)), &got,
                         &where) == 0 ||
                got == 0) {
                break;
            }
            done += got;
        }
        return done;
    }

private:
    HANDLE file_;
    std::uint64_t size_;
};

}  // namespace

std::shared_ptr<apps::ByteSource> open_file_source(const std::string& path, std::uint64_t size) {
    auto file = std::make_shared<FileSource>(path, size);
    return file->ok() ? file : nullptr;
}

}  // namespace iclforge::hearth
