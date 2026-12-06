# LeviReplayMod (Android / LeviLauncher Port of Playback)

## Structure
- `src/playback/` — Reused platform-independent C++ core from Playback-main (Timeline, Keyframes, Bezier/Hermite interpolation, Undo/Redo CommandStack, ProjectStore, ReplayWriter/Reader, Editor UI).
- `src/android/` — Android arm64-v8a native backend:
  - `RuntimeRttiResolver`: Auto-resolves MCPE VTables across versions via RTTI (`dl_iterate_phdr` + `.rodata` + `.data.rel.ro`).
  - `EglImGuiHook`: Hooks `eglSwapBuffers` for mobile-scaled ImGui Replay Browser / Timeline Editor / Export UI + OpenGL ES frame capture.
  - `MediaCodecVideoWriter`: Hardware MP4 export (`AMediaCodec` H.264/H.265 + `AMediaMuxer`) with FPS, Resolution, and Bitrate settings.
  - `FmodAndroidAudio`: `libfmod.so` audio capture hooks.
  - `McpeHooks`: Hooks `StartMenuScreenController`, `HudScreenController`, `ClientInstance`, `LevelRendererPlayer`, etc.
- `resources/ui/` — `start_screen.json`, `pause_screen.json`, `hud_screen.json` (adds the in-game **Replays** button on the Minecraft Main Menu).

## How to Build `.levipack`
### Option A: GitHub Actions (Recommended, Zero Setup on Phone)
1. Push this folder to a GitHub repository.
2. Go to **Actions -> Build LeviReplayMod (.levipack)** -> Download `LeviReplayMod.levipack` artifact.
3. Import `LeviReplayMod.levipack` into **LeviLauncher**.

### Option B: Termux / PC with Android NDK
```bash
export ANDROID_NDK_HOME=/path/to/android-ndk-r28b
./build_termux.sh
```
