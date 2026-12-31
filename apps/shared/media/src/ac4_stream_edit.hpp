#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/ac4/io/elementary.hpp"

// Edits of an AC-4 elementary stream that leave its audio alone: what `forge cut`, `cat`,
// `metadata` and `normalize` do to a `.ac4` file
// (apps/forge/cli/src/commands/ac4_stream_tools.cpp).
//
// Frames move whole. Two things in a frame are ever rewritten, each a field of a fixed width where
// it stands, so that no frame changes size: the sequence_counter of the first frame after a join,
// which a splicer sets to 0 (ETSI TS 103 190-1 V1.4.1 clause 4.3.3.2.2), and the metadata values
// the caller names. A sync frame that carries a CRC gets a new one.
//
// Where a metadata field stands comes from iclforge::ac4::Decoder::parse()'s syntax trace: the
// reader the decoder itself uses says at which bit it read each element, and nothing here knows the
// syntax a second time.
//
// Nothing here prints; a problem comes back as a sentence the caller says its own way.

namespace iclforge::inline v1::apps::ac4_edit {

// One sync frame of a stream, with what a cut and a join need of its table of contents.
struct Frame {
    std::size_t offset = 0;  // of the sync frame, in the stream
    std::size_t length = 0;  // the sync word, the size, the frame and the CRC where there is one
    std::span<const std::byte> raw;  // raw_ac4_frame
    bool crc = false;                // carries crc_word
    // A cut can start here: an I-frame in every substream and, in the efficient high frame rate
    // mode, the first of the frames its unit is spread over.
    bool start = false;
};

struct Stream {
    std::vector<Frame> frames;
    iclforge::ac4::Toc toc;  // the first frame's
    double frames_per_second = 0.0;
    // The transmission frames one coded frame is spread over (Part 2 clause 5.1.3): 1, 2 or 4.
    int unit_frames = 1;
    // A content signature follows the last frame. It covers the stream as it was, so it is not a
    // frame and is not copied.
    bool signature = false;
};

// The frames of `stream`, whose bytes the result refers to. Refused: a stream that is not sync
// frames from its first byte to its last (a content signature apart), a frame whose CRC does not
// match or whose table of contents does not read, and one whose frame rate the tables do not
// define.
[[nodiscard]] std::expected<Stream, std::string> read_stream(std::span<const std::byte> stream);

// The bytes of a frame of `stream` with its sequence_counter set to 0, the mark of a splice: the
// frame as it is where it has that already.
[[nodiscard]] std::vector<std::byte> as_splice(std::span<const std::byte> stream,
                                               const Frame& frame);

// ---- metadata
// ------------------------------------------------------------------------------------

// The values a presentation sends, by the syntax's names; the ones set are written over the
// stream's.
enum class Field : std::uint8_t {
    kDialnorm,
    kDrcProfile,
    kLoroCentre,
    kLoroSurround,
    kLtrtCentre,
    kLtrtSurround,
    kLfe,
    kPreferredDownmix,
    kLoroCorrection,
    kLtrtCorrection,
};
inline constexpr std::size_t kFieldCount = 10;

// The element's name in the syntax tables.
[[nodiscard]] std::string_view field_name(Field field) noexcept;

// A code for each field, as the syntax sends it; unset leaves the stream's.
struct Edit {
    std::array<std::optional<std::uint32_t>, kFieldCount> codes{};

    [[nodiscard]] std::optional<std::uint32_t>& operator[](Field f) {
        return codes[static_cast<std::size_t>(f)];
    }
    [[nodiscard]] const std::optional<std::uint32_t>& operator[](Field f) const {
        return codes[static_cast<std::size_t>(f)];
    }
    [[nodiscard]] bool empty() const noexcept;
    bool operator==(const Edit&) const = default;
};

// The codes of values in dB, each to the exact step; nothing for a value the syntax cannot send.
// -infinity is a mix gain that is off.
[[nodiscard]] std::optional<std::uint32_t> dialnorm_code(double dbfs) noexcept;  // 0 to -31.75
[[nodiscard]] std::optional<std::uint32_t> centre_code(double db) noexcept;      // Table 149
[[nodiscard]] std::optional<std::uint32_t> surround_code(double db) noexcept;    // Table 149a
[[nodiscard]] std::optional<std::uint32_t> lfe_code(double db) noexcept;         // 5.5 to -25.5
[[nodiscard]] std::optional<std::uint32_t> correction_code(double db) noexcept;  // -7.5 to 7.5

struct Summary {
    std::size_t frames = 0;
    std::size_t changed = 0;  // frames a value of which is not what it was
    // For each presentation edited, the first value the stream had in each field asked for. A
    // stream of bitstream_version 0 or 1 has the one entry, 0.
    std::map<std::size_t, std::array<std::optional<std::uint32_t>, kFieldCount>> before;
};

// Rewrites `stream` in place: for each presentation, by its place in the table of contents, the
// values edit_for() gives. A stream of bitstream_version 0 or 1 keeps them in its audio substreams,
// which presentations share, so there every presentation has to be given the same edit. Refused,
// with `stream` as it was: what read_stream() refuses, a field no frame of a presentation sends
// (its name is in the sentence: the edit writes over what is there and adds nothing), a frame whose
// dialnorm cannot be reached, and the efficient high frame rate mode, whose frames are fragments.
[[nodiscard]] std::expected<Summary, std::string> edit_metadata(
    std::vector<std::byte>& stream, const std::function<Edit(std::size_t presentation)>& edit_for);

}  // namespace iclforge::apps::ac4_edit
