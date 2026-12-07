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
VoidSelfFn gOrigStartMenuOpen = nullptr;
VoidSelfFn gOrigPauseTick     = nullptr;
VoidSelfFn gOrigPauseOpen     = nullptr;
VoidSelfFn gOrigHudTick       = nullptr;

void hookedStartMenuTick(void* self) {
    gLastMainMenuMs.store(nowMs(), std::memory_order_relaxed);
    if (gOrigStartMenuTick) gOrigStartMenuTick(self);
}
void hookedStartMenuOpen(void* self) {
    gLastMainMenuMs.store(nowMs(), std::memory_order_relaxed);
    if (gOrigStartMenuOpen) gOrigStartMenuOpen(self);
}

void hookedPauseTick(void* self) {
    gLastPauseMenuMs.store(nowMs(), std::memory_order_relaxed);
    if (gOrigPauseTick) gOrigPauseTick(self);
}
void hookedPauseOpen(void* self) {
    gLastPauseMenuMs.store(nowMs(), std::memory_order_relaxed);
    if (gOrigPauseOpen) gOrigPauseOpen(self);
}

void hookedHudTick(void* self) {
    auto& eng = ReplayAndroidEngine::instance();
    if (eng.autoRecordOnJoin() && !eng.isRecording()) {
        eng.startRecording();
        eng.setAutoRecordOnJoin(false);
    }
    auto& eng = ReplayAndroidEngine::instance();
    if (eng.isRecording() && !eng.isRecordingPaused()) {
        const uint8_t tickMarker[4] = {0x54, 0x4B, 0x00, 0x01};
        eng.recordPacket(0xFFFF0001, tickMarker, sizeof(tickMarker));
    }
    if (gOrigHudTick) gOrigHudTick(self);
}
} // namespace

bool McpeHooks::isOnMainMenu() {
    return (nowMs() - gLastMainMenuMs.load(std::memory_order_relaxed)) < 500;
}

bool McpeHooks::isOnPauseMenu() {
    return (nowMs() - gLastPauseMenuMs.load(std::memory_order_relaxed)) < 500;
}

bool McpeHooks::installAll() {
    auto& rtti = RuntimeRttiResolver::instance();
    uintptr_t base = rtti.baseAddress();

    auto hookSlot = [&](VTableInfo const& vt, uintptr_t fallbackVtOff, size_t slot, void* hookFn, void** origFn) {
        uintptr_t target = 0;
        if (vt.slots.size() > slot) {
            target = vt.slots[slot];
        } else if (base && fallbackVtOff) {
            target = *reinterpret_cast<uintptr_t*>(base + fallbackVtOff + slot * sizeof(uintptr_t));
        }
        if (target) {
            pl::memory::hook(reinterpret_cast<void*>(target), hookFn, origFn);
        }
    };

    auto startMenu = rtti.findVTable("25StartMenuScreenController");
    hookSlot(startMenu, 0x139909E0, 3, reinterpret_cast<void*>(&hookedStartMenuTick), reinterpret_cast<void**>(&gOrigStartMenuTick));
    hookSlot(startMenu, 0x139909E0, 7, reinterpret_cast<void*>(&hookedStartMenuOpen), reinterpret_cast<void**>(&gOrigStartMenuOpen));

    auto pauseMenu = rtti.findVTable("21PauseScreenController");
    hookSlot(pauseMenu, 0x139A5C20, 3, reinterpret_cast<void*>(&hookedPauseTick), reinterpret_cast<void**>(&gOrigPauseTick));
    hookSlot(pauseMenu, 0x139A5C20, 7, reinterpret_cast<void*>(&hookedPauseOpen), reinterpret_cast<void**>(&gOrigPauseOpen));

    auto hud = rtti.findVTable("19HudScreenController");
    hookSlot(hud, 0x139BC940, 3, reinterpret_cast<void*>(&hookedHudTick), reinterpret_cast<void**>(&gOrigHudTick));

    LOGI("McpeHooks installed (base=0x%lx)", (unsigned long)base);
    return true;
}

} // namespace playback::android
