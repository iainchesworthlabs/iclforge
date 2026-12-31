#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The little XML the IMF package needs: text that is safe to put in a document, and where the
// elements of an existing Composition Playlist are, so that a new version can be made from the
// document's own bytes.

namespace iclforge::inline v1::iab::detail {

// Whether `text` is UTF-8 with only the characters XML 1.0 2.2 allows.
[[nodiscard]] bool is_xml_text(std::string_view text);

// `text` as the content of an element, with its markup characters escaped. A character that XML
// cannot carry becomes U+FFFD.
[[nodiscard]] std::string xml_escape(std::string_view text);

// One element, by its place in the text.
struct XmlElement {
    std::string_view name;          // without a prefix
    std::string ns;                 // the namespace URI, empty for none
    std::size_t begin = 0;          // the '<' of the start tag
    std::size_t content_begin = 0;  // after the start tag
    std::size_t content_end = 0;  // the '<' of the end tag; content_begin for an empty-element tag
    std::size_t end = 0;          // after the end tag
    std::size_t parent = 0;       // its own index for the root
};

// The elements of a document in the order they start, or nullopt when it is not UTF-8 or its tags
// do not nest. References and names in the text between the tags are not checked.
//
// A document type declaration is refused, so no entity but the five of XML 1.0 4.6 can be defined.
// Nesting past 100 is refused too: a Composition Playlist has about a dozen levels.
//
// Attributes are checked for form, and only xmlns is kept. The views point into `text`.
[[nodiscard]] std::optional<std::vector<XmlElement>> scan_xml(std::string_view text);

}  // namespace iclforge::iab::detail
