#include "EglImGuiHook.h"
#include "McpeHooks.h"
#include "MediaCodecVideoWriter.h"
#include "ReplayAndroidEngine.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/log.h>
#include <atomic>
#include <dlfcn.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <pl/memory/Hook.hpp>
#include <vector>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "LeviReplay", __VA_ARGS__)

namespace playback::android {

using EglSwapBuffersFn = EGLBoolean (*)(EGLDisplay, EGLSurface);
static EglSwapBuffersFn gOrigEglSwapBuffers = nullptr;

using GameActivityMotionFromJavaFn = bool (*)(void*, void*, void*, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t,
                                              uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
using GetAxisValueFn = float (*)(const void* pointerAxes, int32_t axis);

static GameActivityMotionFromJavaFn gOrigMotionFromJava = nullptr;
static GetAxisValueFn               gGetAxisValue       = nullptr;

static std::atomic<int>   gFbWidth{1280};
static std::atomic<int>   gFbHeight{720};
static std::atomic<float> gLastTx{0}, gLastTy{0};
static std::atomic<int>   gLastTAct{-1}, gTouchCount{0};
static ImVec2 gPauseBarMin{0, 0};
static ImVec2 gPauseBarMax{0, 0};

static bool hookedMotionFromJava(void* env, void* motionEvent, void* outEvent,
                                 uintptr_t a3, uintptr_t a4, uintptr_t a5, uintptr_t a6, uintptr_t a7,
                                 uintptr_t a8, uintptr_t a9, uintptr_t a10, uintptr_t a11, uintptr_t a12,
                                 uintptr_t a13, uintptr_t a14, uintptr_t a15) {
    bool ok = gOrigMotionFromJava(env, motionEvent, outEvent, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15);
    if (!ok || !outEvent) return ok;

    const uint8_t* evBytes = reinterpret_cast<const uint8_t*>(outEvent);
    int32_t rawAction = *reinterpret_cast<const int32_t*>(evBytes + 8);
    int32_t act = rawAction & 0xFF;

    float x = 0.0f, y = 0.0f;
    if (gGetAxisValue) {
        x = gGetAxisValue(evBytes + 64, 0);
        y = gGetAxisValue(evBytes + 64, 1);
        if (x == 0.0f && y == 0.0f) {
            x = gGetAxisValue(evBytes + 60, 0);
            y = gGetAxisValue(evBytes + 60, 1);
        }
    }

    gLastTx.store(x, std::memory_order_relaxed);
    gLastTy.store(y, std::memory_order_relaxed);
    gLastTAct.store(act, std::memory_order_relaxed);
    gTouchCount.fetch_add(1, std::memory_order_relaxed);

    auto& ui = EglImGuiHook::instance();
    if (ui.isReplayBrowserVisible() || ui.isEditorVisible()) {
        ui.handleTouch(act, x, y);
        return false;
    }

    if (McpeHooks::isOnMainMenu()) {
        float w = static_cast<float>(gFbWidth.load(std::memory_order_relaxed));
        float h = static_cast<float>(gFbHeight.load(std::memory_order_relaxed));
        if (w > 0 && h > 0 && x >= w * 0.33f && x <= w * 0.67f && y >= h * 0.45f && y <= h * 0.58f) {
            if (act == 1 || act == 6) {
                ReplayAndroidEngine::instance().refreshReplays();
                ui.setReplayBrowserVisible(true);
            }
            return false;
        }
    }

    if (McpeHooks::isOnPauseMenu()) {
        if (x >= gPauseBarMin.x && x <= gPauseBarMax.x && y >= gPauseBarMin.y && y <= gPauseBarMax.y) {
            ui.handleTouch(act, x, y);
            return false;
        }
    }
    return true;
}

static EGLBoolean hookedEglSwapBuffers(EGLDisplay dpy, EGLSurface surface) {
    EGLint w = 0, h = 0;
    eglQuerySurface(dpy, surface, EGL_WIDTH, &w);
    eglQuerySurface(dpy, surface, EGL_HEIGHT, &h);
    gFbWidth.store(w, std::memory_order_relaxed);
    gFbHeight.store(h, std::memory_order_relaxed);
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
        LOGI("Hooked GameActivityMotionEvent_fromJava");
    }
    return true;
}

void EglImGuiHook::handleTouch(int action, float x, float y) {
    if (!mInitialized) return;
    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(x, y);
    int act = action & 0xFF;
    if (act == 0 || act == 5) io.AddMouseButtonEvent(0, true);
    else if (act == 1 || act == 6 || act == 3) io.AddMouseButtonEvent(0, false);
}

void EglImGuiHook::renderOverlayUI(int fbWidth, int fbHeight) {
    if (fbWidth <= 0 || fbHeight <= 0) return;
    auto& engine = ReplayAndroidEngine::instance();

    if (mExportTap.active && mExportTap.onFrameCaptured) {
        std::vector<uint8_t> rgba(static_cast<size_t>(fbWidth) * fbHeight * 4);
        glReadPixels(0, 0, fbWidth, fbHeight, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        mExportTap.onFrameCaptured(rgba.data(), static_cast<uint32_t>(fbWidth), static_cast<uint32_t>(fbHeight));
    }

    bool showPauseBar = !mBrowserVisible && !mEditorVisible && McpeHooks::isOnPauseMenu();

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

    if (showPauseBar) {
        ImGui::SetNextWindowPos(ImVec2(fbWidth * 0.5f, 20.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::Begin("##PauseRecBar", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
        if (!engine.isRecording()) {
            if (ImGui::Button(" Start Recording ", ImVec2(0, 64))) engine.startRecording();
        } else {
            if (!engine.isRecordingPaused()) {
                if (ImGui::Button(" Pause Recording ", ImVec2(0, 64))) engine.pauseRecording();
            } else {
                if (ImGui::Button(" Resume Recording ", ImVec2(0, 64))) engine.resumeRecording();
            }
            ImGui::SameLine();
            if (ImGui::Button(" Stop Recording ", ImVec2(0, 64))) engine.stopRecording();
        }
        ImGui::SameLine();
        if (ImGui::Button(" Replays ", ImVec2(0, 64))) {
            engine.refreshReplays();
            mBrowserVisible = true;
        }
        gPauseBarMin = ImGui::GetWindowPos();
        ImVec2 sz = ImGui::GetWindowSize();
        gPauseBarMax = ImVec2(gPauseBarMin.x + sz.x, gPauseBarMin.y + sz.y);
        ImGui::End();
    }

    if (mBrowserVisible) {
        ImGui::SetNextWindowSize(ImVec2(fbWidth * 0.88f, fbHeight * 0.84f), ImGuiCond_Always);
        ImGui::SetNextWindowPos(ImVec2(fbWidth * 0.5f, fbHeight * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("Saved Replays - LeviReplay", &mBrowserVisible)) {
            static int selectedIdx = -1;
            static char renameBuf[128] = {};
            if (ImGui::Button("Refresh")) engine.refreshReplays();
            ImGui::SameLine();
            if (ImGui::Button("Close")) mBrowserVisible = false;
            ImGui::Separator();

            auto const& list = engine.replays();
            if (list.empty()) {
                ImGui::TextWrapped("No recordings yet! Join a world, pause the game, and tap Start Recording.");
            }
            ImGui::BeginChild("ReplayList", ImVec2(0, fbHeight * 0.45f), true);
            for (int i = 0; i < static_cast<int>(list.size()); ++i) {
                bool sel = (selectedIdx == i);
                std::string label = list[i].name + "  |  " + std::to_string(static_cast<int>(list[i].durationSec)) + "s  |  " + std::to_string(list[i].sizeBytes / 1024) + " KB";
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

        ImGui::SetNextWindowSize(ImVec2(fbWidth * 0.96f, fbHeight * 0.50f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(fbWidth * 0.02f, fbHeight * 0.48f), ImGuiCond_FirstUseEver);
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

    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
    ImGui::Begin("##Dbg", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs);
    ImGui::Text("FB=%dx%d | MM=%d PM=%d | Touch=%d (%.0f,%.0f act=%d)",
                fbWidth, fbHeight, (int)McpeHooks::isOnMainMenu(), (int)McpeHooks::isOnPauseMenu(),
                gTouchCount.load(), gLastTx.load(), gLastTy.load(), gLastTAct.load());
    ImGui::End();

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

} // namespace playback::android
