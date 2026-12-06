#include "McpeHooks.h"
#include "EglImGuiHook.h"
#include "ReplayAndroidEngine.h"
#include "RuntimeRttiResolver.h"

#include <android/log.h>
#include <pl/memory/Hook.hpp>
#include <pl/memory/Signature.hpp>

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

    // 1. RTTI VTable hooks (version-agnostic across MCPE updates)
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

    // 2. Verified 1.26.66.1 ARM64 AOB signatures (optional cross-version resolution)
    // ScreenView::_handlePointerLocation: 08 04 40 F9 00 29 40 F9 ?? ?? ?? ?? 28 04 40 F9
    // Packet::readNoHeader: F4 4F 13 A9 FD 03 04 91 54 D0 3B D5 F3 03 00 AA
    // LevelRendererPlayer::bobView: 80 00 00 B4 08 00 40 F9 08 05 40 F9 00 01 3F D6
    // GraphicsMode toggle xref: 48 ?? ?? ?? E1 03 1F 2A ?? ?? ?? ?? F6 03 00 2A

    return true;
}

} // namespace playback::android
