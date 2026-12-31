#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "iclforge/sendspin/discovery.hpp"
#include "iclforge/sendspin/messages.hpp"
#include "iclforge/sendspin/noise.hpp"
#include "iclforge/sendspin/pairing_messages.hpp"
#include "iclforge/sendspin/server_host.hpp"
#include "network_group_sink.hpp"
#include "network_view.hpp"
#include "pairing_store.hpp"

// Discovery, connection, pairing and groups. Owns this computer's Sendspin server identity,
// browses `_sendspin._tcp`,
// keeps a connection to each sink it can, pairs on request, and makes the
// groups a person builds on the Network page; the window polls status() and
// calls tick() the way HearthController polls Engine::status() (A5's own
// reason: no on_change() callback, so nothing here has to cross onto the Qt
// thread by itself).
//
// A row is a sink mDNS lists, keyed by its instance name, and it stays while
// mDNS lists it, a connection to it is live, or the owner keeps it through a
// firmware update (keep_sink()) - not only while this computer happens to be
// connected. What a sink last said about itself (its hello and support
// objects) is kept with the row, so a sink whose connection ended still reads
// as what it is.
//
// Connections. Every sink found is dialled. What it gets once it says hello is
// ServerHost's decision: a paired sink gets playback (so reconnecting to a
// sink this computer has paired with is meant to hold it - "this is now one of
// Hearth's own sinks"); any other waits with no activities. A sink another
// server holds refuses that wait (connection.md, Multiple servers: an
// activation with nothing declared ranks below any holder, bar the
// last-playback exception) with client/goodbye concurrent_attempt, and a
// connection displaced by another server's later activation ends with
// another_server: either way the row is marked held elsewhere and is NOT
// dialled again by itself - dialling a paired sink would take it back, and an
// unpaired one would only be refused again - until the person asks: pair it,
// take it back (connect_sink()), or look again (rescan()). Any other failure -
// the dial, the handshake, a connection that drops - is dialled again after a
// back-off (1, 2, 4, 8, 15, then every 30 seconds), driven by tick().
//
// Players that connect here. A web page cannot listen or advertise itself, so
// while let_browsers_play() is on, Hearth serves the player page
// (apps/hearth/web) and listens for the pages that dial back. A player that
// dialled has a row too, keyed by its client_id. There is no address to dial,
// so nothing here connects to it: its row goes with its connection, or, once
// it is paired, waits for the player to come back.
//
// Pairing is asked for explicitly (pair_sink()), never by selecting a row. On a
// connection that is waiting it starts at once (ServerHost::pair()); without one
// - the usual case for a sink another server holds - it dials to pair
// (ServerHost::dial_to_pair()), so the connection's first activation is the
// pairing, which the sink admits beside or over the other server rather than
// refusing. Only the dynamic six-digit code is offered: it is what the page
// takes, and what a Hearth sink shows on its own page and console.
//
// A group is membership and volume/mute only here - streaming a programme to
// one is Player's job (network_group_sink.hpp): this class only ever calls
// iclforge::sendspin::Group::add()/remove()/set_group_volume()/set_member_volume()
// and the like, never start()/push()/push_burst(). iclforge::sendspin::Group keeps
// no member list of its own to read back, so groups_ (below) is this class's
// own record of which of ITS sinks belong to which group, in sink-id terms
// (this class's mDNS-instance ids). A member only needs this computer to have
// heard its client_id once - a sink that has said hello, now or earlier in this
// run: Group::add() takes a client that is not connected, and starts it at the
// next audio pushed once it is (server_host.cpp's try_start()), so a sink that
// drops off Wi-Fi for a few seconds stays in every group it was in.
//
// A sink's own settings pages (issue #875, push_sink_settings()/
// push_sink_identify() below) need a live connection offering
// _iclforge_player@v1: ServerHost::iclforge_command() resolves by client_id
// alone (server_host.cpp), and ClientView carries iclforge_support/
// iclforge_state as soon as such a client connects, neither Group-gated.
//
// What A6 still does not have: a warning BEFORE this computer takes a paired
// sink that another server is playing to (network-in-use.png). The wire has no
// way to ask "is someone else using this" without claiming it (issue #876):
// only the displaced side hears of a displacement. What IS here is the after-
// the-fact half - held_elsewhere, from the goodbye reasons ServerHost passes on
// (ServerHostEvents::on_client_goodbye()).

namespace iclforge::inline v1::hearth {

struct NetworkStatus {
    std::uint64_t generation = 0;
    std::vector<SinkFacts> sinks{};
    std::string selected_id{};
    // Set when the selected sink's pairing attempt just ended without
    // pairing (pairing_messages::AbortReason, in words), or could not start;
    // cleared by the next select_sink() or a fresh attempt.
    std::string pairing_error{};
    std::vector<GroupFacts> groups{};
    // The port the player page is served on; nothing while browsers may not play.
    std::optional<std::uint16_t> browser_port{};
    // Mutually exclusive with selected_id: selecting a sink clears this, and
    // selecting a group clears selected_id.
    std::string selected_group_id{};
};

// How NetworkSinks finds sinks. Every member has a default, so a designated
// initializer names only what it changes.
struct NetworkSinksOptions {
    // Whether to browse `_sendspin._tcp` over mDNS at all: true for the
    // window. False for a test process, whose rows come only from the
    // on_found() calls it makes itself: browsing, it would list - and so dial
    // (this file's own header comment) - every real sink on whatever network
    // it runs on, which for CI's self-hosted runners is someone's home
    // network.
    bool browse = true;
    // Reaches the mDNS browser this starts
    // (sendspin::discovery::mdns::Options::request_firewall_exception, whose
    // own comment says why) - true for a real window that needs other
    // machines' replies to actually arrive; false for a binary with no main()
    // of its own to finish the elevated relaunch the request makes, such as
    // iclforge-tests' live test. With browse off there is no socket to ask for.
    bool request_firewall_exception = true;
    // The person's setting to start with: look_for_players().
    bool look_for_players = true;
    // Makes the browser in place of mDNS, whatever `browse` says: for a test.
    std::function<std::unique_ptr<sendspin::discovery::Browser>(
        sendspin::discovery::BrowseListener&)>
        make_browser{};
    // The interface let_browsers_play() listens on: every one for the window,
    // loopback for a test.
    std::string listen_address = "0.0.0.0";
};

class NetworkSinks final : private sendspin::discovery::BrowseListener, private sendspin::ServerHostEvents {
   public:
    using Clock = std::chrono::steady_clock;

    // `store` outlives this: it is both the key ring ServerHost pairs
    // through and, via PairingRecordView::paired_on, where a paired sink's
    // own "Paired on" text comes from. `identity` is this computer's server
    // identity, which has to be the same on every start for a pairing to
    // outlive the process (server_identity.hpp says why). `options` says
    // whether mDNS is browsed at all (NetworkSinksOptions' own comments).
    NetworkSinks(sendspin::noise::KeyPair identity, std::string name, PairingStore& store,
                 NetworkSinksOptions options = {});
    // Explicit, not defaulted: stops host_/browser_'s own background
    // threads before any other member they call back into (sinks_ and the
    // rest) is torn down - see the .cpp for why that order matters.
    ~NetworkSinks() override;
    NetworkSinks(const NetworkSinks&) = delete;
    NetworkSinks& operator=(const NetworkSinks&) = delete;
    NetworkSinks(NetworkSinks&&) = delete;
    NetworkSinks& operator=(NetworkSinks&&) = delete;

    // True when the host started (mDNS and the listening socket are both
    // platform calls that can fail - a machine with no usable interface, or
    // the port already taken). False leaves every other method a no-op and
    // status() an empty list.
    [[nodiscard]] bool started() const { return host_ != nullptr; }

    // Serves the player page on `port` (0 for any free one) and takes the
    // players that connect there, or stops both, which ends the connections of
    // those players. False when the port cannot be had: another program has it.
    bool let_browsers_play(std::optional<std::uint16_t> port);

    // Whether to look for players over mDNS: the Settings page's switch. Off, there is no mDNS
    // socket, the rows are the paired players alone, each at the address it last had, and the
    // connections to the others end. A paired player that has moved to another address since is not
    // found again until this is on.
    void look_for_players(bool look);

    // Dials what is due: the sinks whose back-off has run out. The owner calls
    // it often - the window on its status poll - since nothing else here has
    // a clock of its own to wake up on.
    void tick(Clock::time_point now = Clock::now());

    // NetworkSinkList.qml's "Look again": asks mDNS again now rather than at
    // its next scheduled query (discovery::Browser::refresh()), and dials at
    // once every sink that is not connected - bar a paired sink another
    // server holds, which only connect_sink() takes back.
    void rescan();

    // The Network page's own selection. Nothing else: pairing is pair_sink().
    void select_sink(const std::string& id);
    // Pairs sink `id` by a dynamic code: at once on a connection that is
    // waiting, else by dialling to pair (this file's own header comment). The
    // sink then shows six digits, which submit_pairing_code() takes.
    void pair_sink(const std::string& id);
    // The digits from the code boxes (NetworkPairing.qml), once all of them
    // are filled in.
    void submit_pairing_code(const std::string& id, const std::string& code);
    void cancel_pairing(const std::string& id);
    // Drops the pairing record: the sink has to be paired again, with a new
    // code (ServerHost::unpair(), which also asks the store to forget it; the
    // store alone for a sink that is not connected).
    void forget_pairing(const std::string& id);
    // Connects to sink `id` now: a paired sink another server holds is taken
    // back (its playback activation displaces the holder), and any other that
    // is not connected is dialled without waiting for its back-off.
    void connect_sink(const std::string& id);
    // Keeps sink `id`'s row while `keep` is true, even once mDNS no longer
    // lists it and nothing is connected to it. A Hearth sink taking a
    // firmware update withdraws its mDNS service and stops its Sendspin player
    // until it restarts, and the Network page follows the update on that row:
    // NetworkController keeps a sink while anything it asked the sink's own
    // web server for is under way. A kept row is dialled after its back-off
    // like any other that is not connected, so it reconnects once the sink's
    // player is back, whether or not mDNS has said so yet. With `keep` false
    // again, a row mDNS no longer lists and nothing is connected to goes at
    // once, as it would have without this. An id this class does not know -
    // never found, or already gone - is left alone: this keeps a row but never
    // makes one, and is not remembered for a row mDNS finds later.
    void keep_sink(const std::string& id, bool keep);

    // Sends `settings` to sink `id` as a complete replacement - Settings
    // "replaces the sink's settings whole" (iclforge_player.hpp's own
    // comment), so this is never a sparse patch: NetworkController reads
    // status()'s own intended_settings first and merges a page edit onto it
    // before calling this, the same "whole struct, apply what changed"
    // shape HearthController::setDecoderSettings() already uses locally.
    // `settings.revision` is overwritten with this sink's own next number -
    // the caller does not choose it. False, nothing sent, for a sink that is
    // not connected or does not offer _iclforge_player@v1; true updates
    // status()'s intended_settings to `settings` (with the assigned
    // revision) so the page shows it as "current" at once, optimistically -
    // there is no read-back to confirm it with (see SinkFacts::
    // intended_settings's own comment). Whether the sink actually applied it
    // shows up later, separately, in status()'s iclforge_state.
    bool push_sink_settings(const std::string& id, sendspin::player::Settings settings);

    // Sets whether audio Hearth decodes for this sink is sent as Opus (lossy, a twelfth of PCM's
    // bytes) rather than PCM, for a sink on a link too poor for PCM. It takes effect at the
    // group's next play, and is kept with the sink's pairing record (PairingStore::set_opus()) so
    // that the next start has it, read back when the sink first says hello. False when the sink is
    // not known or lists no Opus.
    bool set_sink_opus_fallback(const std::string& id, bool opus);

    // Gives sink `id` a new name, which the sink keeps and every server then shows. False for a sink
    // that does not take one now (SinkFacts::can_rename), and for no name at all. The row follows once
    // the sink reports it. A sink may then advertise itself under another mDNS instance: on_found()
    // knows it by its address, and the row, its groups and its id stay.
    bool rename_sink(const std::string& id, const std::string& name);
    // Starts the identify tone on `output`, moving it there if another
    // output was already sounding it, or stops it with std::nullopt - same
    // connectedness and return-value terms as push_sink_settings(). Tracked
    // optimistically the same way, in status()'s identify_slot, since the
    // wire has no "identify state" to read back either.
    bool push_sink_identify(const std::string& id, std::optional<sendspin::player::Identify> identify);

    // Makes a new, empty group (ServerHost::make_group()) and selects it;
    // empty string if the host never started. Not persisted across a run.
    std::string create_group(const std::string& name);
    // Bookkeeping only: iclforge::sendspin::Group has no concept of its own
    // display name on the wire, so renaming never touches the library.
    void rename_group(const std::string& group_id, const std::string& name);
    // Ends the group's own programme if one was running and forgets it.
    void delete_group(const std::string& group_id);
    void select_group(const std::string& group_id);
    // A no-op for a sink that has never said hello this run: Group::add()
    // takes a client_id, which only a hello gives. A sink that has, but is not
    // connected now, joins and plays once it is (this file's header comment).
    void add_group_member(const std::string& group_id, const std::string& sink_id);
    void remove_group_member(const std::string& group_id, const std::string& sink_id);
    void set_group_volume(const std::string& group_id, std::int32_t volume);
    void set_group_muted(const std::string& group_id, bool muted);
    void set_member_volume(const std::string& group_id, const std::string& sink_id, std::int32_t volume);
    void set_member_muted(const std::string& group_id, const std::string& sink_id, bool muted);

    [[nodiscard]] NetworkStatus status() const;

    // The real Group behind `group_id` (a GroupFacts::id status() lists),
    // for the app's own network output seam to resolve and stream to
    // (issue #874's own exit) - this class's other methods only ever call
    // add()/remove()/set_group_volume() and the like on it (this file's own
    // header comment says why), never start()/push()/push_burst(), which is
    // Player's job once handed the group itself. Null for an id this class
    // does not know. By id, not by this class's own bookkeeping name
    // (GroupEntry::name): rename_group() is bookkeeping only, with no
    // uniqueness check, so a name cannot resolve one group unambiguously the
    // way iclforge::sendspin::Group::id() (unique per host) does.
    [[nodiscard]] std::shared_ptr<sendspin::Group> group(const std::string& group_id) const;

    // Decides what each connected member of the group `request.group_name` (a group id) is sent
    // the programme `request` describes, and tells the host: choose_sink_form() for each sink
    // (sink_form.hpp), then ServerHost::use_pcm() to move it to PCM at the width chosen or back to
    // the coded stream, and Group::hold() for a sink that takes neither. Answers the layouts the
    // members chosen for PCM take beyond `request.layout`, which is what a MemberPlanner
    // (network_group_sink.hpp) is. Called by the engine as a group opens, so on its thread;
    // the line each member's reason makes is in take_log(). An id this class does not know
    // answers nothing and decides nothing, and the group plays as it would with no planner.
    [[nodiscard]] GroupPlan plan_group(const GroupPlanRequest& request);

    // Tells the members of group `group_id` that are sent the stream as it is, and that take the
    // karaoke settings, how to reproduce it: the singer changed the choice (or the vocals) while
    // the item plays. A settings revision each, applied at the sink's next burst boundary. The
    // members sent PCM have it applied where the PCM is made, and the ones that do not take the
    // keys have nothing to be told. Nothing for an id this class does not know.
    void apply_karaoke(const std::string& group_id, const KaraokeChoice& choice);

    // Tells the members of group `group_id` that hold lyrics (a sink that lists the `lyrics` and
    // `lyrics_position` commands and states a size) what the item playing says and where the sound
    // is: an update with a document is the item's, and replaces what each member holds (an empty one
    // is an item with none); one with only an anchor is sent after the document, and the document is
    // sent first to a member that does not hold it, which is one that joined or came back. A document
    // that does not fit what a member states is sent as none. Nothing for an id this class does not
    // know, and no sink is made to wait: the commands are sent as they are.
    void apply_lyrics(const std::string& group_id, const LyricsUpdate& update);

    // A member's request for the singer's karaoke choice (D8), as the
    // host heard it: the sink asked through its own control (a remote, a touch screen), and the keys
    // are cut to the ones it listed. The singer's choice is the application's to hold, so this class
    // only says who asked, in which group: `group_id` is the group the sink is a member of, empty
    // for none.
    struct SinkRequest {
        std::string group_id;
        std::string sink_id;
        std::string sink_name;
        sendspin::player::Request request;
    };
    using SinkRequestHandler = std::function<void(const SinkRequest& request)>;
    // Called on the host's own thread, with none of this class's locks held, and not at all while
    // none is set. Setting it again replaces it; an empty one clears it.
    void set_request_handler(SinkRequestHandler handler);

    // The host's own trail (ServerHostEvents::on_log()) since the last call,
    // oldest first: what was dialled, what each sink was given, and why a
    // connection ended. At most kLogLines are kept between calls; older ones
    // are dropped.
    static constexpr std::size_t kLogLines = 200;
    [[nodiscard]] std::vector<std::string> take_log();

    // discovery::BrowseListener and ServerHostEvents - public, rather than
    // the more usual private override, so a test can drive this class with a
    // synthetic Service or ClientView directly instead of standing up a real
    // mDNS multicast group or WebSocket to prove the reaction to one (the
    // same reason a fake sink in apps/hearth/engine/tests/test_engine.cpp stands in for
    // a device). Nothing outside a test calls these directly; discovery and
    // ServerHost reach them through the base class references this
    // constructor hands them, never through this name.
    void on_found(const sendspin::discovery::Service& service) override;
    void on_lost(const std::string& instance) override;
    void on_client(const sendspin::ClientView& client) override;
    void on_client_gone(const std::string& client_id) override;
    void on_dial_failed(const std::string& url, bool answered) override;
    // kAnotherServer (another server took playback here) or kConcurrentAttempt
    // (the sink refused this computer's activation for another server's
    // connection, or another server's pairing attempt) marks the row held
    // elsewhere (see this file's own header comment); any other reason is
    // left to on_client() and on_client_gone(), which already cover it.
    void on_client_goodbye(const std::string& client_id, sendspin::messages::GoodbyeReason reason) override;
    void on_pairing_code_wanted(const std::string& client_id) override;
    void on_paired(const std::string& client_id) override;
    void on_pairing_ended(const std::string& client_id,
                          std::optional<sendspin::pairing_messages::AbortReason> reason) override;
    void on_log(std::string_view line) override;
    void on_sink_request(const std::string& group_id, const std::string& client_id,
                         const sendspin::player::Request& request) override;

   private:
    // Sends sink `sink_id` the karaoke settings `choice` is, merged onto the settings last sent it
    // (or the layout it reports, for a sink never sent any), unless the sink has applied exactly
    // that: its reported revision is the revision sent, which a sink that restarted since is not.
    // Only the keys the sink lists are set. False when the sink takes neither key, or the
    // settings could not be sent.
    bool tell_karaoke(const std::string& sink_id, const SinkFacts& facts, const KaraokeChoice& choice);

    struct Entry {
        sendspin::discovery::Service service{};
        // Whether mDNS lists the sink now. A row mDNS has let go of stays
        // while a connection to it is live or keep_sink() keeps it, and goes
        // once neither does.
        bool listed = true;
        // The player dialled Hearth (this file's header comment): never listed,
        // and with no address to dial.
        bool dialled_in = false;
        // Has a pairing record, and is kept at its last address while Hearth does not look for
        // players (look_for_players()): not listed.
        bool remembered = false;
        // keep_sink(): the owner is following a firmware update on the sink,
        // which takes it off mDNS and ends its connection until it restarts.
        bool kept = false;
        // The live connection, once it has said hello.
        std::optional<sendspin::ClientView> client{};
        // What the sink last said about itself: client while connected, kept
        // after the connection ends.
        std::optional<sendspin::ClientView> known{};
        std::string client_id{};
        // set_sink_opus_fallback(); read from the pairing store at the first hello of the run.
        bool opus_fallback = false;

        SinkLink link = SinkLink::kIdle;
        std::uint32_t failed_dials = 0;
        // SinkFacts::dial_failed.
        bool dial_failed = false;
        // When the next dial is due, while link is kRetrying.
        Clock::time_point next_dial{};
        // When the live connection said hello: a connection that lasted a
        // while clears the back-off when it ends, one that did not adds to it.
        Clock::time_point connected_at{};
        bool held_elsewhere = false;

        // pair_sink() asked; cleared once the attempt runs, or is cancelled.
        bool pairing_requested = false;
        // A code was entered, answering the attempt's code_round'th request
        // for one (ClientView::code_requests), and the attempt has not asked
        // for another: asked again, the code did not match (on_client()).
        bool code_entered = false;
        std::uint32_t code_round = 0;

        // This app's own intent for this sink - see SinkFacts::
        // intended_settings/identify_slot's own comments. Neither is reset
        // when the sink's connection drops and reconnects (on_client() keeps
        // the same Entry, keyed by mDNS instance, not by client_id), so a
        // brief reconnect does not forget what was last pushed.
        std::optional<sendspin::player::Settings> intended_settings{};
        std::int64_t next_settings_revision = 1;
        std::optional<std::int32_t> identify_slot{};

        // The lyrics last sent this sink (apply_lyrics()): the item, when, and whether it was told
        // the item has none (a document too big for it). A sink that does not report the item is
        // sent the document again, but not while the first is still being reported, and not an
        // item it was told has none.
        std::int64_t lyrics_sent_item = 0;
        Clock::time_point lyrics_sent_at{};
        bool lyrics_sent_none = false;
    };

    struct GroupEntry {
        std::string name{};
        std::shared_ptr<sendspin::Group> group{};
        // This class's own sink ids, in the order added - see this file's
        // own header comment on why membership is kept here rather than
        // read back from Group, and in sink-id rather than client_id terms.
        std::vector<std::string> member_sink_ids{};
        // What plan_group() last decided for each member, by sink id: the form's key
        // (GroupMemberFacts::form), its label and the reason.
        struct Planned {
            std::string form{};
            std::string label{};
            std::string reason{};
        };
        std::map<std::string, Planned> planned{};
        // The lyrics last given for the group's item, kept to send a member that does not hold
        // them: one that joined while the item played, or reconnected.
        std::int64_t lyrics_item = 0;
        std::string lyrics_text{};
        // The text of each line of that document, in the order a sink counts them by (the same
        // reader's), for the Network page to say which line a sink is on.
        std::vector<std::string> lyrics_line_texts{};
    };

    // A dial to make once mutex_ is released: to pair, or not.
    struct Dial {
        std::string url;
        bool to_pair = false;
    };

    [[nodiscard]] SinkFacts facts_locked(const std::string& instance, const Entry& entry) const;
    [[nodiscard]] GroupFacts group_facts_locked(const std::string& group_id, const GroupEntry& entry) const;
    // The member's client_id, or empty if the sink is not known, or has not
    // said hello this run.
    [[nodiscard]] std::string member_client_id_locked(const std::string& sink_id) const;
    // Marks `entry` dialling and says what to dial, or nothing when it has no
    // URL; called with mutex_ held.
    [[nodiscard]] std::optional<Dial> start_dial_locked(Entry& entry);
    // After a failed dial or a connection that ended: the next dial after the
    // back-off, or none for a row held elsewhere.
    void schedule_retry_locked(Entry& entry, Clock::time_point now);
    // Adds a row for each paired player that has an address and no row, and dials what is idle.
    void remember_players_locked(std::vector<Dial>& dials);
    // Removes a row mDNS no longer lists, nothing is connected to and
    // keep_sink() does not keep, with its indices; true when it did. The row
    // of a player that dialled in also stays while it is paired, and one that is remembered while
    // it is.
    bool forget_if_unlisted_locked(std::map<std::string, Entry>::iterator it);
    void dial(const std::vector<Dial>& dials);
    void publish_locked();

    PairingStore& store_;
    mutable std::mutex mutex_;
    std::unique_ptr<sendspin::ServerHost> host_;
    std::unique_ptr<sendspin::discovery::Browser> browser_;
    const NetworkSinksOptions options_;
    // look_for_players().
    bool looking_ = false;

    // NetworkStatus::browser_port. A copy: asking host_ for it takes a lock that is held while the
    // connections of those players end, which come here for mutex_.
    std::optional<std::uint16_t> browser_port_{};

    // The row of a client that dialled Hearth, made if it is new.
    [[nodiscard]] std::map<std::string, Entry>::iterator row_for_dialled_in_locked(
        const sendspin::ClientView& client);

    // The id of the row `service` belongs to: its instance name, or the row a connected sink has
    // already where it has changed that name.
    [[nodiscard]] std::string row_for_locked(const sendspin::discovery::Service& service);
    [[nodiscard]] std::map<std::string, Entry>::iterator row_of_instance_locked(const std::string& instance);

    // Keyed by the mDNS instance name the sink was found under - the one
    // identifier a row has before any connection exists, and the id this
    // class hands to the page.
    std::map<std::string, Entry> sinks_;
    // The rows whose sinks are now listed under another instance name.
    std::map<std::string, std::string> row_by_new_instance_;
    // The instance a dial's URL belongs to, so on_client() (which knows only
    // the URL it dialled and the client_id the handshake gave) and
    // on_dial_failed() can find their way back to the row on_found() made.
    std::map<std::string, std::string> instance_by_url_;
    // The instance a client_id belongs to, once known - on_client_gone(),
    // on_paired() and on_pairing_ended() name only the client_id.
    std::map<std::string, std::string> instance_by_client_id_;

    std::string selected_id_;
    std::string pairing_error_;
    std::uint64_t generation_ = 0;
    // The host's trail, under a mutex of its own and never with another held through it: the group
    // logs from inside its own lock (Group::State::try_start), the group's facts are read from
    // inside mutex_ (group_facts_locked), and the trail guarded by mutex_ made those two a deadlock
    // that stopped the engine when a member came back to a group that was playing.
    std::mutex log_mutex_;
    // The application's handler for a member's request, under its own lock so that it is read and
    // replaced without taking the sinks' (the host calls it from its own thread).
    std::mutex request_mutex_;
    SinkRequestHandler request_handler_;
    std::vector<std::string> log_;

    // Keyed by iclforge::sendspin::Group::id() - already unique per host, so
    // there is no need for a second id scheme on top of it.
    std::map<std::string, GroupEntry> groups_;
    std::string selected_group_id_;
};

}  // namespace iclforge::hearth
