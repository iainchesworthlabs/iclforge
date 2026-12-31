// The player's two tasks and the ring between them. See
// ../include/iclforge/player.hpp for what this is and why it is here.

#include "iclforge/player.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <expected>
#include <optional>
#include <vector>

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/idf_additions.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "soc/soc_caps.h"

#include "iclforge/ac3/core/eac3_tables.hpp"
#include "lane_executor.hpp"
#include "objects_build.hpp"
#include "iclforge/ac3/core/tables.hpp"
#include "iclforge/ac3/decoder/serving.hpp"
#include "iclforge/ac3/io/elementary.hpp"
#include "iclforge/ac3/io/stream_accumulator.hpp"
#include "iclforge/objects/oamd.hpp"
#include "iclforge/render/render.hpp"

#include "iclforge/decode_heap.hpp"
#include "iclforge/unit_hold.hpp"

#if CONFIG_ICLFORGE_AC4
#include "ac4_bridge.hpp"
#include "ac4_objects.hpp"
#include "iclforge/ac4/io/elementary.hpp"
#endif

namespace iclforge::inline v1 {
namespace {

using iclforge::render::LayoutRenderer;
using iclforge::render::OutputLayout;

// One block per slot is what the player holds of the audio: 256 samples a slot,
// 1 KB, against the 6 KB a frame of them would be. Sixteen slots is §E3.8.2's
// cap on a rendered programme and OutputLayout's on a layout, and what the
// span arrays below are sized for; the samples themselves are sized from the
// play's own layout (Impl::block_storage).
constexpr std::size_t kMaxSlots = OutputLayout::kMaxSlots;

// One event group, shared by the two tasks and the caller. Bits are set and
// cleared by name below; nothing waits with clear-on-exit, so a bit meant for
// one task is never swallowed by another.
constexpr EventBits_t kSourceEnded = BIT0;    // fetch: read() returned 0 and everything is in the ring
constexpr EventBits_t kRewindRequest = BIT1;  // decode -> fetch: the ring is drained, go back
constexpr EventBits_t kRewound = BIT2;        // fetch -> decode: rewind() succeeded
constexpr EventBits_t kRewindFailed = BIT3;   // fetch -> decode: it could not
constexpr EventBits_t kStop = BIT4;           // caller -> both
constexpr EventBits_t kFetchExited = BIT5;
constexpr EventBits_t kDecodeExited = BIT6;
constexpr EventBits_t kFinished = BIT7;       // decode -> caller

// One decoded block as the renderer needs it. `bed` is the coded layout the
// channels are in; `objects` and `places` are the object signals and, on a
// unit's first block, what the renderer places them by.
constexpr std::size_t kMaxObjects = LayoutRenderer::kMaxObjects;

struct BlockView {
    int index = 0;
    std::span<const std::span<const float>> channels;
    std::span<const std::span<const float>> objects;
    const iclforge::ac3::eac3::chanmap::Layout* bed = nullptr;
    std::span<const iclforge::objects::oba::DisplayObject> places;
};

bool same_layout(const iclforge::ac3::eac3::chanmap::Layout& a,
                 const iclforge::ac3::eac3::chanmap::Layout& b) {
    if (a.count != b.count) {
        return false;
    }
    for (int i = 0; i < a.count; ++i) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

// The layout an access unit will decode to, from its headers alone: every
// syncframe's acmod and lfeon, a dependent's chanmap where it carries one,
// unioned in Table E2.5 order - which is how the decoder assembles it
// (§E3.8.2), and what its DecodedAccessUnit::layout reports afterwards. Needed
// BEFORE the decode because the block form hands the samples over during the
// call and the layout only after it; the decoded layout is checked against
// this once the call returns, and wins if they differ.
std::optional<iclforge::ac3::eac3::chanmap::Layout> peek_layout(std::span<const std::byte> unit) {
    std::uint16_t map = 0;
    std::size_t offset = 0;
    while (offset < unit.size()) {
        const auto header = iclforge::ac3::io::read_frame_header(unit.subspan(offset));
        if (!header || header->bytes == 0) {
            return std::nullopt;
        }
        const std::uint16_t own =
            iclforge::ac3::eac3::chanmap::acmod_map(header->acmod, header->lfe);
        if (header->kind == iclforge::ac3::io::StreamKind::kEac3 &&
            header->strmtyp == iclforge::ac3::eac3::StreamType::kDependent) {
            map |= header->chanmap.value_or(own);
        } else {
            map |= own;
        }
        offset += header->bytes;
    }
    if (map == 0) {
        return std::nullopt;
    }
    return iclforge::ac3::eac3::chanmap::expand(map);
}

}  // namespace

struct Player::Impl {
    Impl(const PlayerConfig& cfg, ByteSource& src, PcmSink& snk)
        : config(cfg), source(src), sink(snk), renderer(cfg.layout) {}

    PlayerConfig config;
    ByteSource& source;
    PcmSink& sink;
    LayoutRenderer renderer;

    // Decided at start() from the layout: the decoder's own §7.8 fold for a
    // stereo or mono layout, the renderer for everything else.
    std::optional<iclforge::ac3::DownmixTarget> fold;
    bool reconstruct = false;
    // The coded layout the renderer is set up for, from the headers of the
    // unit about to decode (see peek_layout) or the decoded layout of the
    // last one when the two disagreed.
    iclforge::ac3::eac3::chanmap::Layout bed{};
    bool have_bed = false;
    // The slots that bed reaches, kept with it; see StreamInfo::silent.
    std::uint16_t bed_fed = 0;
    // The word StreamInfo::render reports for a fold, set at start(); null when
    // the layout is rendered rather than folded.
    const char* fold_word = nullptr;
    // Which programme plays: the first E-AC-3 access unit's. A stream may
    // carry up to eight, as independent substreams (§E2.3.1.2), and they are
    // alternatives rather than layers - a second language, a commentary - so
    // the other programmes' units are skipped before they are decoded.
    std::optional<int> programme;

    EventGroupHandle_t events = nullptr;
    StreamBufferHandle_t ring = nullptr;
    // The ring's two allocations, owned here rather than by
    // xStreamBufferCreateWithCaps - see make_ring() for why.
    std::uint8_t* ring_storage = nullptr;
    StaticStreamBuffer_t* ring_struct = nullptr;
    bool ring_in_psram = false;
    TaskHandle_t fetch_task = nullptr;
    TaskHandle_t decode_task = nullptr;
    // Made by xTaskCreatePinnedToCoreWithCaps, so stop() deletes it with caps.
    bool decode_task_with_caps = false;

    // One block per slot of THIS play's layout, the spans the renderer writes
    // through, and the sink's view of them. Allocated at start(), reused for
    // every block, and released at stop() with the ring and the hold.
    //
    // Sized from the layout rather than for sixteen slots: as an array of
    // sixteen inside Impl it carried 4 KB of float storage a 7.1.4 play never
    // read, and 14 KB for a 2.0 one - internal RAM on a part without PSRAM,
    // which is exactly where the twelve-channel shape runs short first. In
    // PSRAM when the part has it, as the ring and the hold are, which is where
    // this storage already sat on a board while it was part of Impl: Impl is
    // larger than SPIRAM_MALLOC_ALWAYSINTERNAL, and a plain `new` for the
    // smaller buffer alone would have moved it into internal RAM there.
    struct HeapFree {
        void operator()(float* samples) const { heap_caps_free(samples); }
    };
    std::unique_ptr<float[], HeapFree> block_storage;
    std::array<std::span<float>, kMaxSlots> block_spans{};
    std::array<std::span<const float>, kMaxSlots> block_views{};
    // The framer's buffer: 16 KB holds an independent substream plus three
    // dependents, which covers Atmos.
    alignas(4) std::array<std::byte, iclforge::ac3::io::kRecommendedBuffer> framing{};
    // The fetch task's read block.
    std::vector<std::byte> staging;

    // Two decoders, constructed on the first access unit that needs each -
    // see the header on why a unit that is one AC-3 syncframe cannot go
    // through Eac3Decoder under a fold.
    std::optional<iclforge::ac3::FrameDecoder> ac3_decoder;
    std::optional<iclforge::ac3::Eac3Decoder> eac3_decoder;
    // PlayerConfig::check_decode_heap's.
    DecodeHeapCheck heap_check;
    // The AC-3 and E-AC-3 decode's second lane (PlayerConfig::decode_lane), made when the decode
    // loop starts and given back when it ends; the decoders are made with a pointer to it.
    std::optional<lanes::TaskExecutor> decode_lane;

#if CONFIG_ICLFORGE_AC4
    // The AC-4 decoder, constructed when the play's first bytes say the stream
    // is AC-4 (decode_loop), and what its blocks are placed by. A play is one
    // codec throughout.
    // The decoder's second lane, when the play asked for one (Ac4Options::parallel). Before the
    // decoder so that it is made first and goes last.
    std::optional<ac4bridge::TaskExecutor> ac4_executor;
    std::optional<iclforge::ac4::Decoder> ac4_decoder;
    std::array<iclforge::ac4::Speaker, iclforge::ac3::eac3::chanmap::kMaxChannels> ac4_speakers{};
    std::size_t ac4_speaker_count = 0;
    bool ac4_objects = false;  // the last block had objects
    ac4bridge::PcmHash ac4_hash;
    ac4bridge::ObjectPlacer ac4_placer;
    // What the decoder was made with, what it leaves out for the board's limit
    // (Ac4Options::max_objects), and what the frame being decoded showed it has to leave out from
    // here on.
    iclforge::ac4::DecoderConfig ac4_config;
    ac4bridge::ObjectsLeftOut ac4_left_out = ac4bridge::ObjectsLeftOut::kNone;
    ac4bridge::ObjectsLeftOut ac4_leave_out = ac4bridge::ObjectsLeftOut::kNone;
    // The rate of a block the sink does not run at: the play is refused once
    // the frame that carried it returns.
    std::uint32_t ac4_refused_rate_hz = 0;
    // Whether a block's channels are more than the renderer's bed holds, or have no
    // location in it (22.2's): refused the same way.
    bool ac4_refused_layout = false;
#endif

    // The renderer's bed as last set. A block carries the bed it was decoded
    // against - a held block its own unit's, which the next unit's headers may
    // since have changed - and the renderer is set up again when that changes.
    iclforge::ac3::eac3::chanmap::Layout renderer_bed{};
    bool renderer_has_bed = false;
    // A unit's object descriptions, gathered on its first block.
    std::array<iclforge::objects::oba::DisplayObject, kMaxObjects> places{};

    // The hold on a play's first unit (PlayerConfig::hold_first_unit), set at
    // start(). It takes the blocks as they were rendered, on their way to the
    // sink. The unit's first block arms it, for `hold_blocks` of them, and it
    // is released when the second unit's first block arrives or the play ends;
    // `holding` is then cleared for the rest of the play.
    bool holding = false;
    std::size_t hold_blocks = UnitHold::kBlocks;
    UnitHold hold;
    float* hold_storage = nullptr;

    // Written by the tasks, read by anyone.
    std::atomic<std::uint64_t> frames_played{0};
    std::atomic<std::uint64_t> frames_held{0};
    std::atomic<std::uint64_t> decode_us{0};
    std::atomic<std::uint64_t> render_us{0};
    std::atomic<std::uint32_t> worst_render_us{0};  // of one block; only the decode task writes it
    std::atomic<std::uint64_t> sink_us{0};
    std::atomic<std::uint64_t> worst_frame_us{0};
    std::atomic<std::uint64_t> fetched_bytes{0};
    std::atomic<std::uint64_t> resync_bytes{0};
    std::atomic<std::uint32_t> passes{0};
    std::atomic<std::uint32_t> layout_mismatches{0};
    std::atomic<std::size_t> ring_low_water{SIZE_MAX};
    std::atomic<bool> finished{false};
    std::atomic<bool> failed{false};
    std::atomic<bool> have_stream{false};
    std::atomic<const char*> failure{""};
    std::atomic<int> error{0};
    std::atomic<float> volume{1.0F};
    std::atomic<std::size_t> decode_stack_free{0};
#if CONFIG_ICLFORGE_AC4
    std::atomic<std::uint64_t> ac4_samples{0};
    std::atomic<std::uint64_t> ac4_hash_us{0};
    std::atomic<std::uint64_t> ac4_pcm_hash{0};
#endif
    // The slots this play has sent something to, bit n for slot n - what
    // StreamInfo::silent names the rest of. Or-ed in by the decode task once
    // per unit.
    std::atomic<std::uint16_t> fed_slots{0};
    StreamInfo stream{};  // written once, before have_stream is set

    // The ring, allocated by hand rather than through
    // xStreamBufferCreateWithCaps.
    //
    // ESP-IDF v6.1's matching vStreamBufferDeleteWithCaps is broken: it
    // deletes the buffer with vSemaphoreDelete(), i.e. vQueueDelete(), which
    // reads the stream buffer's struct as a queue's and checks the queue's
    // "statically allocated" byte - at an offset that in the smaller
    // StaticStreamBuffer_t is another field, or memory past its end. When
    // that byte reads 0 it frees the struct itself, and the helper's own
    // heap_caps_free then frees it again. Whether it does depends on what the
    // heap put beside the ring, so it panicked ("block already marked as
    // free", from Player::stop()) on every CI QEMU run of the streaming
    // example's http shape and on no local run of the same image.
    //
    // What follows is what the helper does, less the wrong delete: our own
    // heap_caps_malloc for both parts, xStreamBufferCreateStatic, and in
    // free_ring() vStreamBufferDelete - which frees nothing for a static
    // buffer - then heap_caps_free for both. It keeps "PSRAM when present",
    // which is all the helper was here for.
    bool make_ring(std::uint32_t caps) {
        ring_struct = static_cast<StaticStreamBuffer_t*>(
            heap_caps_malloc(sizeof(StaticStreamBuffer_t), caps));
        ring_storage = static_cast<std::uint8_t*>(heap_caps_malloc(config.ring_bytes, caps));
        if (ring_struct != nullptr && ring_storage != nullptr) {
            ring = xStreamBufferCreateStatic(config.ring_bytes, 1, ring_storage, ring_struct);
        }
        if (ring == nullptr) {
            free_ring();
            return false;
        }
        return true;
    }

    void free_ring() {
        if (ring != nullptr) {
            vStreamBufferDelete(ring);
            ring = nullptr;
        }
        heap_caps_free(ring_struct);
        heap_caps_free(ring_storage);
        ring_struct = nullptr;
        ring_storage = nullptr;
    }

    // Sampled from the decode task only: the high-water mark is that task's.
    void sample_decode_stack() {
        decode_stack_free.store(static_cast<std::size_t>(uxTaskGetStackHighWaterMark(nullptr)));
    }

    // The figures as they stood when the last pass completed, copied by the
    // decode task at that moment and read by whoever reports it. A spinlock
    // rather than atomics because the copy has to be of one moment.
    portMUX_TYPE snapshot_lock = portMUX_INITIALIZER_UNLOCKED;
    PlayerStats pass_snapshot{};

    [[nodiscard]] PlayerStats snapshot() const {
        PlayerStats s;
        s.frames_played = frames_played.load();
        s.frames_held = frames_held.load();
        s.decode_us = decode_us.load();
        s.render_us = render_us.load();
        s.worst_render_us = worst_render_us.load();
        s.sink_us = sink_us.load();
        s.worst_frame_us = worst_frame_us.load();
        s.fetched_bytes = fetched_bytes.load();
        s.resync_bytes = resync_bytes.load();
        s.passes = passes.load();
        s.layout_mismatches = layout_mismatches.load();
        const std::size_t low = ring_low_water.load();
        s.ring_low_valid = low != SIZE_MAX;
        s.ring_low_water = s.ring_low_valid ? low : 0;
        s.decode_stack_free = decode_stack_free.load();
        s.finished = finished.load();
        s.failed = failed.load();
#if CONFIG_ICLFORGE_AC4
        s.ac4_samples = ac4_samples.load();
        s.ac4_hash_us = ac4_hash_us.load();
        s.ac4_pcm_hash = ac4_pcm_hash.load();
#endif
        s.failure = failure.load();
        s.error = error.load();
        return s;
    }

    static void fetch_entry(void* self) { static_cast<Impl*>(self)->fetch_loop(); }
    // The decode task's last act. A stack made with caps (PlayerConfig::
    // decode_stack_in_psram) is freed by vTaskDeleteWithCaps() and only from
    // another task, so that task parks and stop() deletes it; for the usual
    // stack the task deletes itself and the idle task frees it.
    void end_decode_task() {
        xEventGroupSetBits(events, kDecodeExited);
        if (decode_task_with_caps) {
            vTaskSuspend(nullptr);
        }
        vTaskDelete(nullptr);
    }

    static void decode_entry(void* self) { static_cast<Impl*>(self)->decode_loop(); }

    [[nodiscard]] bool stopping() const { return (xEventGroupGetBits(events) & kStop) != 0; }

    // The decode is over: the last pass played, the source could not rewind,
    // or something failed. A unit still held plays first, so a stream of one
    // unit is heard. Called from the decode task only.
    void finish(const char* why, bool is_failure, int code) {
        release_hold();
        sample_decode_stack();
        failure.store(why);
        error.store(code);
        if (is_failure) {
            failed.store(true);
        }
        finished.store(true);
        // Stopping the fetch task too: a finished player has no more use for
        // bytes, and a source blocked in read() would otherwise sit there.
        xEventGroupSetBits(events, kFinished | kStop);
    }

    // --- the fetch task ------------------------------------------------------
    void fetch_loop() {
        for (;;) {
            if (stopping()) {
                break;
            }
            const std::size_t got = source.read(staging);
            if (got == 0) {
                // Not "wait" - there will never be more. Tell the decoder, then
                // wait to be asked back to the start, or to stop.
                xEventGroupSetBits(events, kSourceEnded);
                const EventBits_t bits = xEventGroupWaitBits(events, kRewindRequest | kStop, pdFALSE,
                                                             pdFALSE, portMAX_DELAY);
                if ((bits & kStop) != 0) {
                    break;
                }
                xEventGroupClearBits(events, kRewindRequest);
                if (source.rewind()) {
                    xEventGroupClearBits(events, kSourceEnded);
                    xEventGroupSetBits(events, kRewound);
                    continue;
                }
                xEventGroupSetBits(events, kRewindFailed);
                break;
            }
            fetched_bytes.fetch_add(got);
            // Into the ring, in pieces when it is full. A full ring is the
            // source being ahead of the DAC, which is what it is for; the wait
            // is bounded so a stop request is seen.
            std::size_t sent = 0;
            while (sent < got && !stopping()) {
                sent += xStreamBufferSend(ring, staging.data() + sent, got - sent,
                                          pdMS_TO_TICKS(100));
            }
        }
        xEventGroupSetBits(events, kFetchExited);
        vTaskDelete(nullptr);
    }

    // --- the decode task -----------------------------------------------------

    // The coded layout a unit's blocks are placed by, from its headers. Only
    // when it changes, which for a stream is once. The renderer itself is set
    // up when a block arrives with a bed other than the one it has
    // (output_block).
    void prepare_bed(std::span<const std::byte> unit) {
        if (fold.has_value()) {
            return;  // the decoder's output stage does the placing
        }
        const auto peeked = peek_layout(unit);
        if (!peeked.has_value()) {
            return;  // a unit the framer accepted and the header reader did not; the decoder will say
        }
        if (!have_bed || !same_layout(bed, *peeked)) {
            bed = *peeked;
            have_bed = true;
        }
    }

    // What the decoder returned afterwards, against what the headers said. A
    // disagreement places the next unit by the decoded layout.
    void confirm_bed(const iclforge::ac3::eac3::chanmap::Layout& decoded) {
        if (fold.has_value() || same_layout(bed, decoded)) {
            return;
        }
        layout_mismatches.fetch_add(1);
        bed = decoded;
        have_bed = true;
    }

    // The objects a unit's first block is placed by, as describe_objects
    // gives them, into `into` (kMaxObjects room): the first of the object
    // signals the block carries, at most kMaxObjects. Only what the renderer
    // reads is kept - the label views the decoder's storage, which is gone
    // once the decode call returns, so it is cleared.
    static std::size_t gather_places(const iclforge::ac3::PcmBlock& pcm,
                                     iclforge::objects::oba::DisplayObject* into) {
        if (pcm.object_metadata == nullptr || pcm.objects.empty()) {
            return 0;
        }
        const std::vector<iclforge::objects::oba::DisplayObject> described =
            iclforge::objects::oba::describe_objects(*pcm.object_metadata);
        const std::size_t count = std::min({described.size(), pcm.objects.size(), kMaxObjects});
        for (std::size_t i = 0; i < count; ++i) {
            into[i] = described[i];
            into[i].label = {};
        }
        return count;
    }

    // One block onto the layout and into the sink, timed in two parts:
    // placing it, and the sink's write - which on a paced sink is mostly the
    // wait for the DAC. Runs in the decode task: inside the decode call, or
    // from finish() for a unit still held.
    void output_block(const BlockView& view) {
        const std::int64_t entered = esp_timer_get_time();
        const std::size_t slots = config.layout.slots();
        const std::size_t n = view.channels.empty() ? 0 : view.channels.front().size();
        const float gain = volume.load();
        const std::span<const std::span<float>> out(block_spans.data(), slots);
        // The renderer reads the block's samples; the object description has
        // already reached it through `places`.
        const iclforge::ac3::PcmBlock pcm{.index = view.index,
                                .blocks = 0,
                                .channels = view.channels,
                                .objects = view.objects,
                                .object_indices = {},
                                .object_metadata = nullptr};
        if (fold.has_value()) {
            renderer.render_folded(pcm, gain, out);
            if (view.index == 0) {
                fed_slots.fetch_or(config.layout.connected_slots());
            }
        } else {
            if (view.bed != nullptr && (!renderer_has_bed || !same_layout(renderer_bed, *view.bed))) {
                renderer_bed = *view.bed;
                renderer_has_bed = true;
                renderer.set_bed(renderer_bed);
                bed_fed = renderer.bed_slots();
            }
            if (reconstruct && view.index == 0) {
                renderer.set_objects(view.places);
            }
            renderer.render(pcm, reconstruct, gain, out);
            if (view.index == 0) {
                // What render() placed: the objects and the bed's LFE when it
                // placed objects, the bed when it did not.
                const bool placed = reconstruct && renderer.object_count() > 0 && !view.objects.empty();
                fed_slots.fetch_or(placed ? static_cast<std::uint16_t>(renderer.object_slots() |
                                                                       renderer.bed_slots(true))
                                          : bed_fed);
            }
        }
        write_block(view.index, n, entered);
    }

    // The slots' `n` samples into the sink, or into the hold while a play's
    // first unit is held: block `index` of its unit, whose rendering began at
    // `entered`.
    void write_block(int index, std::size_t n, std::int64_t entered) {
        const std::size_t slots = config.layout.slots();
        for (std::size_t slot = 0; slot < slots; ++slot) {
            block_views[slot] = std::span<const float>(block_spans[slot].data(),
                                                       std::min(n, block_spans[slot].size()));
        }
        const std::int64_t rendered = esp_timer_get_time();
        const std::span<const std::span<const float>> block(block_views.data(), slots);
        if (!holding || !hold_block(index, block)) {
            // The second unit's first block, or one the hold cannot take: what
            // is held plays first, and nothing is held after it.
            release_hold();
            sink.write(block);
        }
        render_us.fetch_add(static_cast<std::uint64_t>(rendered - entered));
        worst_render_us.store(
            std::max(worst_render_us.load(), static_cast<std::uint32_t>(rendered - entered)));
        sink_us.fetch_add(static_cast<std::uint64_t>(esp_timer_get_time() - rendered));
    }

    // One block from the decoder, onto the layout and into the sink.
    void deliver(const iclforge::ac3::PcmBlock& pcm) {
        const std::size_t count =
            reconstruct && pcm.index == 0 ? gather_places(pcm, places.data()) : 0;
        output_block(BlockView{.index = pcm.index,
                               .channels = pcm.channels,
                               .objects = pcm.objects,
                               .bed = have_bed ? &bed : nullptr,
                               .places = std::span<const iclforge::objects::oba::DisplayObject>(
                                   places.data(), count)});
    }

    // Into the hold, which the play's first block arms: block `index` of its
    // unit, as it is in the slots.
    bool hold_block(int index, std::span<const std::span<const float>> slots) {
        return (hold.armed() || arm_hold(slots.size())) && hold.offer(index, slots, {});
    }

    // Room for a unit of blocks of `slots` slots: in PSRAM when the part has
    // it, as the bitstream ring is, with "has it" asked rather than learned
    // from a failed allocation (see start()). Without the room the play goes
    // on unheld.
    bool arm_hold(std::size_t slots) {
        const std::size_t floats =
            UnitHold::storage_floats(slots, iclforge::ac3::kSamplesPerBlock, hold_blocks);
        const std::uint32_t caps = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0
                                       ? (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
                                       : (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        hold_storage = static_cast<float*>(heap_caps_malloc(floats * sizeof(float), caps));
        if (hold_storage != nullptr && hold.arm(std::span<float>(hold_storage, floats), slots, 0,
                                                iclforge::ac3::kSamplesPerBlock, hold_blocks)) {
            return true;
        }
        std::printf("player: no room to hold the first unit (%u bytes); it plays as it comes\n",
                    static_cast<unsigned>(floats * sizeof(float)));
        free_hold();
        return false;
    }

    // What the hold has, played in the order it came; then the play goes on
    // unheld.
    void release_hold() {
        if (!holding) {
            return;
        }
        holding = false;
        hold.release(
            [&](std::size_t /*position*/, int /*index*/,
                std::span<const std::span<const float>> slots,
                std::span<const std::span<const float>> /*objects*/) { sink.write(slots); });
        free_hold();
    }

    // The hold's storage back, with nothing left held in it.
    void free_hold() {
        hold.clear();
        heap_caps_free(hold_storage);
        hold_storage = nullptr;
    }

    // StreamInfo's account of how the layout is served (see player.hpp), once
    // the first unit has said what the stream is: `silent` is filled in by
    // Player::stream(), since it grows as the play goes on.
    void describe_stream(const std::optional<iclforge::ac3::eac3::chanmap::Layout>& coded,
                         bool dual_mono) {
        const std::string_view text = config.layout.text();
        const std::size_t n = std::min(text.size(), stream.layout.size() - 1);
        std::copy_n(text.data(), n, stream.layout.data());
        stream.layout[n] = '\0';
        stream.render = fold_word != nullptr ? fold_word : (stream.objects_rendered ? "objects" : "channels");
        std::size_t used = 0;
        const auto add = [&](std::string_view name) {
            if (used + name.size() + 2 > stream.coded.size()) {
                return;
            }
            if (used > 0) {
                stream.coded[used++] = ',';
            }
            std::copy_n(name.data(), name.size(), stream.coded.data() + used);
            used += name.size();
            stream.coded[used] = '\0';
        };
        if (dual_mono) {
            add("Ch1");
            add("Ch2");
        } else if (coded.has_value()) {
            for (const auto location : *coded) {
                add(iclforge::ac3::eac3::chanmap::name(location));
            }
        }
    }

    // The decoder's configuration for this play: the configured one, with the decode lane
    // where there is one.
    iclforge::ac3::DecoderConfig decoder_config() {
        iclforge::ac3::DecoderConfig cfg = config.decoder;
        if (decode_lane.has_value()) {
            cfg.executor = &*decode_lane;
        }
        return cfg;
    }

    // True when the unit produced audio, false when the decoder held it back
    // (§3.7's transient pre-noise processing releases each frame one call late).
    // What a unit's headers say of the decode it needs: its first substream's channels, and the
    // dependent substreams behind it.
    [[nodiscard]] static CodedShape coded_shape(std::span<const std::byte> unit) {
        CodedShape shape;
        bool first = true;
        while (!unit.empty()) {
            const auto header = iclforge::ac3::io::read_frame_header(unit);
            if (!header || header->bytes == 0 || header->bytes > unit.size()) {
                break;
            }
            if (first) {
                shape.eac3 = header->kind == iclforge::ac3::io::StreamKind::kEac3;
                shape.channels = header->coded_channels();
                first = false;
            } else if (header->strmtyp == iclforge::ac3::eac3::StreamType::kDependent) {
                ++shape.dependents;
            }
            unit = unit.subspan(header->bytes);
        }
        return shape;
    }

    std::expected<bool, iclforge::ac3::DecodeError> decode_unit(std::span<const std::byte> unit) {
        const auto header = iclforge::ac3::io::read_frame_header(unit);
        const bool one_ac3_syncframe = header.has_value() &&
                                       header->kind == iclforge::ac3::io::StreamKind::kAc3 &&
                                       header->bytes == unit.size();
        prepare_bed(unit);
        bool delivered = false;
        const auto deliver_block = [&](const iclforge::ac3::PcmBlock& pcm) {
            deliver(pcm);
            delivered = true;
        };
        if (one_ac3_syncframe) {
            if (!ac3_decoder.has_value()) {
                ac3_decoder.emplace(decoder_config());
            }
            const auto decoded = ac3_decoder->decode_frame_by_block(unit, deliver_block);
            if (!decoded) {
                return std::unexpected(decoded.error());
            }
            if (!have_stream.load()) {
                stream = {.eac3 = false,
                          .acmod = static_cast<int>(decoded->acmod),
                          .channels = header->coded_channels(),
                          .substreams = 1,
                          .dialnorm = decoded->dialnorm,
                          .objects = false,
                          .objects_rendered = false,
                          .slots = static_cast<int>(config.layout.slots())};
                describe_stream(peek_layout(unit),
                                decoded->acmod == iclforge::ac3::Acmod::kDualMono);
                have_stream.store(true);
            }
            return delivered;
        }
        if (!eac3_decoder.has_value()) {
            eac3_decoder.emplace(decoder_config());
        }
        const auto decoded = eac3_decoder->decode_access_unit_by_block(unit, deliver_block);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        if (!decoded->has_value()) {
            return false;
        }
        const auto& au = **decoded;
        confirm_bed(au.layout);
        if (!have_stream.load()) {
            // Dual mono has no Table E2.5 layout, so its count is 0; it is two
            // channels all the same.
            const bool dual_mono = au.acmod == iclforge::ac3::Acmod::kDualMono;
            stream = {.eac3 = true,
                      .acmod = static_cast<int>(au.acmod),
                      .channels = dual_mono ? 2 : au.layout.count,
                      .substreams = au.substream_count,
                      .dialnorm = au.dialnorm,
                      .objects = au.object_metadata.has_value(),
                      .objects_rendered = reconstruct && au.object_metadata.has_value(),
                      .slots = static_cast<int>(config.layout.slots())};
            describe_stream(au.layout, dual_mono);
            have_stream.store(true);
        }
        return delivered;
    }

#if CONFIG_ICLFORGE_AC4
    // --- AC-4 ------------------------------------------------------------------

    // One block from the AC-4 decoder onto the layout and into the sink: the
    // bed its channels are in, for the renderer, and then deliver(), which is
    // what an AC-3 block goes through. `index` counts the blocks of the frame
    // being decoded, as an E-AC-3 unit's block index does.
    void ac4_deliver(const iclforge::ac4::PcmBlock& block, int index) {
        using enum ac4bridge::ObjectsLeftOut;
        if (ac4_leave_out == kNone && ac4_left_out == kNone && config.ac4.max_objects >= 0 &&
            config.objects != iclforge::ac3::render::ObjectsPolicy::kAlways) {
            ac4_leave_out =
                ac4bridge::to_leave_out(block, static_cast<std::size_t>(config.ac4.max_objects));
        }
        if (ac4_leave_out != kNone) {
            return;  // this frame is decoded again (decode_ac4_frame())
        }
        if (static_cast<std::uint32_t>(block.sample_rate_hz) != config.sample_rate_hz) {
            ac4_refused_rate_hz = static_cast<std::uint32_t>(block.sample_rate_hz);
            return;
        }
        if (block.speakers.size() > LayoutRenderer::kMaxCoded ||
            !ac4bridge::placeable(block.speakers)) {
            ac4_refused_layout = true;
            return;
        }
        const std::size_t count = std::min(block.speakers.size(), ac4_speakers.size());
        if (count != ac4_speaker_count ||
            !std::equal(block.speakers.begin(),
                        block.speakers.begin() + static_cast<std::ptrdiff_t>(count),
                        ac4_speakers.begin())) {
            std::copy_n(block.speakers.begin(), count, ac4_speakers.begin());
            ac4_speaker_count = count;
            bed = ac4bridge::bed(block.speakers);
            have_bed = true;
        }
        if (config.ac4.pcm_hash) {
            const std::int64_t entered = esp_timer_get_time();
            for (const std::span<const float> channel : block.channels) {
                ac4_hash.add(channel);
            }
            for (const iclforge::ac4::BlockObject& object : block.objects) {
                ac4_hash.add(object.samples);
            }
            ac4_hash_us.fetch_add(static_cast<std::uint64_t>(esp_timer_get_time() - entered));
        }
        ac4_samples.fetch_add(block.samples);
        ac4_objects = !block.objects.empty();
        // Objects beside channels are placed when the layout asks for them, and objects alone
        // always: there is nothing else to play.
        if (!block.objects.empty() && (reconstruct || block.channels.empty())) {
            output_ac4_objects(block, index);
            return;
        }
        deliver(iclforge::ac3::PcmBlock{.index = index,
                              .blocks = 0,
                              .channels = block.channels,
                              .objects = {},
                              .object_indices = {},
                              .object_metadata = nullptr});
    }

    // Block `index` of its frame, one that has objects, onto the layout and into the sink.
    void output_ac4_objects(const iclforge::ac4::PcmBlock& block, int index) {
        const std::int64_t entered = esp_timer_get_time();
        const std::span<const std::span<float>> out(block_spans.data(), config.layout.slots());
        if (!renderer_has_bed || !same_layout(renderer_bed, bed)) {
            renderer_bed = bed;
            renderer_has_bed = true;
            renderer.set_bed(renderer_bed);
            bed_fed = renderer.bed_slots();
        }
        renderer.render_with(iclforge::ac3::PcmBlock{.index = index,
                                                     .blocks = 0,
                                                     .channels = block.channels,
                                                     .objects = {},
                                                     .object_indices = {},
                                                     .object_metadata = nullptr},
                             block.samples, volume.load(), out,
                             [&](std::size_t, std::span<const std::span<float>> slots) {
                                 // The decoder is done with its second lane by now.
                                 ac4_placer.add(block, renderer, slots, ac4_config.executor);
                             });
        fed_slots.fetch_or(config.layout.connected_slots());
        write_block(index, block.samples, entered);
    }

    // True when the frame produced audio, false when it gave nothing (a frame
    // that waits for an I-frame the stream has not sent yet).
    std::expected<bool, iclforge::ac4::DecodeError> decode_ac4_frame(
        std::span<const std::byte> frame, std::span<const std::byte> ahead) {
        int index = 0;
        const auto deliver_block = [&](const iclforge::ac4::PcmBlock& block) {
            ac4_deliver(block, index++);
        };
        const auto decoded = ac4_decoder->decode_by_block(frame, ahead, deliver_block);
        if (ac4_leave_out != ac4bridge::ObjectsLeftOut::kNone) {
            // More than the board decodes in real time: a decoder that leaves the excess out takes
            // over, from this frame where it is an I-frame, as a stream's first is.
            ac4_left_out = std::exchange(ac4_leave_out, ac4bridge::ObjectsLeftOut::kNone);
            std::printf("player: AC-4 objects past the %d this board decodes in real time: %s\n",
                        config.ac4.max_objects,
                        ac4_left_out == ac4bridge::ObjectsLeftOut::kObjects
                            ? "the channels play alone"
                            : "they play as the signals they are coded in");
            ac4bridge::leave_out(ac4_left_out, ac4_config);
            ac4_decoder.emplace(ac4_config);
            ac4_placer.reset();
            return decode_ac4_frame(frame, ahead);
        }
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        if (!decoded->has_value()) {
            return false;
        }
        if (!have_stream.load() && (have_bed || ac4_objects)) {
            const auto& loudness = ac4_decoder->metadata().loudness;
            stream = {.eac3 = false,
                      .acmod = 0,
                      .channels = static_cast<int>((*decoded)->speakers.size()),
                      .substreams = 1,
                      .dialnorm = loudness.dialnorm_dbfs.has_value()
                                      ? static_cast<int>(std::lround(-*loudness.dialnorm_dbfs))
                                      : 0,
                      .objects = ac4_objects || ac4_left_out == ac4bridge::ObjectsLeftOut::kObjects,
                      .objects_rendered = ac4_objects && (reconstruct || !have_bed),
                      .slots = static_cast<int>(config.layout.slots())};
            stream.ac4 = true;
            stream.objects_left_out =
                ac4_left_out == ac4bridge::ObjectsLeftOut::kObjects          ? "objects"
                : ac4_left_out == ac4bridge::ObjectsLeftOut::kReconstruction ? "separation"
                                                                             : "";
            describe_stream(have_bed ? std::optional(bed) : std::nullopt, false);
            have_stream.store(true);
        }
        return true;
    }

    // The decode task for an AC-4 play: the ring, the passes and the finish of
    // decode_loop, over iclforge::ac4::SyncFrameSplitter and iclforge::ac4::Decoder. `lead` is what
    // decode_loop took from the ring to tell the codec, which is the first bytes
    // of the stream and goes to the splitter first.
    void decode_loop_ac4(std::span<const std::byte> lead) {
        using Status = iclforge::ac4::SyncFrameSplitter::Status;
#if CONFIG_SPIRAM_USE_MALLOC
        // CONFIG_ICLFORGE_AC4_INTERNAL_BELOW for as long as this play's decoder
        // allocates, and ESP-IDF's own limit back after it (the component's
        // Kconfig has why). The heap keeps no other value to restore: the limit
        // is set only from configuration.
        struct InternalBelow {
            explicit InternalBelow(int below) {
                heap_caps_malloc_extmem_enable(
                    below >= 0 ? static_cast<std::size_t>(below)
                               : static_cast<std::size_t>(CONFIG_ICLFORGE_AC4_INTERNAL_BELOW));
            }
            ~InternalBelow() { heap_caps_malloc_extmem_enable(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL); }
            InternalBelow(const InternalBelow&) = delete;
            InternalBelow& operator=(const InternalBelow&) = delete;
        };
        const InternalBelow placement{config.ac4.internal_below};
#endif
        // The least heap any AC-4 decode has asked for: the 2.0 fixtures' peak
        // since D14f, 286,365 bytes. A floor, not a
        // fit: a wider or A-CPL stream asks for more, and a part under the
        // floor cannot decode any. It is refused here, with the figures,
        // where it would otherwise be met as an abort() inside a frame: an
        // ESP32-C6 with Wi-Fi up has 117 KB.
        constexpr std::size_t kAc4FloorHeapBytes = 286365;
        if (const std::size_t room = heap_caps_get_free_size(MALLOC_CAP_8BIT);
            room < kAc4FloorHeapBytes) {
            std::printf(
                "player: AC-4 needs at least %lu bytes of heap and %lu are free: "
                "refused\n",
                static_cast<unsigned long>(kAc4FloorHeapBytes), static_cast<unsigned long>(room));
            finish("memory", true, static_cast<int>(room));
            return;
        }
        iclforge::ac4::DecoderConfig decoder_config;
        decoder_config.output.downmix = ac4bridge::target(fold);
        decoder_config.decoding = config.ac4.core ? iclforge::ac4::DecodingMode::kCore : iclforge::ac4::DecodingMode::kFull;
#if SOC_CPU_CORES_NUM > 1
        // A second lane on the core the decode task is not on, at its priority: the decoder
        // hands it a frame's per-channel stages (iclforge/ac4/decoder/executor.hpp).
        if (config.ac4.parallel && (config.decode_core == 0 || config.decode_core == 1)) {
            ac4_executor.emplace();
            // 32 KB where the stack goes to PSRAM and 24 KB where it takes internal RAM: the
            // lane's stages never used more than 5.7 KB of it on the boards (A-SPX's units), and
            // the syntax of the next frame, which it also reads, used 11.4 KB at 5.1 and 13.2 KB at
            // 5.1.4 on the ESP32-P4.
            const bool in_psram =
                config.decode_stack_in_psram && heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0;
            if (ac4_executor->start(1 - config.decode_core, config.decode_priority,
                                    in_psram ? 32768 : 24576, in_psram)) {
                decoder_config.executor = &*ac4_executor;
                std::printf("player: AC-4 stages on cores %d and %d\n",
                            static_cast<int>(config.decode_core),
                            static_cast<int>(1 - config.decode_core));
            } else {
                std::printf("player: no second lane for AC-4, one core\n");
                ac4_executor.reset();
            }
        }
#endif
        // The lane's task and its stack go back when this play's decode ends, not at the next
        // play: the decoder is not used after the loop, and holds the pointer harmlessly.
        struct LaneRelease {
            std::optional<ac4bridge::TaskExecutor>& lane;
            ~LaneRelease() { lane.reset(); }
        };
        const LaneRelease release_lane{ac4_executor};
        ac4_config = decoder_config;
        ac4_decoder.emplace(ac4_config);
        ac4_placer.reset();
        hold_blocks = UnitHold::kMaxBlocks;
        iclforge::ac4::SyncFrameSplitter splitter{std::span<std::byte>(framing)};
        std::uint64_t resync_before = 0;
        std::span<const std::byte> pending = lead;

        // One frame decoded: false where the play is over. `ahead` is the frame after it, which a
        // decoder with a second lane reads while it reconstructs this one (Decoder::decode()).
        const auto decode_one = [&](std::span<const std::byte> bytes,
                                    std::span<const std::byte> ahead) -> bool {
            const std::int64_t started = esp_timer_get_time();
            const auto decoded = decode_ac4_frame(bytes, ahead);
            const auto elapsed = static_cast<std::uint64_t>(esp_timer_get_time() - started);
            if (ac4_refused_rate_hz != 0) {
                finish("sample rate", true, static_cast<int>(ac4_refused_rate_hz));
                return false;
            }
            if (ac4_refused_layout) {
                finish("channel layout", true, 0);
                return false;
            }
            if (!decoded) {
                const std::string_view why = ac4_decoder->refusal_reason();
                std::printf(
                    "player: AC-4 frame %llu: %.*s\n",
                    static_cast<unsigned long long>(frames_played.load() + frames_held.load()),
                    static_cast<int>(why.size()), why.data());
                finish("decode", true, static_cast<int>(decoded.error()));
                return false;
            }
            decode_us.fetch_add(elapsed);
            std::uint64_t worst = worst_frame_us.load();
            while (elapsed > worst && !worst_frame_us.compare_exchange_weak(worst, elapsed)) {
            }
            if (!*decoded) {
                frames_held.fetch_add(1);
                return true;
            }
            frames_played.fetch_add(1);
            resync_bytes.store(resync_before + splitter.resynchronised_bytes());
            return true;
        };
        // With a second lane a frame is decoded when the one after it has arrived, a frame of the
        // stream held back in a buffer of its own (the splitter's moves under the next call).
        const bool look_ahead = ac4_executor.has_value();
        std::vector<std::byte> held;
        bool have_held = false;

        while (!stopping()) {
            const auto next = splitter.next();

            if (next.status == Status::kNeedMoreInput) {
                const auto dst = splitter.writable();
                if (!pending.empty()) {
                    const std::size_t taken = std::min(pending.size(), dst.size());
                    std::copy_n(pending.begin(), taken, dst.begin());
                    pending = pending.subspan(taken);
                    splitter.commit(taken);
                    continue;
                }
                // The ring's low water, as decode_loop measures it.
                if (frames_played.load() > 0 && (xEventGroupGetBits(events) & kSourceEnded) == 0) {
                    const std::size_t banked = xStreamBufferBytesAvailable(ring);
                    std::size_t low = ring_low_water.load();
                    while (banked < low && !ring_low_water.compare_exchange_weak(low, banked)) {
                    }
                }
                const bool source_ended = (xEventGroupGetBits(events) & kSourceEnded) != 0;
                const std::size_t got = xStreamBufferReceive(
                    ring, dst.data(), dst.size(), source_ended ? 0 : pdMS_TO_TICKS(100));
                if (got > 0) {
                    splitter.commit(got);
                    continue;
                }
                if ((xEventGroupGetBits(events) & kSourceEnded) != 0 &&
                    xStreamBufferIsEmpty(ring) == pdTRUE) {
                    splitter.finish();
                }
                continue;
            }

            if (next.status == Status::kTruncated) {
                continue;  // a frame the stream ended in the middle of; kEndOfStream follows
            }

            if (next.status == Status::kEndOfStream) {
                // What the decoder holds back is this pass's to hand over: a
                // block short of 256 samples, at the end.
                if (have_held) {
                    have_held = false;
                    if (!decode_one(held, {})) {
                        break;
                    }
                }
                int index = 0;
                (void)ac4_decoder->flush([&](const iclforge::ac4::PcmBlock& block) { ac4_deliver(block, index++); });
                resync_bytes.store(resync_before + splitter.resynchronised_bytes());
                sample_decode_stack();
                ac4_pcm_hash.store(ac4_hash.state);
                const std::uint32_t done = passes.fetch_add(1) + 1;
                {
                    PlayerStats snap = snapshot();
                    snap.passes = done;
                    taskENTER_CRITICAL(&snapshot_lock);
                    pass_snapshot = snap;
                    taskEXIT_CRITICAL(&snapshot_lock);
                }
                if (config.max_passes != 0 && done >= config.max_passes) {
                    finish("passes", false, 0);
                    break;
                }
                xEventGroupClearBits(events, kRewound | kRewindFailed);
                xEventGroupSetBits(events, kRewindRequest);
                const EventBits_t bits = xEventGroupWaitBits(
                    events, kRewound | kRewindFailed | kStop, pdFALSE, pdFALSE, portMAX_DELAY);
                if ((bits & kRewound) == 0) {
                    finish("end of stream", false, 0);
                    break;
                }
                resync_before += splitter.resynchronised_bytes();
                splitter = iclforge::ac4::SyncFrameSplitter{std::span<std::byte>(framing)};
                // The next pass is the stream again from its start: a decoder
                // that carried its history over would decode its first frames
                // differently, and the hash is of one pass.
                ac4_decoder->reset();
                ac4_placer.reset();
                ac4_hash = ac4bridge::PcmHash{};
                continue;
            }

            if (next.status != Status::kFrame) {
                finish("framing", true, static_cast<int>(next.status));
                break;
            }

            if (!look_ahead) {
                if (!decode_one(next.frame.raw_ac4_frame, {})) {
                    break;
                }
                continue;
            }
            if (!have_held) {
                held.assign(next.frame.raw_ac4_frame.begin(), next.frame.raw_ac4_frame.end());
                have_held = true;
                continue;
            }
            const bool more = decode_one(held, next.frame.raw_ac4_frame);
            held.assign(next.frame.raw_ac4_frame.begin(), next.frame.raw_ac4_frame.end());
            if (!more) {
                break;
            }
        }
    }
#endif  // CONFIG_ICLFORGE_AC4

    void decode_loop() {
        using Status = iclforge::ac3::io::AccessUnitAccumulator::Status;
        iclforge::ac3::io::AccessUnitAccumulator accumulator{framing};
        // resynchronised_bytes() is per accumulator; the running total
        // survives the re-arm at each pass.
        std::uint64_t resync_before = 0;

#if CONFIG_ICLFORGE_AC4
        // AC-4's sync word tells its streams from AC-3's and E-AC-3's, and a play
        // is one codec throughout: the first two bytes of the stream decide which
        // framer and decoder read it. They are taken from the ring to be looked
        // at and go on to whichever it is, ahead of the rest.
        std::array<std::byte, 2> lead{};
        std::size_t lead_bytes = 0;
        while (lead_bytes < lead.size() && !stopping()) {
            const bool ended = (xEventGroupGetBits(events) & kSourceEnded) != 0;
            const std::size_t got = xStreamBufferReceive(ring, lead.data() + lead_bytes,
                                                         lead.size() - lead_bytes,
                                                         ended ? 0 : pdMS_TO_TICKS(100));
            lead_bytes += got;
            if (got == 0 && ended && xStreamBufferIsEmpty(ring) == pdTRUE) {
                break;  // shorter than that: the AC-3 framer says what it makes of it
            }
        }
        if (ac4bridge::is_ac4(std::span<const std::byte>(lead.data(), lead_bytes))) {
            decode_loop_ac4(std::span<const std::byte>(lead.data(), lead_bytes));
            end_decode_task();
            return;
        }
        if (lead_bytes > 0) {
            const auto dst = accumulator.writable();
            std::memcpy(dst.data(), lead.data(), lead_bytes);
            accumulator.commit(lead_bytes);
        }
#endif

#if SOC_CPU_CORES_NUM > 1
        // A second lane on the core the decode task is not on, at its priority: the decoder hands it
        // a substream's channels' transforms and a JOC reconstruction's banks and objects
        // (iclforge/base/executor.hpp). Its stack in PSRAM where there is PSRAM: what it runs used
        // under 8 KB of it on the boards, and internal RAM is what Wi-Fi leaves.
        if (config.decode_lane && (config.decode_core == 0 || config.decode_core == 1)) {
            decode_lane.emplace();
            const bool in_psram = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0;
            if (decode_lane->start(1 - config.decode_core, config.decode_priority,
                                   in_psram ? 16384 : 12288, in_psram)) {
                std::printf("player: decode stages on cores %d and %d\n",
                            static_cast<int>(config.decode_core),
                            static_cast<int>(1 - config.decode_core));
            } else {
                std::printf("player: no second lane for the decode, one core\n");
                decode_lane.reset();
            }
        }
#endif
        // The lane's task and its stack go back when this play's decode ends; the decoders are
        // not used after the loop (they are made again for the next play).
        struct DecodeLaneRelease {
            std::optional<lanes::TaskExecutor>& lane;
            ~DecodeLaneRelease() { lane.reset(); }
        };
        const DecodeLaneRelease release_decode_lane{decode_lane};

        while (!stopping()) {
            const auto unit = accumulator.next();

            if (unit.status == Status::kNeedMoreInput) {
                const auto dst = accumulator.writable();
                // How much the fetch task had banked as the decoder came for
                // more. Not during the first frame, when the ring is still
                // filling, and not after the source has ended, when the ring
                // drains to nothing by design: neither zero says anything about
                // the buffering, and the figure is only worth having if it does.
                if (frames_played.load() > 0 &&
                    (xEventGroupGetBits(events) & kSourceEnded) == 0) {
                    const std::size_t banked = xStreamBufferBytesAvailable(ring);
                    std::size_t low = ring_low_water.load();
                    while (banked < low && !ring_low_water.compare_exchange_weak(low, banked)) {
                    }
                }
                // Once the source has ended, everything it will ever send is
                // already in the ring: take what is there without waiting, so
                // the end of a pass is seen at once. Blocking here - for the
                // whole timeout, on a ring nothing will refill - added 100 ms
                // to every pass, which made the six-frame sample take half as
                // long again as its audio.
                const bool source_ended = (xEventGroupGetBits(events) & kSourceEnded) != 0;
                const std::size_t got = xStreamBufferReceive(
                    ring, dst.data(), dst.size(), source_ended ? 0 : pdMS_TO_TICKS(100));
                if (got > 0) {
                    accumulator.commit(got);
                    continue;
                }
                if ((xEventGroupGetBits(events) & kSourceEnded) != 0 &&
                    xStreamBufferIsEmpty(ring) == pdTRUE) {
                    // finish() is what closes the last access unit, whose end
                    // is otherwise only found by reading the start of a
                    // successor that is not coming.
                    accumulator.finish();
                }
                continue;
            }

            if (unit.status == Status::kEndOfStream) {
                resync_bytes.store(resync_before + accumulator.resynchronised_bytes());
                sample_decode_stack();
                const std::uint32_t done = passes.fetch_add(1) + 1;
                {
                    PlayerStats snap = snapshot();
                    snap.passes = done;
                    taskENTER_CRITICAL(&snapshot_lock);
                    pass_snapshot = snap;
                    taskEXIT_CRITICAL(&snapshot_lock);
                }
                if (config.max_passes != 0 && done >= config.max_passes) {
                    finish("passes", false, 0);
                    break;
                }
                // Back to the start, if the source can. The ring is empty here
                // by construction: finish() only ran with the ring drained and
                // the source ended.
                xEventGroupClearBits(events, kRewound | kRewindFailed);
                xEventGroupSetBits(events, kRewindRequest);
                const EventBits_t bits = xEventGroupWaitBits(
                    events, kRewound | kRewindFailed | kStop, pdFALSE, pdFALSE, portMAX_DELAY);
                if ((bits & kRewound) == 0) {
                    finish("end of stream", false, 0);
                    break;
                }
                resync_before += accumulator.resynchronised_bytes();
                accumulator = iclforge::ac3::io::AccessUnitAccumulator{framing};
                continue;
            }

            if (unit.status != Status::kUnit) {
                finish("framing", true, static_cast<int>(accumulator.error()));
                break;
            }

            // Before anything is decoded: a stream at a rate the sink does not
            // run at is refused (PlayerConfig::sample_rate_hz), and a unit of a
            // programme other than the one playing is skipped, uncounted.
            if (const auto header = iclforge::ac3::io::read_frame_header(unit.bytes)) {
                const std::uint32_t hz = iclforge::ac3::sample_rate_hz(header->sample_rate);
                if (hz != config.sample_rate_hz) {
                    finish("sample rate", true, static_cast<int>(hz));
                    break;
                }
                if (header->kind == iclforge::ac3::io::StreamKind::kEac3) {
                    if (!programme.has_value()) {
                        programme = header->substreamid;
                    } else if (header->substreamid != *programme) {
                        continue;
                    }
                }
            }

            if (config.check_decode_heap) {
                const CodedShape shape = coded_shape(unit.bytes);
                const std::size_t room = heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
                if (!heap_check.admits(shape, room)) {
                    std::printf("player: this stream's decode can need %lu bytes of heap and %lu "
                                "are free: refused\n",
                                static_cast<unsigned long>(decode_heap_bytes(shape)),
                                static_cast<unsigned long>(room));
                    finish("memory", true, static_cast<int>(room));
                    break;
                }
            }

            // The time is decode AND render AND the sink's wait, because the
            // blocks reach the sink from inside the decode call. On a paced
            // sink that wait is the DAC's clock, not work; deliver() times the
            // render and the sink's part separately, and the sink's own
            // counters say whether the wait was ever too long.
            const std::int64_t started = esp_timer_get_time();
            const auto decoded = decode_unit(unit.bytes);
            const auto elapsed = static_cast<std::uint64_t>(esp_timer_get_time() - started);
            if (!decoded) {
                finish("decode", true, static_cast<int>(decoded.error()));
                break;
            }
            decode_us.fetch_add(elapsed);
            std::uint64_t worst = worst_frame_us.load();
            while (elapsed > worst && !worst_frame_us.compare_exchange_weak(worst, elapsed)) {
            }
            if (!*decoded) {
                frames_held.fetch_add(1);
                continue;
            }
            frames_played.fetch_add(1);
            resync_bytes.store(resync_before + accumulator.resynchronised_bytes());
        }
        end_decode_task();
    }
};

Player::Player(const PlayerConfig& config, ByteSource& source, PcmSink& sink)
    : impl_(std::make_unique<Impl>(config, source, sink)) {}

Player::~Player() { stop(); }

bool Player::start() {
    auto& im = *impl_;
    if (im.events != nullptr) {
        return true;  // already started
    }
    const std::size_t slots = im.config.layout.slots();
    if (slots == 0 || slots > kMaxSlots) {
        std::printf("player: the layout must have 1..%u slots\n", static_cast<unsigned>(kMaxSlots));
        return false;
    }
    // The block storage, for this layout's slots and no more (see Impl), held
    // from here until stop(). Zeroed, as the array it replaced was: a slot the
    // renderer leaves alone for a block has to read as silence, not as
    // whatever the heap held. A start() that failed after this point left its
    // storage behind, and that goes before this one is taken.
    const std::size_t floats = slots * iclforge::ac3::kSamplesPerBlock;
    const std::uint32_t block_caps = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0
                                         ? (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
                                         : (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    im.block_storage.reset();
    im.block_storage.reset(
        static_cast<float*>(heap_caps_calloc(floats, sizeof(float), block_caps)));
    if (!im.block_storage) {
        std::printf("player: no room for %u bytes of block storage (%u slots)\n",
                    static_cast<unsigned>(floats * sizeof(float)), static_cast<unsigned>(slots));
        return false;
    }
    for (std::size_t slot = 0; slot < slots; ++slot) {
        im.block_spans[slot] =
            std::span<float>(im.block_storage.get() + (slot * iclforge::ac3::kSamplesPerBlock),
                             iclforge::ac3::kSamplesPerBlock);
    }
    im.staging.resize(im.config.fetch_bytes);
    set_volume(im.config.volume);

    // How the layout is served: the decoder's own §7.8 stage for a stereo or
    // mono room, the renderer for everything else, with the objects
    // reconstructed when the layout asks for what the bed cannot give.
    const iclforge::ac3::render::Serving serving =
        iclforge::ac3::render::serve(im.config.layout, im.config.stereo_fold,
                                     iclforge::buildable_objects(im.config.objects));
    im.fold = serving.fold;
    im.fold_word = im.fold == iclforge::ac3::DownmixTarget::kMono   ? "mono"
                   : im.fold == iclforge::ac3::DownmixTarget::kLtRt ? "ltrt"
                   : im.fold.has_value()                  ? "loro"
                                                          : nullptr;
    im.reconstruct = serving.reconstruct;
    iclforge::ac3::render::configure_decoder(serving, im.config.decoder);
    im.renderer = LayoutRenderer{im.config.layout};
    // Placed objects trail their bed by the reconstruction's own delay, which
    // depends on the domain, and the renderer holds the bed's LFE back by it.
    im.renderer.set_joc_domain(im.config.decoder.joc_domain);

    im.events = xEventGroupCreate();
    if (im.events == nullptr) {
        std::printf("player: no memory for the event group\n");
        return false;
    }

    // The ring: PSRAM when asked for and present, internal SRAM otherwise. A
    // trigger level of one byte, so the decoder wakes on whatever arrives.
    // "Present" is asked, not learned from a failed allocation: that failure
    // reaches any failed-allocation hook the application has registered, and
    // reads there as running out of memory.
    if (im.config.ring_in_psram && heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0) {
        im.ring_in_psram = im.make_ring(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (im.ring == nullptr) {
        (void)im.make_ring(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (im.ring == nullptr) {
        std::printf("player: no memory for a %lu-byte ring\n",
                    static_cast<unsigned long>(im.config.ring_bytes));
        return false;
    }
    // -1 for tskNO_AFFINITY, the spelling the example's Kconfig uses for "any
    // core", rather than the constant's own 2147483647.
    const auto core_number = [](BaseType_t core) {
        return core == tskNO_AFFINITY ? -1 : static_cast<int>(core);
    };
    std::printf("player: ring %lu bytes in %s, fetch on core %d at priority %u, decode on core %d "
                "at priority %u\n",
                static_cast<unsigned long>(im.config.ring_bytes),
                im.ring_in_psram ? "PSRAM" : "internal SRAM",
                core_number(im.config.fetch_core), static_cast<unsigned>(im.config.fetch_priority),
                core_number(im.config.decode_core),
                static_cast<unsigned>(im.config.decode_priority));
    const char* how = "as coded, the bed placed";
    if (im.fold == iclforge::ac3::DownmixTarget::kMono) {
        how = "the decoder's mono fold";
    } else if (im.fold == iclforge::ac3::DownmixTarget::kLtRt) {
        how = "the decoder's Lt/Rt fold";
    } else if (im.fold.has_value()) {
        how = "the decoder's Lo/Ro fold";
    } else if (im.reconstruct) {
        how = "as coded, objects placed when the stream has them";
    }
    std::printf("player: layout %s, %u slots, %s\n", im.config.layout.text().data(),
                static_cast<unsigned>(slots), how);

    im.holding = im.config.hold_first_unit;
    im.hold_blocks = UnitHold::kBlocks;
    if (im.holding) {
        std::printf("player: a play's first unit is held until its second has decoded\n");
    }

    // The decoder first, so the ring never fills before anything can drain it.
    //
    // The stack in PSRAM is asked for and checked for presence as the ring is,
    // not learned from a failed allocation: it goes there when the profile asks
    // for it, and when the largest internal block, read now, is too small for it
    // (the P4X's I2S queue leaves 37 KB, and an image with the AC-4 decoder has
    // a 40 KB stack to place; an AC-3 play then could not start its decode task).
    // Where the stack fits, internal RAM keeps it, as the profile's baseline was
    // measured.
    constexpr std::size_t kTaskSlackBytes = 1024;
    const bool psram_present = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0;
    const bool internal_fits =
        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >=
        im.config.decode_stack_bytes + kTaskSlackBytes;
    BaseType_t decode_created = pdFAIL;
    if (psram_present && (im.config.decode_stack_in_psram || !internal_fits)) {
        decode_created = xTaskCreatePinnedToCoreWithCaps(
            &Impl::decode_entry, "ac3-decode", im.config.decode_stack_bytes, &im,
            im.config.decode_priority, &im.decode_task, im.config.decode_core,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        im.decode_task_with_caps = decode_created == pdPASS;
        if (im.decode_task_with_caps) {
            std::printf("player: decode stack %lu bytes in PSRAM%s\n",
                        static_cast<unsigned long>(im.config.decode_stack_bytes),
                        im.config.decode_stack_in_psram ? "" : " (no internal block that size)");
        }
    }
    if (decode_created != pdPASS) {
        decode_created = xTaskCreatePinnedToCore(
            &Impl::decode_entry, "ac3-decode", im.config.decode_stack_bytes, &im,
            im.config.decode_priority, &im.decode_task, im.config.decode_core);
    }
    if (decode_created != pdPASS) {
        std::printf("player: could not start the decode task\n");
        return false;
    }
    if (xTaskCreatePinnedToCore(&Impl::fetch_entry, "ac3-fetch", im.config.fetch_stack_bytes, &im,
                                im.config.fetch_priority, &im.fetch_task,
                                im.config.fetch_core) != pdPASS) {
        std::printf("player: could not start the fetch task\n");
        xEventGroupSetBits(im.events, kStop);
        return false;
    }
    return true;
}

void Player::stop() {
    auto& im = *impl_;
    if (im.events == nullptr) {
        return;
    }
    xEventGroupSetBits(im.events, kStop);
    // Both tasks check kStop within a bounded wait, except a fetch blocked in
    // the source's own read - a socket with a long timeout - which is the one
    // thing that can make this wait its full length.
    EventBits_t want = 0;
    if (im.fetch_task != nullptr) {
        want |= kFetchExited;
    }
    if (im.decode_task != nullptr) {
        want |= kDecodeExited;
    }
    if (want != 0) {
        const EventBits_t bits =
            xEventGroupWaitBits(im.events, want, pdFALSE, pdTRUE, pdMS_TO_TICKS(15000));
        if ((bits & want) != want) {
            std::printf("player: a task did not exit in 15 s; leaving it\n");
            return;
        }
    }
    if (im.decode_task_with_caps && im.decode_task != nullptr) {
        vTaskDeleteWithCaps(im.decode_task);
    }
    im.decode_task_with_caps = false;
    im.fetch_task = nullptr;
    im.decode_task = nullptr;
    im.holding = false;
    im.free_hold();
    im.free_ring();
    im.block_storage.reset();
    vEventGroupDelete(im.events);
    im.events = nullptr;
}

PlayerStats Player::stats() const { return impl_->snapshot(); }

PlayerStats Player::last_pass() const {
    auto& im = *impl_;
    taskENTER_CRITICAL(&im.snapshot_lock);
    const PlayerStats s = im.pass_snapshot;
    taskEXIT_CRITICAL(&im.snapshot_lock);
    return s;
}

std::optional<StreamInfo> Player::stream() const {
    const auto& im = *impl_;
    if (!im.have_stream.load()) {
        return std::nullopt;
    }
    StreamInfo info = im.stream;
    // The connected slots nothing has reached yet, named as the layout names
    // them; the decode task keeps adding to what has been reached.
    im.config.layout.names_of(
        static_cast<std::uint16_t>(im.config.layout.connected_slots() & ~im.fed_slots.load()),
        info.silent);
    return info;
}

bool Player::finished() const { return impl_->finished.load(); }

void Player::set_volume(float volume) {
    impl_->volume.store(volume < 0.0F ? 0.0F : (volume > 1.0F ? 1.0F : volume));
}

float Player::volume() const { return impl_->volume.load(); }

bool Player::wait(TickType_t ticks) {
    if (impl_->events == nullptr) {
        return finished();
    }
    xEventGroupWaitBits(impl_->events, kFinished, pdFALSE, pdFALSE, ticks);
    return finished();
}

}  // namespace iclforge
