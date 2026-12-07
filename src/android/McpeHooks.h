#pragma once
namespace playback::android {
class McpeHooks {
public:
    static bool installAll();
    static bool isOnMainMenu();
    static bool isOnPauseMenu();
};
} // namespace playback::android
