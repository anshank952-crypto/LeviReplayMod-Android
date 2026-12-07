#include "android/EglImGuiHook.h"
#include "android/FmodAndroidAudio.h"
#include "android/McpeHooks.h"
#include "android/RuntimeRttiResolver.h"

#include <android/log.h>
#include <chrono>
#include <thread>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "LeviReplay", __VA_ARGS__)

namespace {

void initReplayModThread() {
    LOGI("LeviReplayMod initializing...");
    // Hook EGL + Touch IMMEDIATELY (0ms) so UI always renders
    playback::android::EglImGuiHook::instance().install();

    auto& rtti = playback::android::RuntimeRttiResolver::instance();
    for (int i = 0; i < 40; ++i) {
        if (rtti.initialize()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    playback::android::FmodAndroidAudio::install();
    playback::android::McpeHooks::installAll();
    LOGI("LeviReplayMod hooks installed!");
}

__attribute__((constructor)) void leviReplayEntry() {
    std::thread(initReplayModThread).detach();
}

} // namespace
