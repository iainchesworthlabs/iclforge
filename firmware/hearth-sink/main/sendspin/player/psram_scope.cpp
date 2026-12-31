#include "psram_scope.hpp"

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// The task whose allocations a PsramScope sends to PSRAM, or none.
namespace {

std::atomic<TaskHandle_t> g_scoped_task{nullptr};

// Internal RAM that `new` leaves free on the ESP32-P4: under it, a block comes from PSRAM first.
// ESP-IDF sends every block under 16 KB to internal RAM until there is none left, and an AC-4
// decoder's blocks take all of it, with a 9.1.6 layout's DMA queue beside them. What can only be
// internal - a FreeRTOS object, a task's stack - then fails: at 8.9 KB free the largest block was 80
// bytes, so some 9 KB of the figure is never usable. The ESP32-S3 has its own limit for AC-4
// (CONFIG_ICLFORGE_AC4_INTERNAL_BELOW), and its PSRAM is too slow to take more of the decoders.
#if CONFIG_IDF_TARGET_ESP32P4 && CONFIG_SPIRAM
constexpr std::size_t kKeepInternalFree = 32768;
#else
constexpr std::size_t kKeepInternalFree = 0;
#endif

[[nodiscard]] bool internal_is_short(std::size_t size) noexcept {
    return kKeepInternalFree > 0 && heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) <
                                        kKeepInternalFree + size;
}

[[nodiscard]] void* take(std::size_t size) noexcept {
    if (size == 0) {
        size = 1;
    }
    const TaskHandle_t scoped = g_scoped_task.load(std::memory_order_relaxed);
    if ((scoped != nullptr && scoped == xTaskGetCurrentTaskHandle()) || internal_is_short(size)) {
        if (void* const block = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) {
            return block;
        }
    }
    return std::malloc(size);
}

}  // namespace

namespace iclforge::inline v1::player {

PsramScope::PsramScope() : previous_(g_scoped_task.exchange(xTaskGetCurrentTaskHandle())) {}

PsramScope::~PsramScope() {
    g_scoped_task.store(static_cast<TaskHandle_t>(previous_));
}

}  // namespace iclforge::player

// The replaceable global allocation functions, as libstdc++ has them without exceptions: an
// allocation that cannot be made aborts (the board restarts and says where), and the nothrow forms
// answer null. The aligned forms are left to libstdc++, which pairs its own new and delete.
void* operator new(std::size_t size) {
    void* const block = take(size);
    if (block == nullptr) {
        std::abort();
    }
    return block;
}

void* operator new[](std::size_t size) {
    return operator new(size);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    return take(size);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    return take(size);
}

void operator delete(void* block) noexcept {
    std::free(block);
}

void operator delete[](void* block) noexcept {
    std::free(block);
}

void operator delete(void* block, std::size_t) noexcept {
    std::free(block);
}

void operator delete[](void* block, std::size_t) noexcept {
    std::free(block);
}

void operator delete(void* block, const std::nothrow_t&) noexcept {
    std::free(block);
}

void operator delete[](void* block, const std::nothrow_t&) noexcept {
    std::free(block);
}
