#include "McpeHooks.h"
#include "EglImGuiHook.h"
#include "ReplayAndroidEngine.h"
#include "RuntimeRttiResolver.h"

#include <android/log.h>
#include <functional>
#include <pl/memory/Hook.hpp>
#include <string>
#include <unordered_set>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "LeviReplay", __VA_ARGS__)

namespace playback::android {

namespace {
// Verified MCPE 1.26.66.1 offsets relative to libminecraftpe.so base
constexpr uintptr_t kOffGetNameId                   = 0x0E830540;
constexpr uintptr_t kOffRegisterButtonPressedHandler = 0x0E82FEAC;

using GetNameIdFn = uint32_t (*)(void* ctrl, std::string const& name);
using ButtonHandlerFn = std::function<int(void* propertyBag)>;
using RegBtnFn = void (*)(void* ctrl, uint32_t id, ButtonHandlerFn handler);

GetNameIdFn gGetNameId = nullptr;
RegBtnFn    gOrigRegBtn = nullptr;
uint32_t    gMenuPlayId = 0;
uint32_t    gReplayBtnId = 0;
std::unordered_set<void*> gRegisteredCtrls;

void hookedRegisterButton(void* ctrl, uint32_t id, ButtonHandlerFn handler) {
    gOrigRegBtn(ctrl, id, std::move(handler));
    if (gGetNameId && gMenuPlayId == 0) {
        gMenuPlayId   = gGetNameId(ctrl, "button.menu_play");
        gReplayBtnId  = gGetNameId(ctrl, "button.playback_open_replays");
    }
    if (id == gMenuPlayId && gReplayBtnId != 0 && gRegisteredCtrls.insert(ctrl).second) {
        LOGI("Injecting native Main Menu Replays button handler on ctrl=%p", ctrl);
        gOrigRegBtn(ctrl, gReplayBtnId, [](void*) -> int {
            ReplayAndroidEngine::instance().refreshReplays();
            EglImGuiHook::instance().setReplayBrowserVisible(true);
            return 0x3; // ViewRequest::ConsumeEvent | DelayedFocusRefresh
        });
    }
}

using VoidSelfFn = void (*)(void*);
VoidSelfFn gOrigHudTick = nullptr;
void hookedHudTick(void* self) {
    if (gOrigHudTick) gOrigHudTick(self);
}
} // namespace

bool McpeHooks::installAll() {
    auto& rtti = RuntimeRttiResolver::instance();
    uintptr_t base = rtti.baseAddress();

    if (base) {
        gGetNameId = reinterpret_cast<GetNameIdFn>(base + kOffGetNameId);
        pl::memory::hook(reinterpret_cast<void*>(base + kOffRegisterButtonPressedHandler),
                         reinterpret_cast<void*>(&hookedRegisterButton),
                         reinterpret_cast<void**>(&gOrigRegBtn));
        LOGI("Hooked MinecraftScreenController::registerButtonPressedHandler @ base+0x%lx",
             (unsigned long)kOffRegisterButtonPressedHandler);
    }

    auto hud = rtti.findVTable("19HudScreenController");
    if (hud.slots.size() > 7) {
        pl::memory::hook(reinterpret_cast<void*>(hud.slots[7]),
                         reinterpret_cast<void*>(&hookedHudTick),
                         reinterpret_cast<void**>(&gOrigHudTick));
    }
    return true;
}

} // namespace playback::android
