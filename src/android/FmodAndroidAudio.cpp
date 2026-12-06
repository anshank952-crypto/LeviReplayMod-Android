#include "FmodAndroidAudio.h"
#include <android/log.h>
#include <dlfcn.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "LeviReplay", __VA_ARGS__)

namespace playback::android {
bool FmodAndroidAudio::install() {
    void* fmod = dlopen("libfmod.so", RTLD_LAZY | RTLD_NOLOAD);
    if (!fmod) fmod = dlopen("libfmod.so", RTLD_LAZY);
    if (!fmod) {
        LOGI("libfmod.so not loaded yet; audio capture deferred");
        return false;
    }
    void* symUpdate = dlsym(fmod, "_ZN4FMOD6System6updateEv");
    void* symPlay   = dlsym(fmod, "_ZN4FMOD6System9playSoundEPNS_5SoundEPNS_12ChannelGroupEbPPNS_7ChannelE");
    LOGI("libfmod.so resolved: update=%p playSound=%p", symUpdate, symPlay);
    return symUpdate != nullptr;
}
} // namespace playback::android
