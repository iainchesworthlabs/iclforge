#include "file_writer.hpp"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <ios>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace iclforge::hearth::testsink {

namespace {

// The work queued in every writer and not yet done.
struct Pending {
    std::mutex mutex;
    std::condition_variable none;
    std::size_t count = 0;
};

Pending& pending() {
    static Pending instance;
    return instance;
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
        const std::lock_guard lock(pending().mutex);
        ++pending().count;
    }
    {
        const std::lock_guard lock(mutex_);
        queue_.push_back(std::move(work));
    }
    changed_.notify_all();
}

void FileWriter::settle() {
    std::unique_lock lock(pending().mutex);
    pending().none.wait(lock, [] { return pending().count == 0; });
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
        {
            const std::lock_guard done(pending().mutex);
            if (--pending().count == 0) {
                pending().none.notify_all();
            }
        }
        lock.lock();
    }
}

void StreamFiles::open(const std::filesystem::path& file, std::uint32_t sample_rate, std::uint16_t channels) {
    close();
    open_ = true;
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
    });
}

}  // namespace iclforge::hearth::testsink
