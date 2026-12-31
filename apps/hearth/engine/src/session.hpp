#pragma once

#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/ac4/core/toc.hpp"
#include "iclforge/ac4/decoder/decoder.hpp"
#include "item_source.hpp"
#include "coded_stream.hpp"
#include "container_input.hpp"
#include "queue.hpp"
#include "decoder_settings.hpp"
#include "stream_decoder.hpp"
#include "truehd_index.hpp"

// One queue item, opened.
//
// The session owns the source of the item's bytes and what a walk over them
// found - where its access units lie, how many samples each codes, its rate
// and width - and reads them, a window at a time, through a StreamDecoder on
// request. It owns no decoder and no output: the player keeps one
// StreamDecoder for the output layout and hands it to whichever session is
// current, which is what lets one item end and the next begin without
// anything being reopened.
//
// Splitting and timing are io::scan()'s, not a second reading of the same
// headers (apps::index_ac3() has it read one frame period at a time, so the
// stream is never whole in memory): a scan already reports an AC-3 stream, an
// E-AC-3 stream and an AC-3 core carrying E-AC-3 dependents as the right
// units, and records each unit's own length - 1536 samples for AC-3, and 256,
// 512, 768 or 1536 for an E-AC-3 unit, which a player that assumes 1536 gets
// wrong in both its duration and its seeks.
//
// An item plays only the part of its stream its loader says to: an MP4 edit
// list's priming at the start and padding at the end are decoded - the
// decoder needs them - but never delivered, so two such items join with
// nothing of either encoder's making between them (the plan's Gapless
// playback section). Positions and durations count from the start of that
// part.
//
// A decoder that starts part-way through a stream - after a seek, or when the
// settings change and a new one takes over - has none of the overlap the unit
// before would have left it, and its first block would differ from an
// unbroken decode's. So it starts one unit early, and that unit is decoded
// and dropped: from the first frame delivered on, the audio is what an
// unbroken decode gives.
//
// No file I/O: the path is turned into bytes by an ItemLoader, which the
// application supplies (reading the file and demuxing Matroska, MP4 or
// MPEG-TS through apps/shared/media/src/container_input.hpp, whose functions the engine
// does not compile) and a test supplies over memory.
//
// AC-4: the units are the stream's sync frames, and
// each one's length the samples iclforge::ac4::Decoder puts out for it, which
// ac4_stream.hpp works out before anything is decoded. What differs is where
// a decoder can start. An AC-4 decoder needs the configuration an I-frame
// sends, and its output runs behind its input by latency_samples() - 1,313
// samples at frame_rate_index 13, more where the sample rate converter runs -
// through filters whose memory the frames before carry. So a decoder starting
// part-way through starts at the last I-frame at least kAc4PreRollSamples
// before the unit wanted, and everything before that unit is decoded and
// dropped; what comes out from there is an unbroken decode's, but for the
// dynamic range control's gain smoothing, whose state takes longer than any
// pre-roll to settle where the stream compresses hard. The latency is not
// heard: StreamDecoder drops it at the start and brings out what it held back
// at the end, so a unit's sound comes out at the unit's own place (`forge
// decode`, which writes what the decoder puts out, leaves it in). A frame waiting
// for an I-frame puts out nothing, and plays as silence of its length.
//
// TrueHD and MLP: 1,200 units a second, so
// the units are not listed one by one. truehd_index.hpp indexes the units a decoder can join at,
// and every unit has the same length, so a unit's start is its number times that; the session holds
// that index and a cursor on the stream's source (which an ItemLoader may give as a file read in
// windows rather than as bytes), and an item's duration and its samples are exact to the last,
// less the padding the last unit counts. A decoder can only start at a unit with a major sync, so a
// seek, or a handover to a new decoder, starts at the last indexed one before the place wanted,
// decodes forward and drops what comes before it. The audio from the place wanted on is what an
// unbroken decode gives, and nothing is rounded to a restart. A unit the decoder cannot read plays
// as silence of its length until the next restart header (StreamDecoder).
//
// One programme: an AC-4 stream is sent to a sink whole, and a sink decodes
// the presentation it would choose with no preferences; ac4_presentation()
// says which the listener's choice would play, for the player to compare.

namespace iclforge::inline v1::hearth {

// What an ItemLoader hands over: the item's elementary stream, and the part
// of it to play.
struct LoadedItem {
    // The stream, whole in memory. Empty when `source` is set.
    std::vector<std::byte> bytes{};
    // A stream the loader has not read into memory: the session indexes it and reads it as it plays
    // (coded_stream.hpp, truehd_stream.hpp). Set instead of `bytes`. read_item_bytes() gives the
    // stream of either.
    std::shared_ptr<ByteSource> source{};
    // `bytes` or `source` is a TrueHD or MLP stream: the container's track says so, or the file's
    // first bytes. Without it a stream whose first bytes are a TrueHD access unit with a major sync
    // is taken for one all the same.
    bool truehd = false;
    // Samples at the stream's rate to decode but not play, from the start.
    std::uint64_t skip_samples = 0;
    // Samples to play after those, or to the end when unset.
    std::optional<std::uint64_t> play_samples = std::nullopt;
    // Anything to show beside the item: an edit list that could not be
    // applied, say.
    std::string note{};
    // What the file's container said about the stream, for the media
    // information; empty for a bare elementary stream.
    apps::ContainerFacts container{};
    // Set when the file holds an AC-3, E-AC-3 or AC-4 track beside the one this item is (which is
    // TrueHD, the first track Hearth can play, as a remux has it first): reads that track in its
    // place. A Session opened with TrackPreference::kCompressed calls it.
    std::function<std::expected<LoadedItem, std::string>()> compressed_track{};
};

// The item's stream in memory, wherever it is: for what works on a whole song, and not for playing.
[[nodiscard]] inline std::vector<std::byte> read_item_bytes(const LoadedItem& item) {
    return item.source ? apps::read_whole(*item.source) : item.bytes;
}

// What reads an item, given to a session, a player or an inspector: a function of the item's path
// and, for a file with several audio tracks, of the one to read (ContainerFacts::track). A function
// of the path alone reads items that have no tracks to choose from, and refuses one that is asked
// for.
class ItemLoader {
public:
    using Result = std::expected<LoadedItem, std::string>;
    using Track = std::optional<std::uint64_t>;

    ItemLoader() = default;
    template <typename Fn>
        requires(!std::same_as<std::remove_cvref_t<Fn>, ItemLoader> &&
                 (std::is_invocable_r_v<Result, Fn&, const std::string&, Track> ||
                  std::is_invocable_r_v<Result, Fn&, const std::string&>))
    ItemLoader(Fn fn) {  // NOLINT(google-explicit-constructor): a function is given as one.
        if constexpr (std::is_invocable_r_v<Result, Fn&, const std::string&, Track>) {
            load_ = std::move(fn);
        } else {
            load_ = [load = std::move(fn)](const std::string& path, Track track) mutable -> Result {
                if (track) {
                    return std::unexpected(std::string{"The item has no tracks to choose from."});
                }
                return load(path);
            };
        }
    }

    [[nodiscard]] explicit operator bool() const { return static_cast<bool>(load_); }
    [[nodiscard]] Result operator()(const std::string& path, Track track = std::nullopt) const {
        return load_(path, track);
    }

private:
    std::function<Result(const std::string&, Track)> load_;
};

class Session {
public:
    // A unit's report, with how many of the frames the item plays came from
    // it; units the item plays nothing of are not reported.
    using ReportFn = std::function<void(const UnitReport& report, std::size_t frames)>;
    // An access unit the item plays, as the stream carries it, the samples it
    // codes, and where its first one is, counted from the start of what the
    // item plays: what a bitstream output sends.
    using SentFn = std::function<void(std::span<const std::byte> unit, std::uint32_t samples,
                                      std::uint64_t start)>;

    // What a decoder starting part-way through an AC-4 stream decodes and
    // drops before the unit wanted, at least: past the decoder's latency
    // (1,313 samples at frame_rate_index 13, up to about 2,300 with the
    // sample rate converter) and the frame alignment and QMF history behind
    // it, with room to spare.
    static constexpr std::uint64_t kAc4PreRollSamples = 6144;

    // Loads `path` and scans it. The error is a sentence for the queue list.
    // `programme` picks one programme of a multi-programme E-AC-3 stream by
    // its independent substream id; unset, or naming one the stream does not
    // carry (which the item's note then says), the first plays. An AC-4
    // stream plays whichever presentation its decoder is set to, and
    // `presentation` is only what the item's facts describe: its channels.
    // `container_track` is the audio track of the file to play, by its id; a
    // file that has no such track does not open. Unset, the loader takes the
    // first it can play, and `track` says whether a compressed one goes
    // before it.
    [[nodiscard]] static std::expected<Session, std::string> open(
        const std::string& path, const ItemLoader& loader,
        std::optional<int> programme = std::nullopt,
        const iclforge::ac4::PresentationChoice& presentation = {},
        TrackPreference track = TrackPreference::kBest,
        std::optional<std::uint64_t> container_track = std::nullopt);

    Session(Session&&) noexcept = default;
    Session& operator=(Session&&) noexcept = default;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session() = default;

    [[nodiscard]] const ItemFacts& facts() const { return facts_; }
    [[nodiscard]] std::size_t unit_count() const {
        return index_ ? static_cast<std::size_t>(index_->units) : units_.size();
    }
    // The programme's first access unit, as the stream carries it.
    [[nodiscard]] std::span<const std::byte> first_unit() const { return first_unit_; }
    // The programme playing: its independent substream id (0 for AC-3 and
    // AC-4).
    [[nodiscard]] int programme() const { return programme_; }
    // Whether that is the stream's first programme, which is the one a
    // receiver decodes when the stream is sent to it whole. Always, for AC-4:
    // see ac4_presentation().
    [[nodiscard]] bool first_programme() const { return first_programme_; }
    // Mixes the associated service labelled `bsmod` into the programme from the next unit decoded,
    // or none (DecoderSettings::associated_service). The first of the stream's other programmes
    // with that label is taken; a stream without one, a 1+1 programme, which has no soundfield to
    // mix into, and a karaoke one play as they are.
    void choose_associated(std::optional<int> bsmod);
    // The service being mixed in, or nothing.
    [[nodiscard]] const std::optional<apps::AssociatedChoice>& associated() const {
        return associated_;
    }
    // Whether the item is AC-4.
    [[nodiscard]] bool ac4() const { return ac4_; }
    // The file holds an AC-3, E-AC-3 or AC-4 track that this item is not, because the track it
    // plays came first: opening the item again with TrackPreference::kCompressed plays that one.
    [[nodiscard]] bool has_compressed_track() const { return has_compressed_track_; }
    // Whether the item is TrueHD or MLP, and what the index of its stream says.
    [[nodiscard]] bool truehd() const { return index_.has_value(); }
    [[nodiscard]] const TruehdIndex* truehd_index() const { return index_ ? &*index_ : nullptr; }
    // The presentation of the stream's first table of contents that an AC-4
    // decoder set to `choice` plays (iclforge::ac4::select_presentation()); nothing for
    // an item that is not AC-4, or a choice nothing meets. A sink decodes the
    // presentation of the default choice, {}.
    [[nodiscard]] std::optional<std::size_t> ac4_presentation(
        const iclforge::ac4::PresentationChoice& choice) const;
    // The samples the unit covering `position` codes, counted from the start
    // of what the item plays.
    [[nodiscard]] std::uint32_t unit_samples_at(std::uint64_t position) const;
    // Every sample the item plays: the part of the stream its loader named,
    // counted from the units' own lengths.
    [[nodiscard]] std::uint64_t total_samples() const { return window_end_ - window_start_; }
    // Everything the item plays has been delivered, and the decoder has let
    // go of the stream.
    [[nodiscard]] bool finished() const { return finished_; }

    // Decodes units until at least `wanted` frames have been delivered, and
    // releases the end of the stream once the last frame the item plays has
    // gone - so an item that has finished has delivered every frame it will
    // ever deliver. Each unit's report follows its frames. `sent`, when
    // given, is handed each unit the item plays as it goes into the decoder:
    // the priming units before the item's part, and the unit a decoder
    // starting part-way through is primed with, are decoded and not sent.
    // Returns the frames this call delivered; an undecodable unit ends the
    // call with the reason, having been sent, and the session carries on from
    // the next unit if asked again.
    [[nodiscard]] std::expected<std::size_t, std::string> render(StreamDecoder& decoder,
                                                                 const StreamDecoder::BlockFn& deliver,
                                                                 std::size_t wanted,
                                                                 const ReportFn& reported = {},
                                                                 const SentFn& sent = {});

    // For a bitstream output, which can only send whole units: the part the
    // item plays grows to the whole units it touches, so what is decoded and
    // delivered is what is sent. A receiver decodes a whole frame, so an edit
    // list's priming or padding inside the first or last unit is heard.
    // Called before anything is rendered.
    void play_whole_units();
    [[nodiscard]] bool whole_units() const { return whole_units_; }

    // The next frame delivered is the first of the unit covering `to`,
    // counted from the start of what the item plays and clamped to it. The
    // decoder is reset - what it holds belongs to the old place - and primed
    // with the unit before.
    void seek(std::chrono::milliseconds to, StreamDecoder& decoder);
    // For an output that is sent the item's units and cannot start in the middle of a TrueHD restart
    // interval: the next frame delivered, and the next unit sent, is the first of the last indexed
    // unit with a major sync at or before the one covering `to`. That is before the place asked for,
    // and position_samples() says where. Any other item seeks as seek() does.
    void seek_to_restart(std::chrono::milliseconds to, StreamDecoder& decoder);
    // The same as seek() to the sample: the next frame delivered is `position`, counted from the
    // start of what the item plays and clamped to it. What seek() does with a time at the item's rate.
    void seek_to_sample(std::uint64_t position, StreamDecoder& decoder);

    // For a new decoder taking over from `current`: everything `current` has
    // held back comes out now through `deliver`, and the session carries on
    // from the unit it would have decoded next, primed with the unit before -
    // so nothing is lost, nothing repeats, and the handover cannot be heard
    // beyond what the new decoder's own settings change. The caller replaces
    // `current` with the new decoder before the next render().
    void hand_over(StreamDecoder& current, const StreamDecoder::BlockFn& deliver,
                   const ReportFn& reported = {});

    // Where the next frame render() delivers sits, in samples from the start
    // of what the item plays.
    [[nodiscard]] std::uint64_t position_samples() const;

private:
    Session() = default;

    // Where the frames and reports a render() call is delivering go, for the
    // call's window callbacks, and the frame count the current decoder call
    // started at.
    struct Target {
        const StreamDecoder::BlockFn* deliver = nullptr;
        std::size_t* frames = nullptr;
        const ReportFn* reported = nullptr;
        std::size_t unit_start = 0;
    };

    // Hands on the part of a decoded block the item plays, if any.
    void deliver_window(const Target& target, std::span<const std::span<const float>> slots,
                        std::size_t n);
    // Hands on a unit's report if the item played any of its frames.
    static void report_window(const Target& target, const UnitReport& report);
    // The decoder's report callback for `target`, or none when it has no
    // caller to go to.
    static StreamDecoder::UnitFn unit_reports(Target& target);
    // The next frame delivered is the first of `unit`, with the unit before it
    // decoded first and dropped.
    void start_at(std::size_t unit, StreamDecoder& decoder);

    // The associated service's units that start in [from, to), in stream samples. Valid until the
    // next call.
    [[nodiscard]] std::span<const std::span<const std::byte>> service_units(std::uint64_t from,
                                                                            std::uint64_t to);
    // The unit a decoder starting at `unit` begins with: the one before for
    // AC-3 and E-AC-3, for AC-4 an I-frame kAc4PreRollSamples or more
    // before it, where the stream has one, and for TrueHD or MLP the last
    // indexed unit with a major sync at or before it.
    [[nodiscard]] std::size_t first_decoded(std::size_t unit) const;

    // Where a unit starts, in stream samples: the sum of the lengths before it. `unit` may be
    // unit_count(), which is the stream's end.
    [[nodiscard]] std::uint64_t start_of(std::size_t unit) const;
    // The last unit starting at or before `sample`, or the last unit if there is none after it.
    [[nodiscard]] std::size_t unit_containing(std::uint64_t sample) const;
    // Opens a TrueHD or MLP item: indexes source_.
    [[nodiscard]] std::expected<void, std::string> open_truehd(const std::string& path,
                                                               std::string& note);

    // Where the stream is read from, and the window on it that units_ are read through (TrueHD and
    // MLP have cursor_ in its place).
    std::shared_ptr<ByteSource> source_;
    std::optional<apps::StreamWindow> reader_;
    // An AC-3 or E-AC-3 stream's description, and where the units of its programmes lie.
    ac3::io::ScannedStream scanned_{};
    std::vector<apps::ProgrammeUnits> programme_units_;
    // The programme's access units, and the stream sample each starts at -
    // one more entry than there are units, the last being the stream's end.
    std::vector<apps::CodedUnit> units_;
    std::vector<std::uint64_t> starts_;
    int programme_ = 0;
    bool first_programme_ = true;
    // The associated service mixed in: which it is, its access units, the stream sample each starts
    // at (one more entry than there are units), and the window they are read through.
    std::optional<apps::AssociatedChoice> associated_;
    std::vector<apps::CodedUnit> associated_units_;
    std::vector<std::uint64_t> associated_starts_;
    std::optional<apps::StreamWindow> service_reader_;
    std::vector<std::span<const std::byte>> service_views_;
    // AC-4: the first frame's table of contents, and which units are
    // I-frames (sized with the units, set by index).
    bool ac4_ = false;
    bool has_compressed_track_ = false;
    iclforge::ac4::Toc ac4_toc_{};
    std::vector<bool> iframes_;
    // A copy of the first unit.
    std::vector<std::byte> first_unit_;
    // TrueHD and MLP: the index of the stream's restarts, the cursor on it, and the bytes the
    // cursor had passed over as of the last unit handed to a decoder (any more is lost data).
    std::optional<TruehdIndex> index_;
    std::optional<TruehdCursor> cursor_;
    std::uint64_t skipped_seen_ = 0;
    ItemFacts facts_{};
    // The part of the stream the item plays, in stream samples.
    std::uint64_t window_start_ = 0;
    std::uint64_t window_end_ = 0;
    // The next unit to decode, and the stream sample the next frame the
    // decoder hands over sits at.
    std::size_t next_ = 0;
    std::uint64_t next_frame_ = 0;
    // Frames before this are a priming unit's, decoded and not delivered.
    std::uint64_t skip_until_ = 0;
    bool finished_ = false;
    bool whole_units_ = false;
};

}  // namespace iclforge::hearth
