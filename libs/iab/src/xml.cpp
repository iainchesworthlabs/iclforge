#include "xml.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "unicode.hpp"

namespace iclforge::inline v1::iab::detail {

namespace {

constexpr std::size_t kMaxDepth = 100;
// Namespace declarations in force at one place. Each element looks its prefix up in them.
constexpr std::size_t kMaxBindings = 1000;

// XML 1.0 2.2 Char.
bool is_xml_char(char32_t c) {
    return c == 0x9 || c == 0xA || c == 0xD || (c >= 0x20 && c <= 0xFFFD) || c >= 0x10000;
}

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

// What ends a name here. The characters XML 1.0 allows in a name are not checked further.
bool ends_name(char c) {
    return is_space(c) || c == '/' || c == '>' || c == '=' || c == '<' || c == '"' || c == '\'' ||
           c == '&';
}

struct Binding {
    std::string prefix;
    std::string uri;
};

struct Open {
    std::size_t element = 0;
    std::size_t bindings = 0;  // how many were in force outside it
    std::string_view qname;
};

// The XML 1.0 4.1 references in an attribute value; nullopt for one that is not defined.
std::optional<std::string> unescape(std::string_view value) {
    std::string out;
    while (!value.empty()) {
        if (value.front() != '&') {
            out.push_back(value.front());
            value.remove_prefix(1);
            continue;
        }
        static constexpr std::pair<std::string_view, char> kEntities[] = {
            {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
        const auto* const it = std::ranges::find_if(
            kEntities, [&](const auto& e) { return value.starts_with(e.first); });
        if (it == std::ranges::end(kEntities)) {
            return std::nullopt;
        }
        out.push_back(it->second);
        value.remove_prefix(it->first.size());
    }
    return out;
}

class Scanner {
   public:
    explicit Scanner(std::string_view text) : text_(text) {}

    std::optional<std::vector<XmlElement>> run() {
        if (!is_xml_text(text_)) {
            return std::nullopt;
        }
        if (text_.starts_with("\xEF\xBB\xBF")) {
            at_ = 3;
        }
        while (at_ < text_.size()) {
            if (text_[at_] != '<') {
                // Character data belongs inside the root.
                if (open_.empty() && !is_space(text_[at_])) {
                    return std::nullopt;
                }
                ++at_;
                continue;
            }
            const auto rest = text_.substr(at_);
            bool ok = false;
            if (rest.starts_with("<!--")) {
                ok = skip_past("-->", 4);
            } else if (rest.starts_with("<![CDATA[")) {
                ok = !open_.empty() && skip_past("]]>", 9);
            } else if (rest.starts_with("<?")) {
                ok = skip_past("?>", 2);
            } else if (rest.starts_with("</")) {
                ok = end_tag();
            } else if (!rest.starts_with("<!")) {
                ok = start_tag();
            }
            if (!ok) {
                return std::nullopt;
            }
        }
        if (elements_.empty() || !open_.empty()) {
            return std::nullopt;
        }
        return std::move(elements_);
    }

   private:
    bool skip_past(std::string_view mark, std::size_t from) {
        const auto found = text_.find(mark, at_ + from);
        if (found == std::string_view::npos) {
            return false;
        }
        at_ = found + mark.size();
        return true;
    }

    void skip_space() {
        while (at_ < text_.size() && is_space(text_[at_])) {
            ++at_;
        }
    }

    std::string_view name() {
        const auto start = at_;
        while (at_ < text_.size() && !ends_name(text_[at_])) {
            ++at_;
        }
        return text_.substr(start, at_ - start);
    }

    bool end_tag() {
        const auto begin = at_;
        at_ += 2;
        const auto qname = name();
        skip_space();
        if (open_.empty() || at_ >= text_.size() || text_[at_] != '>' ||
            qname != open_.back().qname) {
            return false;
        }
        ++at_;
        auto& element = elements_[open_.back().element];
        element.content_end = begin;
        element.end = at_;
        bindings_.resize(open_.back().bindings);
        open_.pop_back();
        return true;
    }

    bool start_tag() {
        if ((open_.empty() && !elements_.empty()) || open_.size() >= kMaxDepth) {
            return false;  // a second root, or too deep
        }
        const auto begin = at_;
        const auto outer = bindings_.size();
        ++at_;
        const auto qname = name();
        if (qname.empty()) {
            return false;
        }
        bool empty_tag = false;
        for (;;) {
            const auto before = at_;
            skip_space();
            if (at_ >= text_.size()) {
                return false;
            }
            if (text_[at_] == '>') {
                ++at_;
                break;
            }
            if (text_.substr(at_).starts_with("/>")) {
                at_ += 2;
                empty_tag = true;
                break;
            }
            if (at_ == before || !attribute()) {
                return false;
            }
        }

        const auto colon = qname.find(':');
        const auto prefix =
            colon == std::string_view::npos ? std::string_view{} : qname.substr(0, colon);
        const auto local = colon == std::string_view::npos ? qname : qname.substr(colon + 1);
        const auto bound = std::find_if(bindings_.rbegin(), bindings_.rend(),
                                        [&](const Binding& b) { return b.prefix == prefix; });
        if (local.empty() || (bound == bindings_.rend() && !prefix.empty())) {
            return false;
        }
        const auto index = elements_.size();
        elements_.push_back({.name = local,
                             .ns = bound == bindings_.rend() ? std::string{} : bound->uri,
                             .begin = begin,
                             .content_begin = at_,
                             .content_end = at_,
                             .end = at_,
                             .parent = open_.empty() ? index : open_.back().element});
        if (empty_tag) {
            bindings_.resize(outer);
        } else {
            open_.push_back({.element = index, .bindings = outer, .qname = qname});
        }
        return true;
    }

    bool attribute() {
        const auto key = name();
        skip_space();
        if (key.empty() || at_ >= text_.size() || text_[at_] != '=') {
            return false;
        }
        ++at_;
        skip_space();
        if (at_ >= text_.size() || (text_[at_] != '"' && text_[at_] != '\'')) {
            return false;
        }
        const auto close = text_.find(text_[at_], at_ + 1);
        if (close == std::string_view::npos) {
            return false;
        }
        const auto value = text_.substr(at_ + 1, close - at_ - 1);
        at_ = close + 1;
        if (value.contains('<')) {
            return false;
        }
        if (key == "xmlns" || key.starts_with("xmlns:")) {
            auto uri = unescape(value);
            if (!uri || bindings_.size() >= kMaxBindings) {
                return false;
            }
            bindings_.push_back(
                {.prefix = std::string(key == "xmlns" ? std::string_view{} : key.substr(6)),
                 .uri = std::move(*uri)});
        }
        return true;
    }

    std::string_view text_;
    std::size_t at_ = 0;
    std::vector<XmlElement> elements_;
    std::vector<Open> open_;
    std::vector<Binding> bindings_;
};

}  // namespace

bool is_xml_text(std::string_view text) {
    while (!text.empty()) {
        const auto c = take_utf8(text);
        if (!c || !is_xml_char(*c)) {
            return false;
        }
    }
    return true;
}

std::string xml_escape(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    while (!text.empty()) {
        auto c = take_utf8(text).value_or(kReplacementCharacter);
        if (!is_xml_char(c)) {
            c = kReplacementCharacter;
        }
        switch (c) {
            case U'&':
                out += "&amp;";
                break;
            case U'<':
                out += "&lt;";
                break;
            case U'>':
                out += "&gt;";
                break;
            // XML 1.0 2.11 and 3.3.3 change a literal carriage return when the text is read.
            case U'\r':
                out += "&#13;";
                break;
            default:
                append_utf8(out, c);
                break;
        }
    }
    return out;
}

std::optional<std::vector<XmlElement>> scan_xml(std::string_view text) {
    return Scanner(text).run();
}

}  // namespace iclforge::iab::detail
