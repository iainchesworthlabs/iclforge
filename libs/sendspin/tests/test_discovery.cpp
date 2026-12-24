#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "iclforge/sendspin/discovery.hpp"

// What an owner reads from a service browsing found: its TXT values and the URL to dial.

using iclforge::sendspin::discovery::Service;

TEST_CASE("discovery: a service's TXT values and URL", "[sendspin][discovery]") {
    Service service{.instance = "Kitchen",
                    .host = "kitchen.local",
                    .addresses = {"192.168.1.20", "10.0.0.4"},
                    .port = 8928,
                    .txt = {{.key = "path", .value = "/sendspin"}, {.key = "name", .value = "Kitchen"}}};
    CHECK(service.txt_value("name") == std::optional<std::string>("Kitchen"));
    CHECK_FALSE(service.txt_value("missing").has_value());
    CHECK(service.url() == std::optional<std::string>("ws://192.168.1.20:8928/sendspin"));

    // Without a path the specification's recommended one is used.
    service.txt.clear();
    CHECK(service.url() == std::optional<std::string>("ws://192.168.1.20:8928/sendspin"));
    // A path that is not RFC 3986's path-absolute is not dialled.
    for (const char* bad : {"player", "", "//other.host/x", "/a b", "/a?b", "/a#b", "/%zz"}) {
        CAPTURE(bad);
        service.txt = {{.key = "path", .value = bad}};
        CHECK_FALSE(service.url().has_value());
    }
    service.txt = {{.key = "path", .value = "/rooms/kitchen%20sink"}};
    CHECK(service.url() == std::optional<std::string>("ws://192.168.1.20:8928/rooms/kitchen%20sink"));

    service.txt.clear();
    // No address, or no port: nothing to dial.
    service.port = 0;
    CHECK_FALSE(service.url().has_value());
    service.port = 8928;
    service.addresses.clear();
    CHECK_FALSE(service.url().has_value());
}
