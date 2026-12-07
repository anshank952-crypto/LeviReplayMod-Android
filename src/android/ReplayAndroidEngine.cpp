#include "ReplayAndroidEngine.h"
#include "EglImGuiHook.h"
#include <algorithm>
#include <android/log.h>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "LeviReplay", __VA_ARGS__)
namespace fs = std::filesystem;

namespace playback::android {

static constexpr const char* kExportDir = "/sdcard/Movies/LeviReplay";

static uint64_t nowMs() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

static bool isDirWritable(std::string const& dir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string probe = dir + "/.probe";
    std::ofstream f(probe, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) return false;
    f << "ok";
    f.close();
    fs::remove(probe, ec);
    return true;
}

ReplayAndroidEngine& ReplayAndroidEngine::instance() {
    static ReplayAndroidEngine inst;
    return inst;
}

std::string const& ReplayAndroidEngine::replayDirectory() {
    if (!mReplayDir.empty()) return mReplayDir;
    const char* candidates[] = {
        "/sdcard/games/com.mojang/replays",
        "/sdcard/Download/LeviReplays",
        "/data/user/0/org.levimc.launcher/files/replays",
        "/data/data/org.levimc.launcher/files/replays"
    };
    for (const char* c : candidates) {
        if (isDirWritable(c)) {
            mReplayDir = c;
            break;
        }
    }
    if (mReplayDir.empty()) mReplayDir = "/sdcard/Download/LeviReplays";
    LOGI("Using replay directory: %s", mReplayDir.c_str());
    return mReplayDir;
}

void ReplayAndroidEngine::refreshReplays() {
    mReplays.clear();
    std::error_code ec;
    std::string const& dir = replayDirectory();
    fs::create_directories(dir, ec);
    for (auto const& ent : fs::directory_iterator(dir, ec)) {
        if (!ent.is_regular_file()) continue;
        auto ext = ent.path().extension().string();
        if (ext == ".mcpr" || ext == ".replay") {
            float dur = 120.0f;
            std::ifstream meta(ent.path().string() + ".meta.json");
            if (meta) {
                try {
                    nlohmann::json mj;
                    meta >> mj;
                    dur = std::max(1.0f, mj.value("durationSec", 120.0f));
                } catch (...) {}
            }
            mReplays.push_back({ent.path().stem().string(), ent.path().string(), ent.file_size(ec), dur});
        }
    }
    std::sort(mReplays.begin(), mReplays.end(), [](auto const& a, auto const& b) { return a.name > b.name; });
}

bool ReplayAndroidEngine::openReplay(std::string const& path) {
    mState = ReplayProjectState{};
    mState.replayPath = path;
    mUndoStack.clear();
    mRedoStack.clear();
    loadProject(path);
    return true;
}

bool ReplayAndroidEngine::deleteReplay(std::string const& path) {
    std::error_code ec;
    fs::remove(path + ".proj.json", ec);
    fs::remove(path + ".meta.json", ec);
    bool ok = fs::remove(path, ec);
    refreshReplays();
    return ok;
}

bool ReplayAndroidEngine::renameReplay(std::string const& path, std::string const& newName) {
    std::error_code ec;
    fs::path oldP(path);
    fs::path newP = oldP.parent_path() / (newName + oldP.extension().string());
    fs::rename(oldP, newP, ec);
    if (!ec && fs::exists(path + ".proj.json", ec)) {
        fs::rename(path + ".proj.json", newP.string() + ".proj.json", ec);
    }
    if (!ec && fs::exists(path + ".meta.json", ec)) {
        fs::rename(path + ".meta.json", newP.string() + ".meta.json", ec);
    }
    refreshReplays();
    return !ec;
}

void ReplayAndroidEngine::saveProject() {
    if (mState.replayPath.empty()) return;
    nlohmann::json j;
    j["durationSec"] = mState.durationSec;
    j["visuals"] = {
        {"shadersActive", mState.visuals.shadersActive},
        {"showRecordedHud", mState.visuals.showRecordedHud},
        {"showHeldMaps", mState.visuals.showHeldMaps},
        {"viewBobbing", mState.visuals.viewBobbing},
        {"portalEffect", mState.visuals.portalEffect},
        {"sleepEffect", mState.visuals.sleepEffect},
        {"povMode", mState.visuals.povMode},
        {"overrideTime", mState.visuals.overrideTime},
        {"timeOfDay", mState.visuals.timeOfDay},
        {"overrideWeather", mState.visuals.overrideWeather},
        {"rainLevel", mState.visuals.rainLevel}
    };
    j["keyframes"] = nlohmann::json::array();
    for (auto const& kf : mState.keyframes) {
        j["keyframes"].push_back({
            {"t", kf.timeSec}, {"x", kf.x}, {"y", kf.y}, {"z", kf.z},
            {"yaw", kf.yaw}, {"pitch", kf.pitch}, {"roll", kf.roll},
            {"fov", kf.fov}, {"interp", static_cast<int>(kf.interp)}
        });
    }
    std::ofstream out(mState.replayPath + ".proj.json");
    if (out) out << j.dump(2);
}

void ReplayAndroidEngine::loadProject(std::string const& replayPath) {
    std::ifstream meta(replayPath + ".meta.json");
    if (meta) {
        try {
            nlohmann::json mj;
            meta >> mj;
            mState.durationSec = std::max(1.0f, mj.value("durationSec", 120.0f));
        } catch (...) {}
    }
    std::ifstream in(replayPath + ".proj.json");
    if (!in) return;
    nlohmann::json j;
    try { in >> j; } catch (...) { return; }
    mState.durationSec = j.value("durationSec", mState.durationSec);
    if (j.contains("visuals")) {
        auto const& v = j["visuals"];
        mState.visuals.shadersActive   = v.value("shadersActive", false);
        mState.visuals.showRecordedHud = v.value("showRecordedHud", true);
        mState.visuals.showHeldMaps    = v.value("showHeldMaps", true);
        mState.visuals.viewBobbing     = v.value("viewBobbing", true);
        mState.visuals.portalEffect    = v.value("portalEffect", true);
        mState.visuals.sleepEffect     = v.value("sleepEffect", true);
        mState.visuals.povMode         = v.value("povMode", 0);
        mState.visuals.overrideTime    = v.value("overrideTime", false);
        mState.visuals.timeOfDay       = v.value("timeOfDay", 0.25f);
        mState.visuals.overrideWeather = v.value("overrideWeather", false);
        mState.visuals.rainLevel       = v.value("rainLevel", 0.0f);
    }
    mState.keyframes.clear();
    if (j.contains("keyframes") && j["keyframes"].is_array()) {
        for (auto const& k : j["keyframes"]) {
            mState.keyframes.push_back({
                k.value("t", 0.0f), k.value("x", 0.0f), k.value("y", 64.0f), k.value("z", 0.0f),
                k.value("yaw", 0.0f), k.value("pitch", 0.0f), k.value("roll", 0.0f),
                k.value("fov", 70.0f), static_cast<InterpType>(k.value("interp", 0))
            });
        }
    }
}

void ReplayAndroidEngine::pushUndo() {
    mUndoStack.push_back(mState);
    if (mUndoStack.size() > 64) mUndoStack.erase(mUndoStack.begin());
    mRedoStack.clear();
}

void ReplayAndroidEngine::addKeyframeAtPlayhead(CameraKeyframe const& kf) {
    pushUndo();
    mState.keyframes.push_back(kf);
    std::sort(mState.keyframes.begin(), mState.keyframes.end(), [](auto const& a, auto const& b) {
        return a.timeSec < b.timeSec;
    });
    saveProject();
}

void ReplayAndroidEngine::removeKeyframe(size_t idx) {
    if (idx >= mState.keyframes.size()) return;
    pushUndo();
    mState.keyframes.erase(mState.keyframes.begin() + static_cast<ptrdiff_t>(idx));
    saveProject();
}

void ReplayAndroidEngine::undo() {
    if (mUndoStack.empty()) return;
    mRedoStack.push_back(mState);
    mState = std::move(mUndoStack.back());
    mUndoStack.pop_back();
    saveProject();
}

void ReplayAndroidEngine::redo() {
    if (mRedoStack.empty()) return;
    mUndoStack.push_back(mState);
    mState = std::move(mRedoStack.back());
    mRedoStack.pop_back();
    saveProject();
}

CameraKeyframe ReplayAndroidEngine::evaluateCamera(float t) const {
    if (mState.keyframes.empty()) return CameraKeyframe{};
    if (mState.keyframes.size() == 1 || t <= mState.keyframes.front().timeSec) return mState.keyframes.front();
    if (t >= mState.keyframes.back().timeSec) return mState.keyframes.back();

    size_t i = 0;
    while (i + 1 < mState.keyframes.size() && mState.keyframes[i + 1].timeSec < t) ++i;
    auto const& a = mState.keyframes[i];
    auto const& b = mState.keyframes[i + 1];
    float span = std::max(0.0001f, b.timeSec - a.timeSec);
    float u = std::clamp((t - a.timeSec) / span, 0.0f, 1.0f);

    if (a.interp == InterpType::Hold) return a;
    if (a.interp == InterpType::Ease || a.interp == InterpType::Smooth) {
        u = u * u * (3.0f - 2.0f * u);
    } else if (a.interp == InterpType::CubicBezier) {
        float inv = 1.0f - u;
        u = 3.0f * inv * u * u * 0.25f + u * u * u + 3.0f * inv * inv * u * 0.15f;
    }

    auto lerp = [u](float p0, float p1) { return p0 + (p1 - p0) * u; };
    return {
        t, lerp(a.x, b.x), lerp(a.y, b.y), lerp(a.z, b.z),
        lerp(a.yaw, b.yaw), lerp(a.pitch, b.pitch), lerp(a.roll, b.roll),
        lerp(a.fov, b.fov), a.interp
    };
}

float ReplayAndroidEngine::currentRecordingSec() const {
    if (!mRecording) return 0.0f;
    uint64_t now = mRecordingPaused ? mRecPauseStartMs : nowMs();
    uint64_t elapsed = (now > mRecStartMs + mRecPausedAccumMs) ? (now - mRecStartMs - mRecPausedAccumMs) : 0;
    return static_cast<float>(elapsed) / 1000.0f;
}

bool ReplayAndroidEngine::startRecording(std::string const& customName) {
    std::lock_guard<std::mutex> lk(mRecMutex);
    if (mRecording) return true;
    std::string const& dir = replayDirectory();
    std::error_code ec;
    fs::create_directories(dir, ec);

    std::string fname = customName;
    if (fname.empty()) {
        std::time_t t = std::time(nullptr);
        char buf[64];
        std::strftime(buf, sizeof(buf), "replay_%Y%m%d_%H%M%S", std::localtime(&t));
        fname = buf;
    }
    mCurrentRecPath = dir + "/" + fname + ".mcpr";
    mRecStream.open(mCurrentRecPath, std::ios::binary | std::ios::trunc);
    if (!mRecStream.is_open()) {
        mLastStatus = "Failed to open: " + mCurrentRecPath;
        return false;
    }

    const char magic[8] = {'M', 'C', 'P', 'R', 1, 0, 0, 0};
    mRecStream.write(magic, 8);
    mRecStartMs = nowMs();
    mRecPausedAccumMs = 0;
    mRecPauseStartMs = 0;
    mRecPacketCount = 0;
    mRecording = true;
    mRecordingPaused = false;
    mLastStatus = "Recording: " + fname + ".mcpr";
    LOGI("Recording started: %s", mCurrentRecPath.c_str());
    return true;
}

void ReplayAndroidEngine::pauseRecording() {
    std::lock_guard<std::mutex> lk(mRecMutex);
    if (!mRecording || mRecordingPaused) return;
    mRecordingPaused = true;
    mRecPauseStartMs = nowMs();
    mLastStatus = "Recording Paused";
}

void ReplayAndroidEngine::resumeRecording() {
    std::lock_guard<std::mutex> lk(mRecMutex);
    if (!mRecording || !mRecordingPaused) return;
    mRecPausedAccumMs += (nowMs() - mRecPauseStartMs);
    mRecordingPaused = false;
    mLastStatus = "Recording Resumed";
}

void ReplayAndroidEngine::stopRecording() {
    std::lock_guard<std::mutex> lk(mRecMutex);
    if (!mRecording) return;
    if (mRecordingPaused) {
        mRecPausedAccumMs += (nowMs() - mRecPauseStartMs);
    }
    uint64_t totalMs = (nowMs() - mRecStartMs) - mRecPausedAccumMs;
    mRecStream.flush();
    mRecStream.close();
    mRecording = false;
    mRecordingPaused = false;

    nlohmann::json meta = {
        {"durationSec", std::max(1.0f, static_cast<float>(totalMs) / 1000.0f)},
        {"packetCount", mRecPacketCount},
        {"mcpeVersion", "1.26.66.1"}
    };
    std::ofstream mf(mCurrentRecPath + ".meta.json");
    if (mf) mf << meta.dump(2);

    mLastStatus = "Saved: " + fs::path(mCurrentRecPath).filename().string();
    refreshReplays();
}

void ReplayAndroidEngine::recordPacket(uint32_t packetId, const uint8_t* data, size_t size) {
    std::lock_guard<std::mutex> lk(mRecMutex);
    if (!mRecording || mRecordingPaused || !mRecStream.is_open()) return;
    uint32_t tsMs = static_cast<uint32_t>((nowMs() - mRecStartMs) - mRecPausedAccumMs);
    uint32_t len  = static_cast<uint32_t>(size);
    mRecStream.write(reinterpret_cast<const char*>(&tsMs), sizeof(tsMs));
    mRecStream.write(reinterpret_cast<const char*>(&packetId), sizeof(packetId));
    mRecStream.write(reinterpret_cast<const char*>(&len), sizeof(len));
    if (len > 0 && data) {
        mRecStream.write(reinterpret_cast<const char*>(data), len);
    }
    ++mRecPacketCount;
}

bool ReplayAndroidEngine::handleChatCommand(std::string const& msg) {
    std::string lower = msg;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
    if (lower == "/start recording" || lower == "/record start") { startRecording(); return true; }
    if (lower == "/stop recording"  || lower == "/record stop")  { stopRecording(); return true; }
    if (lower == "/pause recording" || lower == "/record pause") { pauseRecording(); return true; }
    if (lower == "/resume recording"|| lower == "/record resume"){ resumeRecording(); return true; }
    return false;
}

bool ReplayAndroidEngine::startExport(VideoExportSettings const& cfg) {
    std::error_code ec;
    fs::create_directories(kExportDir, ec);
    VideoExportSettings actual = cfg;
    if (actual.outputPath.empty()) {
        actual.outputPath = std::string(kExportDir) + "/replay_export.mp4";
    }
    if (!mVideoWriter.open(actual)) return false;
    mExporting = true;
    mExportFrameIdx = 0;
    mExportTotalFrames = static_cast<uint64_t>(std::max(1.0f, mState.durationSec) * actual.fps);
    mExportProgress = 0.0f;

    ExportFrameTapConfig tap{};
    tap.active = true;
    tap.width  = actual.width;
    tap.height = actual.height;
    tap.onFrameCaptured = [this](const uint8_t* rgba, uint32_t w, uint32_t h) {
        onCapturedExportFrame(rgba, w, h);
    };
    EglImGuiHook::instance().setExportTap(std::move(tap));
    return true;
}

void ReplayAndroidEngine::onCapturedExportFrame(const uint8_t* rgba, uint32_t w, uint32_t h) {
    if (!mExporting) return;
    mVideoWriter.writeRgbaFrame(rgba, w, h, mExportFrameIdx++);
    mExportProgress = static_cast<float>(mExportFrameIdx) / static_cast<float>(std::max<uint64_t>(1, mExportTotalFrames));
    if (mExportFrameIdx >= mExportTotalFrames) {
        stopExport();
    }
}

void ReplayAndroidEngine::stopExport() {
    if (!mExporting) return;
    mExporting = false;
    EglImGuiHook::instance().setExportTap(ExportFrameTapConfig{});
    mVideoWriter.close();
}

} // namespace playback::android
