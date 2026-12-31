#include "platform/computer.hpp"

#include <windows.h>

#include <cstdlib>
#include <filesystem>
#include <string>

namespace iclforge::inline v1::hearth::player::platform {

std::string computer_name() {
    const char* const name = std::getenv("COMPUTERNAME");
    return name != nullptr ? std::string(name) : std::string();
}

std::filesystem::path data_directory() {
    if (const wchar_t* const local = _wgetenv(L"LOCALAPPDATA");
        local != nullptr && *local != L'\0') {
        return local;
    }
    return std::filesystem::current_path();
}

bool prepare_console() {
    HANDLE const output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (output == INVALID_HANDLE_VALUE || output == nullptr || GetConsoleMode(output, &mode) == 0) {
        return false;
    }
    SetConsoleOutputCP(CP_UTF8);
    return SetConsoleMode(output, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
}

}  // namespace iclforge::hearth::player::platform
