#!/data/data/com.termux/files/usr/bin/bash
set -e

SYSROOT="$HOME/android-ndk-r29/toolchains/llvm/prebuilt/linux-aarch64/sysroot"
if [ ! -d "$SYSROOT" ]; then
  echo "NDK sysroot not found at $SYSROOT"
  exit 1
fi

mkdir -p third_party build_out/obj build_out/pack/lib/arm64-v8a

# 1. Dependencies clone karein
[ -d third_party/preloader-android ] || git clone --depth 1 https://github.com/LiteLDev/preloader-android.git third_party/preloader-android
[ -d third_party/imgui ] || git clone --depth 1 --branch v1.91.5-docking https://github.com/ocornut/imgui.git third_party/imgui
[ -d third_party/json ] || git clone --depth 1 --branch v3.11.3 https://github.com/nlohmann/json.git third_party/json

CXX="clang++"
FLAGS="-std=c++20 -O2 -fPIC -DPLAYBACK_ANDROID=1 -DIMGUI_IMPL_OPENGL_ES3 \
  --target=aarch64-linux-android28 --sysroot=$SYSROOT \
  -I$SYSROOT/usr/include/c++/v1 \
  -Isrc -Iinclude \
  -Ithird_party/preloader-android/include \
  -Ithird_party/imgui -Ithird_party/imgui/backends \
  -Ithird_party/json/include"

SRCS=(
  src/main.cpp
  src/android/RuntimeRttiResolver.cpp
  src/android/EglImGuiHook.cpp
  src/android/MediaCodecVideoWriter.cpp
  src/android/FmodAndroidAudio.cpp
  src/android/McpeHooks.cpp
  src/android/ReplayAndroidEngine.cpp
  third_party/imgui/imgui.cpp
  third_party/imgui/imgui_draw.cpp
  third_party/imgui/imgui_tables.cpp
  third_party/imgui/imgui_widgets.cpp
  third_party/imgui/backends/imgui_impl_opengl3.cpp
)

OBJS=()
for s in "${SRCS[@]}"; do
  obj="build_out/obj/$(basename "$s").o"
  echo "[CXX] $s"
  $CXX $FLAGS -c "$s" -o "$obj"
  OBJS+=("$obj")
done

echo "[LINK] liblevireplay.so"
$CXX --target=aarch64-linux-android28 --sysroot="$SYSROOT" -shared -fPIC \
  -L"$SYSROOT/usr/lib/aarch64-linux-android/28" \
  "${OBJS[@]}" \
  -Wl,--allow-shlib-undefined \
  -lEGL -lGLESv3 -landroid -lmediandk -llog -lz -ldl -lc++_shared \
  -o build_out/pack/lib/arm64-v8a/liblevireplay.so

cp manifest.json.in build_out/pack/manifest.json
cp -r resources build_out/pack/
cp -r assets build_out/pack/

cd build_out/pack
zip -r -q ../../LeviReplayMod.levipack .
echo "[+] SUCCESS! Built: ~/LeviReplayMod-Android/LeviReplayMod-Android/LeviReplayMod.levipack"
