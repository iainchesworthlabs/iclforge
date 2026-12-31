#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "iclforge/ac3/io/wav.hpp"

// The thread a test sink's output writes its files on. The sink calls an output with the session's
// lock held, and a file can take many seconds to open or write on a busy disk. In that time the
// sink would read nothing, and the server would end the connection.

namespace iclforge::inline v1::hearth::testsink {

class FileWriter {
   public:
    FileWriter();
    // Does the work still queued first.
    ~FileWriter();
    FileWriter(const FileWriter&) = delete;
    FileWriter& operator=(const FileWriter&) = delete;
    FileWriter(FileWriter&&) = delete;
    FileWriter& operator=(FileWriter&&) = delete;

    // Queues `work`, which is done in order. It must not throw.
    void post(std::function<void()> work);

    // Waits until every stream in the process is closed and its files are written: for a test about
    // to read a sink's files. A sink counts the last audio before it reads the end of the stream, so
    // the count alone does not say that the files are whole. False if that takes over a minute.
    [[nodiscard]] static bool settle();

   private:
    void run();

    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::function<void()>> queue_;
    bool stopping_ = false;
    std::thread thread_;
};

// A stream's float WAV file and the play-time log beside it (`.times.csv`), written on a thread of
// their own: every call returns at once.
class StreamFiles {
   public:
    StreamFiles() = default;
    ~StreamFiles();
    StreamFiles(const StreamFiles&) = delete;
    StreamFiles& operator=(const StreamFiles&) = delete;
    StreamFiles(StreamFiles&&) = delete;
    StreamFiles& operator=(StreamFiles&&) = delete;

    // Closes the last stream's files and starts `file` and its log. A file that cannot be opened is
    // reported on standard error, and the stream is then not written.
    void open(const std::filesystem::path& file, std::uint32_t sample_rate, std::uint16_t channels);
    // One line for the log.
    void log(std::string line);
    void write(std::vector<float> interleaved);
    void close();
    // Whether a stream's files were opened and not closed since.
    [[nodiscard]] bool is_open() const { return open_; }

   private:
    bool open_ = false;
    // The writer's thread's own.
    ac3::io::WavStreamWriter wav_;
    std::ofstream log_;
    // Last, so that its thread has ended before what it writes to goes.
    FileWriter writer_;
};

}  // namespace iclforge::hearth::testsink
