#include "McpeHooks.h"
#include "EglImGuiHook.h"
#include "ReplayAndroidEngine.h"
#include "RuntimeRttiResolver.h"

#include <android/log.h>
#include <atomic>
#include <chrono>
#include <pl/memory/Hook.hpp>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "LeviReplay", __VA_ARGS__)

namespace playback::android {

namespace {
std::atomic<uint64_t> gLastMainMenuMs{0};
std::atomic<uint64_t> gLastPauseMenuMs{0};

uint64_t nowMs() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

using VoidSelfFn = void (*)(void*);
VoidSelfFn gOrigStartMenuTick = nullptr;
VoidSelfFn gOrigPauseTick     = nullptr;
VoidSelfFn gOrigHudTick       = nullptr;

void hookedStartMenuTick(void* self) {
    gLastMainMenuMs.store(nowMs(), std::memory_order_relaxed);
    if (gOrigStartMenuTick) gOrigStartMenuTick(self);
}

void hookedPauseTick(void* self) {
    gLastPauseMenuMs.store(nowMs(), std::memory_order_relaxed);
    if (gOrigPauseTick) gOrigPauseTick(self);
}

void hookedHudTick(void* self) {
    if (gOrigHudTick) gOrigHudTick(self);
}
} // namespace

bool McpeHooks::isOnMainMenu() {
    return (nowMs() - gLastMainMenuMs.load(std::memory_order_relaxed)) < 300;
}

bool McpeHooks::isOnPauseMenu() {
    return (nowMs() - gLastPauseMenuMs.load(std::memory_order_relaxed)) < 300;
}

bool McpeHooks::installAll() {
    auto& rtti = RuntimeRttiResolver::instance();

    auto startMenu = rtti.findVTable("25StartMenuScreenController");
    if (startMenu.slots.size() > 7) {
        pl::memory::hook(reinterpret_cast<void*>(startMenu.slots[7]),
                         reinterpret_cast<void*>(&hookedStartMenuTick),
                         reinterpret_cast<void**>(&gOrigStartMenuTick));
        LOGI("Hooked StartMenuScreenController::tick");
    }

    auto pauseMenu = rtti.findVTable("21PauseScreenController");
    if (pauseMenu.slots.size() > 7) {
        pl::memory::hook(reinterpret_cast<void*>(pauseMenu.slots[7]),
                         reinterpret_cast<void*>(&hookedPauseTick),
                         reinterpret_cast<void**>(&gOrigPauseTick));
        LOGI("Hooked PauseScreenController::tick");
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
