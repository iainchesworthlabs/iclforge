#include <cstddef>
#include <cstdint>
#include <ios>
#include <span>
#include <sstream>
#include <string>

#include "iclforge/iab/ac3iab.hpp"
#include "iclforge/iab/dlc.hpp"
#include "iclforge/iab/imf_package.hpp"
#include "iclforge/iab/mxf.hpp"

#include "../src/xml.hpp"

// iclforge::iab::parse_iabitstream(std::istream&) and iclforge::iab::parse_mxf_iab(std::istream&)
// (libs/iab/src/iab_reader.cpp, mxf_reader.cpp), plus iclforge::iab::parse_iaframe
// on the same bytes - the IAB reader, phases 1 and 2.
//
// The whole of ac3iab exists to read files this project did not write: an
// elementary .iab IABitstream, or an IAB track file that a mastering tool
// clip-wrapped into MXF. Both arrive from outside, and until now neither had
// a harness - the gap this file closes.
//
// Three entry points from one input rather than three harnesses, because they
// are three framings of the same bytes and libFuzzer's corpus is more useful
// shared between them than split three ways:
//
//   parse_iabitstream  §7's Preamble+IAFrame run, the elementary form
//   parse_mxf_iab      the KLV walk that extracts that run from a track file
//   parse_iaframe      §9.1 Table 5, one already-extracted frame's payload
//
// Two more read what an IMF package is made from: read_iab_track_file_info, the header metadata of
// a track file, and detail::scan_xml, the elements of an existing composition playlist.
//
// decode_dlc (Annex B) is reached two ways: on the AudioDataDLC elements parse_iaframe finds, and
// directly on the input after its first byte, which picks the IAFrame rate. The DLC decoder reads
// predictor orders, region lengths, Rice quotients and residual widths from the stream.
//
// parse_iaframe is reached directly as well as through the other two because
// it is a public entry point in its own right (see ac3iab.hpp's own note on
// why), so a caller holding one extracted frame can reach the §9.1 parser
// without the framing above it ever running.
//
// What this is expected to press on: the reader sizes almost everything from
// the stream's own numbers - ElementSize, IAFrameLength, the BER lengths in
// the MXF Key/Length/Value walk, and the Plex(n) escape chain in
// BitReader::read_plex, whose §5.2 bound (`width >= 32` is kBadEscape) is
// exactly the kind of clause a fuzzer finds the far side of.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string bytes(reinterpret_cast<const char*>(data), size);

    {
        std::istringstream stream(bytes, std::ios::binary);
        (void)iclforge::iab::parse_iabitstream(stream);
    }
    {
        std::istringstream stream(bytes, std::ios::binary);
        (void)iclforge::iab::parse_mxf_iab(stream);
    }
    {
        std::istringstream stream(bytes, std::ios::binary);
        (void)iclforge::iab::read_iab_track_file_info(stream);
    }
    (void)iclforge::iab::detail::scan_xml(bytes);
    const auto frame = iclforge::iab::parse_iaframe(
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(data), size));
    if (frame.has_value()) {
        (void)iclforge::iab::decode_audio(*frame);
    }

    if (size > 1) {
        iclforge::iab::AudioDataDlc element;
        element.coded.assign(reinterpret_cast<const std::byte*>(data) + 1,
                             reinterpret_cast<const std::byte*>(data) + size);
        (void)iclforge::iab::decode_dlc(element, static_cast<std::uint8_t>(data[0] & 0x0F));
        (void)iclforge::iab::decode_dlc(element, static_cast<std::uint8_t>(data[0] & 0x0F),
                                        {.base_layer_only = true});
    }

    return 0;
}
