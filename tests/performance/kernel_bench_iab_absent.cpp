// The stand-in for kernel_bench_iab.cpp in a build without iclforge::iab.
#include "kernel_bench.hpp"

namespace perf::kernel_bench {

void add_iab_kernels(std::vector<KernelResult>& /*results*/,
                     const iclforge::ac3::io::WavData& /*wav*/) {}

}  // namespace perf::kernel_bench
