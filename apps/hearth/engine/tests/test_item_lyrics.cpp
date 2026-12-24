#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <string_view>
#include <thread>

#include "iclforge/lyrics/lyrics.hpp"
#include "item_lyrics.hpp"

// apps/hearth/engine/src/item_lyrics.*: the lyrics inside an item's own file. The two container
// readers and the cues have their own tests (libs/containers/tests, libs/lyrics/tests/test_cues.cpp);
// here is that a file on disk is told apart and read, and that a reading can be left.

namespace {

namespace fs = std::filesystem;

std::string number(std::uint64_t value, int bytes) {
    std::string out;
    for (int i = bytes - 1; i >= 0; --i) {
        out.push_back(static_cast<char>((value >> (8 * i)) & 0xFFU));
    }
    return out;
}
std::string element(std::string_view id, const std::string& body) {
    return std::string{id} + number((std::uint64_t{1} << 56) | body.size(), 8) + body;
}

// A Matroska file of two text tracks: one whose text cannot be read, then one of SubRip cues.
std::string matroska_song() {
    const auto track = [](int id, const char* codec) {
        return element("\xAE", element("\xD7", number(static_cast<std::uint64_t>(id), 1)) +
                                   element("\x83", number(17, 1)) + element("\x86", codec));
    };
    const auto cue = [](int id, int time, int length, const std::string& text) {
        return element("\xA0", element("\xA1", number(static_cast<std::uint64_t>(0x80 | id), 1) +
                                                   number(static_cast<std::uint64_t>(time), 2) +
                                                   number(0, 1) + text) +
                                   element("\x9B", number(static_cast<std::uint64_t>(length), 2)));
    };
    return element("\x1A\x45\xDF\xA3", element("\x42\x82", "matroska")) +
           element("\x18\x53\x80\x67",
                   element("\x16\x54\xAE\x6B", track(1, "S_TEXT/ASS") + track(2, "S_TEXT/UTF8")) +
                       element("\x1F\x43\xB6\x75",
                               element("\xE7", number(1000, 2)) + cue(1, 0, 10, "no columns") +
                                   cue(2, 0, 900, "Should auld") + cue(2, 1000, 500, "acquaintance")));
}

class Folder {
   public:
    Folder()
        : path_(fs::temp_directory_path() /
                ("iclforge-item-lyrics-" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))) {
        fs::create_directories(path_);
    }
    ~Folder() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    [[nodiscard]] std::string write(const char* name, const std::string& bytes) const {
        std::ofstream(path_ / name, std::ios::binary) << bytes;
        return (path_ / name).string();
    }
    [[nodiscard]] const fs::path& path() const { return path_; }

   private:
    fs::path path_;
};

}  // namespace

TEST_CASE("item lyrics: the first text track that can be read is the item's lyrics",
          "[hearth][lyrics][item-lyrics]") {
    const Folder folder;
    const std::string song = folder.write("song.mka", matroska_song());
    const auto lyrics = iclforge::hearth::read_embedded_lyrics(song, 5000);
    REQUIRE(lyrics.has_value());
    REQUIRE(lyrics->lines.size() == 2);
    CHECK(lyrics->lines[0].text == "Should auld");
    CHECK(lyrics->lines[0].start_ms == 1000);
    CHECK(lyrics->lines[0].end_ms == 1900);
    CHECK(lyrics->lines[1].start_ms == 2000);

    CHECK_FALSE(iclforge::hearth::read_embedded_lyrics(folder.write("song.ac3", "\x0B\x77 not a container")));
    CHECK_FALSE(iclforge::hearth::read_embedded_lyrics((folder.path() / "gone.mkv").string()));

    // Read away from the caller, and once.
    iclforge::hearth::EmbeddedLyricsReader reader;
    CHECK_FALSE(reader.take().has_value());
    reader.start(song, 5000);
    std::optional<std::optional<iclforge::lyrics::Lyrics>> taken;
    for (int i = 0; i < 500 && !taken; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
        taken = reader.take();
    }
    REQUIRE(taken.has_value());
    REQUIRE(taken->has_value());
    CHECK((*taken)->lines.size() == 2);
    CHECK_FALSE(reader.reading());
    CHECK_FALSE(reader.take().has_value());
    reader.start(song, 5000);
    reader.cancel();
    CHECK_FALSE(reader.take().has_value());
}

TEST_CASE("item lyrics: a stream made from an item is given the words inside it, or beside it",
          "[hearth][lyrics][item-lyrics]") {
    const Folder folder;
    const std::string song = folder.write("song.mka", matroska_song());
    const auto inside = iclforge::hearth::place_item_lyrics(song, folder.path() / "mine.ac3", 5000);
    REQUIRE(inside.has_value());
    CHECK(inside->filename() == "mine.lrc");
    const auto read = iclforge::lyrics::read_lyrics(*inside, 5000);
    REQUIRE(read.has_value());
    // The two lines and the gap between them.
    REQUIRE(read->lines.size() == 3);
    CHECK(read->lines[1].text.empty());
    CHECK(read->lines[1].start_ms == 1900);

    static_cast<void>(folder.write("song.lrc", "[00:01.00]beside\n"));
    const auto beside = iclforge::hearth::place_item_lyrics(song, folder.path() / "two.ac3", 5000);
    REQUIRE(beside.has_value());
    CHECK(iclforge::lyrics::read_lyrics(*beside, 5000)->lines[0].text == "beside");
    CHECK_FALSE(iclforge::hearth::place_item_lyrics((folder.path() / "gone.ac3").string(), folder.path() / "three.ac3"));
}
