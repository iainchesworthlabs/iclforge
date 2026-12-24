#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/sendspin/json.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/pairing_messages.hpp"

// The core and pairing messages' readers (libs/sendspin/src/messages.cpp and
// pairing_messages.cpp): what a server reads from a client once the handshake is done
// (client/hello, client/state, client/time, client/command, client-stream/start, client/goodbye,
// and the client's pairing messages) and what a client reads from a server (server/hello,
// server/activate, server/time, server/state, server/command, stream/start, stream/clear,
// stream/end, group/update, and the server's pairing messages), with the
// objects of the other roles (state_roles.cpp, stream_roles.cpp) and of _iclforge_player@v1
// (iclforge_player.cpp) that they carry. Every reader sees the payload of every input, whatever
// its type says.
//
// Whatever reads must write back out, and that text must read and write back to itself: one
// pass settles what the writer leaves out, such as an activity or a codec it does not
// recognise, and after it the writer and reader agree. A second read that fails is not a
// finding, since the first read can hold values no writer is meant to be given, such as a
// pairing activation whose method it did not recognise.

namespace {

namespace m = iclforge::sendspin::messages;
namespace pm = iclforge::sendspin::pairing_messages;
namespace json = iclforge::sendspin::json;

// Reads `text` as a message and hands its payload to `read`, which returns an expected.
template <class Read>
[[nodiscard]] auto read_text(const std::string& text, const Read& read) {
    std::vector<json::Token> tokens;
    json::Document document;
    using Result = decltype(read(json::Value{}));
    if (!document.parse(text, tokens, 4096)) {
        return Result(std::unexpected(m::MessageError::kMalformed));
    }
    const auto envelope = m::read_envelope(document);
    if (!envelope) {
        return Result(std::unexpected(m::MessageError::kMalformed));
    }
    return read(envelope->payload);
}

// The settling check for one message type.
template <class Read, class Write>
void settle(json::Value payload, const Read& read, const Write& write) {
    const auto first = read(payload);
    if (!first) {
        return;
    }
    const std::string written = write(*first);
    const auto second = read_text(written, read);
    if (second && write(*second) != written) {
        std::abort();
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view text{reinterpret_cast<const char*>(data), size};
    std::vector<json::Token> tokens;
    json::Document document;
    if (!document.parse(text, tokens, 4096)) {
        return 0;
    }
    const auto envelope = m::read_envelope(document);
    if (!envelope) {
        return 0;
    }
    const json::Value payload = envelope->payload;

    settle(payload, m::read_server_hello, m::write_server_hello);
    settle(payload, m::read_client_time, m::write_client_time);
    settle(payload, m::read_server_time, m::write_server_time);
    settle(
        payload, [](json::Value p) { return m::read_stream_start(p); }, m::write_stream_start);
    settle(payload, m::read_stream_clear, m::write_stream_clear);
    settle(payload, m::read_stream_end, m::write_stream_end);
    settle(payload, m::read_client_goodbye, m::write_client_goodbye);
    settle(
        payload, [](json::Value p) { return m::read_client_command(p); }, m::write_client_command);
    settle(
        payload, [](json::Value p) { return m::read_client_stream_start(p); },
        [](const std::optional<m::ClientStreamStart>& start) {
            return start ? m::write_client_stream_start(*start) : std::string{};
        });
    (void)m::read_client_stream_end(payload);
    settle(payload, pm::read_client_pair_init, pm::write_client_pair_init);
    settle(payload, pm::read_server_pair_auth, pm::write_server_pair_auth);
    settle(payload, pm::read_client_pair_auth, pm::write_client_pair_auth);
    settle(payload, pm::read_server_pair_confirm, pm::write_server_pair_confirm);
    settle(payload, pm::read_client_pair_finalize, pm::write_client_pair_finalize);

    settle(payload, m::read_client_hello, m::write_client_hello);
    settle(payload, m::read_activate, m::write_activate);
    settle(
        payload, [](json::Value p) { return m::read_client_state(p); }, m::write_client_state);
    settle(
        payload, [](json::Value p) { return m::read_server_command(p); }, m::write_server_command);
    settle(payload, m::read_group_update, m::write_group_update);
    settle(
        payload, [](json::Value p) { return m::read_server_state(p); }, m::write_server_state);
    settle(payload, pm::read_pair_pending, pm::write_pair_pending);
    settle(payload, pm::read_server_pair_init, pm::write_server_pair_init);
    settle(payload, pm::read_client_pair_confirm, pm::write_client_pair_confirm);
    settle(payload, pm::read_pair_abort, [](const pm::PairAbort& abort) {
        // Only a reason the reader knows can be written, and a client's names its attempt.
        if (!abort.reason) {
            return std::string{};
        }
        return abort.pairing_index ? pm::write_client_pair_abort(*abort.reason, *abort.pairing_index)
                                   : pm::write_server_pair_abort(*abort.reason);
    });
    return 0;
}
