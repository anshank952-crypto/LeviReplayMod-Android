#include "android/EglImGuiHook.h"
#include "android/FmodAndroidAudio.h"
#include "android/McpeHooks.h"
#include "android/RuntimeRttiResolver.h"

#include <android/log.h>
#include <pl/Input.hpp>
#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "LeviReplay", __VA_ARGS__)

namespace {
class LeviReplayMod {
public:
    void onLoad() {
        LOGI("LeviReplayMod loading on Android (LeviLauncher)...");
        playback::android::RuntimeRttiResolver::instance().initialize();
        playback::android::EglImGuiHook::instance().install();
        playback::android::FmodAndroidAudio::install();
        playback::android::McpeHooks::installAll();

        // Register LeviLauncher quick toggle fallback in case Main Menu JSON UI is overridden
        pl::ModMenu::registerToggle("Open Replay Browser", false, [](bool enabled) {
            playback::android::EglImGuiHook::instance().setReplayBrowserVisible(enabled);
        });
        pl::ModMenu::registerToggle("Open Replay Editor", false, [](bool enabled) {
            playback::android::EglImGuiHook::instance().setEditorVisible(enabled);
        });
    }
};

LeviReplayMod gMod;
} // namespace

PL_REGISTER_MOD("levireplay", gMod.onLoad());
