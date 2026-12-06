#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace playback::android {

struct VTableInfo {
    uintptr_t              vtableAddr = 0;
    std::vector<uintptr_t> slots;
};

class RuntimeRttiResolver {
public:
    static RuntimeRttiResolver& instance();

    // Scans loaded libminecraftpe.so in memory (via dl_iterate_phdr) to resolve
    // base address, .rodata RTTI names, and .data.rel.ro VTables across any MCPE version.
    bool initialize();

    uintptr_t baseAddress() const { return mBase; }
    VTableInfo findVTable(std::string const& mangledRttiName) const;
    uintptr_t  findStringXrefFunction(std::string const& literal) const;

private:
    uintptr_t mBase = 0;
    uintptr_t mTextStart = 0;
    uintptr_t mTextEnd = 0;
    std::unordered_map<std::string, VTableInfo> mVTables;
};

} // namespace playback::android
