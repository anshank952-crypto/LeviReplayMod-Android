#pragma once
#include <cstdint>
#include <string>

namespace playback::android {

struct VideoExportSettings {
    std::string outputPath;
    uint32_t    width = 1920;
    uint32_t    height = 1080;
    uint32_t    fps = 60;
    uint32_t    bitrateBps = 20 * 1000 * 1000;
    bool        useHevc = false;
};

class MediaCodecVideoWriter {
public:
    bool open(VideoExportSettings const& settings);
    bool writeRgbaFrame(const uint8_t* rgba, uint32_t srcWidth, uint32_t srcHeight, uint64_t frameIndex);
    void close();

private:
    struct Impl;
    Impl* mImpl = nullptr;
};

} // namespace playback::android
