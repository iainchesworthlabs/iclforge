// The real sink for a part with a WIDE I2S TDM frame - the ESP32-P4, whose one
// controller carries 512 bits a frame (I2S_LL_SLOT_FRAME_BIT_MAX), four
// times the ESP32-S3/C6's 128, which is enough on its own to reach this
// product's full sixteen-channel target. Silicon below v3.0 can clock half of
// that frame, 256 bits: see "THE FRAME IS 256 BITS BELOW v3.0" below.
//
// See ../../audio_sink.hpp for why this is a directory CMake picks rather
// than a branch in the player, and
// ../../../../../libs/device/include/iclforge/sink_plan.hpp for the mode/slot-count
// arithmetic this file only calls.
//
// ONE LINE, DELIBERATELY, NOT A PARAMETERIZED COPY OF sink/i2s. That file's
// second line exists because the S3/C6 need one to reach past their own
// 128-bit ceiling, and it shares line 0's bit clock/word-select pins - both
// facts specific to a part whose one controller cannot reach the product
// target alone. Reusing that file's second-line machinery here would also be
// wrong on this part specifically: I2S_LL_INST_NUM is 3 on the ESP32-P4 (three
// physical controllers), so sink/i2s's `kSecondController = I2S_LL_INST_NUM
// > 1` would read true and a stored "second line wired" setting could bring
// up an independent second 512-bit line where the product wants one wide
// line into both DACs. This file's sink_second_line_possible() answers false
// unconditionally instead of deriving it from the instance count, and never
// asks sink_plan.hpp for a second line at all.
//
// 1-2 channels: standard I2S, mono or stereo slot mode. 3 or more: TDM, up to
// the frame's own ceiling (kTdmFrameBits: 16 slots at 32-bit and 32 at 16 on
// v3.x silicon, 8 and 16 below it). CONFIG_ICLFORGE_EXAMPLE_I2S_FIXED_FRAME=1
// opens TDM at the full width for 1-2 channels too, for a TDM DAC set up for
// one frame shape (an ES9080) - see sink_plan.hpp's header comment for why.
//
// THE FRAME IS 256 BITS BELOW v3.0. TDM always opens at the line's full width
// however many of its slots a layout uses, because a TDM DAC is set up for one
// frame shape and a play cannot change it. (The slot MASK is another matter:
// only the layout's channels are enabled, so the DMA queue holds those alone
// and the controller sends zeros in the rest - dma_slots, below.) The driver
// runs its master clock at 3 times the bit clock or more and needs a source of
// at least twice that (esp_driver_i2s/i2s_tdm.c, i2s_common.c). At 48 kHz a
// 512-bit frame therefore needs 147.456 MHz and a 256-bit one 73.728 MHz.
// v3.x silicon has a 160 MHz PLL for I2S. v1.x silicon has none
// (esp_hal_i2s/esp32p4/include/hal/i2s_ll.h: "No PLL clock source before
// version 3"): its audio PLL stops at 125 MHz (CLK_LL_APLL_MAX_HZ), so a
// 512-bit frame does not open there ("sample rate is too large", seen on a
// v1.3 board, 2026-09-23) and a 256-bit one is inside it.
//
// Slot width and sample rate: CONFIG_ICLFORGE_EXAMPLE_I2S_SLOT_BITS, 32 by
// default, reused unchanged from the narrow sink - the same Kconfig options
// this file and sink/i2s share are mutually exclusive at build time via the
// sink choice, so there is no conflict in reading the same symbols.
//
// RECONFIGURING BETWEEN PLAYS, NOT MID-PLAY, exactly as sink/i2s: sink_open
// is callable more than once, and prefers i2s_channel_reconfig_std_slot/
// _tdm_slot over a full disable+delete+recreate whenever it can stay in the
// same mode.

#include "audio_sink.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

#include "iclforge/ac3/core/tables.hpp"
#include "iclforge/dac_queue_model.hpp"
#include "iclforge/hardware_info.hpp"
#include "iclforge/interleave.hpp"
#include "iclforge/playout.hpp"
#include "iclforge/sink_plan.hpp"
#include "driver/i2s_std.h"
#include "driver/i2s_tdm.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/i2s_ll.h"

#include "../../settings.hpp"
#include "../sink_common.hpp"

namespace player {
namespace {

// See sink/i2s/audio_sink.cpp's copy of this variable for the full reasoning
// - unchanged here.
int g_slot_bits = CONFIG_ICLFORGE_EXAMPLE_I2S_SLOT_BITS;
static_assert(CONFIG_ICLFORGE_EXAMPLE_I2S_SLOT_BITS == 16 ||
                  CONFIG_ICLFORGE_EXAMPLE_I2S_SLOT_BITS == 32,
              "CONFIG_ICLFORGE_EXAMPLE_I2S_SLOT_BITS is 16 or 32");
constexpr bool kSlave = CONFIG_ICLFORGE_EXAMPLE_I2S_SLAVE != 0;
constexpr iclforge::SinkFrame kFrame = CONFIG_ICLFORGE_EXAMPLE_I2S_FIXED_FRAME != 0
                                           ? iclforge::SinkFrame::fixed
                                           : iclforge::SinkFrame::follow_layout;

[[nodiscard]] std::size_t bytes_per_slot() { return static_cast<std::size_t>(g_slot_bits) / 8; }

[[nodiscard]] i2s_data_bit_width_t data_bits() {
    return g_slot_bits == 32 ? I2S_DATA_BIT_WIDTH_32BIT : I2S_DATA_BIT_WIDTH_16BIT;
}

// The bits of the TDM frame this sink opens (see the top-of-file comment). Chosen at build time: an image for
// silicon below v3.0 does not start on a v3.x chip, nor the other way round.
#if CONFIG_IDF_TARGET_ESP32P4 && CONFIG_ESP32P4_SELECTS_REV_LESS_V3
constexpr int kTdmFrameBits = iclforge::kEsp32p4OldTdmFrameBits;
#else
constexpr int kTdmFrameBits = I2S_LL_SLOT_FRAME_BIT_MAX;
#endif
static_assert(kTdmFrameBits <= I2S_LL_SLOT_FRAME_BIT_MAX);

// What the sink carries at a slot width: this line's own ceiling. No second line, ever: see the top-of-file comment.
[[nodiscard]] std::size_t ceiling_at(int slot_bits) {
    return iclforge::sink_ceiling(slot_bits, /*second_line=*/false, kTdmFrameBits);
}

// ... at the width in force - what sink_slots() reports.
[[nodiscard]] std::size_t ceiling() { return ceiling_at(g_slot_bits); }

// One line's hardware state - see sink/i2s/audio_sink.cpp's copy.
struct Line {
    i2s_chan_handle_t chan = nullptr;
    bool tdm = false;
    std::size_t slots = 0;
    std::size_t channels = 0;
};

struct LineGpio {
    gpio_num_t bclk;
    gpio_num_t ws;
    gpio_num_t dout;
    bool slave;
};

const LineGpio kLineGpio{
    static_cast<gpio_num_t>(CONFIG_ICLFORGE_EXAMPLE_I2S_BCLK_GPIO),
    static_cast<gpio_num_t>(CONFIG_ICLFORGE_EXAMPLE_I2S_WS_GPIO),
    static_cast<gpio_num_t>(CONFIG_ICLFORGE_EXAMPLE_I2S_DOUT_GPIO),
    kSlave,
};

Line g_line;
iclforge::DacQueueModel g_model;

iclforge::DmaRing g_ring;
iclforge::DmaClock g_clock;

IRAM_ATTR bool on_sent(i2s_chan_handle_t /*handle*/, i2s_event_data_t* /*event*/, void* /*context*/) {
    g_ring.sent(esp_timer_get_time());
    return false;
}

// One block of interleaved samples, in whichever width the sink is set to.
// The frame is kTdmFrameBits bits however it divides - sixteen 32-bit slots or
// thirty-two 16-bit ones at 512 - so kTdmFrameBits/8 bytes serves both.
union LineBuffer {
    std::array<std::int32_t, iclforge::ac3::kSamplesPerBlock*(kTdmFrameBits / 32)> wide;
    std::array<std::int16_t, iclforge::ac3::kSamplesPerBlock*(kTdmFrameBits / 16)> narrow;
};
static_assert(sizeof(LineBuffer) == iclforge::ac3::kSamplesPerBlock * (kTdmFrameBits / 8),
              "a line's block is kTdmFrameBits/8 bytes a frame at either slot width");
LineBuffer g_buffer{};

constexpr int kDmaDescriptors = CONFIG_ICLFORGE_EXAMPLE_I2S_DMA_DESCRIPTORS;
constexpr int kDmaFrames = CONFIG_ICLFORGE_EXAMPLE_I2S_DMA_FRAMES;
// The controller's widest frame whatever kTdmFrameBits is, so the plan is the
// same on every chip revision, and at either slot width, so the plan
// does not move when the width does - see sink/i2s/audio_sink.cpp's copy of
// this constant for why that matters (dma_frame_num has to keep dividing
// every write).
constexpr std::size_t kLineBytesPerFrame = I2S_LL_SLOT_FRAME_BIT_MAX / 8;
const DmaPlan g_dma_plan =
    dma_plan(kDmaDescriptors, kDmaFrames, kLineBytesPerFrame, iclforge::ac3::kSamplesPerBlock);

void restart_clock(std::uint32_t sample_rate) {
    g_ring.reset();
    g_clock.open(static_cast<std::uint32_t>(g_dma_plan.descriptors), static_cast<std::uint32_t>(g_dma_plan.frames),
                 sample_rate);
}

// See sink/i2s/audio_sink.cpp's copy for the reasoning; unchanged here.
i2s_slot_mode_t std_slot_mode(std::size_t slots) {
    if (g_slot_bits == 16) {
        return I2S_SLOT_MODE_STEREO;
    }
    return slots <= 1 ? I2S_SLOT_MODE_MONO : I2S_SLOT_MODE_STEREO;
}

i2s_tdm_slot_mask_t slot_mask(std::size_t slots) {
    unsigned mask = 0;
    for (std::size_t slot = 0; slot < slots; ++slot) {
        mask |= 1U << slot;
    }
    return static_cast<i2s_tdm_slot_mask_t>(mask);
}

// What one frame of the DMA queue holds, in slots (iclforge::dma_slots). A standard line carries
// the slots it clocks. A TDM line clocks the layout's full frame (plan.slots: kTdmFrameBits
// bits, whatever the layout) but only the first `channels` of them are enabled, and the
// driver's DMA buffer holds those alone: with the skip mask off, the controller takes one sample
// per enabled slot from the buffer, in order, and sends zeros in the others (i2s_ll.h: "Disable,
// just output 0"; i2s_tdm.c sizes the buffer by popcount(slot_mask), `active_slot`). The queue is
// the same depth in time (kDmaDescriptors x kDmaFrames frames) and costs 4 bytes a frame for each
// channel and not for each slot of the frame: 73,728 bytes of internal RAM for a 5.1 layout where
// all sixteen slots took 196,608.
[[nodiscard]] std::size_t dma_slots(const Line& line) {
    return iclforge::dma_slots(line.tdm, line.slots, line.channels);
}

// The TDM slot configuration for a plan: the frame is `plan.slots` slots wide and `plan.channels`
// of them carry audio.
[[nodiscard]] i2s_tdm_slot_config_t tdm_slot_config(const iclforge::SinkLinePlan& plan) {
    i2s_tdm_slot_config_t cfg = I2S_TDM_PHILIPS_SLOT_DEFAULT_CONFIG(
        data_bits(), I2S_SLOT_MODE_STEREO, slot_mask(plan.channels));
    cfg.total_slot = static_cast<uint32_t>(plan.slots);
    return cfg;
}

// Brings the line to exactly `plan.slots` slots in `plan.tdm` mode - see
// sink/i2s/audio_sink.cpp's configure_line for the full reasoning on the
// reconfigure-in-place preference. Identical logic, one line instead of two.
void close_line(Line& line) {
    if (line.chan != nullptr) {
        (void)i2s_channel_disable(line.chan);
        (void)i2s_del_channel(line.chan);
        line.chan = nullptr;
    }
    line.slots = 0;
    line.channels = 0;
}

bool configure_line(Line& line, const iclforge::SinkLinePlan& plan, const LineGpio& gpio,
                    std::uint32_t sample_rate) {
    const std::size_t carried_before = line.channels;
    line.channels = plan.channels;

    if (plan.slots == 0) {
        close_line(line);
        return true;
    }

    // A TDM line's DMA queue holds the channels it carries and not the slots it clocks
    // (dma_slots), so another channel count is another buffer even in the same frame.
    if (line.chan != nullptr && line.tdm == plan.tdm && line.slots == plan.slots &&
        (!plan.tdm || carried_before == plan.channels)) {
        return true;
    }

    if (line.chan != nullptr && line.tdm == plan.tdm) {
        if (i2s_channel_disable(line.chan) != ESP_OK) {
            return false;
        }
        restart_clock(sample_rate);
        esp_err_t err;
        if (plan.tdm) {
            const i2s_tdm_slot_config_t slot_cfg = tdm_slot_config(plan);
            err = i2s_channel_reconfig_tdm_slot(line.chan, &slot_cfg);
        } else {
            i2s_std_slot_config_t slot_cfg =
                I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(data_bits(), std_slot_mode(plan.slots));
            err = i2s_channel_reconfig_std_slot(line.chan, &slot_cfg);
        }
        if (err != ESP_OK || i2s_channel_enable(line.chan) != ESP_OK) {
            std::printf("error: could not reconfigure the I2S line to %u slots (%u carried)\n",
                        static_cast<unsigned>(plan.slots), static_cast<unsigned>(plan.channels));
            // A buffer that was freed and not made again would be taken for an open line by the
            // next open of the same plan: the line is closed and the next open makes it afresh.
            close_line(line);
            return false;
        }
        line.slots = plan.slots;
        return true;
    }

    if (line.chan != nullptr) {
        (void)i2s_channel_disable(line.chan);
        (void)i2s_del_channel(line.chan);
        line.chan = nullptr;
    }
    i2s_chan_config_t chan_cfg =
        I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, gpio.slave ? I2S_ROLE_SLAVE : I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = static_cast<uint32_t>(g_dma_plan.descriptors);
    chan_cfg.dma_frame_num = static_cast<uint32_t>(g_dma_plan.frames);
    chan_cfg.auto_clear = true;
    if (i2s_new_channel(&chan_cfg, &line.chan, nullptr) != ESP_OK) {
        std::printf("error: could not allocate the I2S channel\n");
        return false;
    }
    restart_clock(sample_rate);
    i2s_event_callbacks_t callbacks{};
    callbacks.on_sent = &on_sent;
    if (i2s_channel_register_event_callback(line.chan, &callbacks, nullptr) != ESP_OK) {
        std::printf("warning: no DMA interrupts from the I2S line; a Sendspin stream plays untimed\n");
    }

    esp_err_t init_err;
    if (plan.tdm) {
        i2s_tdm_config_t tdm_cfg = {};
        tdm_cfg.clk_cfg = I2S_TDM_CLK_DEFAULT_CONFIG(sample_rate);
        // Not I2S_CLK_SRC_DEFAULT: on silicon below v3.0 that is the 40 MHz crystal, too
        // slow for any TDM frame ("sample rate is too large", found on a board
        // 2026-09-23). The audio PLL is tuned to the clock that is asked of it
        // (i2s_set_get_apll_freq) and reaches the 256-bit frame's 73.728 MHz. The driver
        // raises I2S_TDM_CLK_DEFAULT_CONFIG's 256x MCLK multiple to three bit clocks on
        // its own, with a warning.
#if CONFIG_IDF_TARGET_ESP32P4 && !CONFIG_ESP32P4_SELECTS_REV_LESS_V3
        // Chip revision v3.x (sdkconfig.p4-rev3): 512 bits a frame is a 24.576 MHz bit clock
        // at 48 kHz and a 73.728 MHz master clock, which needs a source of 147.456 MHz or
        // more: the 160 MHz PLL, divided by 2.17.
        tdm_cfg.clk_cfg.clk_src = I2S_CLK_SRC_PLL_160M;
#else
        tdm_cfg.clk_cfg.clk_src = I2S_CLK_SRC_APLL;
#endif
        tdm_cfg.slot_cfg = tdm_slot_config(plan);
        tdm_cfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
        tdm_cfg.gpio_cfg.bclk = gpio.bclk;
        tdm_cfg.gpio_cfg.ws = gpio.ws;
        tdm_cfg.gpio_cfg.dout = gpio.dout;
        tdm_cfg.gpio_cfg.din = I2S_GPIO_UNUSED;
        init_err = i2s_channel_init_tdm_mode(line.chan, &tdm_cfg);
    } else {
        i2s_std_config_t std_cfg = {};
        std_cfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate);
        std_cfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(data_bits(), std_slot_mode(plan.slots));
        std_cfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
        std_cfg.gpio_cfg.bclk = gpio.bclk;
        std_cfg.gpio_cfg.ws = gpio.ws;
        std_cfg.gpio_cfg.dout = gpio.dout;
        std_cfg.gpio_cfg.din = I2S_GPIO_UNUSED;
        init_err = i2s_channel_init_std_mode(line.chan, &std_cfg);
    }
    if (init_err != ESP_OK || i2s_channel_enable(line.chan) != ESP_OK) {
        std::printf("error: could not start I2S%s\n", plan.tdm ? " in TDM mode" : "");
        return false;
    }
    line.tdm = plan.tdm;
    line.slots = plan.slots;
    return true;
}

std::size_t write_line(const Line& line, std::span<const std::span<const float>> channels,
                       std::size_t frames, LineBuffer& buffer) {
    std::size_t bytes = 0;
    const void* data = nullptr;
    const std::size_t stride = dma_slots(line);
    if (g_slot_bits == 16 && line.tdm) {
        iclforge::interleave_16in16(channels, stride, frames,
                                    std::span<std::int16_t>(buffer.narrow).first(frames * stride));
        bytes = frames * stride * sizeof(std::int16_t);
        data = buffer.narrow.data();
    } else if (g_slot_bits == 16) {
        const std::array<std::span<const float>, 2> pair = {
            channels[0], channels.size() > 1 ? channels[1] : channels[0]};
        iclforge::interleave_16(pair, frames, std::span<std::int16_t>(buffer.narrow).first(frames * 2));
        bytes = frames * 2 * sizeof(std::int16_t);
        data = buffer.narrow.data();
    } else {
        iclforge::interleave_24in32(channels, stride, frames,
                                    std::span<std::int32_t>(buffer.wide).first(frames * stride));
        bytes = frames * stride * sizeof(std::int32_t);
        data = buffer.wide.data();
    }
    std::size_t written = 0;
    (void)i2s_channel_write(line.chan, data, bytes, &written, portMAX_DELAY);
    return bytes;
}

}  // namespace

bool sink_open(std::uint32_t sample_rate, int channels) {
    if (channels <= 0) {
        std::printf("error: %d channels is not a sink to open\n", channels);
        return false;
    }
    const auto plan = iclforge::plan_sink(static_cast<std::size_t>(channels), g_slot_bits,
                                          /*second_line=*/false, kFrame, kTdmFrameBits);
    if (!plan.has_value()) {
        std::printf("error: %d channels do not fit this sink's %u-slot ceiling (%d-bit slots)\n",
                    channels, static_cast<unsigned>(ceiling()), g_slot_bits);
        return false;
    }

    iclforge::SinkLinePlan line_plan = plan->line0;
    if (g_slot_bits == 16 && !line_plan.tdm && line_plan.slots > 0) {
        line_plan.slots = 2;
    }

    if (!configure_line(g_line, line_plan, kLineGpio, sample_rate)) {
        return false;
    }

    const std::size_t bytes_per_frame = dma_slots(g_line) * bytes_per_slot();
    const std::size_t dma_bytes = static_cast<std::size_t>(g_dma_plan.descriptors) *
                                  static_cast<std::size_t>(g_dma_plan.frames) * bytes_per_frame;
    g_model.open(sample_rate * static_cast<std::uint32_t>(bytes_per_frame), dma_bytes);

    const bool fixed = kFrame == iclforge::SinkFrame::fixed;
    char mode[48] = "";
    if (g_line.tdm) {
        std::snprintf(mode, sizeof mode, " (tdm%s, %u carried)", fixed ? ", fixed frame" : "",
                      static_cast<unsigned>(g_line.channels));
    }
    std::printf("sink: i2s-wide %lu Hz %d-bit, %d channels: %u slots%s, %s, bclk=%d ws=%d "
                "dout=%d, dma=%dx%d frames of %u bytes (%ld ms)\n",
                static_cast<unsigned long>(sample_rate), g_slot_bits, channels,
                static_cast<unsigned>(g_line.slots), mode,
                kSlave ? "slave (the DAC clocks)" : "master", kLineGpio.bclk, kLineGpio.ws,
                kLineGpio.dout, g_dma_plan.descriptors, g_dma_plan.frames,
                static_cast<unsigned>(bytes_per_frame), static_cast<long>(g_model.capacity_ms()));
    return true;
}

void sink_write(std::span<const std::span<const float>> channels) {
    if (channels.empty()) {
        return;
    }
    std::size_t frames = channels[0].size();
    if (frames > iclforge::ac3::kSamplesPerBlock) {
        frames = iclforge::ac3::kSamplesPerBlock;
    }

    g_model.arriving(esp_timer_get_time());
    std::size_t bytes_for_model = 0;

    if (g_line.slots > 0) {
        const std::size_t used = std::min(g_line.channels, channels.size());
        bytes_for_model = write_line(g_line, channels.subspan(0, used), frames, g_buffer);
    }

    g_model.queued(bytes_for_model, esp_timer_get_time());
}

std::optional<iclforge::PlayoutWrite> sink_write_timed(std::span<const std::span<const float>> channels) {
    if (g_line.slots == 0 || channels.empty()) {
        return std::nullopt;
    }
    sink_write(channels);
    const auto buffers = static_cast<std::uint32_t>(iclforge::ac3::kSamplesPerBlock / static_cast<std::size_t>(g_dma_plan.frames));
    const std::optional<iclforge::DmaClock::Taken> taken = g_clock.took(g_ring, esp_timer_get_time(), buffers);
    if (!taken) {
        return std::nullopt;
    }
    return iclforge::PlayoutWrite{.play_us = taken->play_us, .late = taken->late, .gap = taken->skipped > 0};
}

const char* sink_name() { return "i2s_wide"; }

int sink_slots() { return static_cast<int>(ceiling()); }

int sink_max_slots() { return static_cast<int>(std::max(ceiling_at(16), ceiling_at(32))); }

// sink_ceiling()'s own arithmetic (sink_plan.hpp: slots = frame_bit_max /
// slot_bits) means the max above always comes from the narrower width - see
// sink/i2s's own copy of this comment.
int sink_max_slots_bit_width() { return 16; }

// Never a second line on this sink - see the top-of-file comment on why
// I2S_LL_INST_NUM alone (3 on the ESP32-P4) is not a safe proxy here, unlike
// sink/i2s's kSecondController.
bool sink_second_line_possible() { return false; }

int sink_frame_bit_max() { return kTdmFrameBits; }

bool sink_tdm_usable() { return true; }

int sink_slot_bits() { return g_slot_bits; }

bool sink_set_slot_bits(int bits) {
    if (bits != 16 && bits != 32) {
        std::printf("error: %d-bit slots is not a width this sink has (16 or 32)\n", bits);
        return false;
    }
    if (bits == g_slot_bits) {
        return true;
    }
    g_slot_bits = bits;
    close_line(g_line);
    std::printf("sink: i2s-wide slot width %d-bit, ceiling %u slots\n", g_slot_bits,
                static_cast<unsigned>(ceiling()));
    return true;
}

std::uint64_t sink_frames_written() { return g_model.writes(); }

void sink_begin_play() { g_model.restart(); }

void sink_close() { close_line(g_line); }

void sink_report() { g_model.report(); }

}  // namespace player
