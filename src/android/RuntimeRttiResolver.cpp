#include "RuntimeRttiResolver.h"
#include <android/log.h>
#include <cstdio>
#include <cstring>
#include <elf.h>
#include <link.h>
#include <vector>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "LeviReplay", __VA_ARGS__)

namespace playback::android {

namespace {
struct SegRange { uintptr_t start = 0, end = 0; };
struct LibRanges {
    uintptr_t base = 0;
    uintptr_t textStart = 0, textEnd = 0;
    std::vector<SegRange> dataSegments;
};

int phdrCallback(struct dl_phdr_info* info, size_t, void* data) {
    if (!info->dlpi_name || !std::strstr(info->dlpi_name, "libminecraftpe.so")) return 0;
    auto* out = static_cast<LibRanges*>(data);
    out->base = info->dlpi_addr;
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const auto& ph = info->dlpi_phdr[i];
        if (ph.p_type != PT_LOAD) continue;
        uintptr_t start = info->dlpi_addr + ph.p_vaddr;
        uintptr_t end   = start + ph.p_memsz;
        if (ph.p_flags & PF_X) {
            out->textStart = start;
            out->textEnd   = end;
        }
        if (ph.p_flags & PF_R) {
            out->dataSegments.push_back({start, end});
        }
    }
    return 1;
}

uintptr_t findBaseFromProcMaps() {
    FILE* fp = std::fopen("/proc/self/maps", "r");
    if (!fp) return 0;
    char line[512];
    uintptr_t lowest = 0;
    while (std::fgets(line, sizeof(line), fp)) {
        if (!std::strstr(line, "libminecraftpe.so")) continue;
        uintptr_t start = 0;
        if (std::sscanf(line, "%lx-", &start) == 1) {
            if (lowest == 0 || start < lowest) lowest = start;
        }
    }
    std::fclose(fp);
    return lowest;
}
} // namespace

RuntimeRttiResolver& RuntimeRttiResolver::instance() {
    static RuntimeRttiResolver inst;
    return inst;
}

bool RuntimeRttiResolver::initialize() {
    LibRanges range{};
    dl_iterate_phdr(phdrCallback, &range);
    if (!range.base) {
        range.base = findBaseFromProcMaps();
    }
    if (!range.base) return false;
    mBase      = range.base;
    mTextStart = range.textStart;
    mTextEnd   = range.textEnd;
    LOGI("Resolved libminecraftpe.so base=0x%lx", (unsigned long)mBase);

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

    std::unordered_map<uintptr_t, std::string> nameAddrToClass;
    for (auto const& seg : range.dataSegments) {
        if (seg.start >= mTextStart && seg.end <= mTextEnd) continue;
        const char* p = reinterpret_cast<const char*>(seg.start);
        size_t lenSeg = seg.end - seg.start;
        for (const char* cls : kClasses) {
            size_t len = std::strlen(cls);
            if (lenSeg <= len + 2) continue;
            const char* cur = p + 1;
            const char* limit = p + lenSeg - len - 1;
            while (cur < limit) {
                const void* hit = memmem(cur, static_cast<size_t>(limit - cur), cls, len);
                if (!hit) break;
                size_t idx = static_cast<size_t>(static_cast<const char*>(hit) - p);
                if (p[idx - 1] == '\0' && p[idx + len] == '\0') {
                    nameAddrToClass[seg.start + idx] = cls;
                    break;
                }
                cur = static_cast<const char*>(hit) + 1;
            }
        }
    }

    std::unordered_map<uintptr_t, std::string> tiToClass;
    for (auto const& seg : range.dataSegments) {
        if (seg.start >= mTextStart && seg.end <= mTextEnd) continue;
        for (uintptr_t p = seg.start; p + 16 <= seg.end; p += sizeof(uintptr_t)) {
            uintptr_t val = *reinterpret_cast<uintptr_t*>(p);
            auto it = nameAddrToClass.find(val);
            if (it != nameAddrToClass.end()) tiToClass[p - sizeof(uintptr_t)] = it->second;
        }
    }

    for (auto const& seg : range.dataSegments) {
        if (seg.start >= mTextStart && seg.end <= mTextEnd) continue;
        for (uintptr_t p = seg.start; p + 16 <= seg.end; p += sizeof(uintptr_t)) {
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
            }
        }
    }
    return true;
}

VTableInfo RuntimeRttiResolver::findVTable(std::string const& mangledRttiName) const {
    auto it = mVTables.find(mangledRttiName);
    return it != mVTables.end() ? it->second : VTableInfo{};
}

uintptr_t RuntimeRttiResolver::findStringXrefFunction(std::string const&) const { return 0; }

} // namespace playback::android
