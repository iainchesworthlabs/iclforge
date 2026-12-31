#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "iclforge/base/bitreader.hpp"
#include "decoder/syntax/context.hpp"

// The audio spectral frontend's syntax (ETSI TS 103 190-1 V1.4.1 clauses 4.2.7
// and 4.2.8, semantics 4.3.6) and stereo audio processing's (4.2.10, 4.3.8):
// sf_info, sf_info_lfe, sf_data, chparam_info and sap_data.
//
// The speech spectral frontend has no sf_info() fields and is read by
// parse_ssf_data() (syntax/ssf.hpp), which the channel elements call in place
// of parse_sf_data() for a track that selects it.

namespace iclforge::inline v1::ac4::detail {

inline constexpr int kMaxWindows = 16;       // 4.3.6.2.6: num_windows is at most 16
inline constexpr int kMaxSfb = 64;           // max_sfb is at most 6 bits
inline constexpr int kLongFrameIndex = 4;    // Pseudocode 2's "long frame" transform length index

// A value for each window group, of which a frame has from one to sixteen: only the groups it has
// take memory. A frame of one long block, as most are, has one group, which is kept in the object,
// so such a frame allocates nothing here. A group that no one wrote reads as T{}, and writing one
// makes it and those before it.
template <typename T>
class PerGroup {
   public:
    // `groups` of them, each T{}.
    void reset(std::size_t groups) {
        first_ = T{};
        others_.assign(groups > 1 ? groups - 1 : 0, T{});
    }

    [[nodiscard]] T& operator[](std::size_t g) {
        if (g == 0) {
            return first_;
        }
        if (g > others_.size()) {
            others_.resize(g);
        }
        return others_[g - 1];
    }
    [[nodiscard]] const T& operator[](std::size_t g) const noexcept {
        static constexpr T kUnwritten{};
        if (g == 0) {
            return first_;
        }
        return g <= others_.size() ? others_[g - 1] : kUnwritten;
    }

   private:
    T first_{};
    std::vector<T> others_;
};

// asf_transform_info() and asf_psy_info() with Pseudocodes 2 to 5's helpers.
struct AsfPsyInfo {
    // 4.2.8.1. transf_length[] holds transform length INDICES (Tables 100 to
    // 105), not sample counts; get_transf_length() returns 4 for a long frame.
    bool b_long_frame = true;
    std::array<int, 2> transf_length{};
    // Set when frame_len_base < 1536, where one index covers the whole frame.
    bool single_transf_length = false;

    // 4.2.8.2
    bool b_dual_maxsfb = false;
    bool b_side_limited = false;
    bool b_different_framing = false;
    std::array<int, 2> max_sfb{};
    std::array<int, 2> max_sfb_side{};
    int n_grp_bits = 0;
    std::array<std::uint8_t, kMaxWindows> scale_factor_grouping{};

    // Pseudocode 3 and 4.
    int num_windows = 1;
    int num_window_groups = 1;
    std::array<std::uint8_t, kMaxWindows> window_to_group{};
    std::array<std::uint8_t, kMaxWindows> num_win_in_group{};
};

struct SfInfo {
    bool is_lfe = false;       // read by sf_info_lfe()
    int spec_frontend = 0;     // 0 = ASF, 1 = SSF (Table 94)
    AsfPsyInfo psy{};
};

// Pseudocode 2: the transform length index of window group g.
[[nodiscard]] int get_transf_length(const SubstreamContext& ctx, const AsfPsyInfo& psy, int g) noexcept;

// The transform length in samples at the internal rate for an index at this
// frame_len_base (Tables 99, 100 and 103).
[[nodiscard]] int transform_length_samples(const SubstreamContext& ctx, int index) noexcept;

// Pseudocode 5. `side_channel` is Pseudocode 5's b_side_channel: set while the
// side channel of an ASPX_ACPL_1 pair is read.
[[nodiscard]] int get_max_sfb(const SubstreamContext& ctx, const AsfPsyInfo& psy, int g,
                              bool side_channel) noexcept;

struct AsfSection {
    std::uint8_t cb = 0;
    std::uint8_t start = 0;  // scale factor band
    std::uint8_t end = 0;    // one past the last band
};

// ac4_hsf_ext_substream()'s own header (Table 17): max_sfb_ext_hsf[0] and,
// when the owning element's first track has b_different_framing set, [1] -
// the only b_different_framing known before any track's asf_section_data()
// (which needs this value) has been read. Peeked from the extension
// substream before the owner's own content is read; see
// parse_hsf_ext_header().
struct HsfExtHeader {
    std::array<int, 2> max_sfb_ext_hsf{};
};

// get_max_sfb_hsf(g), 4.3.16.2 Pseudocode 18: get_max_sfb(g) plus this
// group's share of the HSF extension's own additional bands.
[[nodiscard]] int get_max_sfb_hsf(const SubstreamContext& ctx, const AsfPsyInfo& psy, int g,
                                  const HsfExtHeader& hsf) noexcept;

// One section of the HSF extension's own scale factor bands: sfb at or past
// num_sfb_48(transform_length), the second half of a Table 39 split (see
// ERRATA.md, "asf_section_data()'s max_sfb, with an active HSF extension"),
// or a section that starts beyond it outright. `start`/`end` are absolute
// scale factor band indices, the same axis SfData's own sections use.
struct HsfSection {
    std::uint8_t cb = 0;
    int start = 0;
    int end = 0;
};

// sf_hsf_data()'s state for one track: 4.2.7.4 and 4.2.8.7 to 4.2.8.9
// (Tables 36a, 42a to 42c). Exists only where a track's HSF extension is
// active - kept separate from SfData, whose own per-sfb arrays are sized to
// kMaxSfb (64, what a 6-bit max_sfb needs) and would overflow at a 192 kHz
// extension's num_sfb (up to 111). Every per-sfb vector here is indexed by
// (sfb - start_sfb[g]), i.e. relative to this group's first HSF band.
struct HsfSfData {
    std::array<int, kMaxWindows> start_sfb{};    // num_sfb_48(transform_length) for group g
    std::array<int, kMaxWindows> max_sfb_hsf{};  // get_max_sfb_hsf(g)
    std::array<std::vector<HsfSection>, kMaxWindows> sections{};
    // sect_sfb_offset[g][sfb - start_sfb[g]] for sfb from start_sfb[g] to
    // max_sfb_hsf[g], relative to this group's first HSF line (offset 0).
    std::array<std::vector<std::uint32_t>, kMaxWindows> sect_sfb_offset{};
    std::array<std::vector<std::uint8_t>, kMaxWindows> sfb_cb{};

    // 4.2.8.7 asf_hsf_spectral_data(): this track's own HSF lines, the same
    // shape as SfData::quant_spec but concatenated across groups separately.
    std::vector<std::int16_t> quant_spec;
    std::array<std::vector<std::uint16_t>, kMaxWindows> max_quant_idx{};

    // 4.2.8.8 asf_hsf_scalefac_data().
    std::array<std::vector<std::int16_t>, kMaxWindows> dpcm_sf{};
    std::array<std::vector<bool>, kMaxWindows> scale_factor_present{};

    // 4.2.8.9 asf_hsf_snf_data(), read only when the owner's own
    // b_snf_data_exists (SfData::b_snf_data_exists) was set.
    std::array<std::vector<std::int16_t>, kMaxWindows> dpcm_snf{};
    std::array<std::vector<bool>, kMaxWindows> snf_present{};
};

// The bands of one window group of an sf_data().
struct SfGroup {
    // sect_sfb_offset[sfb] for sfb <= max_sfb(g) (Pseudocode 4, with the entry at max_sfb that
    // section ends need).
    std::array<std::uint16_t, kMaxSfb + 1> sect_sfb_offset{};
    std::array<std::uint16_t, kMaxSfb> max_quant_idx{};
    // The codebook index of each delta read (4.2.8.5, Table A.1, and 4.2.8.6, Table A.13), and the
    // bands that have a scale factor, or a noise level, at all.
    std::array<std::int16_t, kMaxSfb> dpcm_sf{};
    std::array<std::int16_t, kMaxSfb> dpcm_snf{};
    std::array<bool, kMaxSfb> scale_factor_present{};
    std::array<bool, kMaxSfb> snf_present{};
    std::array<std::uint8_t, kMaxSfb> sfb_cb{};
};

// One sf_data() of the ASF: 4.2.8.3 to 4.2.8.6.
struct SfData {
    // Per window group; parse_sf_data() makes the frame's.
    std::array<std::vector<AsfSection>, kMaxWindows> sections{};
    std::array<int, kMaxWindows> num_sec_lsf{};
    PerGroup<SfGroup> groups;
    std::array<int, kMaxWindows> max_sfb{};

    // 4.2.8.4: every quantised spectral line of the frame, in the order the
    // syntax reads them, signed, escapes resolved. Sixteen bits: an escape's magnitude is at
    // most 8 191 (Table 40; read_ext_code() refuses a longer ext_code).
    std::vector<std::int16_t> quant_spec;

    int reference_scale_factor = 0;  // 4.2.8.5

    // 4.2.8.6. first_scf_found is the value asf_scalefac_data() (Pseudocode 21) left it in after
    // this track's core bands - Table 42b's asf_hsf_scalefac_data() carries it on rather than
    // starting over, since a track whose core has no non-zero band still has one reference-setting
    // "first" scale factor to find.
    bool b_snf_data_exists = false;
    bool first_scf_found = false;
};

// sf_info(spec_frontend, b_dual_maxsfb, b_side_limited), 4.2.7.1.
[[nodiscard]] ParseResult parse_sf_info(BitReader& r, const SubstreamContext& ctx, int spec_frontend,
                                        bool b_dual_maxsfb, bool b_side_limited, SfInfo& out);

// sf_info_lfe(), 4.2.7.2.
[[nodiscard]] ParseResult parse_sf_info_lfe(BitReader& r, const SubstreamContext& ctx, SfInfo& out);

// sf_data(spec_frontend), 4.2.7.3, against the sf_info that governs it. `hsf`
// is the owning element's peeked HSF extension header, or nullptr where no
// extension is active for this substream; when set, asf_section_data() reads
// on to get_max_sfb_hsf(g) instead of get_max_sfb(g) and the bands at or
// past num_sfb_48 go to `hsf_out`, which must be set then, rather than `out` (see HsfSfData).
// `out`'s own fields are exactly as without HSF otherwise: a channel with no active extension is
// unaffected byte for byte. `out` must be new.
[[nodiscard]] ParseResult parse_sf_data(BitReader& r, const SubstreamContext& ctx,
                                        const SfInfo& info, bool side_channel,
                                        const HsfExtHeader* hsf, SfData& out, HsfSfData* hsf_out);

// Peeks ac4_hsf_ext_substream()'s header (Table 17): max_sfb_ext_hsf[0], and
// [1] when `b_different_framing` (the owning element's first track's own
// AsfPsyInfo::b_different_framing - see HsfExtHeader) is set. Reads exactly
// the bits Table 17 shows before its channel loop, so the reader is
// positioned to continue with sf_hsf_data() once every track's sf_data() has
// been read with the peeked header.
[[nodiscard]] ParseResult parse_hsf_ext_header(BitReader& r, bool b_different_framing, HsfExtHeader& out);

// sf_hsf_data(), 4.2.7.4: asf_hsf_spectral_data(), asf_hsf_scalefac_data()
// and asf_hsf_snf_data() (Tables 36a, 42a to 42c) for one track, using the
// section/codebook/offset state `core`'s own sf_data() call already built
// while reading with the extended bound (see parse_sf_data's `hsf`
// parameter). `hsf_out` must be the same HsfSfData that call populated, and
// `num_window_groups` the same track's SfInfo.psy.num_window_groups.
[[nodiscard]] ParseResult parse_sf_hsf_data(BitReader& r, int num_window_groups, const SfData& core,
                                            HsfSfData& hsf_out);

// chparam_info() and sap_data(), 4.2.10.
struct ChparamGroup {
    std::array<std::int16_t, kMaxSfb> dpcm_alpha_q{};  // Table A.1 indices
    std::array<bool, kMaxSfb> ms_used{};
    std::array<bool, kMaxSfb> sap_coeff_used{};
};

struct ChparamInfo {
    int sap_mode = 0;
    PerGroup<ChparamGroup> groups;
    bool sap_coeff_all = false;
    bool delta_code_time = false;
};

[[nodiscard]] ParseResult parse_chparam_info(BitReader& r, const SubstreamContext& ctx, const SfInfo& info,
                                             ChparamInfo& out);

// n_side_bits for a transform length index at this frame_len_base (Table 106).
[[nodiscard]] int n_side_bits(const SubstreamContext& ctx, int transform_index) noexcept;

}  // namespace iclforge::ac4::detail
