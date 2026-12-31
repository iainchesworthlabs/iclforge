#include "file_writer.hpp"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <ios>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace iclforge::inline v1::hearth::testsink {

namespace {

// The work queued in every writer and not yet done. An open stream counts as one more: its files are
// not whole until it is closed.
struct Pending {
    std::mutex mutex;
    std::condition_variable none;
    std::size_t count = 0;
};

Pending& pending() {
    static Pending instance;
    return instance;
}

void add_pending() {
    const std::lock_guard lock(pending().mutex);
    ++pending().count;
}

void finish_pending() {
    const std::lock_guard lock(pending().mutex);
    if (--pending().count == 0) {
        pending().none.notify_all();
    }
}

}  // namespace

FileWriter::FileWriter() : thread_([this] { run(); }) {}

FileWriter::~FileWriter() {
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    changed_.notify_all();
    thread_.join();
}

void FileWriter::post(std::function<void()> work) {
    {
        const std::lock_guard lock(mutex_);
        queue_.push_back(std::move(work));
        // Counted before the thread can take it, and not at all if there was no memory to queue it.
        add_pending();
    }
    changed_.notify_all();
}

bool FileWriter::settle() {
    std::unique_lock lock(pending().mutex);
    return pending().none.wait_for(lock, std::chrono::seconds(60), [] { return pending().count == 0; });
}

void FileWriter::run() {
    std::unique_lock lock(mutex_);
    while (true) {
        changed_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
        if (queue_.empty()) {
            return;
        }
        const std::function<void()> work = std::move(queue_.front());
        queue_.pop_front();
        lock.unlock();
        work();
        finish_pending();
        lock.lock();
    }
}

StreamFiles::~StreamFiles() {
    try {
        close();
    } catch (const std::exception&) {
        // There was no memory to queue the work. The files' own destructors close them, after
        // the writer's.
        finish_pending();
    }
}

void StreamFiles::open(const std::filesystem::path& file, std::uint32_t sample_rate, std::uint16_t channels) {
    close();
    open_ = true;
    add_pending();
    writer_.post([this, file, sample_rate, channels] {
        if (!wav_.open(file.string(), sample_rate, channels)) {
            std::cerr << "cannot write " + file.string() + "\n";
            return;
        }
        log_.open(std::filesystem::path(file).replace_extension(".times.csv"), std::ios::trunc);
        log_ << "local_time_us,first_frame,frames\n";
    });
}

void StreamFiles::log(std::string line) {
    if (open_) {
        writer_.post([this, text = std::move(line)] {
            if (log_.is_open()) {
                log_ << text << "\n";
            }
        });
    }
}

void StreamFiles::write(std::vector<float> interleaved) {
    if (open_) {
        writer_.post([this, samples = std::move(interleaved)] {
            if (wav_.is_open()) {
                (void)wav_.write(samples);
            }
        });
    }
}

void StreamFiles::close() {
    if (!open_) {
        return;
    }
    open_ = false;
    writer_.post([this] {
        wav_.close();
        if (log_.is_open()) {
            log_.close();
        }
        finish_pending();
    });
}

}  // namespace iclforge::hearth::testsink
