#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// The fakes qml_test_main.cpp's TestServices hands the real controllers: a
// room of fake render endpoints with a clock of their own (for
// HearthController::set_test_outputs()), and an in-process Hearth test sink
// (apps/hearth/testsink) announced to NetworkController's own NetworkSinks as
// if mDNS had found it.
//
// Qt-free, and free of every iclforge::render/iclforge::hearth header too: those reach
// iclforge::render::OutputLayout, whose slots() collides with the `slots` macro
// qml_test_main.cpp's Qt headers define (hearth_controller.cpp's own #undef
// comment). test_room.cpp is where the real headers are; this file only
// forward-declares what it passes through.

namespace iclforge::inline v1::hearth {
class NetworkSinks;
}
namespace iclforge::inline v1::hearth::ui {
struct TestOutputs;
}

namespace iclforge::inline v1::hearth::uitest {

struct FakeEndpoint {
    std::string id;
    std::string name;
    bool is_default = false;
    std::uint16_t channels = 2;
    // 0 for "the standard arrangement for the width" (default_speakers()).
    std::uint32_t speakers = 0;
    bool passthrough = false;
};

// What the fake device has been asked to do so far - read by a suite to
// prove the engine really played into it, not just that a property changed.
struct RoomReading {
    bool open = false;
    bool paused = false;
    std::string endpoint;
    std::uint32_t sample_rate = 0;
    std::uint16_t channels = 0;
    std::uint32_t opens = 0;
    std::uint64_t frames_heard = 0;
    // Frames the engine has handed the device, every open together: once it
    // has grown by kToneWindow, tone_level_db() reads none of what it read
    // before.
    std::uint64_t frames_submitted = 0;
    // The largest |sample| submitted since reset_peak(), across every slot -
    // non-zero means decoded audio, not silence, reached the device.
    double peak = 0.0;
};

// What the room's IEC 61937 link has been asked to do so far: the output an
// endpoint with `passthrough` set takes a bitstream on, in place of decoded
// audio. Read by a suite to prove the window sent a receiver the stream.
struct LinkReading {
    bool open = false;
    bool paused = false;
    std::string endpoint;
    // What the link was opened to carry, "AC-3" or "E-AC-3"; empty while closed.
    std::string format;
    std::uint32_t sample_rate = 0;
    std::uint32_t opens = 0;
    // Bursts the engine has handed the link, every open together, and how
    // many of them were not a burst of the open format's length that reads
    // back as IEC 61937.
    std::uint64_t bursts = 0;
    std::uint64_t bad_bursts = 0;
    // Content frames the link's clock has played, every open together.
    std::uint64_t frames_heard = 0;
    // Since the link last opened: the data type its bursts' preambles named
    // ("AC-3", "E-AC-3"), empty before the first, and the bytes of elementary
    // stream they carried.
    std::string data_type;
    std::uint64_t payload_bytes = 0;
};

class FakeRoom;

[[nodiscard]] std::shared_ptr<FakeRoom> make_room(std::vector<FakeEndpoint> endpoints);
// The TestOutputs over `room` - one PCM sink whose open() plays into
// whichever endpoint the engine's output decision names, and one passthrough
// sink whose open() is the room's link on an endpoint that takes a bitstream.
// `group_wait` is how long a play waits for a network group to be ready.
[[nodiscard]] std::shared_ptr<iclforge::hearth::ui::TestOutputs> outputs_for(
    const std::shared_ptr<FakeRoom>& room, std::chrono::milliseconds group_wait = std::chrono::milliseconds{0});
[[nodiscard]] RoomReading read(const FakeRoom& room);
[[nodiscard]] LinkReading read_link(const FakeRoom& room);
// Whether the elementary stream the link has carried since it last opened is
// the start of the files at `paths`, one after another, byte for byte - or,
// with `whole`, every byte of them: the streams were sent as they are, and
// joined on the one link. False with nothing carried yet, and for a file that
// cannot be read.
[[nodiscard]] bool link_carried(const FakeRoom& room, const std::vector<std::string>& paths, bool whole);
void reset_peak(FakeRoom& room);
// Whether endpoint `id` says it takes AC-3 and E-AC-3 as a bitstream from here
// on, as a receiver switched on or off does. False for an id the room lacks.
bool set_passthrough(FakeRoom& room, const std::string& id, bool takes);
// An output plugged in while the room is in use.
void plug_in(FakeRoom& room, FakeEndpoint endpoint);
// The device clock's rate against real time (1.0 = real time).
void set_speed(FakeRoom& room, double speed);
// The level of the tone at `hz` in rendered slot `slot`, in dB against full
// scale, over the last kToneWindow samples the engine submitted - a Hann-
// windowed DFT at that one frequency, so a suite can hold what it hears to a
// formula tone by tone. -infinity with nothing there.
inline constexpr std::size_t kToneWindow = 16384;
[[nodiscard]] double tone_level_db(const FakeRoom& room, std::size_t slot, double hz);

// An AC-4 stream of tones as iclforge::ac4::Encoder writes it, in
// sync frames at `path`, for the AC-4 decoder page's suite; false, with
// `error` set, where it could not be written. `kind`:
//   "tones"          5.1 for 20 seconds, a tone a channel (L 440, R 620, C
//                    800, LFE 90, Ls 1030, Rs 1270 Hz, -20 dBFS), dialnorm -24
//                    dBFS, the downmix's gains (Lo/Ro centre -1.5 dB and
//                    surround -4.5, Lt/Rt -3 and -6, the LFE -4.5, Lt/Rt
//                    preferred), and dialogue enhancement on C up to 9 dB.
//   "presentations"  20 seconds of stereo music and effects (L 331, R 457
//                    Hz), English dialogue (1 117 Hz, up to 6 dB) and audio
//                    description (1 531 Hz): presentation 1 the first two,
//                    presentation 2 all three.
bool write_ac4_stream(const std::string& path, const std::string& kind, std::string* error);

// An AC-3 stream of tones as iclforge::ac3::FrameEncoder writes it, 10 seconds at
// 48 kHz, at `path`, for the karaoke page's suite; false, with `error` set, where it
// could not be written. `kind` is "karaoke-" or "main-" and then the coding mode:
// "karaoke-3/2" is bsmod 7 (Annex C's karaoke type), "main-3/2" the same audio flagged
// a complete main service. 3/2 carries an LFE, the other modes none. One tone a coded
// channel, in Table 5.8's order with the LFE last: L 440, C 800, R 620, Ls 1030,
// Rs 1270, LFE 90 Hz - so for a karaoke stream L, M, R, V1 and V2 - at -20 dBFS.
// "eac3-karaoke-3/2" is the same programme as E-AC-3, one independent substream; "eac3-karaoke-3/2+rear"
// adds the 7.1 rear pair in a dependent substream (1500, 1700, 1900 and 2100 Hz), which a
// karaoke reproduction has no vocals for. "eac3-described-3/2" is a complete main of the same six
// tones with a mono audio description of 1500 Hz as a second programme.
bool write_ac3_stream(const std::string& path, const std::string& kind, std::string* error);

// An in-process apps/hearth/testsink Sink on 127.0.0.1, dynamic six-digit
// codes, no mDNS advertisement, its state and output directories under
// `directory`.
class TestSinkHost;

// `accept_settings`: the sink lists the Settings command and applies one
// (SinkOptions::accept_settings). `lyrics_max_bytes` above 0: it states a size of lyric document it
// holds and lists the lyric commands (SinkOptions::lyrics_max_bytes).
[[nodiscard]] std::shared_ptr<TestSinkHost> start_test_sink(const std::string& name, const std::string& directory,
                                                            bool accept_settings, std::string* error,
                                                            std::uint32_t lyrics_max_bytes = 0);
// Hands `host` to `sinks` as a found `_sendspin._tcp` service (instance
// `host`'s name), which dials it.
void announce(iclforge::hearth::NetworkSinks& sinks, const TestSinkHost& host);
// What the person at the sink does: allows pairing on it for five minutes, or takes that back.
void allow_pairing(TestSinkHost& host, bool allowed);
// The last pairing code the sink printed, digits only; empty if none yet.
[[nodiscard]] std::string pairing_code(const TestSinkHost& host);
[[nodiscard]] std::vector<std::string> log_lines(const TestSinkHost& host);
[[nodiscard]] std::uint32_t connections(const TestSinkHost& host);

}  // namespace iclforge::hearth::uitest
