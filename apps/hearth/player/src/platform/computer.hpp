#pragma once

#include <filesystem>
#include <string>

// What hearth-player asks of the operating system beside its audio and its network: one
// platform/<os>/computer.cpp each for Windows, macOS and the other POSIX systems, which the build
// chooses.

namespace iclforge::inline v1::hearth::player::platform {

// The computer's name on its network without a domain; empty when it has none.
[[nodiscard]] std::string computer_name();
// Where this user's programs keep their data.
[[nodiscard]] std::filesystem::path data_directory();
// Makes the console take UTF-8 text and the escape sequences the live lyrics are drawn with. False
// when standard output is not a console, or is one that takes no escape sequences.
bool prepare_console();

}  // namespace iclforge::hearth::player::platform
