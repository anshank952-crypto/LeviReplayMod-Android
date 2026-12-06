#include "RuntimeRttiResolver.h"
#include <android/log.h>
#include <cstring>
#include <elf.h>
#include <link.h>
#include <string_view>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "LeviReplay", __VA_ARGS__)

namespace playback::android {

namespace {
struct LibRange {
    uintptr_t base = 0;
    uintptr_t textStart = 0, textEnd = 0;
    uintptr_t roStart = 0, roEnd = 0;
    uintptr_t dataRelStart = 0, dataRelEnd = 0;
};

int phdrCallback(struct dl_phdr_info* info, size_t, void* data) {
    if (!info->dlpi_name || !std::strstr(info->dlpi_name, "libminecraftpe.so")) return 0;
    auto* out = static_cast<LibRange*>(data);
    out->base = info->dlpi_addr;
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const auto& ph = info->dlpi_phdr[i];
        if (ph.p_type != PT_LOAD) continue;
        uintptr_t start = info->dlpi_addr + ph.p_vaddr;
        uintptr_t end   = start + ph.p_memsz;
        if (ph.p_flags & PF_X) {
            out->textStart = start;
            out->textEnd   = end;
        } else if ((ph.p_flags & PF_R) && !(ph.p_flags & PF_W)) {
            out->roStart = start;
            out->roEnd   = end;
        } else if (ph.p_flags & PF_W) {
            out->dataRelStart = start;
            out->dataRelEnd   = end;
        }
    }
    return 1;
}
} // namespace

RuntimeRttiResolver& RuntimeRttiResolver::instance() {
    static RuntimeRttiResolver inst;
    return inst;
}

bool RuntimeRttiResolver::initialize() {
    LibRange range{};
    dl_iterate_phdr(phdrCallback, &range);
    if (!range.base) {
        LOGI("libminecraftpe.so not found in dl_iterate_phdr");
        return false;
    }
    mBase      = range.base;
    mTextStart = range.textStart;
    mTextEnd   = range.textEnd;
    LOGI("Resolved libminecraftpe.so base=0x%lx text=[0x%lx, 0x%lx)",
         (unsigned long)mBase, (unsigned long)mTextStart, (unsigned long)mTextEnd);

    // Target RTTI names verified against MCPE 1.26.66.1 & cross-version compatible
    static constexpr const char* kClasses[] = {
        "25StartMenuScreenController", "24MainMenuScreenController",
        "21PauseScreenController", "19HudScreenController",
        "16InGamePlayScreen", "14ClientInstance", "13MinecraftGame",
        "20ClientNetworkHandler", "26LegacyClientNetworkHandler",
        "19LevelRendererPlayer", "19LevelRendererCamera",
        "18ItemInHandRenderer", "19HudVignetteRenderer",
        "21ActorRenderDispatcher", "16VanillaCameraAPI",
        "7Weather", "15TheEndDimension", "17LevelSoundManager"
    };

    if (range.roStart && range.dataRelStart) {
        const char* ro = reinterpret_cast<const char*>(range.roStart);
        size_t roLen   = range.roEnd - range.roStart;

        std::unordered_map<uintptr_t, std::string> nameAddrToClass;
        for (const char* cls : kClasses) {
            size_t len = std::strlen(cls);
            for (size_t i = 1; i + len + 1 < roLen; ++i) {
                if (ro[i - 1] == '\0' && ro[i + len] == '\0' && std::memcmp(ro + i, cls, len) == 0) {
                    nameAddrToClass[range.roStart + i] = cls;
                    break;
                }
            }
        }

        // Scan relocated memory for typeinfo -> name pointer (at +8), then vtable -> typeinfo (at -8)
        std::unordered_map<uintptr_t, std::string> tiToClass;
        auto scanPtrs = [&](uintptr_t start, uintptr_t end) {
            for (uintptr_t p = start; p + 16 <= end; p += sizeof(uintptr_t)) {
                uintptr_t val = *reinterpret_cast<uintptr_t*>(p);
                auto it = nameAddrToClass.find(val);
                if (it != nameAddrToClass.end()) {
                    tiToClass[p - sizeof(uintptr_t)] = it->second;
                }
            }
        };
        scanPtrs(range.roStart, range.roEnd);
        scanPtrs(range.dataRelStart, range.dataRelEnd);

        for (uintptr_t p = range.dataRelStart; p + 16 <= range.dataRelEnd; p += sizeof(uintptr_t)) {
            uintptr_t val = *reinterpret_cast<uintptr_t*>(p);
            auto it = tiToClass.find(val);
            if (it == tiToClass.end()) continue;
            VTableInfo vt{};
            vt.vtableAddr = p + sizeof(uintptr_t);
            for (int slot = 0; slot < 48; ++slot) {
                uintptr_t fn = *reinterpret_cast<uintptr_t*>(vt.vtableAddr + slot * sizeof(uintptr_t));
                if (fn < mTextStart || fn >= mTextEnd) break;
                vt.slots.push_back(fn);
            }
            if (!vt.slots.empty() && mVTables.find(it->second) == mVTables.end()) {
                mVTables[it->second] = std::move(vt);
                LOGI("RTTI VTable [%s] -> 0x%lx (%zu slots)",
                     it->second.c_str(), (unsigned long)(vt.vtableAddr - mBase), mVTables[it->second].slots.size());
            }
        }
    }
    return true;
}

VTableInfo RuntimeRttiResolver::findVTable(std::string const& mangledRttiName) const {
    auto it = mVTables.find(mangledRttiName);
    return it != mVTables.end() ? it->second : VTableInfo{};
}

uintptr_t RuntimeRttiResolver::findStringXrefFunction(std::string const&) const {
    return 0; // Optional AOB / ADRP+ADD runtime fallback
}

} // namespace playback::android
