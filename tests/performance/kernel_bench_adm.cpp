// The ADM module's rows of iclforge-kernelbench: a BW64 master of one second with 15 objects (the
// most that a stream carries) that each move 100 times a second, read from memory, then turned into
// object paths for an encoder.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "iclforge/adm/ac3adm.hpp"
#include "iclforge/adm/bridge.hpp"
#include "kernel_bench.hpp"

namespace perf::kernel_bench {

void add_adm_kernels(std::vector<KernelResult>& results, const iclforge::ac3::io::WavData& wav) {
    namespace adm = iclforge::adm;
    constexpr std::size_t kObjects = 15;
    constexpr std::size_t kSamples = 48000;
    constexpr std::size_t kStep = 480;

    std::vector<std::vector<float>> audio;
    std::vector<adm::WriteObjectUpdate> updates;
    for (std::size_t i = 0; i < kObjects; ++i) {
        audio.push_back(looped(wav, i, kSamples));
    }
    for (std::size_t at = 0; at < kSamples; at += kStep) {
        adm::WriteObjectUpdate update;
        update.sample_offset = at;
        update.state.position.x = static_cast<double>(at) / kSamples;
        updates.push_back(update);
    }
    adm::WriteInput input;
    input.sample_rate = 48000;
    for (std::size_t i = 0; i < kObjects; ++i) {
        input.channels.push_back(
            {.name = "Object " + std::to_string(i + 1), .pcm = audio[i], .updates = updates});
    }

    const auto path = std::filesystem::temp_directory_path() / "iclforge-kernelbench-adm.wav";
    if (!adm::write_bw64(path.string(), must(adm::write(input), "building an ADM document"))) {
        std::fprintf(stderr, "kernelbench: writing %s failed\n", path.string().c_str());
        std::exit(1);
    }
    std::ifstream in(path, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    std::filesystem::remove(path);

    results.push_back(time_kernel("adm_read_15obj_1s", [&] {
        std::istringstream stream(bytes);
        g_sink += static_cast<double>(
            must(adm::parse_bw64(stream), "reading ADM BWF").model.objects.size());
    }));
    std::istringstream stream(bytes);
    const auto document = must(adm::parse_bw64(stream), "reading ADM BWF");
    results.push_back(time_kernel("adm_to_objects_15obj_1s", [&] {
        g_sink +=
            static_cast<double>(must(adm::build(document), "building the objects").channel_count());
    }));
}

}  // namespace perf::kernel_bench
