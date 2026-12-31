// The IAB module's rows of iclforge-kernelbench. A frame here is one of 24 fps (2,000 samples,
// 41.67 ms) with a 10-channel bed and 32 moving objects, which is a full cinema frame. The two DLC
// rows are one channel of that frame, so a frame costs 42 of them.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "iclforge/iab/ac3iab.hpp"
#include "iclforge/iab/dlc.hpp"
#include "iclforge/iab/writer.hpp"
#include "kernel_bench.hpp"

namespace perf::kernel_bench {

void add_iab_kernels(std::vector<KernelResult>& results, const iclforge::ac3::io::WavData& wav) {
    namespace iab = iclforge::iab;
    constexpr std::uint8_t kFps24 = 0;
    constexpr std::uint32_t kBed = 10;
    constexpr std::uint32_t kObjects = 32;
    constexpr std::size_t kSamples = 2000;
    constexpr std::size_t kSubBlocks = 8;

    iab::IaFrame frame;
    frame.bit_depth = 24;
    frame.frame_rate_code = kFps24;
    frame.max_rendered = kBed + kObjects;
    iab::BedDefinition bed;
    bed.meta_id = 1;
    for (std::uint32_t ch = 0; ch < kBed; ++ch) {
        bed.channels.push_back(
            {.channel_id = ch, .audio_data_id = ch + 1, .gain = 1.0, .decorrelation = {}});
    }
    frame.beds.push_back(bed);
    for (std::uint32_t i = 0; i < kObjects; ++i) {
        iab::ObjectDefinition object;
        object.meta_id = i + 2;
        object.audio_data_id = kBed + i + 1;
        for (std::size_t b = 0; b < kSubBlocks; ++b) {
            iab::ObjectPanSubBlock pan;
            pan.position = {.x = static_cast<double>(i) / kObjects,
                            .y = static_cast<double>(b) / kSubBlocks,
                            .z = 0.5};
            object.sub_blocks.push_back(pan);
        }
        frame.objects.push_back(object);
    }
    for (std::uint32_t id = 1; id <= kBed + kObjects; ++id) {
        frame.audio_dlc.push_back(
            must(iab::encode_dlc(id, looped(wav, id - 1, kSamples), kFps24), "DLC encoding"));
    }

    const auto samples = looped(wav, 0, kSamples);
    results.push_back(time_kernel("iab_dlc_encode", [&] {
        g_sink += static_cast<double>(
            must(iab::encode_dlc(1, samples, kFps24), "DLC encoding").coded.size());
    }));
    results.push_back(time_kernel("iab_dlc_decode", [&] {
        g_sink += static_cast<double>(
            must(iab::decode_dlc(frame.audio_dlc[0], kFps24), "DLC decoding").samples[64]);
    }));
    const auto written = must(iab::write_iaframe(frame), "writing an IAFrame");
    results.push_back(time_kernel("iab_frame_write", [&] {
        g_sink += static_cast<double>(must(iab::write_iaframe(frame), "writing an IAFrame").size());
    }));
    results.push_back(time_kernel("iab_frame_parse", [&] {
        g_sink += static_cast<double>(
            must(iab::parse_iaframe(written), "reading an IAFrame").objects.size());
    }));
    results.push_back(time_kernel("iab_frame_decode_audio", [&] {
        g_sink += static_cast<double>(
            must(iab::decode_audio(frame), "decoding an IAFrame's audio").size());
    }));
}

}  // namespace perf::kernel_bench
