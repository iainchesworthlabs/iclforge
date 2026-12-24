// The title card's store of what a server says is playing (iclforge/title_card.hpp), on the host.
//
// What is held here is what the panel would show: a title card that keeps the last track's artist, loses
// its title on a pause, or runs the song's clock from the wrong moment is a screen that says what nobody
// said. The two servers it meets send metadata@v1 differently (the specification a whole state each
// time, aiosendspin 9.1.1 only what changed), and each test
// names the one it is about.

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <string>

#include "iclforge/title_card.hpp"

namespace nv = iclforge::nowview;

namespace {

nv::TitleUpdate::Progress progress(std::int64_t position_ms, std::int64_t duration_ms, std::int32_t speed = 1000) {
    return {.position_ms = position_ms, .duration_ms = duration_ms, .speed = speed};
}

constexpr std::int64_t kSecond = 1'000'000;

}  // namespace

TEST_CASE("title card: nothing is known until a title arrives", "[title_card]") {
    nv::TitleStore store;
    CHECK_FALSE(store.known());
    CHECK(store.revision() == 0);
    CHECK_FALSE(store.position_ms(10 * kSecond).has_value());
    CHECK_FALSE(store.length_ms().has_value());

    // An artist with no title is not a card.
    nv::TitleUpdate update;
    update.artist = "Miles Davis";
    store.apply(update);
    CHECK_FALSE(store.known());
    CHECK(store.artist() == "Miles Davis");

    update.title = "Blue in Green";
    store.apply(update);
    CHECK(store.known());
    CHECK(store.title() == "Blue in Green");
}

TEST_CASE("title card: the specification's object is the whole state, so what it leaves out is cleared",
          "[title_card][spec]") {
    nv::TitleStore store;
    nv::TitleUpdate first;
    first.timestamp_us = 100 * kSecond;
    first.title = "Blue in Green";
    first.artist = "Miles Davis";
    first.album = "Kind of Blue";
    first.year = 1959;
    first.progress = progress(0, 337'000);
    store.apply(first);
    CHECK(store.album() == "Kind of Blue");
    CHECK(store.year() == 1959);
    REQUIRE(store.length_ms().has_value());
    CHECK(*store.length_ms() == 337'000);

    // The next track names a title alone: its artist, album, year and position are gone, not the last
    // track's.
    nv::TitleUpdate second;
    second.timestamp_us = 440 * kSecond;
    second.title = "Evening News";
    store.apply(second);
    CHECK(store.title() == "Evening News");
    CHECK(store.artist().empty());
    CHECK(store.album().empty());
    CHECK_FALSE(store.year().has_value());
    CHECK_FALSE(store.progress().has_value());
    CHECK_FALSE(store.position_ms(450 * kSecond).has_value());
}

TEST_CASE("title card: a pause says it all again, and moves only the position", "[title_card][spec]") {
    nv::TitleStore store;
    nv::TitleUpdate update;
    update.timestamp_us = 100 * kSecond;
    update.title = "Blue in Green";
    update.artist = "Miles Davis";
    update.progress = progress(0, 337'000);
    store.apply(update);
    const std::uint32_t before = store.revision();

    update.timestamp_us = 160 * kSecond;
    update.progress = progress(60'000, 337'000, 0);
    store.apply(update);
    CHECK(store.title() == "Blue in Green");
    CHECK(store.revision() == before);
    // Paused at a minute, whatever the time.
    CHECK(store.position_ms(400 * kSecond) == 60'000);
}

TEST_CASE("title card: an object with nothing in it is nothing playing", "[title_card]") {
    nv::TitleStore store;
    nv::TitleUpdate first;
    first.title = "Blue in Green";
    first.progress = progress(0, 337'000);
    store.apply(first);
    REQUIRE(store.known());

    store.apply({});
    CHECK_FALSE(store.known());
    CHECK_FALSE(store.progress().has_value());

    // Said again, it changes nothing a second time.
    const std::uint32_t revision = store.revision();
    store.apply({});
    CHECK(store.revision() == revision);
}

TEST_CASE("title card: the position runs on the server's clock from where the progress was told", "[title_card][position]") {
    nv::TitleStore store;
    nv::TitleUpdate first;
    first.timestamp_us = 100 * kSecond;
    first.title = "Blue in Green";
    first.progress = progress(20'000, 337'000);
    store.apply(first);
    CHECK(store.position_ms(100 * kSecond) == 20'000);
    CHECK(store.position_ms(105 * kSecond) == 25'000);

    SECTION("it is held between nought and the duration") {
        CHECK(store.position_ms(50 * kSecond) == 0);
        CHECK(store.position_ms(1000 * kSecond) == 337'000);
    }

    SECTION("a speed other than one moves it faster or slower") {
        nv::TitleUpdate fast;
        fast.timestamp_us = 200 * kSecond;
        fast.progress = progress(0, 337'000, 2000);
        store.apply(fast);
        CHECK(store.position_ms(210 * kSecond) == 20'000);
        nv::TitleUpdate paused;
        paused.timestamp_us = 220 * kSecond;
        paused.progress = progress(10'000, 337'000, 0);
        store.apply(paused);
        CHECK(store.position_ms(900 * kSecond) == 10'000);
    }

    SECTION("no duration is no ceiling, and no length") {
        nv::TitleUpdate radio;
        radio.timestamp_us = 300 * kSecond;
        radio.progress = progress(0, 0);
        store.apply(radio);
        CHECK(store.position_ms(4000 * kSecond) == 3'700'000);
        CHECK_FALSE(store.length_ms().has_value());
    }

    SECTION("a negative figure from a server is held at nought") {
        nv::TitleUpdate odd;
        odd.timestamp_us = 300 * kSecond;
        odd.progress = progress(-5000, -1, -3);
        store.apply(odd);
        CHECK(store.position_ms(310 * kSecond) == 0);
        CHECK_FALSE(store.length_ms().has_value());
    }
}

TEST_CASE("title card: the revision moves when a word does, and not when the same words arrive again", "[title_card]") {
    nv::TitleStore store;
    nv::TitleUpdate update;
    update.title = "Blue in Green";
    update.artist = "Miles Davis";
    store.apply(update);
    const std::uint32_t first = store.revision();
    CHECK(first > 0);
    store.apply(update);
    CHECK(store.revision() == first);
    update.artist = "Bill Evans";
    store.apply(update);
    CHECK(store.revision() == first + 1);
}

TEST_CASE("title card: a long text is cut at a character, not in the middle of one", "[title_card][limits]") {
    nv::TitleStore store;
    // Three bytes a character: 256 falls inside one, so the cut backs up to 255.
    std::string long_title;
    for (int i = 0; i < 100; ++i) {
        long_title += "\xE6\x97\xA5";
    }
    REQUIRE(long_title.size() == 300);
    // The update holds views, so the texts it points at are named: a temporary would be gone by apply().
    const std::string long_artist(500, 'a');
    nv::TitleUpdate update;
    update.title = long_title;
    update.artist = long_artist;
    store.apply(update);
    CHECK(store.title().size() == 255);
    CHECK(store.title() == long_title.substr(0, 255));
    CHECK(store.artist().size() == nv::TitleStore::kArtistBytes);

    // A text that fits is kept as it is, up to the byte.
    const std::string fits(nv::TitleStore::kTitleBytes, 'b');
    update.title = fits;
    store.apply(update);
    CHECK(store.title().size() == nv::TitleStore::kTitleBytes);
}

TEST_CASE("title card: the strings keep their capacity, so applying an update allocates nothing", "[title_card][limits]") {
    nv::TitleStore store;
    const char* const title_at = store.title().data();
    const char* const artist_at = store.artist().data();
    const char* const album_at = store.album().data();
    CHECK(store.title().capacity() >= nv::TitleStore::kTitleBytes);
    CHECK(store.artist().capacity() >= nv::TitleStore::kArtistBytes);
    CHECK(store.album().capacity() >= nv::TitleStore::kAlbumBytes);

    const std::string long_title(1000, 't');
    const std::string long_artist(1000, 'a');
    const std::string long_album(1000, 'l');
    nv::TitleUpdate update;
    update.title = long_title;
    update.artist = long_artist;
    update.album = long_album;
    store.apply(update);
    update.title = {};
    store.apply(update);
    update.title = "Short";
    store.apply(update);
    CHECK(store.title().data() == title_at);
    CHECK(store.artist().data() == artist_at);
    CHECK(store.album().data() == album_at);
}
