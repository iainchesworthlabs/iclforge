#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "iclforge/ac3/core/coupling.hpp"
#include "iclforge/ac3/core/crc16.hpp"
#include "iclforge/ac3/core/eac3_tools.hpp"
#include "iclforge/ac3/core/exponents.hpp"
#include "iclforge/ac3/decoder/decoder.hpp"
#include "iclforge/ac3/decoder/syntax_trace.hpp"
#include "iclforge/ac3/verify/eac3_mirror.hpp"
#include "iclforge/base/bitwriter.hpp"

// What an E-AC-3 decoder keeps from one audio block to the next when a tool changes inside a
// frame. This project's encoder sends each tool's strategy once, in block 0, so no round trip
// reaches these rules. Dolby's encoder does change the tools inside a frame, and a decoder that
// keeps the wrong state reads every later field at the wrong bit.
//
// The frames here are written field by field from Tables E1.2 to E1.4. They are 2/0 frames of six
// blocks whose SNR offsets are all zero, so no block has mantissas (§7.2.2.1.1): each block is its
// side information alone, and one bit read too many or too few shows in where the last block ends.

namespace {

using iclforge::BitWriter;
using iclforge::ac3::ExpStrategy;
using iclforge::ac3::kBlocksPerFrame;
namespace coupling = iclforge::ac3::coupling;
namespace eac3 = iclforge::ac3::eac3;

constexpr std::size_t kFrameWords = 256;
constexpr int kChannels = 2;

using BlockFlags = std::array<bool, kBlocksPerFrame>;

// bsi() and audfrm(). `coupled` is cplinu for each block, `resend` is cplstre (block 0's is
// implied), and `exponents` marks the blocks that send new exponents, as D45, in every stream.
BitWriter begin_frame(const BlockFlags& coupled, const BlockFlags& resend,
                      const BlockFlags& exponents) {
    BitWriter w;
    w.put(0x0B77, 16);
    w.put(0, 2);                 // strmtyp
    w.put(0, 3);                 // substreamid
    w.put(kFrameWords - 1, 11);  // frmsiz
    w.put(0, 2);                 // fscod: 48 kHz
    w.put(3, 2);                 // numblkscod: six blocks
    w.put(2, 3);                 // acmod: 2/0
    w.put(0, 1);                 // lfeon
    w.put(16, 5);                // bsid
    w.put(31, 5);                // dialnorm
    w.put(0, 1);                 // compre
    w.put(0, 1);                 // mixmdate
    w.put(0, 1);                 // infomdate
    w.put(0, 1);                 // addbsie

    w.put(1, 1);  // expstre: a strategy for each block
    w.put(0, 1);  // ahte
    w.put(0, 2);  // snroffststr
    w.put(0, 8);  // transproce to spxattene
    w.put(coupled[0] ? 1 : 0, 1);
    for (std::size_t blk = 1; blk < coupled.size(); ++blk) {
        w.put(resend[blk] ? 1 : 0, 1);
        if (resend[blk]) {
            w.put(coupled[blk] ? 1 : 0, 1);
        }
    }
    for (std::size_t blk = 0; blk < coupled.size(); ++blk) {
        const auto strategy =
            static_cast<std::uint32_t>(exponents[blk] ? ExpStrategy::kD45 : ExpStrategy::kReuse);
        for (int stream = coupled[blk] ? 0 : 1; stream <= kChannels; ++stream) {
            w.put(strategy, 2);
        }
    }
    w.put(0, 5 * kChannels);  // convexpstr
    w.put(0, 6);              // frmcsnroffst
    w.put(0, 4);              // frmfsnroffst
    w.put(0, 1);              // blkstrtinfoe
    return w;
}

std::vector<std::byte> end_frame(BitWriter& w) {
    std::vector<std::byte> frame = w.take();
    REQUIRE(frame.size() + 3 <= kFrameWords * 2);
    frame.resize(kFrameWords * 2);
    const auto crc =
        iclforge::ac3::crc16(std::span<const std::byte>{frame}.subspan(2, frame.size() - 4));
    frame[frame.size() - 2] = static_cast<std::byte>(crc >> 8);
    frame[frame.size() - 1] = static_cast<std::byte>(crc & 0xFF);
    return frame;
}

// Exponents that are all the same: every differential is zero.
void put_flat_exponents(BitWriter& w, int groups) {
    w.put(4, 4);
    for (int g = 0; g < groups; ++g) {
        w.put(2 * 25 + 2 * 5 + 2, 7);
    }
}

// Both channels' own exponents, to `endmant`.
void put_channel_exponents(BitWriter& w, int endmant) {
    for (int ch = 0; ch < kChannels; ++ch) {
        put_flat_exponents(w, iclforge::ac3::exponent_group_count(ExpStrategy::kD45, endmant));
        w.put(0, 2);  // gainrng
    }
}

// spxinu to spxbndstrce, both channels in the tool.
void put_spx_strategy(BitWriter& w, int spxbegf, int spxendf, std::span<const bool> structure) {
    w.put(1, 1);     // spxinu
    w.put(0b11, 2);  // chinspx
    w.put(0, 2);     // spxstrtf
    w.put(static_cast<std::uint32_t>(spxbegf), 3);
    w.put(static_cast<std::uint32_t>(spxendf), 3);
    w.put(structure.empty() ? 0 : 1, 1);
    for (const bool merged : structure) {
        w.put(merged ? 1 : 0, 1);
    }
}

// spxblnd to spxcomant for one channel. Each band has its own coordinate, from `seed` on.
void put_spx_coordinates(BitWriter& w, int bands, int seed) {
    w.put(7, 5);  // spxblnd
    w.put(0, 2);  // mstrspxco
    for (int bnd = 0; bnd < bands; ++bnd) {
        w.put(static_cast<std::uint32_t>(seed + bnd), 4);
        w.put(1, 2);
    }
}

std::vector<double> spx_coordinates(int bands, int seed) {
    std::vector<double> out;
    for (int bnd = 0; bnd < bands; ++bnd) {
        out.push_back(coupling::decode_coordinate_as<double>(
            {.exp = static_cast<std::uint8_t>(seed + bnd), .mant = 1}, 0,
            coupling::kSpxMantissaBits));
    }
    return out;
}

void check_coordinates(const std::vector<double>& actual, const std::vector<double>& expected) {
    REQUIRE(actual.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        CAPTURE(i);
        CHECK(actual[i] == Catch::Approx(expected[i]).epsilon(1e-6));
    }
}

// Decodes one frame whose blocks end at `end_bit`, and gives what the decoder kept for each block.
iclforge::ac3::verify::Eac3SubstreamTrace decode_frame(std::span<const std::byte> frame,
                                                       std::size_t end_bit) {
    iclforge::ac3::verify::Eac3AccessUnitTrace trace;
    iclforge::ac3::FrameSyntax syntax;
    iclforge::ac3::Eac3Decoder decoder{{.eac3_trace = &trace, .syntax = &syntax}};
    const auto decoded = decoder.decode_substream(frame);
    REQUIRE(decoded.has_value());
    CHECK(syntax.blocks.back().end_bit == end_bit);
    REQUIRE(trace.size() == 1);
    return trace.substreams()[0];
}

}  // namespace

TEST_CASE("a block that turns spectral extension off implies the next coordinates",
          "[eac3][decoder][spx]") {
    // Table E1.4: spxinu == 0 with spxstre sets chinspx to 0 and firstspxcos to 1 in every
    // channel. Block 4 turns the tool on again, so it sends no spxcoe.
    constexpr int kBegf = 3;
    constexpr int kEndf = 2;
    constexpr int kBands = 2;
    const int spx_start = eac3::spx_band_start(eac3::spx_begin_subbnd(kBegf));
    constexpr int kFullEndmant = 73;  // chbwcod 0

    BitWriter w = begin_frame({}, {}, {true, false, true, false, true, false});
    for (int blk = 0; blk < kBlocksPerFrame; ++blk) {
        w.put(0, 1);  // dynrnge
        if (blk > 0) {
            w.put(blk == 2 || blk == 4 ? 1 : 0, 1);  // spxstre
        }
        if (blk == 0 || blk == 4) {
            put_spx_strategy(w, kBegf, kEndf, {});
            put_spx_coordinates(w, kBands, 1 + blk);
            put_spx_coordinates(w, kBands, 2 + blk);
        } else if (blk == 2) {
            w.put(0, 1);  // spxinu
        } else if (blk == 5) {
            w.put(1, 1);  // spxcoe[0]
            put_spx_coordinates(w, kBands, 9);
            w.put(0, 1);  // spxcoe[1]
        } else if (blk == 1) {
            w.put(0, 2);  // spxcoe
        }
        if (blk == 0) {
            w.put(0, 4);  // rematflg
        } else {
            w.put(0, 1);  // rematstr
        }
        if (blk == 2) {
            w.put(0, 6 * kChannels);  // chbwcod
        }
        if (blk % 2 == 0 && blk <= 4) {
            put_channel_exponents(w, blk == 2 ? kFullEndmant : spx_start);
        }
        w.put(0, 1);  // convsnroffste
    }
    const std::size_t end = w.bit_count();
    const auto trace = decode_frame(end_frame(w), end);

    CHECK(trace.blocks[1].spxinu);
    check_coordinates(trace.blocks[1].channels[1].spxco, spx_coordinates(kBands, 2));
    CHECK_FALSE(trace.blocks[3].spxinu);
    CHECK_FALSE(trace.blocks[3].channels[0].in_spx);
    CHECK(trace.blocks[4].channels[0].in_spx);
    check_coordinates(trace.blocks[4].channels[0].spxco, spx_coordinates(kBands, 5));
    check_coordinates(trace.blocks[4].channels[1].spxco, spx_coordinates(kBands, 6));
    check_coordinates(trace.blocks[5].channels[0].spxco, spx_coordinates(kBands, 9));
    check_coordinates(trace.blocks[5].channels[1].spxco, spx_coordinates(kBands, 6));
}

TEST_CASE("a spectral extension region that moves takes its band structure by sub-band",
          "[eac3][decoder][spx]") {
    // Table E1.4 indexes spxbndstrc by the absolute sub-band. Block 0 sends the flags of sub-bands
    // 3 to 6. Block 2 starts the region at sub-band 4 and sends none, so it uses those of 5 and 6.
    constexpr std::array<bool, 4> kStructure = {true, true, false, false};
    const int first_start = eac3::spx_band_start(eac3::spx_begin_subbnd(0));
    const int second_start = eac3::spx_band_start(eac3::spx_begin_subbnd(2));

    BitWriter w = begin_frame({}, {}, {true, false, true, false, false, false});
    for (int blk = 0; blk < kBlocksPerFrame; ++blk) {
        w.put(0, 1);  // dynrnge
        if (blk > 0) {
            w.put(blk == 2 ? 1 : 0, 1);  // spxstre
        }
        if (blk == 0) {
            put_spx_strategy(w, 0, 2, kStructure);  // bands {2, 3, 4}, {5} and {6}
            put_spx_coordinates(w, 3, 1);
            put_spx_coordinates(w, 3, 2);
        } else if (blk == 2) {
            put_spx_strategy(w, 2, 2, {});  // bands {4}, {5} and {6}
            for (int ch = 0; ch < kChannels; ++ch) {
                w.put(1, 1);  // spxcoe
                put_spx_coordinates(w, 3, 5 + ch);
            }
        } else {
            w.put(0, 2);  // spxcoe
        }
        w.put(0, blk == 0 ? 3 : 1);  // rematflg, then rematstr
        if (blk == 0 || blk == 2) {
            put_channel_exponents(w, blk == 0 ? first_start : second_start);
        }
        w.put(0, 1);  // convsnroffste
    }
    const std::size_t end = w.bit_count();
    const auto trace = decode_frame(end_frame(w), end);

    check_coordinates(trace.blocks[1].channels[0].spxco, spx_coordinates(3, 1));
    check_coordinates(trace.blocks[5].channels[0].spxco, spx_coordinates(3, 5));
    check_coordinates(trace.blocks[5].channels[1].spxco, spx_coordinates(3, 6));
}

TEST_CASE("a strategy sent again keeps the coordinates it does not send",
          "[eac3][decoder][coupling][spx]") {
    // cplcoe, ecplparam1e and spxcoe at 0 mean "the previous values stay in effect", also in the
    // block that sends the tool's strategy again.
    const bool enhanced = GENERATE(false, true);
    CAPTURE(enhanced);
    constexpr int kSpxBegf = 7;   // sub-band 11, bin 157
    constexpr int kSpxEndf = 5;   // sub-band 13
    constexpr int kSpxBands = 1;  // Table E2.11 joins sub-bands 11 and 12
    constexpr int kEcplBegf = 5;
    const int spx_start = eac3::spx_band_start(eac3::spx_begin_subbnd(kSpxBegf));
    constexpr int kCplBegf = 4;
    const int cpl_start =
        enhanced
            ? eac3::kEcplSubBandTab[static_cast<std::size_t>(eac3::ecpl_begin_subbnd(kEcplBegf))]
            : coupling::start_mant(kCplBegf);
    const int ecpl_bands = eac3::ecpl_group_bands(eac3::ecpl_begin_subbnd(kEcplBegf),
                                                  eac3::ecpl_end_subbnd_from_spx(kSpxBegf),
                                                  eac3::kDefaultEcplBandStructure)
                               .count;
    const int cpl_subbands = coupling::sub_band_count(kCplBegf, eac3::derived_cplendf(kSpxBegf));
    REQUIRE((spx_start - cpl_start) % 12 == 0);

    BitWriter w =
        begin_frame({true, true, true, true, true, true}, {true, false, true, false, false, false},
                    {true, false, false, false, false, false});
    for (int blk = 0; blk < kBlocksPerFrame; ++blk) {
        const bool strategy = blk == 0 || blk == 2;
        w.put(0, 1);  // dynrnge
        if (blk > 0) {
            w.put(strategy ? 1 : 0, 1);  // spxstre
        }
        if (strategy) {
            put_spx_strategy(w, kSpxBegf, kSpxEndf, {});
        }
        if (blk == 0) {
            put_spx_coordinates(w, kSpxBands, 3);
            put_spx_coordinates(w, kSpxBands, 4);
        } else {
            w.put(0, 2);  // spxcoe
        }
        if (strategy) {
            w.put(enhanced ? 1 : 0, 1);  // ecplinu
            if (enhanced) {
                w.put(kEcplBegf, 4);
                w.put(0, 1);  // ecplbndstrce
            } else {
                w.put(0, 1);  // phsflginu
                w.put(kCplBegf, 4);
                w.put(1, 1);  // cplbndstrce
                w.put(0, cpl_subbands - 1);
            }
        }
        if (enhanced) {
            w.put(0, 1);  // ecplangleintrp
        }
        for (int ch = 0; ch < kChannels; ++ch) {
            if (blk > 0) {
                w.put(0, 1);  // cplcoe, ecplparam1e
                if (enhanced && ch > 0) {
                    w.put(0, 1);  // ecplparam2e
                }
            } else if (enhanced) {
                for (int bnd = 0; bnd < ecpl_bands; ++bnd) {
                    w.put(static_cast<std::uint32_t>(3 + ch + bnd), 5);  // ecplamp
                }
                for (int bnd = 0; ch > 0 && bnd < ecpl_bands; ++bnd) {
                    w.put(static_cast<std::uint32_t>(10 + bnd), 6);  // ecplangle
                    w.put(2, 3);                                     // ecplchaos
                }
            } else {
                w.put(1, 2);  // mstrcplco
                for (int bnd = 0; bnd < cpl_subbands; ++bnd) {
                    w.put(static_cast<std::uint32_t>(2 + ch + (bnd % 4)), 4);
                    w.put(6, 4);
                }
            }
            if (enhanced && ch > 0) {
                w.put(0, 1);  // ecpltrans
            }
        }
        w.put(0, blk == 0 ? 4 : 1);  // rematflg, then rematstr
        if (blk == 0) {
            put_flat_exponents(w, (spx_start - cpl_start) / 12);
            put_channel_exponents(w, cpl_start);
        }
        w.put(0, 1);  // convsnroffste
        if (blk == 0) {
            w.put(0, 6);  // cplfleak, cplsleak
        } else {
            w.put(0, 1);  // cplleake
        }
    }
    const std::size_t end = w.bit_count();
    const auto trace = decode_frame(end_frame(w), end);

    for (std::size_t ch = 0; ch < 2; ++ch) {
        CAPTURE(ch);
        const auto& sent = trace.blocks[0].channels[ch];
        const auto& kept = trace.blocks[2].channels[ch];
        check_coordinates(sent.spxco, spx_coordinates(kSpxBands, 3 + static_cast<int>(ch)));
        CHECK(kept.spxco == sent.spxco);
        if (enhanced) {
            REQUIRE(sent.ecplamp.size() == static_cast<std::size_t>(ecpl_bands));
            CHECK(sent.ecplamp[1] == 4 + static_cast<int>(ch));
            CHECK(kept.ecplamp == sent.ecplamp);
            CHECK(kept.ecplangle == sent.ecplangle);
            CHECK(kept.ecplchaos == sent.ecplchaos);
        } else {
            REQUIRE(sent.cplco.size() == static_cast<std::size_t>(cpl_subbands));
            CHECK(sent.cplco[0] > 0.0);
            CHECK(kept.cplco == sent.cplco);
        }
    }
}
