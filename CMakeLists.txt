cmake_minimum_required(VERSION 3.22)
project(LeviReplayMod LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(FetchContent)

FetchContent_Declare(
    preloader_android
    GIT_REPOSITORY https://github.com/LiteLDev/preloader-android.git
    GIT_TAG 0.2.2
)
FetchContent_MakeAvailable(preloader_android)

FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.5-docking
)
FetchContent_MakeAvailable(imgui)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
)
FetchContent_MakeAvailable(nlohmann_json)

set(IMGUI_SOURCES
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)

file(GLOB_RECURSE REPLAY_CORE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/playback/action/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/playback/keyframe/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/playback/state/editing/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/playback/state/editing/commands/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/playback/state/editing/models/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/playback/utils/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/playback/io/cache/*.cpp"
)

set(ANDROID_PORT_SOURCES
    src/main.cpp
    src/android/RuntimeRttiResolver.cpp
    src/android/EglImGuiHook.cpp
    src/android/MediaCodecVideoWriter.cpp
    src/android/FmodAndroidAudio.cpp
    src/android/McpeHooks.cpp
    src/android/ReplayAndroidEngine.cpp
)

add_library(levireplay SHARED
    ${ANDROID_PORT_SOURCES}
    ${IMGUI_SOURCES}
)

target_include_directories(levireplay PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
    ${preloader_android_SOURCE_DIR}/include
)

target_compile_definitions(levireplay PRIVATE
    IMGUI_IMPL_OPENGL_ES3
    PLAYBACK_ANDROID=1
)

if(TARGET preloader)
    target_link_libraries(levireplay PRIVATE preloader)
elseif(TARGET preloader_android)
    target_link_libraries(levireplay PRIVATE preloader_android)
endif()

target_link_options(levireplay PRIVATE -Wl,--allow-shlib-undefined)

target_link_libraries(levireplay PRIVATE
    nlohmann_json::nlohmann_json
    EGL
    GLESv3
    android
    mediandk
    log
    dl
    z
)

configure_file(manifest.json.in ${CMAKE_CURRENT_BINARY_DIR}/manifest.json @ONLY)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/levipack)
add_custom_target(levi_package ALL
    DEPENDS levireplay
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/levipack/lib/arm64-v8a
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:levireplay> ${CMAKE_CURRENT_BINARY_DIR}/levipack/lib/arm64-v8a/
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_BINARY_DIR}/manifest.json ${CMAKE_CURRENT_BINARY_DIR}/levipack/
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/levipack/resources/minecraft_resource_packs
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/resources ${CMAKE_CURRENT_BINARY_DIR}/levipack/resources/minecraft_resource_packs/LeviReplayUI
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/assets ${CMAKE_CURRENT_BINARY_DIR}/levipack/assets
    COMMAND ${CMAKE_COMMAND} -E tar "cf" ${CMAKE_CURRENT_BINARY_DIR}/LeviReplayMod.levipack --format=zip .
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/levipack
    COMMENT "Packaging LeviReplayMod.levipack for LeviLauncher"
)
