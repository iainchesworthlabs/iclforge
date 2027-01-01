// The command line and the environment of the profiling switch, which are the same with and without
// Tracy in the build.
#include <array>
#include <cstddef>
#include <initializer_list>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "platform/process.hpp"
#include "profiling.hpp"

namespace {

namespace profiling = iclforge::profiling;

// An argv that take_arguments() can change.
struct CommandLine {
    explicit CommandLine(std::initializer_list<const char*> words) : storage{words.begin(), words.end()} {
        for (std::string& word : storage) {
            argv.push_back(word.data());
        }
        argv.push_back(nullptr);
        argc = static_cast<int>(storage.size());
    }

    [[nodiscard]] std::vector<std::string> left() const {
        return {argv.begin(), argv.begin() + argc};
    }

    std::vector<std::string> storage;
    std::vector<char*> argv;
    int argc = 0;
};

class Variable {
public:
    Variable(const char* name, const char* value) : name_{name} {
        iclforge::test::platform::set_environment(name, value);
    }
    ~Variable() { iclforge::test::platform::unset_environment(name_); }
    Variable(const Variable&) = delete;
    Variable& operator=(const Variable&) = delete;
    Variable(Variable&&) = delete;
    Variable& operator=(Variable&&) = delete;

private:
    const char* name_;
};

}  // namespace

TEST_CASE("profiling options leave the command line, and the rest stays in order", "[profiling]") {
    CommandLine line{"forge", "--profile=9000", "encode", "in.wav", "--profile-wait=5", "out.ac3",
                     "--profile-remote"};
    profiling::Request request;
    CHECK(profiling::take_arguments(line.argc, line.argv.data(), request).empty());
    CHECK(line.left() == std::vector<std::string>{"forge", "encode", "in.wav", "out.ac3"});
    CHECK(line.argv[static_cast<std::size_t>(line.argc)] == nullptr);
    CHECK(request.on);
    CHECK(request.asked);
    CHECK(request.options.port == 9000);
    CHECK(request.options.allow_remote);
    CHECK(request.wait.count() == 5);
}

TEST_CASE("a command line without profiling options asks for nothing", "[profiling]") {
    CommandLine line{"forge", "encode", "profile", "-p"};
    profiling::Request request;
    CHECK(profiling::take_arguments(line.argc, line.argv.data(), request).empty());
    CHECK(line.left().size() == 4);
    CHECK_FALSE(request.on);
    CHECK_FALSE(request.options.allow_remote);
}

TEST_CASE("a profiling option that is not correct is refused by name", "[profiling]") {
    for (const char* word : {"--profile=0", "--profile=70000", "--profile=x", "--profile=",
                             "--profile-wait=", "--profile-wait=-1", "--profile-wait=99999",
                             "--profiles", "--profile-remote=1"}) {
        CAPTURE(word);
        CommandLine line{"forge", word};
        profiling::Request request;
        CHECK(profiling::take_arguments(line.argc, line.argv.data(), request) == word);
        CHECK_FALSE(request.on);
    }
}

TEST_CASE("the environment asks for profiling, and the command line wins", "[profiling]") {
    const Variable on{"ICLFORGE_PROFILE", "1"};
    const Variable port{"ICLFORGE_PROFILE_PORT", "9100"};
    const Variable wait{"ICLFORGE_PROFILE_WAIT", "3"};
    profiling::Request request = profiling::request_from_environment();
    CHECK(request.on);
    CHECK(request.asked);
    CHECK(request.options.port == 9100);
    CHECK_FALSE(request.options.allow_remote);
    CHECK(request.wait.count() == 3);

    CommandLine line{"forge", "--no-profile"};
    CHECK(profiling::take_arguments(line.argc, line.argv.data(), request).empty());
    CHECK_FALSE(request.on);
}

TEST_CASE("only 1 in the environment lets another computer connect", "[profiling]") {
    for (const char* value : {"0", "yes", ""}) {
        CAPTURE(value);
        const Variable remote{"ICLFORGE_PROFILE_REMOTE", value};
        CHECK_FALSE(profiling::request_from_environment().options.allow_remote);
    }
    const Variable remote{"ICLFORGE_PROFILE_REMOTE", "1"};
    CHECK(profiling::request_from_environment().options.allow_remote);
}

TEST_CASE("ICLFORGE_PROFILE=0 turns off what a Debug build starts by default", "[profiling]") {
    const Variable off{"ICLFORGE_PROFILE", "0"};
    CHECK_FALSE(profiling::request_from_environment().on);
}
