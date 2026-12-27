cmake_minimum_required(VERSION 3.21)

project(MediaHub LANGUAGES CXX)

# --------------------------------------------------
# Qt 6
# --------------------------------------------------

find_package(Qt6 REQUIRED COMPONENTS Widgets Concurrent)

# .rc 需要 RC 语言（工程里只声明了 CXX）。
enable_language(RC)

qt_standard_project_setup()

# 让 target 里的 .qrc 真正被 rcc 编译（默认是关的，否则 resources.qrc 会被静默忽略）。
set(CMAKE_AUTORCC ON)

# --------------------------------------------------
# 依赖目录
# --------------------------------------------------

# third_party 位于项目根目录（本文件上一级），
# 在 C++ 源码里真正的 source dir 是 .../MediaHub/MediaHub。
set(MEDIAHUB_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH "MediaHub 仓库根目录（其中包含 third_party）")

# --------------------------------------------------
# WebView2 SDK
# --------------------------------------------------

set(WEBVIEW2_ROOT
    "${MEDIAHUB_SOURCE_ROOT}/third_party/WebView2"
)

set(WEBVIEW2_INCLUDE
    "${WEBVIEW2_ROOT}/build/native/include"
)

set(WEBVIEW2_LIB
    "${WEBVIEW2_ROOT}/build/native/x64/WebView2LoaderStatic.lib"
)

if(NOT EXISTS "${WEBVIEW2_INCLUDE}/WebView2.h")
    message(FATAL_ERROR "找不到 WebView2.h，请检查 SDK 路径")
endif()

if(NOT EXISTS "${WEBVIEW2_LIB}")
    message(FATAL_ERROR "找不到 WebView2LoaderStatic.lib")
endif()

# --------------------------------------------------
# 创建 MediaHub 主程序
# --------------------------------------------------

qt_add_executable(MediaHub
    main.cpp

    # Windows 资源：exe 图标（IDI_ICON1）与版本信息
    app.rc

    # 应用图标（任务栏 / 标题栏 / Alt+Tab）
    resources.qrc

    detector/MediaInfo.h
    detector/MediaDetector.h
    detector/MediaDetector.cpp

    Mainwindow.h
    Mainwindow.cpp

    ThemeManager.h
    ThemeManager.cpp

    Browser/BrowserEnvironment.h
    Browser/BrowserEnvironment.cpp

    Browser/TabBarStrip.h
    Browser/TabBarStrip.cpp

    Browser/WebViewWidget.h
    Browser/WebViewWidget.cpp
    Browser/BilibiliPlayurl.h
    Browser/BilibiliPlayurl.cpp
    Browser/BilibiliLive.h
    Browser/BilibiliLive.cpp

    Pages/ImageEnhancePage.h
    Pages/ImageEnhancePage.cpp
    Pages/VideoEnhancePage.h
    Pages/VideoEnhancePage.cpp
    Pages/RealtimeEnhancePage.h
    Pages/RealtimeEnhancePage.cpp
    Pages/HistoryPage.h
    Pages/HistoryPage.cpp
    Pages/FavoritePage.h
    Pages/FavoritePage.cpp
    Pages/VideoCenterPage.h
    Pages/VideoCenterPage.cpp
    Pages/SettingsPage.h
    Pages/SettingsPage.cpp
    Pages/MpvPlayerWindow.h
    Pages/MpvPlayerWindow.cpp

    Player/MpvPlayer.h
    Player/MpvPlayer.cpp
    Player/TrtStream.h
    Player/TrtStream.cpp

    Storage/HistoryStore.h
    Storage/HistoryStore.cpp
    Storage/FavoriteStore.h
    Storage/FavoriteStore.cpp
    Storage/PlaylistStore.h
    Storage/PlaylistStore.cpp
    Storage/AppSettings.h
    Storage/AppSettings.cpp
    Storage/ShortcutRegistry.h
    Storage/ShortcutRegistry.cpp
    Storage/ResumeStore.h
    Storage/ResumeStore.cpp

    Realtime/FrameGrabber.h
    Realtime/FrameGrabber.cpp
    Realtime/RealtimeEnhancer.h
    Realtime/RealtimeEnhancer.cpp
    Realtime/WindowCapture.h
    Realtime/WindowCapture.cpp
    Realtime/LiveEnhanceOverlay.h
    Realtime/LiveEnhanceOverlay.cpp
    Realtime/ViewportMap.h

    Util/AppLog.h
    Util/AppLog.cpp
)

# --------------------------------------------------
# 头文件目录
# --------------------------------------------------

target_include_directories(MediaHub PRIVATE
    "${WEBVIEW2_INCLUDE}"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

# --------------------------------------------------
# 链接 Qt、WebView2 和 Windows 系统库
# --------------------------------------------------

target_link_libraries(MediaHub PRIVATE
    Qt6::Widgets
    Qt6::Concurrent
    "${WEBVIEW2_LIB}"

    ole32
    oleaut32
    user32
    shlwapi
    advapi32
    version
    shell32

    dwmapi

    # 网页画面增强：Windows.Graphics.Capture（C++/WinRT）+ D3D11
    d3d11
    windowsapp
)

if(MSVC)
    # C++/WinRT（Windows.Graphics.Capture）在 C++17 下要额外的 /await，
    # 直接在 C++20 下编最省事（它的 await 就是标准协程）。
    target_compile_features(MediaHub PRIVATE cxx_std_20)

    target_compile_options(MediaHub PRIVATE
        /W4
        /utf-8
        /permissive-
    )
    target_compile_definitions(MediaHub PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
endif()

# --------------------------------------------------
# AI 画质增强模块
# --------------------------------------------------

add_subdirectory(Enhancement)
target_link_libraries(MediaHub PRIVATE
    MediaHubEnhancement
)

# 自检测试（快捷键 / 续播 / 坐标换算），退出码 0 = 全过。
add_subdirectory(tests)

# 实时字幕原型（WASAPI 环回 + sherpa-onnx 流式识别），只是量数据用的控制台程序。
add_subdirectory(tools/AsrProbe)

# 主程序依赖它：VS 里点「生成 MediaHub」时也要把 MediaHubAsr 一起编出来，
# 否则 <exe>/asr/MediaHubAsr.exe 不存在——实时字幕点了没反应，就是这个原因
# （ninja 全量构建碰巧会带上它，VS 的 MediaHub 目标不会）。
if(TARGET MediaHubAsr)
    add_dependencies(MediaHub MediaHubAsr)
endif()

# 静态库里的目标文件如果主程序没有直接引用，会被链接器整块丢掉。
# 这里强制把整个静态库链进来，保证 MediaHubEnhancement 的符号真实存在于 exe 中。
if(MSVC)
    target_link_options(MediaHub PRIVATE
        "/WHOLEARCHIVE:$<TARGET_FILE:MediaHubEnhancement>"
    )
endif()

# --------------------------------------------------
# 部署 ONNX Runtime / 模型（共用函数，主程序和测试程序都用它）
# --------------------------------------------------

function(MediaHub_deploy_runtime TARGET)
    set(_ort_root "${MEDIAHUB_SOURCE_ROOT}/third_party/onnxruntime")

    add_custom_command(TARGET ${TARGET} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:${TARGET}>"
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:${TARGET}>/Models"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_ort_root}/bin/onnxruntime.dll"
            "$<TARGET_FILE_DIR:${TARGET}>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_ort_root}/bin/onnxruntime_providers_shared.dll"
            "$<TARGET_FILE_DIR:${TARGET}>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${MEDIAHUB_SOURCE_ROOT}/MediaHub/Enhancement/Models/RealESRGAN_x4plus.onnx"
            "$<TARGET_FILE_DIR:${TARGET}>/Models"
        COMMENT "部署 ONNX Runtime 与 Real-ESRGAN 模型到 $<TARGET_FILE_DIR:${TARGET}>"
        VERBATIM
    )

    # DirectML.dll：third_party 里放了就部署到 exe 旁边。
    # 系统 C:\Windows\System32 也有一个，但版本随 Windows 更新变化，
    # 官方 ORT 包固定搭配 DirectML 1.15.x，跟着 exe 走更可控。
    if(EXISTS "${_ort_root}/bin/DirectML.dll")
        add_custom_command(TARGET ${TARGET} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_ort_root}/bin/DirectML.dll"
                "$<TARGET_FILE_DIR:${TARGET}>"
            VERBATIM
        )
    endif()
endfunction()

MediaHub_deploy_runtime(MediaHub)

# --------------------------------------------------
# 部署 libmpv 与 Anime4K shader（「高画质播放」窗口用）
# --------------------------------------------------

set(_mpv_dll "${MEDIAHUB_SOURCE_ROOT}/third_party/mpv/libmpv-2.dll")
set(_shader_dir "${MEDIAHUB_SOURCE_ROOT}/assets/shaders")

if(EXISTS "${_mpv_dll}")
    add_custom_command(TARGET MediaHub POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_mpv_dll}"
            "$<TARGET_FILE_DIR:MediaHub>/libmpv-2.dll"
        COMMENT "部署 libmpv-2.dll"
        VERBATIM
    )
else()
    message(WARNING "third_party/mpv/libmpv-2.dll 不存在，「高画质播放」窗口将不可用")
endif()

# 实时字幕：sherpa-onnx 的 DLL 放在 <exe>/asr 下。
# 它的 onnxruntime 是 1.28，跟根目录那份 1.24（Real-ESRGAN 用）同名，必须隔离。
set(_asr_bin "${MEDIAHUB_SOURCE_ROOT}/third_party/sherpa-onnx/bin")
if(EXISTS "${_asr_bin}/sherpa-onnx-c-api.dll")
    add_custom_command(TARGET MediaHub POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:MediaHub>/asr"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${_asr_bin}"
            "$<TARGET_FILE_DIR:MediaHub>/asr"
        COMMENT "部署 sherpa-onnx（实时字幕）"
        VERBATIM
    )
else()
    message(WARNING "third_party/sherpa-onnx 缺失，实时字幕不可用")
endif()

if(EXISTS "${_shader_dir}")
    add_custom_command(TARGET MediaHub POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${_shader_dir}"
            "$<TARGET_FILE_DIR:MediaHub>/shaders"
        COMMENT "部署 Anime4K shader"
        VERBATIM
    )
endif()

# --------------------------------------------------
# Windows 程序属性
# --------------------------------------------------

set_target_properties(MediaHub PROPERTIES
    WIN32_EXECUTABLE TRUE
)

# --------------------------------------------------
# Qt 自动部署
# --------------------------------------------------

if(WIN32)
    find_program(WINDEPLOYQT_EXECUTABLE
        NAMES windeployqt
        HINTS "${MEDIAHUB_QT_BIN}"
        REQUIRED
    )

    add_custom_command(TARGET MediaHub POST_BUILD
        COMMAND "${WINDEPLOYQT_EXECUTABLE}"
            --$<IF:$<CONFIG:Debug>,debug,release>
            --compiler-runtime
            "$<TARGET_FILE:MediaHub>"
        COMMENT "Deploying Qt runtime files..."
        VERBATIM
    )
endif()
