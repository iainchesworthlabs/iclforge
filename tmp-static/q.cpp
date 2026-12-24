#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <QGuiApplication>
#include <format>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
static std::map<std::string, std::unique_ptr<std::string>> g = [] {
    std::map<std::string, std::unique_ptr<std::string>> m;
    m.emplace("first long key, longer than the small string", std::make_unique<std::string>("value"));
    return m;
}();
int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    AudioComponentDescription d{kAudioUnitType_Output, kAudioUnitSubType_HALOutput, 0, 0, 0};
    AudioComponent c = AudioComponentFindNext(nullptr, &d);
    std::jthread t{[] { std::cout << std::format("{:.3f}\n", 1.5); }};
    t.join();
    try { (void)std::stoi("x"); } catch (const std::exception& e) { std::cout << e.what() << '\n'; }
    std::cout << app.platformName().toStdString() << ' ' << (c != nullptr) << ' ' << g.size() << '\n';
}
