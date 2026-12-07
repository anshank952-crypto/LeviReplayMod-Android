#include "McpeHooks.h"
#include "EglImGuiHook.h"
#include "ReplayAndroidEngine.h"
#include "RuntimeRttiResolver.h"

#include <android/log.h>
#include <pl/memory/Hook.hpp>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "LeviReplay", __VA_ARGS__)

namespace playback::android {

namespace {
using VoidSelfFn = void (*)(void*);
VoidSelfFn gOrigStartMenuTick = nullptr;
VoidSelfFn gOrigHudTick       = nullptr;

void hookedStartMenuTick(void* self) {
    if (gOrigStartMenuTick) gOrigStartMenuTick(self);
}

void hookedHudTick(void* self) {
    if (gOrigHudTick) gOrigHudTick(self);
}
} // namespace

bool McpeHooks::installAll() {
    auto& rtti = RuntimeRttiResolver::instance();

    auto startMenu = rtti.findVTable("25StartMenuScreenController");
    if (startMenu.slots.size() > 7) {
        pl::memory::hook(reinterpret_cast<void*>(startMenu.slots[7]),
                         reinterpret_cast<void*>(&hookedStartMenuTick),
                         reinterpret_cast<void**>(&gOrigStartMenuTick));
        LOGI("Hooked StartMenuScreenController::tick");
    }

    auto hud = rtti.findVTable("19HudScreenController");
    if (hud.slots.size() > 7) {
        pl::memory::hook(reinterpret_cast<void*>(hud.slots[7]),
                         reinterpret_cast<void*>(&hookedHudTick),
                         reinterpret_cast<void**>(&gOrigHudTick));
        LOGI("Hooked HudScreenController::tick");
    }
    return true;
}

} // namespace playback::android
