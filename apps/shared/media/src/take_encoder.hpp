#pragma once

// The encode half of a take, shared by `forge record`, `forge live` and `forge transcode` and by
// the Forge GUI's recording and live session: a frame of coded channels in, the units it completes
// out, in whichever codec the plan names. Compiled straight into each application, as the rest of
// apps/shared/media/src is.

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "iclforge/ac3/encoder/encoder.hpp"
#include "iclforge/ac3/encoder/plan.hpp"
#include "iclforge/ac3/meta/drc.hpp"
#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/ac4/encoder/encoder.hpp"
#include "ac4_objects_core.hpp"
#include "iclforge/objects/scene.hpp"
#include "recording_sink.hpp"

namespace iclforge::inline v1::apps {

// Which of Table 162's profiles a drc= curve is: plan::Metadata keeps the
// curve (meta::profile()), where AC-4 names the profile (drc_eac3_profile).
[[nodiscard]] std::optional<iclforge::ac3::meta::ProfileId> profile_id_of(
    const iclforge::ac3::meta::Profile& profile);
[[nodiscard]] iclforge::ac4::DrcProfile ac4_profile_of(iclforge::ac3::meta::ProfileId id);

// The AC-4 encoder configuration a plan asks for: its coded channels, rate
// and bitrate, its dialnorm in whole dB, and the DRC profile drc= names as
// drc_eac3_profile; AC-4's defaults for the rest (frame rate index 13, an
// I-frame every 24 frames, the codec mode the rate selects).
[[nodiscard]] iclforge::ac4::EncoderConfig ac4_config_for(const iclforge::ac3::plan::Plan& plan);

// The encode half of a record or live take, and of a transcode: the plan's
// encoder, AC-3, E-AC-3 or AC-4, a frame of its coded channels in, what that
// frame completes out. AC-4's encoder takes the channels in its own order (L
// R C, the LFE, Ls Rs) and holds frames back for its delay, so a frame in can
// complete none or two, and flush() ends the stream; its frames leave as sync
// frames with TS 103 190-2 Annex G's CRC.
class TakeEncoder {
   public:
    struct Unit {
        // An AC-3 frame, an E-AC-3 access unit or an AC-4 sync frame.
        std::vector<std::byte> bytes{};
        // AC-4: whether it is an I-frame (b_iframe_global); every AC-3 and
        // E-AC-3 unit starts afresh.
        bool sync = true;
    };

    TakeEncoder();
    ~TakeEncoder();
    TakeEncoder(const TakeEncoder&) = delete;
    TakeEncoder& operator=(const TakeEncoder&) = delete;
    TakeEncoder(TakeEncoder&&) noexcept;
    TakeEncoder& operator=(TakeEncoder&&) noexcept;

    // The encoder `plan` asks for, and for AC-4 `ac4` in place of
    // ac4_config_for(plan) where given (its channels, rate and bitrate taken
    // from the plan all the same). Empty where it opens, else why not.
    [[nodiscard]] std::string open(
        const iclforge::ac3::plan::Plan& plan,
        const std::optional<iclforge::ac4::EncoderConfig>& ac4 = std::nullopt);
    [[nodiscard]] std::size_t coded_channels() const { return coded_channels_; }

    // A frame of the plan's coded channels (plan::coded_channels' order),
    // each iclforge::ac3::kSamplesPerFrame long, `samples` of them the programme's: AC-4
    // codes those alone, AC-3 and E-AC-3 the frame whole. The units it
    // completes, or why the encoder refused it.
    [[nodiscard]] std::expected<std::vector<Unit>, std::string> encode(
        std::span<const std::span<const float>> coded, std::size_t samples = 1536);
    // An AC-4 object session instead of a plan: `initial` places each object, `lfe` marks the LFE
    // object, as for encode_ac4_objects. The coded channels are then the objects. Empty where it
    // opens, else why not.
    [[nodiscard]] std::string open_objects(
        const Ac4ObjectsParams& params, const std::vector<bool>& lfe,
        std::span<const iclforge::objects::oba::ObjectPlacement> initial);
    // The stream has one metadata update a frame of 2 048 samples, and a session gives the encoder
    // shorter blocks. The end of the frame that starts within the next `samples`, in samples from
    // the start of the session: when the positions that encode_objects() takes are for. Nothing
    // where no frame starts there.
    [[nodiscard]] std::optional<std::int64_t> object_update_due(std::size_t samples) const;
    // A block of each object's audio, all the same length. `placements` is where the objects are at
    // object_update_due(), reached by a ramp over that frame; it is not read where none is due.
    [[nodiscard]] std::expected<std::vector<Unit>, std::string> encode_objects(
        std::span<const std::span<const float>> objects,
        std::span<const iclforge::objects::oba::ObjectPlacement> placements);
    // What AC-4's encoder still holds, to the end of its last frame; nothing
    // for AC-3 and E-AC-3.
    [[nodiscard]] std::expected<std::vector<Unit>, std::string> flush();

    // AC-4's table of contents, which describes the stream to a container;
    // null for AC-3 and E-AC-3.
    [[nodiscard]] const iclforge::ac4::Toc* ac4_toc() const;
    // The largest sync frame the AC-4 encoder writes at its rate, 0 for AC-3
    // and E-AC-3.
    [[nodiscard]] std::size_t ac4_max_frame_bytes() const { return ac4_max_frame_bytes_; }

   private:
    // Takes an encoder that Encoder::create() made of `config`, or says why it made none.
    [[nodiscard]] std::string open_ac4(const iclforge::ac4::EncoderConfig& config);
    [[nodiscard]] std::vector<Unit> ac4_units(
        const std::vector<iclforge::ac4::EncodedFrame>& frames) const;

    std::unique_ptr<iclforge::ac3::FrameEncoder> ac3_;
    std::unique_ptr<iclforge::ac3::eac3::AccessUnitEncoder> eac3_;
    std::unique_ptr<iclforge::ac4::Encoder> ac4_;
    // The coded channel each of the AC-4 encoder's inputs takes, and the
    // views handed to it.
    std::vector<std::size_t> ac4_order_{};
    std::vector<std::span<const float>> ac4_views_{};
    std::size_t ac4_max_frame_bytes_ = 0;
    // An object session: the samples given to the encoder, and the updates of the block in hand.
    std::int64_t object_samples_ = 0;
    std::vector<iclforge::ac4::ObjectMetadataUpdate> object_updates_{};
    std::size_t coded_channels_ = 0;
};

// What an AC-4 take's containers need to know of the stream, from the table of contents of
// `encoder`, which is open on an AC-4 plan: the MPEG-TS frame length, the IEC 61937-14 burst type
// the rate needs, and the fragmented MP4 track of TS 103 190-2 Annexes E, G and H.
[[nodiscard]] RecordingSink::Ac4Carriage ac4_carriage(const TakeEncoder& encoder);

}  // namespace iclforge::apps
