#include "web_player.hpp"

#include <string>

#include "web_player_files.hpp"

namespace iclforge::inline v1::hearth {

std::vector<sendspin::transport::websocket::Page> web_player_pages() {
    const auto page = [](const char* path, const char* content_type, const auto& bytes) {
        return sendspin::transport::websocket::Page{
            path, content_type, std::string(std::begin(bytes), std::end(bytes))};
    };
    return {
        page("/", "text/html; charset=utf-8", web::kIndexHtml),
        page("/player.css", "text/css; charset=utf-8", web::kPlayerCss),
        page("/languages.js", "text/javascript; charset=utf-8", web::kLanguagesJs),
        page("/player.js", "text/javascript; charset=utf-8", web::kPlayerJs),
        page("/speakers.js", "text/javascript; charset=utf-8", web::kSpeakersJs),
        page("/sendspin.js", "text/javascript; charset=utf-8", web::kSendspinJs),
    };
}

}  // namespace iclforge::hearth
