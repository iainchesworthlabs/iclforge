#include "decoder/pcm/lanes.hpp"

namespace iclforge::inline v1::ac4::detail {

void run_indices(Executor* executor, std::size_t count, Executor::Task body, void* context) {
    if (executor == nullptr || count < 2 || executor->lanes() < 2) {
        for (std::size_t i = 0; i < count; ++i) {
            body(context, i, 0);
        }
        return;
    }
    executor->run(count, body, context);
}

}  // namespace iclforge::ac4::detail
