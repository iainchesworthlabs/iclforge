#include "network_sinks.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <string_view>
#include <mutex>
#include <utility>

#include "iclforge/lyrics/lyrics.hpp"
#include "iclforge/sendspin/base64url.hpp"
#include "iclforge/sendspin/json.hpp"
#include "iclforge/sendspin/mdns.hpp"
#include "sink_form.hpp"
#include "web_player.hpp"

namespace iclforge::inline v1::hearth {

namespace ss = iclforge::sendspin;

namespace {

using namespace std::chrono_literals;

// The wait before each dial after a failure: the first comes quickly, since a
// sink that has just restarted is usually back within a second or two, and
// the rest back off to one dial every half minute for a sink that is off.
constexpr std::array<std::chrono::seconds, 6> kBackOff{1s, 2s, 4s, 8s, 15s, 30s};
// A connection that lasted this long clears the back-off when it ends; one
// that ended sooner counts as a failure, so a sink that accepts and then drops
// every connection is not dialled every second.
constexpr std::chrono::seconds kSettled{30};
// Dials in a row that fail while a pairing waits for one, before the page says
// the sink cannot be reached (pairing starts anyway once it can).
constexpr std::uint32_t kPairingDialsBeforeError = 3;

[[nodiscard]] std::chrono::seconds back_off(std::uint32_t failures) {
    const std::size_t index = std::min<std::size_t>(failures == 0 ? 0 : failures - 1, kBackOff.size() - 1);
    return kBackOff.at(index);
}

[[nodiscard]] std::string lower_ascii(std::string_view text) {
    std::string out{text};
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

[[nodiscard]] bool contains_ci(std::string_view haystack, std::string_view needle) {
    return lower_ascii(haystack).find(lower_ascii(needle)) != std::string::npos;
}

[[nodiscard]] bool paired(const std::optional<ss::ClientView>& view) {
    return view.has_value() && view->psk == ss::handshake::PskCategory::kLongTerm;
}

// Whether a sink that has said hello offers the one pairing method the page
// takes; one that has not said is given the benefit of the doubt.
[[nodiscard]] bool offers_code_pairing(const std::optional<ss::ClientView>& view) {
    if (!view.has_value() || !view->hello) {
        return true;
    }
    return std::find(view->pair_methods.begin(), view->pair_methods.end(), ss::messages::PairMethod::kDynamicCode) !=
           view->pair_methods.end();
}

// Text a device gave about itself, for the window to show. Qt's Text reads one with a tag in it as
// HTML, and fetches the images that HTML names; a device needs no pairing to be listed.
[[nodiscard]] std::string shown(std::string text) {
    for (std::size_t at = text.find('<'); at != std::string::npos; at = text.find('<', at)) {
        text.replace(at, 1, "\u2039");
    }
    return text;
}

}  // namespace

NetworkSinks::NetworkSinks(ss::noise::KeyPair identity, std::string name, PairingStore& store,
                           NetworkSinksOptions options)
    : store_(store), options_(std::move(options)) {
    ss::ServerHostOptions host_options{
        .identity = identity,
        .name = std::move(name),
        .languages = {"en"},
        .address = options_.listen_address,
        // Hearth finds players over mDNS and connects to them. It listens only
        // while let_browsers_play() is on, for a person who types its address
        // (no _sendspin-server._tcp advertisement).
        .port = std::nullopt,
        .advertise = false,
        // Discovery is this class's own (below): browsing here too would
        // dial everything twice, once under ServerHost's own timing and once
        // under this class's, and ServerHost's own redial would take back a
        // paired sink another server holds every ten seconds - exactly what
        // this class's own policy (network_sinks.hpp) does not do.
        .browse = false,
        .mdns_interfaces = {},
    };
    auto started = ss::ServerHost::start(std::move(host_options), store, *this);
    if (!started.has_value()) {
        return;
    }
    host_ = std::move(*started);
    look_for_players(options_.look_for_players);
}

void NetworkSinks::look_for_players(bool look) {
    if (!host_) {
        return;
    }
    if (!look) {
        // Not under mutex_, which its thread may be waiting for.
        browser_.reset();
    }
    std::vector<Dial> dials;
    std::vector<std::string> leaving;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        const bool changed = std::exchange(looking_, look) != look;
        if (look && !changed) {
            return;
        }
        for (auto it = sinks_.begin(); it != sinks_.end();) {
            const auto row = it++;
            Entry& entry = row->second;
            if (entry.dialled_in) {
                continue;
            }
            if (look) {
                // mDNS lists the ones that are there within a second or so. A row with a dial out
                // stays until that ends.
                if (std::exchange(entry.remembered, false) && entry.link != SinkLink::kConnecting) {
                    (void)forget_if_unlisted_locked(row);
                }
                continue;
            }
            entry.listed = false;
            // By the record, not by what the last hello said: a sink that has lost its pairing
            // stays, to be paired again.
            entry.remembered = entry.known.has_value() && store_.paired(entry.known->client_key);
            if (!entry.remembered && entry.client.has_value()) {
                leaving.push_back(entry.client_id);
            }
            if (entry.link != SinkLink::kConnecting) {
                (void)forget_if_unlisted_locked(row);
            }
        }
        if (!look) {
            remember_players_locked(dials);
        }
        publish_locked();
    }
    for (const std::string& client_id : leaving) {
        (void)host_->disconnect(client_id);
    }
    dial(dials);
    if (!look) {
        return;
    }
    // With browsing off there is no socket, and the only sinks are the ones
    // the owner hands on_found() itself. browser_ stays null, as it already
    // does when no interface's socket opens.
    if (options_.make_browser) {
        browser_ = options_.make_browser(*this);
    } else if (options_.browse) {
        browser_ = ss::discovery::mdns::browse(
            std::string(ss::discovery::kPlayerService), *this,
            {.request_firewall_exception = options_.request_firewall_exception});
    }
}

void NetworkSinks::remember_players_locked(std::vector<Dial>& dials) {
    for (const PairingRecordView& record : store_.records()) {
        const std::string client_id = ss::base64url::encode(record.client_key);
        if (!record.address || instance_by_client_id_.contains(client_id)) {
            continue;
        }
        const ss::discovery::Service service{
            .instance = record.address->instance,
            .host = record.address->address,
            .addresses = {record.address->address},
            .port = record.address->port,
            .txt = {{.key = "path", .value = record.address->path}}};
        const std::optional<std::string> url = service.url();
        if (!url || instance_by_url_.contains(*url)) {
            // Another row has the address: a second record of a sink that has a new identity.
            continue;
        }
        const std::string id = row_for_locked(service);
        Entry& entry = sinks_[id];
        entry.service = service;
        entry.listed = false;
        entry.remembered = true;
        entry.client_id = client_id;
        entry.opus_fallback = store_.opus(record.client_key);
        // What the record says of it, until it says hello.
        ss::ClientView known;
        known.client_key = record.client_key;
        known.client_id = client_id;
        known.name = record.name;
        known.psk = ss::handshake::PskCategory::kLongTerm;
        entry.known = std::move(known);
        instance_by_client_id_[client_id] = id;
        instance_by_url_[*url] = id;
        if (const std::optional<Dial> one = start_dial_locked(entry)) {
            dials.push_back(*one);
        }
    }
}

NetworkSinks::~NetworkSinks() {
    // browser_ and host_ each dispatch events (on_found()/on_lost()/
    // on_client()/...) back into this object from their own background
    // thread until their destructor actually stops that thread (Browser's
    // joins its mdns thread; ServerHost's joins its worker). A defaulted
    // destructor destroys members in reverse declaration order, which would
    // tear down sinks_/instance_by_url_/instance_by_client_id_ first, while
    // either thread can still be running - confirmed by a real crash: the
    // mdns browse thread received a genuine packet mid-teardown and faulted
    // inside sinks_'s std::map internals while the main thread was blocked
    // in browser_'s own destructor, joining that same thread. Stopping both
    // explicitly here, before any other member's destructor runs, closes
    // that window regardless of member declaration order.
    browser_.reset();
    // groups_ holds shared_ptr<Group>, whose destructor (~Group -> Group::State::leave()/stop())
    // calls back into host_'s ServerHost::State through Group::State::host, a non-owning pointer
    // - the same hazard this destructor already guards against for browser_/host_ themselves, just
    // in the opposite direction: groups_ must be torn down while host_ is still alive, not after.
    // Confirmed by a real hang otherwise: ~Group -> leave() -> host->find() -> State::all()
    // locking a mutex on a ServerHost::State host_.reset() below had already destroyed.
    groups_.clear();
    host_.reset();
}

std::optional<NetworkSinks::Dial> NetworkSinks::start_dial_locked(Entry& entry) {
    const std::optional<std::string> url = entry.service.url();
    if (!url) {
        entry.link = SinkLink::kIdle;
        return std::nullopt;
    }
    entry.link = SinkLink::kConnecting;
    return Dial{.url = *url, .to_pair = entry.pairing_requested};
}

void NetworkSinks::schedule_retry_locked(Entry& entry, Clock::time_point now) {
    if (entry.held_elsewhere || entry.dialled_in) {
        entry.link = SinkLink::kIdle;
        return;
    }
    ++entry.failed_dials;
    entry.link = SinkLink::kRetrying;
    entry.next_dial = now + back_off(entry.failed_dials);
}

bool NetworkSinks::forget_if_unlisted_locked(std::map<std::string, Entry>::iterator it) {
    const Entry& entry = it->second;
    if (entry.listed || entry.client.has_value() || entry.kept) {
        return false;
    }
    // The Settings page can have forgotten its record since.
    const bool remembered =
        entry.remembered && entry.known.has_value() && store_.paired(entry.known->client_key);
    if (remembered || (entry.dialled_in && paired(entry.known))) {
        return false;
    }
    if (const std::optional<std::string> url = entry.service.url()) {
        if (const auto mapped = instance_by_url_.find(*url);
            mapped != instance_by_url_.end() && mapped->second == it->first) {
            instance_by_url_.erase(mapped);
        }
    }
    if (!entry.client_id.empty()) {
        if (const auto mapped = instance_by_client_id_.find(entry.client_id);
            mapped != instance_by_client_id_.end() && mapped->second == it->first) {
            instance_by_client_id_.erase(mapped);
        }
    }
    std::erase_if(row_by_new_instance_, [&](const auto& renamed) { return renamed.second == it->first; });
    sinks_.erase(it);
    return true;
}

std::map<std::string, NetworkSinks::Entry>::iterator NetworkSinks::row_of_instance_locked(const std::string& instance) {
    const auto renamed = row_by_new_instance_.find(instance);
    const auto row = sinks_.find(renamed != row_by_new_instance_.end() ? renamed->second : instance);
    return row != sinks_.end() && row->second.service.instance == instance ? row : sinks_.end();
}

std::string NetworkSinks::row_for_locked(const ss::discovery::Service& service) {
    if (const auto row = row_of_instance_locked(service.instance); row != sinks_.end()) {
        return row->first;
    }
    // Two sinks cannot answer at one address, so while the connection to it lives this is the sink
    // that has that row, renamed.
    if (const std::optional<std::string> url = service.url()) {
        if (const auto mapped = instance_by_url_.find(*url); mapped != instance_by_url_.end()) {
            if (const auto row = sinks_.find(mapped->second); row != sinks_.end() && row->second.client.has_value()) {
                std::erase_if(row_by_new_instance_, [&](const auto& renamed) { return renamed.second == row->first; });
                if (row->first != service.instance) {
                    row_by_new_instance_[service.instance] = row->first;
                }
                return row->first;
            }
        }
    }
    // A name a renamed sink gave up is free for another, though its row still has it as an id.
    std::string id = service.instance;
    for (int next = 2; sinks_.contains(id); ++next) {
        id = fmt::format("{} ({})", service.instance, next);
    }
    if (id != service.instance) {
        row_by_new_instance_[service.instance] = id;
    }
    return id;
}

void NetworkSinks::dial(const std::vector<Dial>& dials) {
    if (!host_) {
        return;
    }
    for (const Dial& one : dials) {
        if (one.to_pair) {
            (void)host_->dial_to_pair(one.url, ss::messages::PairMethod::kDynamicCode, ss::messages::CodeFormat::kDigits);
        } else {
            host_->dial(one.url);
        }
    }
}

bool NetworkSinks::let_browsers_play(std::optional<std::uint16_t> port) {
    if (!host_) {
        return !port.has_value();
    }
    if (!port) {
        host_->stop_listening();
    }
    const bool done =
        !port || host_->port().has_value() || host_->listen(*port, web_player_pages());
    const std::optional<std::uint16_t> listening = host_->port();
    const std::lock_guard<std::mutex> lock(mutex_);
    browser_port_ = listening;
    publish_locked();
    return done;
}

void NetworkSinks::tick(Clock::time_point now) {
    std::vector<Dial> dials;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [instance, entry] : sinks_) {
            if (entry.link == SinkLink::kRetrying && entry.next_dial <= now) {
                if (const std::optional<Dial> one = start_dial_locked(entry)) {
                    dials.push_back(*one);
                }
            }
        }
        if (!dials.empty()) {
            publish_locked();
        }
    }
    dial(dials);
}

void NetworkSinks::rescan() {
    if (browser_) {
        browser_->refresh();
    }
    std::vector<Dial> dials;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [instance, entry] : sinks_) {
            if ((!entry.listed && !entry.remembered) || entry.link == SinkLink::kConnected ||
                entry.link == SinkLink::kConnecting) {
                continue;
            }
            // Dialling a paired sink takes it: that is connect_sink()'s to do,
            // on the person's word, not a side effect of looking again.
            if (entry.held_elsewhere && paired(entry.known)) {
                continue;
            }
            entry.failed_dials = 0;
            if (const std::optional<Dial> one = start_dial_locked(entry)) {
                dials.push_back(*one);
            }
        }
        if (!dials.empty()) {
            publish_locked();
        }
    }
    dial(dials);
}

void NetworkSinks::select_sink(const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    selected_id_ = id;
    selected_group_id_.clear();
    pairing_error_.clear();
    publish_locked();
}

void NetworkSinks::pair_sink(const std::string& id) {
    std::string pair_client_id;
    std::optional<std::string> url;
    std::vector<Dial> dials;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = sinks_.find(id);
        if (it == sinks_.end()) {
            return;
        }
        Entry& entry = it->second;
        if (id == selected_id_) {
            pairing_error_.clear();
        }
        if (!offers_code_pairing(entry.known)) {
            if (id == selected_id_) {
                pairing_error_ = "This sink does not offer pairing by a code, which is how Hearth pairs.";
            }
            publish_locked();
            return;
        }
        if (entry.client.has_value() && entry.client->pairing && entry.client->pairing_attempt) {
            // Already running: the code boxes are the next step.
            return;
        }
        if (entry.dialled_in && !entry.client.has_value()) {
            // Only the player can connect again.
            return;
        }
        entry.pairing_requested = true;
        // Asked for by the person: pairing takes the sink from another server
        // if it has to, which is the point.
        entry.held_elsewhere = false;
        url = entry.service.url();
        if (entry.client.has_value() && entry.client->hello) {
            pair_client_id = entry.client_id;
        } else if (const std::optional<Dial> one = start_dial_locked(entry)) {
            // No live connection, or one still dialling: ServerHost attaches
            // the request to a dial already out at this URL rather than
            // making a second one.
            dials.push_back(*one);
        }
        publish_locked();
    }
    if (!pair_client_id.empty() && host_) {
        if (!host_->pair(pair_client_id, ss::messages::PairMethod::kDynamicCode, ss::messages::CodeFormat::kDigits) &&
            url) {
            // The connection went between the lock and the call.
            dials.push_back(Dial{.url = *url, .to_pair = true});
        }
    }
    dial(dials);
}

void NetworkSinks::submit_pairing_code(const std::string& id, const std::string& code) {
    std::string client_id;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = sinks_.find(id);
        if (it == sinks_.end() || !it->second.client.has_value()) {
            return;
        }
        client_id = it->second.client_id;
        // Marked before the code goes, and with the request it answers: the
        // sink can refuse it and ask again before enter_code() returns, and
        // on_client() tells that request from this one by its count.
        it->second.code_entered = true;
        it->second.code_round = it->second.client->code_requests;
        if (id == selected_id_) {
            pairing_error_.clear();
        }
        publish_locked();
    }
    if (!host_ || !host_->enter_code(client_id, ss::pairing_flow::Code{code})) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = sinks_.find(id);
        if (it != sinks_.end()) {
            it->second.code_entered = false;
            publish_locked();
        }
    }
}

void NetworkSinks::cancel_pairing(const std::string& id) {
    std::string client_id;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = sinks_.find(id);
        if (it != sinks_.end()) {
            it->second.pairing_requested = false;
            if (it->second.client.has_value()) {
                client_id = it->second.client_id;
            }
            publish_locked();
        }
    }
    if (!client_id.empty() && host_) {
        host_->cancel_pairing(client_id);
    }
}

void NetworkSinks::forget_pairing(const std::string& id) {
    std::string client_id;
    std::optional<ss::crypto::Key32> client_key;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = sinks_.find(id);
        if (it == sinks_.end()) {
            return;
        }
        Entry& entry = it->second;
        if (entry.client.has_value()) {
            client_id = entry.client_id;
        } else if (entry.known.has_value()) {
            client_key = entry.known->client_key;
            // Nothing is connected to tell: what the row shows follows the
            // record, which goes below.
            entry.known->psk = ss::handshake::PskCategory::kSentinel;
        }
        entry.held_elsewhere = false;
        // The record goes, and the choice kept with it: a sink paired again starts from PCM.
        entry.opus_fallback = false;
        // A player that is remembered, or that dialled in and has gone, was kept for its pairing
        // alone.
        entry.remembered = false;
        if (entry.dialled_in && entry.known.has_value()) {
            entry.known->psk = ss::handshake::PskCategory::kSentinel;
        }
        (void)forget_if_unlisted_locked(it);
        publish_locked();
    }
    if (!client_id.empty() && host_) {
        host_->unpair(client_id);
    } else if (client_key) {
        store_.forget(*client_key);
    }
}

void NetworkSinks::connect_sink(const std::string& id) {
    std::vector<Dial> dials;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = sinks_.find(id);
        if (it == sinks_.end()) {
            return;
        }
        Entry& entry = it->second;
        entry.held_elsewhere = false;
        if (entry.link != SinkLink::kConnected && entry.link != SinkLink::kConnecting) {
            entry.failed_dials = 0;
            if (const std::optional<Dial> one = start_dial_locked(entry)) {
                dials.push_back(*one);
            }
        }
        publish_locked();
    }
    dial(dials);
}

void NetworkSinks::keep_sink(const std::string& id, bool keep) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = sinks_.find(id);
    if (it == sinks_.end() || it->second.kept == keep) {
        return;
    }
    it->second.kept = keep;
    if (!keep) {
        // Whatever mDNS and the connection let go of while it was kept.
        (void)forget_if_unlisted_locked(it);
    }
    publish_locked();
}

bool NetworkSinks::push_sink_settings(const std::string& id, ss::player::Settings settings) {
    std::string client_id;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = sinks_.find(id);
        if (it == sinks_.end() || !it->second.client.has_value() ||
            !it->second.client->iclforge_support.has_value()) {
            return false;
        }
        client_id = it->second.client_id;
        // Incremented here, under the lock, whether or not the send below
        // succeeds: a number spent on a failed attempt is harmless (the
        // wire has no monotonicity rule to violate), while two calls racing
        // to read the same number before either bumps it is not.
        settings.revision = it->second.next_settings_revision++;
    }
    if (client_id.empty() || !host_) {
        return false;
    }
    ss::player::CommandMessage message;
    message.command = ss::player::Command::kSettings;
    message.settings = settings;
    const bool sent = host_->iclforge_command(client_id, message);
    if (sent) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = sinks_.find(id);
        if (it != sinks_.end()) {
            it->second.intended_settings = settings;
            publish_locked();
        }
    }
    return sent;
}

bool NetworkSinks::set_sink_opus_fallback(const std::string& id, bool opus) {
    std::optional<ss::crypto::Key32> client_key;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = sinks_.find(id);
        if (it == sinks_.end()) {
            return false;
        }
        const std::optional<ss::ClientView>& view = it->second.known;
        const bool lists =
            view.has_value() && view->player_support.has_value() &&
            std::ranges::any_of(view->player_support->supported_formats,
                                [](const ss::messages::AudioFormat& format) {
                                    return format.codec == ss::messages::Codec::kOpus;
                                });
        if (opus && !lists) {
            return false;
        }
        if (it->second.opus_fallback != opus) {
            it->second.opus_fallback = opus;
            publish_locked();
        }
        if (view.has_value()) {
            client_key = view->client_key;
        }
    }
    // Outside the lock: the store writes its file. A sink that never said hello has no key to
    // keep a choice under, and only ever has PCM to leave.
    if (client_key.has_value()) {
        store_.set_opus(*client_key, opus);
    }
    return true;
}

bool NetworkSinks::rename_sink(const std::string& id, const std::string& name) {
    std::string client_id;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        const auto it = sinks_.find(id);
        if (it == sinks_.end() || !it->second.client.has_value() || !it->second.client->takes_name) {
            return false;
        }
        client_id = it->second.client_id;
    }
    return !name.empty() && host_ && host_->rename(client_id, name);
}

bool NetworkSinks::push_sink_identify(const std::string& id, std::optional<ss::player::Identify> identify) {
    std::string client_id;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = sinks_.find(id);
        if (it == sinks_.end() || !it->second.client.has_value() ||
            !it->second.client->iclforge_support.has_value()) {
            return false;
        }
        client_id = it->second.client_id;
    }
    if (client_id.empty() || !host_) {
        return false;
    }
    ss::player::CommandMessage message;
    message.command = ss::player::Command::kIdentify;
    message.identify = identify;
    const bool sent = host_->iclforge_command(client_id, message);
    if (sent) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = sinks_.find(id);
        if (it != sinks_.end()) {
            it->second.identify_slot = identify.has_value() ? std::optional<std::int32_t>(identify->output) : std::nullopt;
            publish_locked();
        }
    }
    return sent;
}

std::string NetworkSinks::create_group(const std::string& name) {
    if (!host_) {
        return {};
    }
    std::shared_ptr<ss::Group> group = host_->make_group(name);
    const std::string id = group->id();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        GroupEntry entry;
        entry.name = name;
        entry.group = std::move(group);
        groups_[id] = std::move(entry);
        selected_group_id_ = id;
        selected_id_.clear();
        publish_locked();
    }
    return id;
}

void NetworkSinks::rename_group(const std::string& group_id, const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = groups_.find(group_id);
    if (it != groups_.end()) {
        it->second.name = name;
        publish_locked();
    }
}

void NetworkSinks::delete_group(const std::string& group_id) {
    std::shared_ptr<ss::Group> group;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = groups_.find(group_id);
        if (it == groups_.end()) {
            return;
        }
        group = std::move(it->second.group);
        groups_.erase(it);
        if (selected_group_id_ == group_id) {
            selected_group_id_.clear();
        }
        publish_locked();
    }
    // group's own destructor (stop(), then every member leaves) runs here,
    // outside mutex_ - this class never holds its own lock across a call
    // into iclforge::sendspin, on either side of it.
}

void NetworkSinks::select_group(const std::string& group_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    selected_group_id_ = group_id;
    selected_id_.clear();
    publish_locked();
}

void NetworkSinks::add_group_member(const std::string& group_id, const std::string& sink_id) {
    std::shared_ptr<ss::Group> group;
    std::string client_id;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = groups_.find(group_id);
        if (it == groups_.end()) {
            return;
        }
        client_id = member_client_id_locked(sink_id);
        if (client_id.empty()) {
            return;
        }
        if (std::find(it->second.member_sink_ids.begin(), it->second.member_sink_ids.end(), sink_id) ==
            it->second.member_sink_ids.end()) {
            it->second.member_sink_ids.push_back(sink_id);
        }
        group = it->second.group;
        publish_locked();
    }
    group->add(client_id);
}

void NetworkSinks::remove_group_member(const std::string& group_id, const std::string& sink_id) {
    std::shared_ptr<ss::Group> group;
    std::string client_id;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = groups_.find(group_id);
        if (it == groups_.end()) {
            return;
        }
        std::erase(it->second.member_sink_ids, sink_id);
        it->second.planned.erase(sink_id);
        client_id = member_client_id_locked(sink_id);
        group = it->second.group;
        publish_locked();
    }
    if (!client_id.empty()) {
        group->remove(client_id);
    }
}

void NetworkSinks::set_group_volume(const std::string& group_id, std::int32_t volume) {
    std::shared_ptr<ss::Group> group;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = groups_.find(group_id);
        if (it != groups_.end()) {
            group = it->second.group;
        }
    }
    if (group) {
        group->set_group_volume(volume);
    }
}

void NetworkSinks::set_group_muted(const std::string& group_id, bool muted) {
    std::shared_ptr<ss::Group> group;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = groups_.find(group_id);
        if (it != groups_.end()) {
            group = it->second.group;
        }
    }
    if (group) {
        group->set_group_muted(muted);
    }
}

void NetworkSinks::set_member_volume(const std::string& group_id, const std::string& sink_id, std::int32_t volume) {
    std::shared_ptr<ss::Group> group;
    std::string client_id;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = groups_.find(group_id);
        if (it != groups_.end()) {
            group = it->second.group;
            client_id = member_client_id_locked(sink_id);
        }
    }
    if (group && !client_id.empty()) {
        group->set_member_volume(client_id, volume);
    }
}

void NetworkSinks::set_member_muted(const std::string& group_id, const std::string& sink_id, bool muted) {
    std::shared_ptr<ss::Group> group;
    std::string client_id;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = groups_.find(group_id);
        if (it != groups_.end()) {
            group = it->second.group;
            client_id = member_client_id_locked(sink_id);
        }
    }
    if (group && !client_id.empty()) {
        group->set_member_muted(client_id, muted);
    }
}

NetworkStatus NetworkSinks::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    NetworkStatus status;
    status.generation = generation_;
    status.browser_port = browser_port_;
    status.selected_id = selected_id_;
    status.pairing_error = pairing_error_;
    status.sinks.reserve(sinks_.size());
    for (const auto& [instance, entry] : sinks_) {
        status.sinks.push_back(facts_locked(instance, entry));
    }
    status.selected_group_id = selected_group_id_;
    status.groups.reserve(groups_.size());
    for (const auto& [id, entry] : groups_) {
        status.groups.push_back(group_facts_locked(id, entry));
    }
    return status;
}

std::shared_ptr<sendspin::Group> NetworkSinks::group(const std::string& group_id) const {
    const std::lock_guard<std::mutex> lock(mutex_);
    const auto found = groups_.find(group_id);
    return found != groups_.end() ? found->second.group : nullptr;
}

std::vector<std::string> NetworkSinks::take_log() {
    const std::lock_guard<std::mutex> lock(log_mutex_);
    return std::exchange(log_, {});
}

SinkFacts NetworkSinks::facts_locked(const std::string& instance, const Entry& entry) const {
    SinkFacts facts;
    facts.id = instance;
    facts.address = entry.service.addresses.empty() ? entry.service.host : entry.service.addresses.front();
    facts.port = entry.service.port;
    facts.dialled_in = entry.dialled_in;
    facts.path = entry.service.txt_value("path").value_or(std::string());
    // mDNS's own name until the sink says its own: the TXT record's `name`
    // (connection.md recommends one) where it has one, else the instance.
    facts.name = shown(entry.service.txt_value("name").value_or(entry.service.instance));

    facts.link = entry.link;
    facts.failed_dials = entry.failed_dials;
    facts.dial_failed = entry.dial_failed;
    facts.held_elsewhere = entry.held_elsewhere;
    facts.pairing_requested = entry.pairing_requested;
    facts.offers_code_pairing = offers_code_pairing(entry.known);

    // What the sink last said about itself: the live connection's view, or
    // the one kept from its last connection.
    if (entry.known.has_value()) {
        const ss::ClientView& client = *entry.known;
        if (!client.name.empty()) {
            facts.name = shown(client.name);
        }
        facts.pair_state =
            client.psk == ss::handshake::PskCategory::kLongTerm ? PairState::kPaired : PairState::kNotPaired;
        facts.lost_pairing = client.credential_mismatch;
        facts.roles = client.supported_roles;
        facts.hardware = shown(client.device_info.product_name);
        facts.firmware = shown(client.device_info.software_version);
        facts.iclforge_support = client.iclforge_support;

        if (client.iclforge_support.has_value()) {
            facts.kind = SinkKind::kHearthSink;
            for (const ss::player::DataType type : client.iclforge_support->data_types) {
                facts.data_types.emplace_back(ss::player::data_type_name(type));
            }
            facts.output_slots = static_cast<std::uint32_t>(client.iclforge_support->outputs.count);
            facts.output_bit_depth = static_cast<std::uint32_t>(client.iclforge_support->outputs.bit_depth);
        }
        if (client.player_support.has_value()) {
            if (facts.kind != SinkKind::kHearthSink) {
                facts.kind = SinkKind::kStandardPlayer;
            }
            for (const ss::messages::AudioFormat& format : client.player_support->supported_formats) {
                // Once each: a player lists a codec for every rate and depth it takes.
                if (const std::string codec{ss::messages::codec_name(format.codec)};
                    std::ranges::find(facts.codecs, codec) == facts.codecs.end()) {
                    facts.codecs.push_back(codec);
                }
                if (format.codec == ss::messages::Codec::kPcm && format.channels > 0 &&
                    format.sample_rate > 0 && format.bit_depth > 0) {
                    facts.pcm_formats.push_back(
                        {.channels = static_cast<std::uint16_t>(format.channels),
                         .sample_rate = static_cast<std::uint32_t>(format.sample_rate),
                         .bit_depth = static_cast<std::uint16_t>(format.bit_depth)});
                }
            }
        }
        // hearth-testsink names itself in DeviceInfo::product_name;
        // nothing else in client/hello says "this is a test double" more
        // directly than that, so this is a heuristic, not a protocol fact.
        if (contains_ci(client.name, "testsink")) {
            facts.kind = SinkKind::kTestSink;
        }
    }

    // What only a live connection can say: the sink's state now, and where
    // pairing on it stands.
    if (entry.client.has_value()) {
        const ss::ClientView& client = *entry.client;
        facts.iclforge_state = client.iclforge_state;
        facts.can_rename = client.takes_name;
        if (client.iclforge_state.has_value()) {
            facts.required_lead_time_ms = static_cast<std::uint32_t>(client.iclforge_state->required_lead_time_ms);
        } else if (client.player_state.has_value()) {
            facts.required_lead_time_ms = static_cast<std::uint32_t>(client.player_state->required_lead_time_ms);
        }
        // available (messaging.md, S6) is a player not reporting itself
        // ready until its time filter has converged - the nearest thing to
        // "the clock is synchronised" this app can read today.
        facts.clock_converged = client.available;
        facts.pairing_active = client.pairing && client.pairing_attempt;
        facts.wants_code = client.wants_code;
        facts.pairing_waits = client.pairing_held_back;
        facts.pairing_message = shown(client.pairing_message.value_or(std::string()));
    }

    if (entry.held_elsewhere) {
        facts.notice = "In use by another server.";
    } else if (facts.lost_pairing) {
        facts.notice = "This sink has lost its pairing with this computer. Pair it again.";
    }

    if (facts.pair_state == PairState::kPaired && entry.known.has_value()) {
        for (const PairingRecordView& record : store_.records()) {
            if (record.client_key == entry.known->client_key) {
                facts.paired_on = record.paired_on;
                break;
            }
        }
    }

    facts.intended_settings = entry.intended_settings;
    facts.identify_slot = entry.identify_slot;
    facts.opus_fallback = entry.opus_fallback;

    // The lyrics it reports, read against the document its group was last given for that item.
    if (facts.iclforge_state.has_value() && facts.iclforge_state->lyrics.has_value()) {
        const sendspin::player::LyricsReport& reported = *facts.iclforge_state->lyrics;
        for (const auto& named : groups_) {
            const GroupEntry& group = named.second;
            if (std::ranges::find(group.member_sink_ids, instance) == group.member_sink_ids.end() ||
                group.lyrics_item != reported.item) {
                continue;
            }
            facts.lyrics_lines = group.lyrics_line_texts.size();
            if (reported.line >= 0 && static_cast<std::size_t>(reported.line) < group.lyrics_line_texts.size()) {
                facts.lyrics_line_text = group.lyrics_line_texts[static_cast<std::size_t>(reported.line)];
            }
            break;
        }
    }

    return facts;
}

GroupPlan NetworkSinks::plan_group(const GroupPlanRequest& request) {
    if (host_ == nullptr) {
        return {};
    }
    struct Member {
        std::string sink_id;
        std::string client_id;
        SinkFacts facts;
    };
    std::vector<Member> members;
    std::shared_ptr<ss::Group> group;
    std::string group_name;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = groups_.find(request.group_name);
        if (found == groups_.end()) {
            return {};
        }
        group = found->second.group;
        group_name = found->second.name;
        for (const std::string& sink_id : found->second.member_sink_ids) {
            const auto sink = sinks_.find(sink_id);
            // A member that is not connected is nothing to decide about: it is sent the
            // programme when it comes back, by the plan of the next one.
            if (sink == sinks_.end() || !sink->second.client.has_value() ||
                sink->second.client_id.empty()) {
                continue;
            }
            members.push_back({.sink_id = sink_id,
                               .client_id = sink->second.client_id,
                               .facts = facts_locked(sink_id, sink->second)});
        }
    }
    if (members.empty() || !group) {
        return {};
    }

    std::vector<SinkFacts> facts;
    facts.reserve(members.size());
    for (const Member& member : members) {
        facts.push_back(member.facts);
    }
    const StreamNeeds needs{.stream = request.stream,
                            .sample_rate = request.sample_rate,
                            .coded_channels = request.coded_channels,
                            .objects = request.objects,
                            .objects_alone = request.objects_alone,
                            .frame_rate = request.frame_rate,
                            .peak_kbps = request.peak_kbps,
                            .presentations = request.presentations,
                            .karaoke = request.karaoke};
    const GroupFormPlan plan = plan_group_forms(needs, request.layout, facts);

    for (std::size_t index = 0; index < members.size(); ++index) {
        const std::string& client_id = members[index].client_id;
        const MemberForm& form = plan.members[index];
        switch (form.action) {
            case MemberAction::kCoded:
                (void)host_->use_pcm(client_id, false);
                group->hold(client_id, false);
                // A karaoke stream goes as it is only to a sink that is told how to reproduce
                // it, which it is before the stream starts: the command is ahead of the
                // stream's start on the same connection.
                if (request.karaoke) {
                    (void)tell_karaoke(members[index].sink_id, members[index].facts, *request.karaoke);
                }
                break;
            case MemberAction::kPcm:
                // The codec is asked for by name, so that a sink that lists Opus first is not
                // sent it when it was not chosen, nor one that lists PCM first when it was.
                (void)host_->use_pcm(client_id, true, 0, form.channels,
                                     form.codec == PcmCodec::kOpus ? ss::messages::Codec::kOpus
                                                                   : ss::messages::Codec::kPcm);
                group->hold(client_id, false);
                break;
            case MemberAction::kHold:
                (void)host_->use_pcm(client_id, false);
                group->hold(client_id, true);
                break;
        }
        on_log(fmt::format("group \"{}\": {}: {}", group_name, members[index].facts.name,
                           form.choice.reason));
    }
    {
        // What the Network page shows beside each member until the next programme opens.
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = groups_.find(request.group_name);
        if (found != groups_.end()) {
            for (std::size_t index = 0; index < members.size(); ++index) {
                const MemberForm& form = plan.members[index];
                found->second.planned[members[index].sink_id] = {
                    .form = form.action == MemberAction::kCoded ? "coded"
                            : form.action == MemberAction::kPcm ? "pcm"
                                                                : "held",
                    .label = form.label,
                    .reason = form.choice.reason};
            }
            publish_locked();
        }
    }
    GroupPlan answer{plan.variants, plan.pcm_rate};
    answer.coded_substreams = plan.coded_substreams;
    answer.sends_coded = std::ranges::any_of(
        plan.members, [](const MemberForm& form) { return form.action == MemberAction::kCoded; });
    return answer;
}

bool NetworkSinks::tell_karaoke(const std::string& sink_id, const SinkFacts& facts,
                                const KaraokeChoice& choice) {
    if (!facts.iclforge_support) {
        return false;
    }
    const std::vector<std::string>& takes = facts.iclforge_support->decoder_settings;
    const auto lists = [&](std::string_view key) {
        return std::ranges::find(takes, key) != takes.end();
    };
    if (!lists("karaoke")) {
        return false;
    }
    ss::player::Settings settings;
    if (facts.intended_settings) {
        settings = *facts.intended_settings;
    } else if (facts.iclforge_state && facts.iclforge_state->layout) {
        // Settings replace the sink's whole, so the layout it is running stays what it is.
        settings.layout = facts.iclforge_state->layout;
    }
    settings.decoder.karaoke = choice.reproduction;
    if (lists("karaoke_vocals")) {
        settings.decoder.karaoke_vocals = choice.vocals;
    }
    // The levels, where they are not the table's and the sink takes the key. The copy above may
    // hold the last ones sent and a settings command replaces the sink's whole, so each is set
    // or cleared here and never left as it was.
    const std::array<double, 3> levels = choice.heard_levels_db();
    const auto level = [&](std::size_t part, std::string_view key) {
        return levels[part] != 0.0 && lists(key) ? std::optional<double>{levels[part]}
                                                  : std::nullopt;
    };
    settings.decoder.karaoke_melody_db = level(0, "karaoke_melody_db");
    settings.decoder.karaoke_vocal1_db = level(1, "karaoke_vocal1_db");
    settings.decoder.karaoke_vocal2_db = level(2, "karaoke_vocal2_db");
    if (facts.intended_settings && facts.iclforge_state &&
        facts.iclforge_state->settings_revision == facts.intended_settings->revision &&
        facts.intended_settings->decoder.karaoke == settings.decoder.karaoke &&
        facts.intended_settings->decoder.karaoke_vocals == settings.decoder.karaoke_vocals &&
        facts.intended_settings->decoder.karaoke_melody_db == settings.decoder.karaoke_melody_db &&
        facts.intended_settings->decoder.karaoke_vocal1_db == settings.decoder.karaoke_vocal1_db &&
        facts.intended_settings->decoder.karaoke_vocal2_db == settings.decoder.karaoke_vocal2_db) {
        return true;
    }
    return push_sink_settings(sink_id, std::move(settings));
}

void NetworkSinks::apply_karaoke(const std::string& group_id, const KaraokeChoice& choice) {
    struct Member {
        std::string sink_id;
        SinkFacts facts;
        bool coded = false;
    };
    std::vector<Member> members;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = groups_.find(group_id);
        if (found == groups_.end()) {
            return;
        }
        for (const std::string& sink_id : found->second.member_sink_ids) {
            const auto sink = sinks_.find(sink_id);
            if (sink == sinks_.end() || !sink->second.client.has_value() ||
                sink->second.client_id.empty()) {
                continue;
            }
            // What the plan of the programme that is playing decided: only a member sent the
            // stream as it is decodes it for itself.
            const auto planned = found->second.planned.find(sink_id);
            members.push_back({.sink_id = sink_id,
                               .facts = facts_locked(sink_id, sink->second),
                               .coded = planned != found->second.planned.end() &&
                                        planned->second.form == "coded"});
        }
    }
    for (const Member& member : members) {
        if (member.coded) {
            (void)tell_karaoke(member.sink_id, member.facts, choice);
        }
    }
}

namespace {

// Whether a sink holds lyrics: the support object states a size, and the state lists both commands.
[[nodiscard]] bool holds_lyrics(const SinkFacts& facts) {
    namespace sp = sendspin::player;
    if (!facts.iclforge_support || facts.iclforge_support->lyrics_max_bytes == 0 || !facts.iclforge_state) {
        return false;
    }
    const std::vector<sp::Command>& commands = facts.iclforge_state->supported_commands;
    return std::ranges::find(commands, sp::Command::kLyrics) != commands.end() &&
           std::ranges::find(commands, sp::Command::kLyricsPosition) != commands.end();
}

// Whether a document goes to a sink as one message: within the size it states, and the message
// within the chunk size it states (65,000 where it states none: a Noise message holds 65,518).
[[nodiscard]] bool document_fits(const sendspin::player::Support& support,
                                 const sendspin::player::CommandMessage& message) {
    if (message.lyrics.text.size() > support.lyrics_max_bytes) {
        return false;
    }
    std::string json;
    sendspin::json::Writer writer(json);
    sendspin::player::write_command(writer, message);
    const std::size_t limit = support.max_chunk_bytes != 0 ? support.max_chunk_bytes : 65'000;
    // The message's envelope (its type and the role's key) is about sixty bytes.
    return json.size() + 64 <= limit;
}

// How long a document just sent is given to be reported before a sink that does not report it is
// sent it again (apply_lyrics()): a round trip and the sink's own polling are well inside it.
constexpr std::chrono::seconds kLyricsResendAfter{2};

}  // namespace

void NetworkSinks::apply_lyrics(const std::string& group_id, const LyricsUpdate& update) {
    namespace sp = sendspin::player;
    struct Member {
        std::string sink_id;
        std::string client_id;
        SinkFacts facts;
    };
    std::vector<Member> members;
    std::string text;
    // The document's lines as a sink counts them (its reader is this one), read before the lock is
    // taken: what the Network page says a sink's reported line is.
    std::vector<std::string> line_texts;
    if (update.document && !update.document->empty()) {
        if (const auto parsed = lyrics::parse_lyrics(*update.document)) {
            line_texts.reserve(parsed->lines.size());
            for (const lyrics::LyricLine& line : parsed->lines) {
                line_texts.push_back(line.text);
            }
        }
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = groups_.find(group_id);
        if (found == groups_.end()) {
            return;
        }
        GroupEntry& entry = found->second;
        if (update.document) {
            entry.lyrics_item = update.item;
            entry.lyrics_text = *update.document;
            entry.lyrics_line_texts = std::move(line_texts);
        } else if (update.item != entry.lyrics_item) {
            // An anchor of an item the group was given no document for: nothing to hold it by.
            return;
        }
        text = entry.lyrics_text;
        for (const std::string& sink_id : entry.member_sink_ids) {
            const auto sink = sinks_.find(sink_id);
            if (sink == sinks_.end() || !sink->second.client.has_value() || sink->second.client_id.empty()) {
                continue;
            }
            // A member the programme's plan sends PCM is on player@v1, which has no lyric commands.
            // plan_group() only asks the host to
            // move it there (use_pcm()), and the host's thread does that a moment later: until
            // then the member is still on the extension role, which would take them, so the role it
            // is on is not what says it is not sent any.
            if (const auto planned = entry.planned.find(sink_id);
                planned != entry.planned.end() && planned->second.form == "pcm") {
                continue;
            }
            members.push_back({.sink_id = sink_id,
                               .client_id = sink->second.client_id,
                               .facts = facts_locked(sink_id, sink->second)});
        }
    }
    if (!host_) {
        return;
    }
    const Clock::time_point now = Clock::now();
    for (const Member& member : members) {
        const SinkFacts& facts = member.facts;
        if (!holds_lyrics(facts)) {
            continue;
        }
        const bool holds_item = facts.iclforge_state->lyrics.has_value() && facts.iclforge_state->lyrics->item == update.item;
        bool send_document = update.document.has_value();
        if (!send_document && !holds_item && !text.empty()) {
            // The sink does not say it holds the item: one that joined, reconnected or restarted
            // while it played. Not while the document sent a moment ago is still on its way to being
            // reported (an anchor follows the document at once, and the sink's report takes a round
            // trip: that sent it three times), and not an item the sink was told has none.
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto sink = sinks_.find(member.sink_id);
            send_document = sink != sinks_.end() &&
                            !(sink->second.lyrics_sent_item == update.item &&
                              (sink->second.lyrics_sent_none || now - sink->second.lyrics_sent_at < kLyricsResendAfter));
        }
        if (send_document) {
            sp::CommandMessage message;
            message.command = sp::Command::kLyrics;
            message.lyrics = sp::LyricsDocument{.item = update.item, .text = text};
            if (!document_fits(*facts.iclforge_support, message)) {
                // Too much for this sink: it is told the item has none, so that it drops the last.
                message.lyrics.text.clear();
            }
            const bool none = message.lyrics.text.empty();
            if (host_->iclforge_command(member.client_id, message)) {
                const std::lock_guard<std::mutex> lock(mutex_);
                if (const auto sink = sinks_.find(member.sink_id); sink != sinks_.end()) {
                    sink->second.lyrics_sent_item = update.item;
                    sink->second.lyrics_sent_at = now;
                    sink->second.lyrics_sent_none = none;
                }
            }
        }
        if (update.anchor) {
            sp::CommandMessage message;
            message.command = sp::Command::kLyricsPosition;
            message.lyrics_position = sp::LyricsAnchor{.item = update.item,
                                                       .position_ms = update.anchor->position_ms,
                                                       .at_us = update.anchor->at_us,
                                                       .speed = update.anchor->speed};
            (void)host_->iclforge_command(member.client_id, message);
        }
    }
}

std::string NetworkSinks::member_client_id_locked(const std::string& sink_id) const {
    auto it = sinks_.find(sink_id);
    if (it == sinks_.end()) {
        return {};
    }
    return it->second.client_id;
}

GroupFacts NetworkSinks::group_facts_locked(const std::string& group_id, const GroupEntry& entry) const {
    GroupFacts facts;
    facts.id = group_id;
    facts.name = entry.name;
    facts.members.reserve(entry.member_sink_ids.size());
    for (const std::string& sink_id : entry.member_sink_ids) {
        GroupMemberFacts member;
        member.sink_id = sink_id;
        auto sink_it = sinks_.find(sink_id);
        if (sink_it == sinks_.end()) {
            // mDNS let the sink go and nothing is connected to it - still a
            // member, shown by its bare id.
            member.name = sink_id;
            facts.members.push_back(std::move(member));
            continue;
        }
        const SinkFacts sink_facts = facts_locked(sink_id, sink_it->second);
        member.name = sink_facts.name;
        member.kind = sink_facts.kind;
        member.required_lead_time_ms = sink_facts.required_lead_time_ms;
        if (const auto planned = entry.planned.find(sink_id); planned != entry.planned.end()) {
            member.form = planned->second.form;
            member.form_label = planned->second.label;
            member.form_reason = planned->second.reason;
        }
        member.connected = sink_it->second.client.has_value();
        if (member.connected && !sink_it->second.client_id.empty()) {
            if (const std::optional<ss::controller::Player> player =
                    entry.group->member_player(sink_it->second.client_id)) {
                member.volume = player->volume;
                member.muted = player->muted;
                member.volume_supported = player->volume_supported;
                member.mute_supported = player->mute_supported;
            }
        }
        facts.members.push_back(std::move(member));
    }
    return facts;
}

void NetworkSinks::publish_locked() {
    ++generation_;
}

void NetworkSinks::on_found(const ss::discovery::Service& service) {
    std::vector<Dial> dials;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const std::string id = row_for_locked(service);
        Entry& entry = sinks_[id];
        const std::optional<std::string> old_url = entry.service.url();
        entry.service = service;
        entry.listed = true;
        const std::optional<std::string> url = service.url();
        if (old_url && old_url != url) {
            if (const auto mapped = instance_by_url_.find(*old_url);
                mapped != instance_by_url_.end() && mapped->second == id) {
                instance_by_url_.erase(mapped);
            }
        }
        if (url) {
            instance_by_url_[*url] = id;
        }
        // Every sink found is dialled (this file's header comment says what it
        // then gets), bar one another server holds; a sink waiting out its
        // back-off is dialled at once, since mDNS hearing from it again is the
        // best sign yet that it is back.
        if (!entry.held_elsewhere && (entry.link == SinkLink::kIdle || entry.link == SinkLink::kRetrying)) {
            if (const std::optional<Dial> one = start_dial_locked(entry)) {
                dials.push_back(*one);
            }
        }
        publish_locked();
    }
    dial(dials);
}

void NetworkSinks::on_lost(const std::string& instance) {
    std::lock_guard<std::mutex> lock(mutex_);
    // An mDNS record expiring a few seconds late is common, so a row whose
    // connection is still live stays until that ends too.
    auto it = row_of_instance_locked(instance);
    if (it == sinks_.end()) {
        return;
    }
    it->second.listed = false;
    (void)forget_if_unlisted_locked(it);
    publish_locked();
}

std::map<std::string, NetworkSinks::Entry>::iterator NetworkSinks::row_for_dialled_in_locked(
    const ss::ClientView& client) {
    if (const auto known = instance_by_client_id_.find(client.client_id);
        known != instance_by_client_id_.end()) {
        if (const auto row = sinks_.find(known->second); row != sinks_.end()) {
            return row;
        }
    }
    const auto row = sinks_.try_emplace(client.client_id).first;
    Entry& entry = row->second;
    entry.listed = false;
    entry.dialled_in = true;
    entry.service.instance = client.name;
    // The address it connected from, without the port that connection had.
    entry.service.host = client.peer.substr(0, client.peer.rfind(':'));
    return row;
}

void NetworkSinks::on_client(const ss::ClientView& client) {
    if (!client.hello) {
        // Not yet a client this page can say anything about.
        return;
    }
    std::unique_lock<std::mutex> lock(mutex_);
    auto sink_it = sinks_.end();
    if (client.url.empty()) {
        sink_it = row_for_dialled_in_locked(client);
    } else if (const auto url_it = instance_by_url_.find(client.url);
               url_it != instance_by_url_.end()) {
        sink_it = sinks_.find(url_it->second);
    }
    if (sink_it == sinks_.end()) {
        return;
    }
    const std::string instance = sink_it->first;
    Entry& entry = sink_it->second;
    if (!entry.known.has_value()) {
        // The first time this run the sink says who it is: what the person chose for it before is
        // read back from the record its key names.
        entry.opus_fallback = store_.opus(client.client_key);
    }
    if (!entry.client.has_value()) {
        entry.connected_at = Clock::now();
    }
    instance_by_client_id_[client.client_id] = instance;
    entry.client = client;
    entry.known = client;
    entry.client_id = client.client_id;
    entry.link = SinkLink::kConnected;
    entry.dial_failed = false;
    // A connection that says hello supersedes whatever ended the last one.
    entry.held_elsewhere = false;
    if (client.pairing_attempt) {
        // The attempt runs: what is left is the person's code.
        entry.pairing_requested = false;
    }
    if (entry.code_entered && client.wants_code && client.code_requests > entry.code_round) {
        // Asked for the code again after one was entered: it did not match, and the attempt goes
        // on to another round under the same code (pairing.md, rounds). A view that still wants
        // the code this one answered is only older than the answer.
        entry.code_entered = false;
        if (instance == selected_id_) {
            pairing_error_ = "That code was not right. Type the code the sink shows.";
        }
    } else if (!client.pairing_attempt) {
        entry.code_entered = false;
    }
    if (!client.url.empty() && paired(entry.known) && !entry.service.addresses.empty()) {
        store_.set_address(client.client_key,
                           {.instance = entry.service.instance,
                            .address = entry.service.addresses.front(),
                            .port = entry.service.port,
                            .path = entry.service.txt_value("path").value_or(std::string())});
    }
    // Answered a dial that was out when the person turned the search off.
    const bool unwanted = !looking_ && !client.url.empty() && !entry.listed && !entry.kept &&
                          !entry.remembered && !paired(entry.known);
    publish_locked();
    lock.unlock();
    if (unwanted && host_) {
        (void)host_->disconnect(client.client_id);
    }
}

void NetworkSinks::on_client_gone(const std::string& client_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto id_it = instance_by_client_id_.find(client_id);
    if (id_it == instance_by_client_id_.end()) {
        return;
    }
    auto sink_it = sinks_.find(id_it->second);
    if (sink_it == sinks_.end()) {
        return;
    }
    Entry& entry = sink_it->second;
    entry.client.reset();
    entry.dial_failed = false;
    const Clock::time_point now = Clock::now();
    if (now - entry.connected_at >= kSettled) {
        entry.failed_dials = 0;
    }
    if (!forget_if_unlisted_locked(sink_it)) {
        schedule_retry_locked(entry, now);
    }
    publish_locked();
}

void NetworkSinks::on_dial_failed(const std::string& url, bool answered) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto url_it = instance_by_url_.find(url);
    if (url_it == instance_by_url_.end()) {
        return;
    }
    auto sink_it = sinks_.find(url_it->second);
    if (sink_it == sinks_.end()) {
        return;
    }
    Entry& entry = sink_it->second;
    if (entry.client.has_value()) {
        // A second connection failing beside a live first one changes nothing.
        return;
    }
    if (forget_if_unlisted_locked(sink_it)) {
        publish_locked();
        return;
    }
    entry.dial_failed = true;
    schedule_retry_locked(entry, Clock::now());
    if (entry.pairing_requested && entry.failed_dials >= kPairingDialsBeforeError && sink_it->first == selected_id_) {
        pairing_error_ = answered ? "The sink answers, but the connection to it fails. Pairing starts once it succeeds."
                                  : "The sink is not answering. Pairing starts once it does.";
    }
    publish_locked();
}

void NetworkSinks::on_client_goodbye(const std::string& client_id, ss::messages::GoodbyeReason reason) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto id_it = instance_by_client_id_.find(client_id);
    if (id_it == instance_by_client_id_.end()) {
        return;
    }
    auto sink_it = sinks_.find(id_it->second);
    if (sink_it == sinks_.end()) {
        return;
    }
    using ss::messages::GoodbyeReason;
    switch (reason) {
        case GoodbyeReason::kAnotherServer:
        case GoodbyeReason::kConcurrentAttempt:
            // A pairing asked for since is dialled regardless: this is the
            // sink refusing the connection that was waiting, not the pairing.
            if (!sink_it->second.pairing_requested) {
                sink_it->second.held_elsewhere = true;
            }
            break;
        case GoodbyeReason::kShutdown:
        case GoodbyeReason::kRestart:
        case GoodbyeReason::kUserRequest:
        case GoodbyeReason::kUnauthorized:
        case GoodbyeReason::kPairingRequired:
        case GoodbyeReason::kUnpaired:
        case GoodbyeReason::kUnrecognized:
        default:
            // Not "someone else is using this sink" - on_client() and
            // on_client_gone() already cover what the row shows for these.
            return;
    }
    publish_locked();
}

void NetworkSinks::on_pairing_code_wanted(const std::string& /*client_id*/) {
    // Nothing to do: enter_code() is called from submit_pairing_code() once
    // the person has filled in every digit box, not from here.
}

void NetworkSinks::on_paired(const std::string& /*client_id*/) {
    std::lock_guard<std::mutex> lock(mutex_);
    pairing_error_.clear();
    publish_locked();
}

void NetworkSinks::on_pairing_ended(const std::string& client_id,
                                    std::optional<ss::pairing_messages::AbortReason> reason) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto id_it = instance_by_client_id_.find(client_id);
    if (id_it == instance_by_client_id_.end()) {
        return;
    }
    if (auto sink_it = sinks_.find(id_it->second); sink_it != sinks_.end()) {
        sink_it->second.pairing_requested = false;
    }
    if (!reason.has_value() || id_it->second != selected_id_) {
        publish_locked();
        return;
    }
    using ss::pairing_messages::AbortReason;
    switch (*reason) {
        case AbortReason::kCodeMismatch:
            pairing_error_ = "That code was not right. Pair again for a new one.";
            break;
        case AbortReason::kAttemptTimeout:
            pairing_error_ = "Took too long. Pair again for a new code.";
            break;
        case AbortReason::kUserCancelled:
            pairing_error_.clear();
            break;
        case AbortReason::kConcurrentAttempt:
            pairing_error_ = "Another pairing attempt is already in progress.";
            break;
        case AbortReason::kMethodNotSupported:
        default:
            pairing_error_ = "The sink could not complete pairing.";
            break;
    }
    publish_locked();
}

void NetworkSinks::set_request_handler(SinkRequestHandler handler) {
    std::lock_guard<std::mutex> lock(request_mutex_);
    request_handler_ = std::move(handler);
}

void NetworkSinks::on_sink_request(const std::string& group_id, const std::string& client_id,
                                   const ss::player::Request& request) {
    SinkRequest heard{.group_id = group_id, .sink_id = {}, .sink_name = {}, .request = request};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto by_client = instance_by_client_id_.find(client_id);
        if (by_client != instance_by_client_id_.end()) {
            heard.sink_id = by_client->second;
            const auto sink = sinks_.find(by_client->second);
            if (sink != sinks_.end()) {
                heard.sink_name = facts_locked(heard.sink_id, sink->second).name;
            }
        }
    }
    on_log("sink " + (heard.sink_name.empty() ? client_id : heard.sink_name) + " asked for the karaoke choice");
    SinkRequestHandler handler;
    {
        std::lock_guard<std::mutex> lock(request_mutex_);
        handler = request_handler_;
    }
    if (handler) {
        handler(heard);
    }
}

void NetworkSinks::on_log(std::string_view line) {
    // Called from inside the group's lock as well as from the host's thread: only the trail's own
    // mutex is taken here (see log_mutex_).
    std::lock_guard<std::mutex> lock(log_mutex_);
    if (log_.size() == kLogLines) {
        log_.erase(log_.begin());
    }
    log_.emplace_back(line);
}

}  // namespace iclforge::hearth
