// The URIs the ESPHome media source takes, checked by the compiler:
//   g++ -std=c++20 -fsyntax-only firmware/esphome/tests/uri_match_test.cpp
#include "../components/iclforge/uri_match.h"

using esphome::iclforge::is_dolby_uri;

static_assert(is_dolby_uri("http://nas.local/film.ac3"));
static_assert(is_dolby_uri("https://nas.local/a/film.ec3"));
static_assert(is_dolby_uri("http://nas.local/film.eac3"));
static_assert(is_dolby_uri("HTTP://nas.local/FILM.EC3"));
static_assert(is_dolby_uri("http://nas.local/film.ec3?token=a.b/c#t=10"));

static_assert(!is_dolby_uri(""));
static_assert(!is_dolby_uri("film.ec3"));
static_assert(!is_dolby_uri("file://film/film.ec3"));
static_assert(!is_dolby_uri("http://nas.local/film.mp3"));
static_assert(!is_dolby_uri("http://nas.local/film.mp3?name=film.ec3"));
static_assert(!is_dolby_uri("http://nas.local/film.ec3/index"));
static_assert(!is_dolby_uri("http://nas.ec3"));
static_assert(!is_dolby_uri("http://nas.local/film"));
