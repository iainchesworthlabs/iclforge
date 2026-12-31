#include "process_tap.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace iclforge::inline v1::pipewire {

namespace {

// How long each of the two round trips may take before the session counts as
// not answering. The same bound capture.cpp puts on a stream's connection.
constexpr int kAnswerTimeoutSeconds = 5;

}  // namespace

spa_audio_channel tap_channel_position(std::string_view name) {
    struct Named {
        std::string_view name;
        spa_audio_channel position;
    };
    static constexpr std::array<Named, 9> kPositions{{{"MONO", SPA_AUDIO_CHANNEL_MONO},
                                                      {"FL", SPA_AUDIO_CHANNEL_FL},
                                                      {"FR", SPA_AUDIO_CHANNEL_FR},
                                                      {"FC", SPA_AUDIO_CHANNEL_FC},
                                                      {"LFE", SPA_AUDIO_CHANNEL_LFE},
                                                      {"SL", SPA_AUDIO_CHANNEL_SL},
                                                      {"SR", SPA_AUDIO_CHANNEL_SR},
                                                      {"RL", SPA_AUDIO_CHANNEL_RL},
                                                      {"RR", SPA_AUDIO_CHANNEL_RR}}};
    const auto* const found = std::ranges::find(kPositions, name, &Named::name);
    return found == kPositions.end() ? SPA_AUDIO_CHANNEL_UNKNOWN : found->position;
}

ProcessTap::ProcessTap(pw_thread_loop* loop, pw_core* core, std::uint32_t process_id)
    : loop_(loop),
      core_(core),
      registry_(pw_core_get_registry(core, PW_VERSION_REGISTRY, 0)),
      graph_(process_id) {
    core_events_.version = PW_VERSION_CORE_EVENTS;
    core_events_.done = &ProcessTap::on_done;
    core_events_.error = &ProcessTap::on_error;
    pw_core_add_listener(core_, &core_listener_, &core_events_, this);
    if (!registry_) {
        failed_ = true;
        return;
    }
    registry_events_.version = PW_VERSION_REGISTRY_EVENTS;
    registry_events_.global = &ProcessTap::on_global;
    registry_events_.global_remove = &ProcessTap::on_global_remove;
    pw_registry_add_listener(registry_.get(), &registry_listener_, &registry_events_, this);
}

ProcessTap::~ProcessTap() {
    for (const auto& [link, proxy] : links_) {
        pw_proxy_destroy(proxy);
    }
    for (const auto& [id, stream] : bound_) {
        spa_hook_remove(&stream->listener);
        pw_proxy_destroy(stream->proxy);
    }
    if (registry_) {
        spa_hook_remove(&registry_listener_);
    }
    spa_hook_remove(&core_listener_);
}

bool ProcessTap::wait_for_graph() {
    // Twice: the first answer says that every existing object has been
    // announced, the second that the info asked for on the way has arrived.
    for (int trip = 0; trip < 2; ++trip) {
        answered_ = false;
        pending_ = pw_core_sync(core_, PW_ID_CORE, 0);
        for (int waited = 0; waited < kAnswerTimeoutSeconds && !answered_ && !failed_; ++waited) {
            pw_thread_loop_timed_wait(loop_, 1);
        }
        if (!answered_ || failed_) {
            return false;
        }
        if (bound_.empty()) {
            break;
        }
    }
    return true;
}

void ProcessTap::link_to(std::uint32_t tap_node) {
    graph_.set_tap_node(tap_node);
    relink();
}

void ProcessTap::on_global(void* data, std::uint32_t id, std::uint32_t /*permissions*/,
                           const char* type, std::uint32_t /*version*/, const spa_dict* props) {
    auto& self = *static_cast<ProcessTap*>(data);
    if (type == nullptr || props == nullptr) {
        return;
    }
    const std::string_view kind{type};
    if (kind == PW_TYPE_INTERFACE_Client) {
        // The two pids and which of them counts: see output_stream_nodes().
        std::uint32_t pid = dict_u32(*props, "pipewire.sec.pid");
        if (pid == 0) {
            pid = dict_u32(*props, PW_KEY_APP_PROCESS_ID);
        }
        self.graph_.add_client(id, pid);
    } else if (kind == PW_TYPE_INTERFACE_Node) {
        if (!is_output_stream(*props)) {
            return;
        }
        const bool relayed = client_api_is_relay(spa_dict_lookup(props, "client.api"));
        self.graph_.add_stream(id, dict_u32(*props, PW_KEY_CLIENT_ID), relayed);
        if (relayed) {
            self.bind_stream(id, type);
        }
    } else if (kind == PW_TYPE_INTERFACE_Port) {
        const char* direction = spa_dict_lookup(props, PW_KEY_PORT_DIRECTION);
        const char* channel = spa_dict_lookup(props, PW_KEY_AUDIO_CHANNEL);
        if (direction == nullptr || channel == nullptr) {
            return;
        }
        self.graph_.add_port(id, dict_u32(*props, PW_KEY_NODE_ID),
                             std::string_view{direction} == "out", channel);
    } else {
        return;
    }
    self.relink();
}

void ProcessTap::on_global_remove(void* data, std::uint32_t id) {
    auto& self = *static_cast<ProcessTap*>(data);
    self.graph_.remove(id);
    if (const auto it = self.bound_.find(id); it != self.bound_.end()) {
        spa_hook_remove(&it->second->listener);
        pw_proxy_destroy(it->second->proxy);
        self.bound_.erase(it);
    }
    self.relink();
}

void ProcessTap::on_done(void* data, std::uint32_t id, int seq) {
    auto& self = *static_cast<ProcessTap*>(data);
    if (id == PW_ID_CORE && seq == self.pending_) {
        self.answered_ = true;
        pw_thread_loop_signal(self.loop_, false);
    }
}

void ProcessTap::on_error(void* data, std::uint32_t id, int /*seq*/, int /*result*/,
                          const char* /*message*/) {
    // Errors on other objects land here too - a link refused because its port
    // went away between the event and the request - and end nothing.
    auto& self = *static_cast<ProcessTap*>(data);
    if (id == PW_ID_CORE) {
        self.failed_ = true;
        pw_thread_loop_signal(self.loop_, false);
    }
}

void ProcessTap::bind_stream(std::uint32_t id, const char* type) {
    auto* proxy =
        static_cast<pw_proxy*>(pw_registry_bind(registry_.get(), id, type, PW_VERSION_NODE, 0));
    if (proxy == nullptr) {
        return;
    }
    auto stream = std::make_unique<BoundStream>();
    stream->tap = this;
    stream->id = id;
    stream->proxy = proxy;
    stream->events.version = PW_VERSION_NODE_EVENTS;
    stream->events.info = [](void* data, const pw_node_info* info) {
        const auto& self = *static_cast<BoundStream*>(data);
        if (info == nullptr || info->props == nullptr) {
            return;
        }
        // Absent from an update that carries other changes: keep what is known.
        if (const std::uint32_t pid = dict_u32(*info->props, PW_KEY_APP_PROCESS_ID); pid != 0) {
            self.tap->graph_.set_claimed_pid(self.id, pid);
            self.tap->relink();
        }
    };
    pw_proxy_add_object_listener(proxy, &stream->listener, &stream->events, stream.get());
    bound_[id] = std::move(stream);
}

void ProcessTap::relink() {
    const auto wanted = graph_.links();
    for (auto it = links_.begin(); it != links_.end();) {
        if (wanted.contains(it->first)) {
            ++it;
            continue;
        }
        pw_proxy_destroy(it->second);
        it = links_.erase(it);
    }
    for (const auto& link : wanted) {
        if (links_.contains(link)) {
            continue;
        }
        // object.linger stays off, so the links go with this connection.
        pw_properties* props = pw_properties_new(nullptr, nullptr);
        pw_properties_setf(props, PW_KEY_LINK_OUTPUT_NODE, "%u", link.output_node);
        pw_properties_setf(props, PW_KEY_LINK_OUTPUT_PORT, "%u", link.output_port);
        pw_properties_setf(props, PW_KEY_LINK_INPUT_NODE, "%u", link.input_node);
        pw_properties_setf(props, PW_KEY_LINK_INPUT_PORT, "%u", link.input_port);
        auto* proxy = static_cast<pw_proxy*>(pw_core_create_object(
            core_, "link-factory", PW_TYPE_INTERFACE_Link, PW_VERSION_LINK, &props->dict, 0));
        pw_properties_free(props);
        if (proxy != nullptr) {
            links_.emplace(link, proxy);
        }
    }
}

}  // namespace iclforge::pipewire
