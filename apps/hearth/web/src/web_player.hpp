// The player page: a web page that plays as a member of a Hearth group, for a device that has a
// browser and no Hearth program. The files of page/, and external/sendspin-js/sendspin.js, compiled
// in (embed_page.cmake).
#pragma once

#include <vector>

#include "iclforge/sendspin/websocket.hpp"

namespace iclforge::inline v1::hearth {

// What ServerHost::listen() serves: "/" and the files it asks for.
[[nodiscard]] std::vector<sendspin::transport::websocket::Page> web_player_pages();

}  // namespace iclforge::hearth
