#include "direct_control.hpp"

#include <jni.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "iclforge/audio/android_controls.hpp"

namespace shield {

using iclforge::audio::PositionSourceError;
using iclforge::objects::oba::ObjectScene;
using iclforge::objects::oba::SceneObject;

std::expected<void, PositionSourceError> DirectControl::start(
    Kind kind, const std::string& id, std::span<const iclforge::objects::oba::Position> positions) {
    stop();
    const std::lock_guard control(control_mutex_);
    std::vector<SceneObject> objects;
    for (const auto& position : positions) {
        objects.push_back({.automation = {{.time_s = 0.0, .position = position, .gain = 1.0}}});
    }
    auto scene = ObjectScene::create(std::move(objects));
    if (!scene) {
        return std::unexpected(PositionSourceError::kDeviceFailed);
    }
    auto session = std::make_unique<Session>(std::move(*scene));
    const auto started = kind == Kind::kMidi ? session->source.start_midi(id, positions)
                                             : session->source.start_game_controller(id, positions);
    if (!started) {
        return started;
    }
    const std::lock_guard lock(mutex_);
    session_ = std::move(session);
    return {};
}

void DirectControl::stop() {
    const std::lock_guard control(control_mutex_);
    std::unique_ptr<Session> ended;
    {
        const std::lock_guard lock(mutex_);
        ended = std::move(session_);
    }
    // The source's thread is joined here, with `mutex_` free: the encode thread has 32 ms for a
    // frame, and a MIDI read may wait longer than that.
}

void DirectControl::apply(std::span<iclforge::objects::oba::ObjectPlacement> placements) {
    const std::lock_guard lock(mutex_);
    if (!session_) {
        return;
    }
    auto& cursor = session_->cursor;
    session_->source.drain_into(cursor, 0.0);
    auto& placed = session_->placed;
    cursor.sample_into(0.0, placed);
    for (std::size_t i = 0; i < std::min(placements.size(), placed.size()); ++i) {
        if (cursor.is_live(i)) {
            placements[i] = placed[i];
        }
    }
}

std::optional<iclforge::audio::PositionSourceStats> DirectControl::stats() const {
    const std::lock_guard lock(mutex_);
    return session_ ? std::optional(session_->source.stats()) : std::nullopt;
}

DirectControl& direct_control() {
    static DirectControl control;
    return control;
}

}  // namespace shield

// --- What ControlInputs.kt and InputController.kt pass on ----------------------------------------

namespace {

std::string text_of(JNIEnv* env, jstring value) {
    const char* const chars = env->GetStringUTFChars(value, nullptr);
    std::string out = chars == nullptr ? "" : chars;
    if (chars != nullptr) {
        env->ReleaseStringUTFChars(value, chars);
    }
    return out;
}

}  // namespace

extern "C" JNIEXPORT void JNICALL Java_com_iclforge_shield_NativeBridge_nativeAddControl(
    JNIEnv* env, jclass /*clazz*/, jboolean midi, jstring id, jstring name) {
    const iclforge::audio::ControlInput input{.id = text_of(env, id), .name = text_of(env, name)};
    if (midi != JNI_FALSE) {
        iclforge::audio::android::add_midi_input(input);
    } else {
        iclforge::audio::android::add_game_controller(input);
    }
}

extern "C" JNIEXPORT void JNICALL Java_com_iclforge_shield_NativeBridge_nativeRemoveControl(
    JNIEnv* env, jclass /*clazz*/, jboolean midi, jstring id) {
    if (midi != JNI_FALSE) {
        iclforge::audio::android::remove_midi_input(text_of(env, id));
    } else {
        iclforge::audio::android::remove_game_controller(text_of(env, id));
    }
}

// id, name, id, name and so on, in the order the devices were added.
extern "C" JNIEXPORT jobjectArray JNICALL Java_com_iclforge_shield_NativeBridge_nativeListControls(
    JNIEnv* env, jclass /*clazz*/, jboolean midi) {
    const auto inputs =
        midi != JNI_FALSE ? iclforge::audio::midi_inputs() : iclforge::audio::game_controllers();
    const jclass string_class = env->FindClass("java/lang/String");
    if (string_class == nullptr) {
        return nullptr;
    }
    const jobjectArray result =
        env->NewObjectArray(static_cast<jsize>(inputs.size() * 2), string_class, nullptr);
    if (result == nullptr) {
        return nullptr;
    }
    jsize at = 0;
    for (const auto& input : inputs) {
        for (const auto& text : {input.id, input.name}) {
            const jstring value = env->NewStringUTF(text.c_str());
            if (value == nullptr) {
                return nullptr;
            }
            env->SetObjectArrayElement(result, at++, value);
            env->DeleteLocalRef(value);
        }
    }
    return result;
}

// MidiReceiver.onSend, on a thread of the MIDI service.
extern "C" JNIEXPORT void JNICALL Java_com_iclforge_shield_NativeBridge_nativeReceiveMidi(
    JNIEnv* env, jclass /*clazz*/, jstring id, jbyteArray bytes, jint offset, jint count) {
    const jsize length = env->GetArrayLength(bytes);
    if (offset < 0 || count <= 0 || offset > length || count > length - offset) {
        return;
    }
    std::vector<std::uint8_t> copy(static_cast<std::size_t>(count));
    env->GetByteArrayRegion(bytes, offset, count, reinterpret_cast<jbyte*>(copy.data()));
    iclforge::audio::android::receive_midi(text_of(env, id), copy);
}

extern "C" JNIEXPORT void JNICALL Java_com_iclforge_shield_NativeBridge_nativeMoveSticks(
    JNIEnv* env, jclass /*clazz*/, jstring id, jfloat left_x, jfloat left_y, jfloat right_y) {
    iclforge::audio::android::move_sticks(text_of(env, id), left_x, left_y, right_y);
}

// `button` is NativeBridge.CONTROL_PREVIOUS, CONTROL_NEXT or CONTROL_RELEASE.
extern "C" JNIEXPORT void JNICALL Java_com_iclforge_shield_NativeBridge_nativePressButton(
    JNIEnv* env, jclass /*clazz*/, jstring id, jint button) {
    using enum iclforge::audio::android::ControllerButton;
    constexpr std::array kButtons{kLeftShoulder, kRightShoulder, kRightFace};
    if (button >= 0 && static_cast<std::size_t>(button) < kButtons.size()) {
        iclforge::audio::android::press_button(text_of(env, id),
                                               kButtons[static_cast<std::size_t>(button)]);
    }
}

extern "C" JNIEXPORT void JNICALL
Java_com_iclforge_shield_NativeBridge_nativeStopDirectControl(JNIEnv* /*env*/, jclass /*clazz*/) {
    shield::direct_control().stop();
}

// Nothing when no source runs. Otherwise: 1 while the device is connected, the object that the
// controller moves (-1 for MIDI), and how many messages have arrived and how many of them meant
// nothing.
extern "C" JNIEXPORT jintArray JNICALL
Java_com_iclforge_shield_NativeBridge_nativeGetDirectControlState(JNIEnv* env, jclass /*clazz*/) {
    const auto stats = shield::direct_control().stats();
    if (!stats) {
        return env->NewIntArray(0);
    }
    const std::array<jint, 4> values{
        stats->connected ? 1 : 0,
        stats->selected_object ? static_cast<jint>(*stats->selected_object) : -1,
        static_cast<jint>(stats->datagrams), static_cast<jint>(stats->messages_dropped)};
    const jintArray result = env->NewIntArray(static_cast<jsize>(values.size()));
    if (result != nullptr) {
        env->SetIntArrayRegion(result, 0, static_cast<jsize>(values.size()), values.data());
    }
    return result;
}
