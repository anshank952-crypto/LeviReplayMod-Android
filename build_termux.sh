#!/data/data/com.termux/files/usr/bin/bash
set -e
pkg install -y cmake ninja clang git zip

if [ -z "$ANDROID_NDK_HOME" ]; then
  echo "Set ANDROID_NDK_HOME to your Android NDK path (r27/r28), or use GitHub Actions (.github/workflows/build.yml)."
  exit 1
fi

cmake -S . -B build-arm64 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-28 \
  -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=Release

cmake --build build-arm64 --target levi_package -j$(nproc)
echo "[+] Built: build-arm64/LeviReplayMod.levipack"
