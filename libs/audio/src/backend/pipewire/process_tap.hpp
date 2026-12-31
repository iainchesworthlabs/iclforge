#pragma once

#include <pipewire/pipewire.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string_view>

#include "pipewire_support.hpp"
#include "tap_graph.hpp"

// The live half of a per-application tap: it follows the session's registry
// and keeps the links tap_graph.hpp asks for in place, for as long as the
// capture runs. capture.cpp owns one beside its stream, on the same thread
// loop and the same connection.
//
// Every member function is called with the thread loop's lock held, except
// where the loop has already been stopped.

namespace iclforge::inline v1::pipewire {

// SPA's position for one of tap_channel_names()' names.
[[nodiscard]] spa_audio_channel tap_channel_position(std::string_view name);

class ProcessTap {
   public:
    // Registers with the registry. `core` must outlive this object.
    ProcessTap(pw_thread_loop* loop, pw_core* core, std::uint32_t process_id);
    ~ProcessTap();
    ProcessTap(const ProcessTap&) = delete;
    ProcessTap& operator=(const ProcessTap&) = delete;

    // Waits (releasing the lock) for the graph as it stands. False when the
    // session did not answer.
    [[nodiscard]] bool wait_for_graph();

    // Whether the process is playing anything now.
    [[nodiscard]] bool process_has_stream() const { return graph_.process_has_stream(); }

    // The capture stream's own node, once the stream has one. Links are made
    // from here on, and follow the application's streams as they come and go.
    void link_to(std::uint32_t tap_node);

   private:
    // A relayed stream, bound for the process id only its info carries.
    struct BoundStream {
        ProcessTap* tap = nullptr;
        std::uint32_t id = 0;
        pw_proxy* proxy = nullptr;
        spa_hook listener{};
        pw_node_events events{};
    };

    static void on_global(void* data, std::uint32_t id, std::uint32_t permissions, const char* type,
                          std::uint32_t version, const spa_dict* props);
    static void on_global_remove(void* data, std::uint32_t id);
    static void on_done(void* data, std::uint32_t id, int seq);
    static void on_error(void* data, std::uint32_t id, int seq, int result, const char* message);

    void bind_stream(std::uint32_t id, const char* type);
    // Makes the links the graph wants and drops the ones it no longer does.
    void relink();

    pw_thread_loop* loop_;
    pw_core* core_;
    Registry registry_;
    spa_hook registry_listener_{};
    pw_registry_events registry_events_{};
    spa_hook core_listener_{};
    pw_core_events core_events_{};
    TapGraph graph_;
    std::map<std::uint32_t, std::unique_ptr<BoundStream>> bound_;
    std::map<TapLink, pw_proxy*> links_;
    int pending_ = 0;
    bool answered_ = false;
    bool failed_ = false;
};

}  // namespace iclforge::pipewire
