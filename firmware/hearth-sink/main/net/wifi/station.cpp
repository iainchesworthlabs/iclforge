// WiFi station: the network a board has, as an engine the two builds that have one share -
// net/wifi/network.cpp (the station alone) and net/dual/network.cpp (the station and a cable). See
// station.hpp and ../../network.hpp.

#include "station.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#include "esp_err.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "esp_netif_net_stack.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "iclforge/link_watch.hpp"
#include "lwip/etharp.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "discovery.hpp"
#include "settings.hpp"
#include "net/frame_copy.hpp"
#include "net/stack.hpp"

namespace player::net {
namespace {

constexpr EventBits_t kConnectedBit = BIT0;
constexpr EventBits_t kFailedBit = BIT1;
constexpr EventBits_t kStoppedBit = BIT2;
constexpr EventBits_t kAssociatedBit = BIT3;
// How long a retry waits for the event loop to hand on the stop. The station
// has stopped by the time esp_wifi_stop() returns; this is only the loop
// catching up with the event it posted.
constexpr TickType_t kStopWait = pdMS_TO_TICKS(5000);
// How long station_up() waits for an address after each association. The
// quick retries in on_event bound how long associating takes, but DHCP asks
// forever, so without this a network that accepts the board and never gives it
// an address would hold the caller for good: Improv's task in the middle of an
// answer, or app_main at boot before Improv has started, with that network
// stored. The station stays associated, and an address that comes after the
// wait still counts.
constexpr unsigned kAddressWaitSeconds = 30;
constexpr TickType_t kAddressWait = pdMS_TO_TICKS(kAddressWaitSeconds * 1000U);

// How many times the station tries again at once after a failure, before a
// caller waiting in station_up() is told the network failed. A try at a
// network that is not there takes a scan's time, about 2.4 s on a board, so
// the default five end about 15 s after the first try.
// Never negative, whatever the option says: below zero, a caller waiting in
// station_up() would never be told the network failed.
constexpr int kQuickRetries =
    CONFIG_ICLFORGE_EXAMPLE_WIFI_RETRIES > 0 ? CONFIG_ICLFORGE_EXAMPLE_WIFI_RETRIES : 0;
// After those the station waits before each try, longer each time up to the
// last, and goes on trying for as long as it runs. An access point that
// restarts is gone for 30 s to two minutes, and a board on the same socket
// boots long before it after a power cut, so giving up would leave either
// board off the network until someone restarted it. The last wait bounds how
// long the board takes to rejoin once the network is back; a scan every 15 s
// or so costs a board on mains power nothing.
constexpr std::array<std::uint32_t, 5> kRetryWaitSeconds{1, 2, 4, 8, 15};
// What the retry timer posts when a wait is over, so that the retry happens on
// the event loop's task like everything else here.
const esp_event_base_t kRetryEvent = "HEARTH_WIFI_RETRY";
constexpr std::int32_t kRetryDue = 0;
// What the link check's timer posts, for the same reason.
constexpr std::int32_t kLinkCheckDue = 1;
// How soon the timer posts again if the event loop's queue was full.
constexpr std::uint64_t kRepostMicros = 100U * 1000U;

// station_up() is asked by app_main at boot, by Improv's task when a client
// hands the board a network, and by the HTTP source when it opens, so the
// callers take turns. Held for everything from here down to g_netif.
std::mutex g_mutex;
// Each of these exists once per boot. A second default station interface is
// an error, and the driver is initialised once. Set up by the first call that
// needs them and reused by every attempt after it. (The IP stack and the
// default event loop are stack.hpp's.)
bool g_driver = false;
// esp_wifi_start() has been called since the station last stopped. A started
// station has to stop before the driver takes another network.
bool g_started = false;
EventGroupHandle_t g_events = nullptr;
esp_netif_t* g_netif = nullptr;
// Runs out when a retry's wait is over. Made with the driver, and started and
// stopped by the event loop's task alone.
esp_timer_handle_t g_retry_timer = nullptr;

// Read and written by the event loop's task alone, in the order the driver
// posted its events, so nothing a stopped station set off can touch them once
// the next start has been handled.
//
// Tries in a row that failed since the station started or last held an
// address: a disconnect, or a connect the driver refused.
int g_failures = 0;
// The station is trying to be on its network, from its STA_START until it
// stops. Nothing gives up in between.
bool g_trying = false;
// A retry is waiting on g_retry_timer. Cleared when it is taken, and when the
// station joins or stops, so that a kRetryDue posted before then is let go.
bool g_retry_due = false;
// The station has held an address since it started.
bool g_held = false;
// It held one and has lost its network since: what the next address is
// reported as, and since when.
bool g_dropped = false;
std::int64_t g_dropped_us = 0;
// The check for a link that is dead without a word from the driver
// (link_watch.hpp), and a restart of the station that it asked for and that
// has not been done.
iclforge::LinkWatch g_watch;
bool g_restart_due = false;
// The STA_STOP to come is that restart's, not somebody switching the station off.
bool g_restarting = false;
// The last thing the check asks for, a restart of the board: read by app_main's
// loop (station_wants_reboot).
std::atomic<bool> g_reboot_wanted{false};
// The network the station last associated with, for the console.
std::array<char, 33> g_ssid{};
// Why the driver refused a connect on the spot, after which no disconnect
// comes to say why. Set by the event loop's task before kFailedBit and read
// after it.
std::atomic<esp_err_t> g_connect_error{ESP_OK};

// Set by join() while it waits for the station, so that the event loop's task
// leaves saying where the board is to it. Written under g_mutex.
std::atomic<bool> g_waiting{false};
// The board holds an address on its network now: set when one comes, cleared
// when the station loses its network or its address, or stops. Read from any
// task.
std::atomic<bool> g_joined{false};
// The station is associated with its access point, address or not: what GET /status calls the
// link. Set and cleared by the event loop's task.
std::atomic<bool> g_associated{false};

// What the station has heard since the last link check (LinkWatch::Heard). Set
// by on_frame, on the driver's task.
std::atomic<bool> g_heard_any{false};
std::atomic<bool> g_heard{false};
std::atomic<bool> g_gateway_answered{false};
// The gateway, in network order. Zero when the network has none, and then the
// link is not judged.
std::atomic<std::uint32_t> g_gateway{0};
// lwIP's own entry for the station's frames, which on_frame hands on to.
netif_input_fn g_input = nullptr;

// A part with PSRAM whose WiFi and lwIP still take internal RAM, the ESP32-P4, keeps every waiting
// frame in PSRAM (frame_copy.hpp). The ESP32-S3's have PSRAM from ESP-IDF
// (CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP), and the ESP32-C6 has none.
#if CONFIG_SPIRAM && !CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP
constexpr bool kFramesInPsram = true;
#else
constexpr bool kFramesInPsram = false;
#endif

// Frames up to this many bytes go to lwIP as a copy of their own size.
constexpr std::size_t kCopyUpTo = 1024;

// lwIP keeps a frame until a program reads it, and with it one of the driver's
// receive buffers: 1,848 bytes, of which the driver has 32 for all it receives.
// A sender whose peer has stopped reading asks again and again with a one-byte
// packet, and each of those kept a buffer until the board could receive nothing.
// The copy gives the buffer back at once. What stays a whole buffer is a frame
// near full size, and the TCP window bounds how many of those can wait.
pbuf* smaller(pbuf* frame) {
    if (frame->next != nullptr || frame->len > kCopyUpTo) {
        return frame;
    }
    pbuf* const copy = pbuf_alloc(PBUF_RAW, frame->len, PBUF_RAM);
    if (copy == nullptr) {
        return frame;
    }
    std::memcpy(copy->payload, frame->payload, frame->len);
    pbuf_free(frame);
    return copy;
}

// Notes what arrives on the way into lwIP.
err_t on_frame(pbuf* frame, netif* interface) {
    constexpr std::size_t kEthernetHeader = 14;
    constexpr std::size_t kArpFrame = kEthernetHeader + 28;
    const auto* const bytes = static_cast<const std::uint8_t*>(frame->payload);
    g_heard_any = true;
    if (frame->len >= kEthernetHeader && std::memcmp(bytes, interface->hwaddr, 6) == 0) {
        g_heard = true;
        // EtherType ARP, operation "reply", and the sender's address.
        if (frame->len >= kArpFrame && bytes[12] == 0x08 && bytes[13] == 0x06 && bytes[20] == 0 &&
            bytes[21] == 2) {
            std::uint32_t sender = 0;
            std::memcpy(&sender, bytes + kEthernetHeader + 14, sizeof(sender));
            if (sender == g_gateway) {
                g_gateway_answered = true;
            }
        }
    }
    pbuf* const handed_on = kFramesInPsram ? frame_in_psram(frame) : smaller(frame);
    const err_t result = g_input(handed_on, interface);
    if (result != ERR_OK && handed_on != frame) {
        // The caller frees its own frame when this fails, and that one is gone.
        pbuf_free(handed_on);
        return ERR_OK;
    }
    return result;
}

// On lwIP's task, by esp_netif_tcpip_exec. ESP-IDF adds the interface to lwIP
// again at each start of the station, with lwIP's own entry.
esp_err_t watch_frames(void*) {
    auto* const interface = static_cast<netif*>(esp_netif_get_netif_impl(g_netif));
    if (interface != nullptr && interface->input != nullptr && interface->input != &on_frame) {
        g_input = interface->input;
        interface->input = &on_frame;
    }
    return ESP_OK;
}

// The same. Every IPv4 host answers ARP, which a gateway may not do for a ping.
esp_err_t probe_gateway(void*) {
    auto* const interface = static_cast<netif*>(esp_netif_get_netif_impl(g_netif));
    ip4_addr_t gateway{};
    gateway.addr = g_gateway;
    if (interface != nullptr && gateway.addr != 0) {
        (void)etharp_request(interface, &gateway);
    }
    return ESP_OK;
}

void on_link_timer(void*) {
    // Let go when the queue is full: the next one is seconds away.
    (void)esp_event_post(kRetryEvent, kLinkCheckDue, nullptr, 0, 0);
}

// Stops the station and starts it on the network it has, for a driver that a
// reconnect did not bring back. STA_START then connects as at any start.
void restart_station() {
    // Not waited for: the holder may be waiting for this task to handle an
    // event. The next check tries again.
    const std::unique_lock lock(g_mutex, std::try_to_lock);
    if (!lock.owns_lock()) {
        return;
    }
    if (!g_started) {
        // Switched off since the check asked for this.
        g_restart_due = false;
        return;
    }
    std::printf("network: restarting the wifi station\n");
    g_restarting = esp_wifi_stop() == ESP_OK;
    if (const esp_err_t err = esp_wifi_start(); err != ESP_OK) {
        std::printf("error: could not start the wifi station (%s); trying again\n",
                    esp_err_to_name(err));
        return;
    }
    g_restart_due = false;
    // As after every start: see join().
    (void)esp_wifi_set_ps(WIFI_PS_NONE);
}

void check_link() {
    using Action = iclforge::LinkWatch::Action;
    const iclforge::LinkWatch::Heard heard{.any = g_heard_any.exchange(false),
                                           .board = g_heard.exchange(false),
                                           .gateway = g_gateway_answered.exchange(false)};
    switch (g_watch.tick(heard)) {
        case Action::kNone:
            break;
        case Action::kProbe:
            (void)esp_netif_tcpip_exec(&probe_gateway, nullptr);
            break;
        case Action::kReconnect:
            std::printf("network: nothing came from '%s' for %u s and the gateway does not answer; "
                        "connecting again\n",
                        g_ssid.data(), g_watch.quiet_seconds());
            // The disconnect this brings is handled as any other, and rejoins.
            (void)esp_wifi_disconnect();
            break;
        case Action::kRestart:
            g_restart_due = true;
            break;
        case Action::kReboot:
            g_reboot_wanted = true;
            break;
    }
    if (g_restart_due) {
        restart_station();
    }
}

void on_retry_timer(void*) {
    // Posted rather than done here, so that only the event loop's task ever
    // reads or writes the retry state above. A full queue is asked again
    // shortly, and a post that arrives after the station stopped or joined is
    // let go there.
    if (esp_event_post(kRetryEvent, kRetryDue, nullptr, 0, 0) != ESP_OK) {
        (void)esp_timer_start_once(g_retry_timer, kRepostMicros);
    }
}

// The next try, once the quick retries are spent.
void retry_later() {
    const std::size_t step = std::min(static_cast<std::size_t>(g_failures - kQuickRetries - 1),
                                      kRetryWaitSeconds.size() - 1);
    g_retry_due = true;
    (void)esp_timer_stop(g_retry_timer);
    if (esp_timer_start_once(g_retry_timer, std::uint64_t{kRetryWaitSeconds[step]} * 1000000U) !=
        ESP_OK) {
        // Refused because the timer is running again already, which is what
        // its own callback does when the event loop's queue was full. That
        // wait is the shorter of the two and its post is the next try, so
        // g_retry_due stays set for it rather than being let go here - a
        // station that stopped trying is the whole thing this avoids.
        std::printf("network: the wifi station keeps the wait it already had before trying again\n");
    }
}

void request_connect() {
    const esp_err_t err = esp_wifi_connect();
    if (err == ESP_OK) {
        return;
    }
    // Refused on the spot, so no disconnect comes to retry from. A caller
    // waiting in station_up() hears why now, and the next try waits, since
    // one made at once would most likely be refused too. A refusal because
    // the station is stopping is let go when its STA_STOP is handled.
    g_connect_error = err;
    xEventGroupSetBits(g_events, kFailedBit);
    g_failures = std::max(g_failures, kQuickRetries) + 1;
    retry_later();
}

// A try failed: the station lost its network, or has not reached it yet.
void on_failure() {
    ++g_failures;
    if (g_failures <= kQuickRetries) {
        request_connect();
        return;
    }
    // The quick retries are spent, and a caller waiting in station_up() hears
    // so from the first try past them. Every try after that sets the bit
    // again, which costs nothing and does not depend on the count passing
    // through one particular value. The station goes on trying either way.
    xEventGroupSetBits(g_events, kFailedBit);
    retry_later();
}

void on_event(void*, esp_event_base_t base, std::int32_t id, void* data) {
    if (base == kRetryEvent && id == kLinkCheckDue) {
        check_link();
        return;
    }
    if (base == kRetryEvent) {
        if (g_retry_due && g_trying) {
            g_retry_due = false;
            request_connect();
        }
        return;
    }
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        // Each start counts its own failures: one that follows a failed
        // attempt starts with every quick retry, not with none left.
        g_failures = 0;
        g_connect_error = ESP_OK;
        g_trying = true;
        g_held = false;
        g_dropped = false;
        request_connect();
        return;
    }
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_STOP) {
        g_trying = false;
        g_retry_due = false;
        (void)esp_timer_stop(g_retry_timer);
        if (g_restarting) {
            g_restarting = false;
            g_watch.dropped();
        } else {
            g_watch.stopped();
            g_reboot_wanted = false;
        }
        g_joined = false;
        g_associated = false;
        xEventGroupSetBits(g_events, kStoppedBit);
        return;
    }
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        const auto* event = static_cast<const wifi_event_sta_connected_t*>(data);
        const std::size_t length = std::min<std::size_t>(event->ssid_len, g_ssid.size() - 1);
        std::memcpy(g_ssid.data(), event->ssid, length);
        g_ssid[length] = '\0';
        g_associated = true;
        xEventGroupSetBits(g_events, kAssociatedBit);
        return;
    }
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        g_associated = false;
        // Nothing to retry once the station has stopped. The disconnect a
        // stop brings can also land just before STA_STOP; the retry it starts
        // is refused, since the station has stopped, and STA_STOP lets go of
        // the wait that refusal sets up.
        if (!g_trying) {
            return;
        }
        g_joined = false;
        g_watch.dropped();
        if (g_held && !g_dropped) {
            const auto* event = static_cast<const wifi_event_sta_disconnected_t*>(data);
            g_dropped = true;
            g_dropped_us = esp_timer_get_time();
            std::printf("network: lost '%s' (reason %u); rejoining\n", g_ssid.data(),
                        static_cast<unsigned>(event->reason));
        }
        on_failure();
        return;
    }
    if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        // The address went while the station stayed associated, a lease that
        // could not be renewed. DHCP goes on asking, and GOT_IP says when it
        // has one again.
        g_joined = false;
        g_watch.dropped();
        return;
    }
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const auto* event = static_cast<const ip_event_got_ip_t*>(data);
        g_failures = 0;
        g_retry_due = false;
        g_held = true;
        g_joined = true;
        g_gateway = event->ip_info.gw.addr;
        (void)esp_netif_tcpip_exec(&watch_frames, nullptr);
        g_watch.joined();
        g_reboot_wanted = false;
        // station_up() says where the board is when it is waiting; this says
        // so for an address that came without it.
        if (g_dropped) {
            const auto seconds = static_cast<long>((esp_timer_get_time() - g_dropped_us) / 1000000);
            std::printf("network: back on '%s' after %ld s, address " IPSTR "\n", g_ssid.data(),
                        seconds, IP2STR(&event->ip_info.ip));
        } else if (!g_waiting) {
            std::printf("network: joined '%s', address " IPSTR "\n", g_ssid.data(),
                        IP2STR(&event->ip_info.ip));
        }
        g_dropped = false;
        xEventGroupSetBits(g_events, kConnectedBit);
    }
}

// The station interface, the driver, the retry timer and the handlers, at the
// first attempt rather than at boot, so a build with nothing to join never
// touches the radio.
void start_driver() {
    if (g_driver) {
        return;
    }
    g_netif = esp_netif_create_default_wifi_sta();
    // The name DHCP registers, and so what a dynamic-DNS server files the board
    // under. Left alone it is ESP-IDF's "espressif", the same on every board, so
    // all of them fight over one record. The board's own name is what mDNS and
    // the control page already use ("hearth-47b39c"). Before esp_wifi_start(),
    // which is when the DHCP client reads it; settings_load() has run by now.
    const std::string host = discovery_host_name();
    if (const esp_err_t err = esp_netif_set_hostname(g_netif, host.c_str()); err != ESP_OK) {
        std::printf("warning: could not set the DHCP host name '%s' (%s); the router will see "
                    "the default\n",
                    host.c_str(), esp_err_to_name(err));
    }

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));

    g_events = xEventGroupCreate();
    esp_timer_create_args_t timer{};
    timer.callback = &on_retry_timer;
    timer.name = "wifi_retry";
    ESP_ERROR_CHECK(esp_timer_create(&timer, &g_retry_timer));
    ESP_ERROR_CHECK(
        esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &on_event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &on_event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, &on_event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(kRetryEvent, ESP_EVENT_ANY_ID, &on_event, nullptr));
    esp_timer_create_args_t check{};
    check.callback = &on_link_timer;
    check.name = "wifi_check";
    check.skip_unhandled_events = true;
    esp_timer_handle_t check_timer = nullptr;
    ESP_ERROR_CHECK(esp_timer_create(&check, &check_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(
        check_timer, std::uint64_t{iclforge::LinkWatch::kTickSeconds} * 1000000U));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    g_driver = true;
}

// A started station stops before it is given another network, since the
// driver refuses a new configuration while the station is still connecting.
// The wait is for STA_STOP to be handled, after which on_event retries
// nothing until the next STA_START.
bool stop_station() {
    if (!g_started) {
        return true;
    }
    xEventGroupClearBits(g_events, kStoppedBit);
    const esp_err_t err = esp_wifi_stop();
    if (err != ESP_OK) {
        std::printf("error: could not stop the wifi station to try another network (%s)\n",
                    esp_err_to_name(err));
        return false;
    }
    g_started = false;
    const EventBits_t bits =
        xEventGroupWaitBits(g_events, kStoppedBit, pdFALSE, pdFALSE, kStopWait);
    if ((bits & kStoppedBit) == 0) {
        std::printf("warning: the wifi station stopped without saying so; trying anyway\n");
    }
    return true;
}

// Starts the station on a network, and blocks until the board holds an
// address there or the quick retries are spent. The station goes on trying
// after a false return.
bool join(const char* ssid, const char* password) {
    start_driver();
    if (!stop_station()) {
        return false;
    }
    xEventGroupClearBits(g_events, kConnectedBit | kFailedBit | kAssociatedBit);

    wifi_config_t config = {};
    std::strncpy(reinterpret_cast<char*>(config.sta.ssid), ssid, sizeof(config.sta.ssid) - 1);
    std::strncpy(reinterpret_cast<char*>(config.sta.password), password,
                 sizeof(config.sta.password) - 1);
    // Every channel is heard before the station chooses, and the strongest
    // access point wins. The driver's own default joins the first that
    // answers, which in a building with several is often a distant one, and
    // the station stays with it. The driver keeps this for its own retries,
    // so a board that loses its network chooses the same way again.
    config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    // Refused rather than fatal. The network came from NVS or an Improv
    // client, and an abort here would reboot into the same stored network and
    // abort again.
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &config);
    if (err != ESP_OK) {
        std::printf("error: the wifi driver refused the network '%s' (%s)\n", ssid,
                    esp_err_to_name(err));
        return false;
    }
    // Before the call, so that a start that fails partway is still stopped
    // at the next attempt.
    g_started = true;
    g_waiting = true;
    err = esp_wifi_start();
    if (err != ESP_OK) {
        g_waiting = false;
        std::printf("error: could not start the wifi station (%s)\n", esp_err_to_name(err));
        return false;
    }
    // Modem sleep off, which a sink on mains power can afford. With it on, the
    // access point holds what it sends the board until the board next wakes,
    // up to a beacon interval later, while what the board sends leaves at
    // once. A Sendspin clock exchange reads that as an offset that moves by
    // milliseconds from one exchange to the next, and a server's read-ahead
    // that arrives while the board sleeps can overflow the access point's
    // queue for it, which stalls the stream's start on retransmissions. Set
    // after every start, the first and every later network's. The station's
    // own retries do not restart it, and the setting holds across them.
    if (esp_wifi_set_ps(WIFI_PS_NONE) != ESP_OK) {
        std::printf("network: could not turn modem sleep off; clock and stream timing will suffer\n");
    }

    // Until the station joins or its quick retries are spent, and for at most
    // kAddressWait from each association. A disconnect that the retries turn
    // into a new association starts the wait again.
    const EventBits_t done = kConnectedBit | kFailedBit;
    EventBits_t bits = 0;
    do {
        bits = xEventGroupWaitBits(g_events, done | kAssociatedBit, pdFALSE, pdFALSE, portMAX_DELAY);
        if ((bits & done) == 0) {
            xEventGroupClearBits(g_events, kAssociatedBit);
            bits = xEventGroupWaitBits(g_events, done | kAssociatedBit, pdFALSE, pdFALSE,
                                       kAddressWait);
        }
    } while ((bits & done) == 0 && (bits & kAssociatedBit) != 0);
    g_waiting = false;
    if ((bits & kConnectedBit) != 0) {
        return true;
    }
    if ((bits & kFailedBit) == 0) {
        // Left associated: an address that comes later still joins the board,
        // and the event loop's task says so.
        std::printf("error: '%s' gave the board no address in %u s\n", ssid, kAddressWaitSeconds);
    } else if (const esp_err_t refused = g_connect_error; refused != ESP_OK) {
        std::printf("error: the wifi driver would not connect to '%s' (%s)\n", ssid,
                    esp_err_to_name(refused));
    } else {
        std::printf("error: could not associate with '%s'\n", ssid);
    }
    std::printf("network: still trying '%s' in the background\n", ssid);
    return false;
}

}  // namespace

namespace {

// The network the station would join: the one the BOARD was told, which is the Kconfig one until
// something stores another (settings.hpp). Stored first, then the image's own: CI flashes its
// SSID into the build and never provisions anything, and a board provisioned over Improv should
// not go back to the build's network at the next boot. Both empty when there is none.
struct Wanted {
    const char* ssid;
    const char* password;
    bool stored;
};

Wanted wanted() {
    const Settings& stored = settings();
    if (stored.ssid[0] != '\0') {
        return {stored.ssid.data(), stored.password.data(), true};
    }
    return {CONFIG_ICLFORGE_EXAMPLE_WIFI_SSID, CONFIG_ICLFORGE_EXAMPLE_WIFI_PASSWORD, false};
}

}  // namespace

bool station_configured() { return wanted().ssid[0] != '\0'; }

void station_prepare() {
    const std::lock_guard lock(g_mutex);
    settings_load();
    stack_start();
    start_driver();
}

bool station_up() {
    const std::lock_guard lock(g_mutex);
    if (g_joined) {
        return true;
    }
    // The network the BOARD was told to join, which is the Kconfig one until
    // something stores another (settings.hpp). NVS itself - which WiFi's own
    // calibration data also needs - is initialised there, before this runs.
    settings_load();
    stack_start();
    // Read again on every call, so a call after a failed one tries what has
    // been stored since: that is how Improv moves a board onto the network it
    // was just given. A board that holds an address returned above, so a
    // network stored while it is on one waits for the next boot.
    const Wanted network = wanted();
    if (network.ssid[0] == '\0') {
        std::printf("error: no network stored and none built in; provision the board first\n");
        return false;
    }
    if (!join(network.ssid, network.password)) {
        return false;
    }
    std::printf("network: wifi station on '%s'%s, address %s\n", network.ssid,
                network.stored ? " (stored)" : " (from the build)", station_address().c_str());
    return true;
}

void station_stop() {
    const std::lock_guard lock(g_mutex);
    if (!g_driver) {
        return;
    }
    // The retries stop with the station (STA_STOP clears g_trying and the timer), so it does
    // not come back by itself; station_up() starts it again.
    if (stop_station()) {
        std::printf("network: the wifi station is switched off\n");
    }
}

bool station_ready() { return g_joined; }

bool station_wants_reboot() { return g_reboot_wanted; }

std::string station_address() {
    if (!g_joined || g_netif == nullptr) {
        return {};
    }
    esp_netif_ip_info_t info{};
    // Zero while a lease that could not be renewed waits out ESP-IDF's
    // lost-address timer.
    if (esp_netif_get_ip_info(g_netif, &info) != ESP_OK || info.ip.addr == 0) {
        return {};
    }
    std::array<char, 16> text{};
    (void)std::snprintf(text.data(), text.size(), IPSTR, IP2STR(&info.ip));
    return std::string(text.data());
}

StationInfo station_info() {
    StationInfo info;
    info.configured = station_configured();
    info.associated = g_associated;
    info.address = station_address();
    // The driver's record of the access point, SSID and signal together,
    // rather than g_ssid, which the event task writes without a lock as the
    // station joins. Asked only while the board holds an address: g_mutex,
    // which says whether the driver is up, is held for as long as a join
    // takes, and this is asked once a poll from the control surface's task.
    wifi_ap_record_t ap{};
    if (g_joined && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        info.ssid = reinterpret_cast<const char*>(ap.ssid);
        info.rssi_dbm = ap.rssi;
    }
    // g_netif is written once, when the interface is made, before g_joined can be set.
    if (g_joined && g_netif != nullptr) {
        std::array<std::uint8_t, 6> mac{};
        if (esp_netif_get_mac(g_netif, mac.data()) == ESP_OK) {
            std::array<char, 18> text{};
            (void)std::snprintf(text.data(), text.size(), "%02x:%02x:%02x:%02x:%02x:%02x", mac[0],
                                mac[1], mac[2], mac[3], mac[4], mac[5]);
            info.mac = text.data();
        }
    }
    return info;
}

const char* station_source() {
    if (settings().ssid[0] != '\0') {
        return "stored";
    }
    return CONFIG_ICLFORGE_EXAMPLE_WIFI_SSID[0] != '\0' ? "built-in" : "none";
}

void station_adopt_built_in() {
    if (settings().ssid[0] != '\0' || CONFIG_ICLFORGE_EXAMPLE_WIFI_SSID[0] == '\0') {
        return;
    }
    // The board builds on the desk take their network from a local sdkconfig
    // fragment, and an image CI publishes has none: without this a board
    // moved to a published image would boot with nowhere to join, fail its
    // trial and go back.
    if (settings_set_network(CONFIG_ICLFORGE_EXAMPLE_WIFI_SSID, CONFIG_ICLFORGE_EXAMPLE_WIFI_PASSWORD)) {
        std::printf("settings: stored the network this image was built with, so an image without one "
                    "still joins it\n");
    }
}

void station_forget_driver_state() {
    // ESP-IDF's driver keeps the station's SSID and passphrase in NVS itself, under its own namespace,
    // each time it is given a network (WIFI_STORAGE_FLASH, the default): a copy beside the one in
    // settings.hpp that a settings erase would leave. esp_wifi_restore() is the driver's own erase, and
    // needs the driver to be up; the namespace is erased directly as well, for a board whose station
    // never came up this run. On a chip whose radio is a companion's (the ESP32-P4) that namespace is the
    // companion's and out of reach: only esp_wifi_restore() across the link can clear it.
    if (g_driver) {
        const esp_err_t restored = esp_wifi_restore();
        if (restored != ESP_OK) {
            std::printf("settings: the wifi driver would not restore its defaults (%s)\n", esp_err_to_name(restored));
        }
    }
    nvs_handle_t handle = 0;
    if (nvs_open("nvs.net80211", NVS_READWRITE, &handle) == ESP_OK) {
        if (nvs_erase_all(handle) == ESP_OK) {
            (void)nvs_commit(handle);
        }
        nvs_close(handle);
    }
}

}  // namespace player::net
