// The renderer's and the IAMF module's rows of iclforge-kernelbench. A renderer row is one AC-3
// frame's length (1,536 samples, 32 ms at 48 kHz), so that it can be read beside a decode of the
// same frame. An IAMF row is one second of 7.1.4 LPCM: the module moves samples and codes nothing.

#include <array>
#include <cstddef>
#include <span>
#include <vector>

#include "iclforge/ac3/core/eac3_tables.hpp"
#include "iclforge/containers/iamf/container.hpp"
#include "iclforge/containers/iamf/iamf.hpp"
#include "iclforge/render/render.hpp"
#include "kernel_bench.hpp"

namespace perf::kernel_bench {

namespace {

constexpr std::size_t kFrame = 1536;

void add_render(std::vector<KernelResult>& results, const iclforge::ac3::io::WavData& wav) {
    namespace chanmap = iclforge::ac3::eac3::chanmap;
    namespace render = iclforge::render;

    const auto bed = chanmap::expand(chanmap::acmod_map(iclforge::ac3::Acmod::k3_2, /*lfe=*/true));
    constexpr std::size_t kObjects = 12;
    std::vector<std::vector<float>> audio;
    for (std::size_t ch = 0; ch < static_cast<std::size_t>(bed.count) + kObjects; ++ch) {
        audio.push_back(looped(wav, ch, kFrame));
    }
    const std::vector<std::span<const float>> views(audio.begin(), audio.end());
    const std::span<const std::span<const float>> all(views);

    // Objects at different places, with half of them wide: a size takes the spreading path.
    std::array<iclforge::objects::oba::DisplayObject, kObjects> objects{};
    for (std::size_t i = 0; i < kObjects; ++i) {
        const double step = static_cast<double>(i) / static_cast<double>(kObjects);
        objects[i].position = {.x = step, .y = 1.0 - step, .z = 0.5 * step};
        if (i % 2 == 1) {
            objects[i].size = {.width = 0.3, .depth = 0.3, .height = 0.3};
        }
    }

    const auto layout = render::OutputLayout::parse("7.1.4");
    if (!layout) {
        std::fprintf(stderr, "kernelbench: the 7.1.4 layout did not parse\n");
        std::exit(1);
    }
    std::vector<std::vector<float>> out(layout->slots(), std::vector<float>(kFrame));
    const std::vector<std::span<float>> out_views(out.begin(), out.end());

    render::PcmBlock block;
    block.blocks = 1;
    block.channels = all.first(static_cast<std::size_t>(bed.count));

    render::LayoutRenderer renderer(*layout);
    renderer.set_bed(bed);
    results.push_back(time_kernel("render_51_to_714", [&] {
        renderer.render(block, /*objects=*/false, 1.0F, out_views);
        g_sink += static_cast<double>(out[0][128]);
    }));

    block.objects = all.subspan(static_cast<std::size_t>(bed.count));
    results.push_back(time_kernel("render_place_12obj_714", [&] {
        renderer.set_objects(objects);
        g_sink += static_cast<double>(renderer.object_gain(3, 0));
    }));
    results.push_back(time_kernel("render_12obj_to_714", [&] {
        renderer.render(block, /*objects=*/true, 1.0F, out_views);
        g_sink += static_cast<double>(out[0][128]);
    }));
}

void add_iamf(std::vector<KernelResult>& results, const iclforge::ac3::io::WavData& wav) {
    namespace iamf = iclforge::containers::iamf;

    constexpr std::size_t kFrames = 47;  // 47 x 1,024 samples: one second at 48 kHz
    const iamf::AudioTrack track;
    std::vector<iamf::Frame> frames(kFrames);
    for (std::size_t ch = 0; ch < 12; ++ch) {
        const auto samples = looped(wav, ch, kFrames * track.samples_per_frame);
        for (std::size_t f = 0; f < kFrames; ++f) {
            const auto part =
                std::span(samples).subspan(f * track.samples_per_frame, track.samples_per_frame);
            frames[f].channels[ch].assign(part.begin(), part.end());
        }
    }
    const auto file = must(iamf::mux(track, frames), "writing IAMF");
    results.push_back(time_kernel("iamf_write_714_1s", [&] {
        g_sink += static_cast<double>(must(iamf::mux(track, frames), "writing IAMF").size());
    }));
    results.push_back(time_kernel("iamf_read_714_1s", [&] {
        g_sink += static_cast<double>(
            must(iamf::read_isobmff(file), "reading IAMF").info.sample_durations.size());
    }));
}

}  // namespace

void add_immersive_kernels(std::vector<KernelResult>& results,
                           const iclforge::ac3::io::WavData& wav) {
    add_render(results, wav);
    add_iamf(results, wav);
}

}  // namespace perf::kernel_bench
