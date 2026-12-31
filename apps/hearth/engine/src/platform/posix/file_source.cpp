#include "file_source.hpp"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <ios>
#include <memory>
#include <span>
#include <string>

namespace iclforge::inline v1::hearth {

namespace {

class FileSource final : public apps::ByteSource {
public:
    FileSource(const std::string& path, std::uint64_t size)
        : file_(path, std::ios::binary), size_(size) {}

    [[nodiscard]] bool ok() const { return static_cast<bool>(file_); }

    [[nodiscard]] std::uint64_t size() const override { return size_; }

    [[nodiscard]] std::size_t read(std::uint64_t offset, std::span<std::byte> out) override {
        if (offset >= size_ || out.empty()) {
            return 0;
        }
        file_.clear();
        file_.seekg(static_cast<std::streamoff>(offset));
        file_.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
        return static_cast<std::size_t>(file_.gcount());
    }

private:
    std::ifstream file_;
    std::uint64_t size_;
};

}  // namespace

std::shared_ptr<apps::ByteSource> open_file_source(const std::string& path, std::uint64_t size) {
    auto file = std::make_shared<FileSource>(path, size);
    return file->ok() ? file : nullptr;
}

}  // namespace iclforge::hearth
