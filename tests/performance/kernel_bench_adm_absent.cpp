// The stand-in for kernel_bench_adm.cpp in a build without iclforge::adm.
#include "kernel_bench.hpp"

namespace perf::kernel_bench {

void add_adm_kernels(std::vector<KernelResult>& /*results*/,
                     const iclforge::ac3::io::WavData& /*wav*/) {}

}  // namespace perf::kernel_bench
