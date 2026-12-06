#pragma once
#include <cstdint>
#include <functional>

namespace playback::android {

struct ExportFrameTapConfig {
    bool     active = false;
    uint32_t width = 1920;
    uint32_t height = 1080;
    std::function<void(const uint8_t* rgba, uint32_t w, uint32_t h)> onFrameCaptured;
};

class EglImGuiHook {
public:
    static EglImGuiHook& instance();

    bool install();
    void setReplayBrowserVisible(bool visible) { mBrowserVisible = visible; }
    bool isReplayBrowserVisible() const { return mBrowserVisible; }

    void setEditorVisible(bool visible) { mEditorVisible = visible; }
    bool isEditorVisible() const { return mEditorVisible; }

    void setExportTap(ExportFrameTapConfig cfg) { mExportTap = std::move(cfg); }
    void handleTouch(int action, float x, float y);

private:
    void renderOverlayUI(int fbWidth, int fbHeight);
    bool                 mInitialized = false;
    bool                 mBrowserVisible = false;
    bool                 mEditorVisible = false;
    ExportFrameTapConfig mExportTap;
};

} // namespace playback::android
