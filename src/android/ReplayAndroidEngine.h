#pragma once
#include "MediaCodecVideoWriter.h"
#include <cstdint>
#include <string>
#include <vector>

namespace playback::android {

enum class InterpType : int {
    Smooth = 0,
    Linear,
    Ease,
    Hold,
    Hermite,
    CubicBezier
};

struct CameraKeyframe {
    float      timeSec = 0.0f;
    float      x = 0.0f, y = 64.0f, z = 0.0f;
    float      yaw = 0.0f, pitch = 0.0f, roll = 0.0f;
    float      fov = 70.0f;
    InterpType interp = InterpType::Smooth;
};

struct ReplayEntry {
    std::string name;
    std::string path;
    uint64_t    sizeBytes = 0;
    float       durationSec = 0.0f;
};

struct ReplayVisualSettings {
    bool  shadersActive = false;
    bool  showRecordedHud = true;
    bool  showHeldMaps = true;
    bool  viewBobbing = true;
    bool  portalEffect = true;
    bool  sleepEffect = true;
    int   povMode = 0; // 0=Freecam/Path, 1=Recorder, 2=Selected Entity
    float timeOfDay = 0.25f;
    bool  overrideTime = false;
    float rainLevel = 0.0f;
    bool  overrideWeather = false;
};

struct ReplayProjectState {
    std::string                 replayPath;
    std::vector<CameraKeyframe> keyframes;
    ReplayVisualSettings        visuals;
    float                       playheadSec = 0.0f;
    float                       durationSec = 120.0f;
    float                       speed = 1.0f;
    bool                        playing = false;
    float                       timelineZoom = 1.0f;
};

class ReplayAndroidEngine {
public:
    static ReplayAndroidEngine& instance();

    void refreshReplays();
    std::vector<ReplayEntry> const& replays() const { return mReplays; }

    bool openReplay(std::string const& path);
    bool deleteReplay(std::string const& path);
    bool renameReplay(std::string const& path, std::string const& newName);

    void saveProject();
    void loadProject(std::string const& replayPath);

    void addKeyframeAtPlayhead(CameraKeyframe const& kf);
    void removeKeyframe(size_t idx);
    void undo();
    void redo();
    bool canUndo() const { return !mUndoStack.empty(); }
    bool canRedo() const { return !mRedoStack.empty(); }

    CameraKeyframe evaluateCamera(float timeSec) const;

    ReplayProjectState& state() { return mState; }
    ReplayProjectState const& state() const { return mState; }

    // Recording & Playback flags
    bool isRecording() const { return mRecording; }
    void startRecording();
    void stopRecording();

    // Export
    bool startExport(VideoExportSettings const& cfg);
    void stopExport();
    bool isExporting() const { return mExporting; }
    float exportProgress() const { return mExportProgress; }
    void onCapturedExportFrame(const uint8_t* rgba, uint32_t w, uint32_t h);

private:
    void pushUndo();

    std::vector<ReplayEntry>        mReplays;
    ReplayProjectState              mState;
    std::vector<ReplayProjectState> mUndoStack;
    std::vector<ReplayProjectState> mRedoStack;
    bool                            mRecording = false;
    bool                            mExporting = false;
    float                           mExportProgress = 0.0f;
    uint64_t                        mExportFrameIdx = 0;
    uint64_t                        mExportTotalFrames = 0;
    MediaCodecVideoWriter           mVideoWriter;
};

} // namespace playback::android
