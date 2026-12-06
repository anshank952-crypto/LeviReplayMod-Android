#include "EglImGuiHook.h"
#include "MediaCodecVideoWriter.h"
#include "ReplayAndroidEngine.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/log.h>
#include <dlfcn.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <pl/memory/Hook.hpp>
#include <vector>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "LeviReplay", __VA_ARGS__)

namespace playback::android {

using EglSwapBuffersFn = EGLBoolean (*)(EGLDisplay, EGLSurface);
static EglSwapBuffersFn gOrigEglSwapBuffers = nullptr;

// GameActivity MotionEvent hook (works across GameActivity 1.x / 2.x / 3.x on ARM64)
using GameActivityMotionFromJavaFn = bool (*)(void*, void*, void*, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t,
                                              uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
using GetAxisValueFn = float (*)(const void* pointerAxes, int32_t axis);

static GameActivityMotionFromJavaFn gOrigMotionFromJava = nullptr;
static GetAxisValueFn               gGetAxisValue       = nullptr;

static bool hookedMotionFromJava(void* env, void* motionEvent, void* outEvent,
                                 uintptr_t a3, uintptr_t a4, uintptr_t a5, uintptr_t a6, uintptr_t a7,
                                 uintptr_t a8, uintptr_t a9, uintptr_t a10, uintptr_t a11, uintptr_t a12,
                                 uintptr_t a13, uintptr_t a14, uintptr_t a15) {
    bool ok = gOrigMotionFromJava(env, motionEvent, outEvent, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15);
    if (!ok || !outEvent) return ok;

    // GameActivityMotionEvent: action at +8 (int32), pointers[0] at +60 or +64
    int32_t rawAction = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(outEvent) + 8);
    int32_t action    = rawAction & 0xFF; // 0=DOWN, 1=UP, 2=MOVE

    float x = 0.0f, y = 0.0f;
    if (gGetAxisValue) {
        // pointers[0] starts at offset 60 (4-byte aligned) in GameActivityMotionEvent
        const void* ptr0 = reinterpret_cast<const uint8_t*>(outEvent) + 60;
        x = gGetAxisValue(ptr0, 0); // AMOTION_EVENT_AXIS_X
        y = gGetAxisValue(ptr0, 1); // AMOTION_EVENT_AXIS_Y
    }

    auto& ui = EglImGuiHook::instance();
    ui.handleTouch(action, x, y);

    // Block touch from reaching Minecraft behind Replay Browser / Editor
    if (ui.isReplayBrowserVisible() || ui.isEditorVisible()) {
        return false;
    }
    return true;
}

static EGLBoolean hookedEglSwapBuffers(EGLDisplay dpy, EGLSurface surface) {
    EGLint w = 0, h = 0;
    eglQuerySurface(dpy, surface, EGL_WIDTH, &w);
    eglQuerySurface(dpy, surface, EGL_HEIGHT, &h);
    EglImGuiHook::instance().renderOverlayUI(w, h);
    return gOrigEglSwapBuffers(dpy, surface);
}

EglImGuiHook& EglImGuiHook::instance() {
    static EglImGuiHook inst;
    return inst;
}

bool EglImGuiHook::install() {
    void* sym = dlsym(RTLD_DEFAULT, "eglSwapBuffers");
    if (!sym) {
        void* egl = dlopen("libEGL.so", RTLD_LAZY);
        if (egl) sym = dlsym(egl, "eglSwapBuffers");
    }
    if (!sym) return false;
    pl::memory::hook(sym, reinterpret_cast<void*>(&hookedEglSwapBuffers),
                     reinterpret_cast<void**>(&gOrigEglSwapBuffers));

    void* mcpe = dlopen("libminecraftpe.so", RTLD_NOLOAD);
    if (!mcpe) mcpe = RTLD_DEFAULT;
    void* motionSym = dlsym(mcpe, "GameActivityMotionEvent_fromJava");
    gGetAxisValue   = reinterpret_cast<GetAxisValueFn>(dlsym(mcpe, "GameActivityPointerAxes_getAxisValue"));
    if (motionSym) {
        pl::memory::hook(motionSym, reinterpret_cast<void*>(&hookedMotionFromJava),
                         reinterpret_cast<void**>(&gOrigMotionFromJava));
        LOGI("Hooked GameActivityMotionEvent_fromJava (getAxisValue=%p)", gGetAxisValue);
    }
    LOGI("Hooked eglSwapBuffers for Android ImGui + Export FrameTap");
    return true;
}

void EglImGuiHook::handleTouch(int action, float x, float y) {
    if (!mInitialized) return;
    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(x, y);
    if (action == 0 || action == 5) { // DOWN / POINTER_DOWN
        io.AddMouseButtonEvent(0, true);
    } else if (action == 1 || action == 6 || action == 3) { // UP / POINTER_UP / CANCEL
        io.AddMouseButtonEvent(0, false);
    }
}

void EglImGuiHook::renderOverlayUI(int fbWidth, int fbHeight) {
    if (fbWidth <= 0 || fbHeight <= 0) return;
    auto& engine = ReplayAndroidEngine::instance();

    if (mExportTap.active && mExportTap.onFrameCaptured) {
        std::vector<uint8_t> rgba(static_cast<size_t>(fbWidth) * fbHeight * 4);
        glReadPixels(0, 0, fbWidth, fbHeight, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        mExportTap.onFrameCaptured(rgba.data(), static_cast<uint32_t>(fbWidth), static_cast<uint32_t>(fbHeight));
    }

    if (!mBrowserVisible && !mEditorVisible) {
        // Still render floating Replays/Rec pill
    }

    if (!mInitialized) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_IsTouchScreen;
        ImGui::StyleColorsDark();
        ImGui::GetStyle().ScaleAllSizes(2.5f);
        io.FontGlobalScale = 2.2f;
        ImGui_ImplOpenGL3_Init("#version 300 es");
        engine.refreshReplays();
        mInitialized = true;
    }

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(fbWidth), static_cast<float>(fbHeight));
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    if (!mBrowserVisible && !mEditorVisible) {
        ImGui::SetNextWindowPos(ImVec2(24.0f, 24.0f), ImGuiCond_FirstUseEver);
        ImGui::Begin("##ReplayPill", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
        if (ImGui::Button("  Replays  ", ImVec2(0, 64))) {
            engine.refreshReplays();
            mBrowserVisible = true;
        }
        ImGui::SameLine();
        if (engine.isRecording()) {
            if (ImGui::Button("  Stop Rec  ", ImVec2(0, 64))) engine.stopRecording();
        } else {
            if (ImGui::Button("  Rec  ", ImVec2(0, 64))) engine.startRecording();
        }
        ImGui::End();
    }

    if (mBrowserVisible) {
        ImGui::SetNextWindowSize(ImVec2(fbWidth * 0.86f, fbHeight * 0.82f), ImGuiCond_Always);
        ImGui::SetNextWindowPos(ImVec2(fbWidth * 0.5f, fbHeight * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("Replay Browser - LeviReplay", &mBrowserVisible)) {
            static int selectedIdx = -1;
            static char renameBuf[128] = {};
            if (ImGui::Button("Refresh")) engine.refreshReplays();
            ImGui::SameLine();
            if (ImGui::Button("Close")) mBrowserVisible = false;
            ImGui::Separator();

            auto const& list = engine.replays();
            ImGui::BeginChild("ReplayList", ImVec2(0, fbHeight * 0.45f), true);
            for (int i = 0; i < static_cast<int>(list.size()); ++i) {
                bool sel = (selectedIdx == i);
                std::string label = list[i].name + " (" + std::to_string(list[i].sizeBytes / 1024) + " KB)";
                if (ImGui::Selectable(label.c_str(), sel)) selectedIdx = i;
            }
            ImGui::EndChild();

            if (selectedIdx >= 0 && selectedIdx < static_cast<int>(list.size())) {
                if (ImGui::Button("Edit in Replay Editor")) {
                    engine.openReplay(list[selectedIdx].path);
                    mBrowserVisible = false;
                    mEditorVisible = true;
                }
                ImGui::SameLine();
                if (ImGui::Button("Delete")) {
                    engine.deleteReplay(list[selectedIdx].path);
                    selectedIdx = -1;
                }
                ImGui::InputText("Rename", renameBuf, sizeof(renameBuf));
                ImGui::SameLine();
                if (ImGui::Button("Apply Rename") && renameBuf[0] != '\0') {
                    engine.renameReplay(list[selectedIdx].path, renameBuf);
                    renameBuf[0] = '\0';
                }
            }
        }
        ImGui::End();
    }

    if (mEditorVisible) {
        auto& st = engine.state();
        if (st.playing) {
            st.playheadSec += ImGui::GetIO().DeltaTime * st.speed;
            if (st.playheadSec > st.durationSec) { st.playheadSec = st.durationSec; st.playing = false; }
        }

        ImGui::SetNextWindowSize(ImVec2(fbWidth * 0.96f, fbHeight * 0.48f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(fbWidth * 0.02f, fbHeight * 0.50f), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("LeviReplay Advanced Editor", &mEditorVisible)) {
            if (ImGui::Button(st.playing ? "Pause" : "Play")) st.playing = !st.playing;
            ImGui::SameLine();
            if (ImGui::Button("<< -5s")) st.playheadSec = std::max(0.0f, st.playheadSec - 5.0f);
            ImGui::SameLine();
            if (ImGui::Button("+5s >>")) st.playheadSec = std::min(st.durationSec, st.playheadSec + 5.0f);
            ImGui::SameLine();
            if (ImGui::Button("Undo") && engine.canUndo()) engine.undo();
            ImGui::SameLine();
            if (ImGui::Button("Redo") && engine.canRedo()) engine.redo();

            ImGui::SliderFloat("Timeline (s)", &st.playheadSec, 0.0f, st.durationSec);
            ImGui::SliderFloat("Speed", &st.speed, 0.1f, 8.0f);
            ImGui::SliderFloat("Track Zoom", &st.timelineZoom, 0.5f, 5.0f);

            if (ImGui::BeginTabBar("EditorTabs")) {
                if (ImGui::BeginTabItem("Camera & Keyframes")) {
                    static int interpIdx = 0;
                    static float kfFov = 70.0f, kfRoll = 0.0f;
                    const char* interps[] = {"Smooth", "Linear", "Ease", "Hold", "Hermite", "Cubic Bezier"};
                    ImGui::Combo("Interpolation", &interpIdx, interps, 6);
                    ImGui::SliderFloat("FOV", &kfFov, 30.0f, 120.0f);
                    ImGui::SliderFloat("Roll", &kfRoll, -180.0f, 180.0f);
                    if (ImGui::Button("+ Add Keyframe")) {
                        CameraKeyframe kf{};
                        kf.timeSec = st.playheadSec;
                        kf.fov     = kfFov;
                        kf.roll    = kfRoll;
                        kf.interp  = static_cast<InterpType>(interpIdx);
                        engine.addKeyframeAtPlayhead(kf);
                    }
                    for (size_t i = 0; i < st.keyframes.size(); ++i) {
                        ImGui::Text("KF#%zu @ %.2fs (%s)", i, st.keyframes[i].timeSec, interps[static_cast<int>(st.keyframes[i].interp)]);
                        ImGui::SameLine();
                        std::string delId = "X##kf" + std::to_string(i);
                        if (ImGui::SmallButton(delId.c_str())) { engine.removeKeyframe(i); break; }
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Shaders & POV")) {
                    ImGui::Checkbox("Activate Shaders / Vibrant Visuals", &st.visuals.shadersActive);
                    const char* povs[] = {"Camera Path", "Recorder POV", "Entity / Player POV"};
                    ImGui::Combo("View POV", &st.visuals.povMode, povs, 3);
                    ImGui::Checkbox("Recorded HUD", &st.visuals.showRecordedHud);
                    ImGui::SameLine();
                    ImGui::Checkbox("Held Maps", &st.visuals.showHeldMaps);
                    ImGui::Checkbox("View Bobbing", &st.visuals.viewBobbing);
                    ImGui::SameLine();
                    ImGui::Checkbox("Portal / Sleep FX", &st.visuals.portalEffect);
                    ImGui::Checkbox("Override Time of Day", &st.visuals.overrideTime);
                    if (st.visuals.overrideTime) ImGui::SliderFloat("Time", &st.visuals.timeOfDay, 0.0f, 1.0f);
                    ImGui::Checkbox("Override Rain", &st.visuals.overrideWeather);
                    if (st.visuals.overrideWeather) ImGui::SliderFloat("Rain", &st.visuals.rainLevel, 0.0f, 1.0f);
                    if (ImGui::Button("Save Project")) engine.saveProject();
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Export MP4")) {
                    static int fps = 60, width = 1920, height = 1080, bitrateMbps = 20;
                    static bool useHevc = false;
                    ImGui::InputInt("FPS", &fps);
                    ImGui::InputInt("Width", &width);
                    ImGui::InputInt("Height", &height);
                    ImGui::InputInt("Bitrate (Mbps)", &bitrateMbps);
                    ImGui::Checkbox("H.265 (HEVC)", &useHevc);
                    if (!engine.isExporting()) {
                        if (ImGui::Button("Start Export")) {
                            VideoExportSettings cfg{};
                            cfg.fps        = static_cast<uint32_t>(std::max(1, fps));
                            cfg.width      = static_cast<uint32_t>(std::max(128, width));
                            cfg.height     = static_cast<uint32_t>(std::max(128, height));
                            cfg.bitrateBps = static_cast<uint32_t>(std::max(1, bitrateMbps)) * 1000000U;
                            cfg.useHevc    = useHevc;
                            engine.startExport(cfg);
                        }
                    } else {
                        ImGui::ProgressBar(engine.exportProgress());
                        if (ImGui::Button("Cancel Export")) engine.stopExport();
                    }
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        ImGui::End();
    }

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

} // namespace playback::android
