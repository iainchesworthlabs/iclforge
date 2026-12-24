#pragma once

#include <cstdint>

// How a TrueHD or MLP stream reaches one output when it is played by following the output: what
// `forge play` decides from what the endpoint says of itself. Header-only and free of any device
// call, so that a test can hold every branch on a machine with no output.

namespace iclforge::apps {

enum class TruehdPlayRoute : std::uint8_t {
    kPassthrough,    // MAT bursts (IEC 61937 data type 22), for the receiver to decode
    kDecodePcm,      // decoded here, on the ordinary output
    kTranscodeAc3,   // re-encoded as AC-3 and passed through
    kUnavailable,    // nothing the output takes, or nothing the caller allows
};

struct TruehdPlayFacts {
    // The stream.
    bool mat_carriage = false;   // TrueHD at a rate MAT has a link for; MLP has none
    int channels = 0;            // of its largest bed presentation
    std::uint32_t sample_rate = 0;
    // The output. takes_mat is what opening the eight-channel link said, never a descriptor alone:
    // bursts sent to an output that is not a bitstream link play as full-scale noise.
    bool takes_mat = false;
    bool takes_ac3 = false;
    bool takes_pcm = false;
    std::uint16_t pcm_channels = 0;  // 0: the output does not say
    // follow=off: passthrough or nothing.
    bool follow = true;
};

// Passthrough where it can be had. Otherwise PCM, which keeps the stream lossless, except on an
// output that says its PCM is stereo and takes AC-3 (an S/PDIF link): there AC-3 is what keeps a
// surround programme's channels. AC-3 has no rate above 48 kHz, so such a stream is decoded.
[[nodiscard]] constexpr TruehdPlayRoute truehd_play_route(const TruehdPlayFacts& facts) {
    if (facts.mat_carriage && facts.takes_mat) {
        return TruehdPlayRoute::kPassthrough;
    }
    if (!facts.follow) {
        return TruehdPlayRoute::kUnavailable;
    }
    const bool ac3_can_carry = facts.takes_ac3 && facts.sample_rate <= 48000U;
    const bool pcm_would_fold = facts.channels > 2 && facts.pcm_channels != 0 &&
                                facts.pcm_channels <= 2;
    if (ac3_can_carry && (pcm_would_fold || !facts.takes_pcm)) {
        return TruehdPlayRoute::kTranscodeAc3;
    }
    return facts.takes_pcm ? TruehdPlayRoute::kDecodePcm : TruehdPlayRoute::kUnavailable;
}

// The bed presentation, as a count of channels (2, 6 or 8), that an output of `output_channels`
// renders without a fold by the mixer: a TrueHD stream carries its own stereo and 5.1 downmixes in
// the substreams under the largest one. `channels` are what substreams 0, 1 and 2 decode to, 0 for
// one the stream lacks. 0 means the largest as it is: it fits, or the output does not say.
[[nodiscard]] constexpr int truehd_presentation_for_output(int first, int second, int third,
                                                           std::uint16_t output_channels) {
    const int largest = third != 0 ? third : second != 0 ? second : first;
    if (output_channels == 0 || largest <= output_channels) {
        return 0;
    }
    if (third != 0 && second != 0 && second <= output_channels) {
        return 6;
    }
    // Nothing under the first substream: a mono output is left to the mixer.
    return second != 0 ? 2 : 0;
}

}  // namespace iclforge::apps
