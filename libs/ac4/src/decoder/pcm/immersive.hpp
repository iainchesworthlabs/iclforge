#pragma once

#include <span>
#include <vector>

#include "iclforge/ac4/decoder/decoder.hpp"
#include "decoder/pcm/aspx.hpp"

// The immersive element's tools beside A-CPL and A-JCC, ETSI TS 103 190-2
// V1.3.1: simple coupling (S-CPL, clause 5.3), in the time domain between the
// IMDCT and QMF analysis, and the gains the QMF domain applies after A-SPX -
// full decoding's in ASPX_SCPL (clause 4.8.3.11.3, Table 10), core decoding's
// in ASPX_SCPL with the A-SPX post-processing (clauses 4.8.3.11.2 and 5.4), and
// the gain core decoding applies in place of A-CPL (clause 4.8.3.14).
//
// The channels hold the intermediate signals A'' to K'' as pcm/routing.hpp's
// header comment gives them until these tools make channels of them.

namespace iclforge::inline v1::ac4::detail {

// Whether `codec_mode`, an immersive_mode, has the simple coupling of scpl_parts().
[[nodiscard]] bool couples_in_time(int codec_mode) noexcept;

// A part of clause 5.3.3's S-CPL, on channels that no other part takes: `gain` on channel `first`,
// or, where `second` is a channel, `gain` times their sum in `first` and their difference in
// `second`. Both are places in the list of speakers.
struct ScplPart {
    int first = -1;
    int second = -1;
    Real gain = Real{1};
};

// Clause 5.3.3 for an immersive element in `codec_mode` (an immersive_mode value), with b_5fronts
// where `fronts`. Each channel of `speakers` is in one part, and the pairs come first. In full
// decoding (Table 23) L, R and C are c_gain times A'', B'' and C'', and each coupled pair (Ls, Lb),
// (Rs, Rb), (Tfl, Tbl) and (Tfr, Tbr) is m_gain (D'' + H'', D'' - H''); with
// b_5fronts only C is c_gain times its signal, and (L, Lscr) and (R, Rscr) are
// (A'' + L'', A'' - L'') and (B'' + M'', B'' - M''), L'' and M'' being held in
// Lscr and Rscr. In core decoding (Table 24) every channel but the LFE is
// c_gain times its signal. c_gain is 2 in SCPL and 1 in ASPX_SCPL, m_gain the
// square root of 2 and 1. No parts in the other modes.
[[nodiscard]] std::vector<ScplPart> scpl_parts(int codec_mode, DecodingMode decoding, bool fronts,
                                               std::span<const Speaker> speakers);

// `part` on a frame of the IMDCT's output, in place: `second` is empty where the part has none.
void apply_scpl(const ScplPart& part, std::span<Real> first, std::span<Real> second) noexcept;

// The gains the immersive element's QMF domain applies to one channel after
// A-SPX, in its subbands below the sbx of the A-SPX data that carried it and
// from that sbx on.
struct BandGains {
    double low = 1.0;
    double high = 1.0;
};

// For a channel `speaker` of an immersive element in `codec_mode`:
//
//   full decoding, ASPX_SCPL     Tables 10 and 11: 2 for C, and for L and R but
//                                with b_5fronts, 1 for those and for Lscr and
//                                Rscr; the square root of 2 for the coupled
//                                pairs;
//   core decoding, ASPX_SCPL     clause 4.8.3.11.2: 2 for every channel A-SPX
//                                makes, and in the subbands from sbx of Ls, Rs,
//                                Tsl and Tsr, and with b_5fronts L and R (Table
//                                9), the post-processing's 0.841395 (-1.5 dB)
//                                as well;
//   core decoding, ASPX_ACPL_1   clause 4.8.3.14: 2 for every channel but the
//   and ASPX_ACPL_2              LFE, in place of A-CPL;
//
// and 1 elsewhere: full decoding's A-CPL (pcm/acpl.hpp) and A-JCC apply their
// own.
[[nodiscard]] BandGains immersive_gains(int codec_mode, DecodingMode decoding, bool fronts,
                                        Speaker speaker) noexcept;

// `gains` on `num_ts` slots of `matrix`, subbands below `sbx` and from it.
void apply_band_gains(std::span<QmfValue> matrix, int num_ts, int sbx, BandGains gains) noexcept;

}  // namespace iclforge::ac4::detail
