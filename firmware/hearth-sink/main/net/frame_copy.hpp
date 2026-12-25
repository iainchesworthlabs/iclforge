#pragma once

#include <cstring>
#include <new>

#include "esp_heap_caps.h"
#include "lwip/pbuf.h"

// A received frame, moved to PSRAM while it waits for its reader.
//
// A driver hands lwIP each frame in a block of the default heap, which is
// internal RAM at this size, and lwIP keeps it until a program reads it. A
// connection whose reader waits, as a URL play's does with its ring full, holds
// a whole TCP window that way: 16 frames, 25 KB. On an ESP32-P4 at 9.1.6 that
// left no block for a new connection's mailbox, which can only be internal, and
// the web server refused it.

namespace player::net {

// Run by lwIP when the last reader has let go of a frame that frame_in_psram() made.
inline void free_psram_frame(pbuf* frame) {
    // The pbuf is the first member of its pbuf_custom, which is the block.
    heap_caps_free(frame);
}

// A copy of the frame in PSRAM, with the frame itself freed, or the frame when it cannot be copied.
[[nodiscard]] inline pbuf* frame_in_psram(pbuf* frame) {
    if (frame->next != nullptr) {
        return frame;
    }
    // The payload follows its header in one block.
    void* const memory =
        heap_caps_malloc(sizeof(pbuf_custom) + frame->len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (memory == nullptr) {
        return frame;
    }
    auto* const block = new (memory) pbuf_custom{};
    block->custom_free_function = &free_psram_frame;
    void* const payload = block + 1;
    pbuf* const copy =
        pbuf_alloced_custom(PBUF_RAW, frame->len, PBUF_REF, block, payload, frame->len);
    if (copy == nullptr) {
        heap_caps_free(memory);
        return frame;
    }
    std::memcpy(payload, frame->payload, frame->len);
    pbuf_free(frame);
    return copy;
}

}  // namespace player::net
