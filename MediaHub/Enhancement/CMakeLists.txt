# --------------------------------------------------
# AI 画质增强模块（静态库）
#
# 依赖路径由根 CMakeLists.txt 通过 MEDIAHUB_SOURCE_ROOT 提供。
# --------------------------------------------------

cmake_minimum_required(VERSION 3.21)

message(STATUS "MediaHub/Enhancement: MEDIAHUB_SOURCE_ROOT = '${MEDIAHUB_SOURCE_ROOT}'")

set(ONNXRUNTIME_ROOT "${MEDIAHUB_SOURCE_ROOT}/third_party/onnxruntime")

message(STATUS "MediaHub/Enhancement: ONNXRUNTIME_ROOT = '${ONNXRUNTIME_ROOT}'")

if(NOT EXISTS "${ONNXRUNTIME_ROOT}/include/onnxruntime_cxx_api.h")
    message(FATAL_ERROR "ONNX Runtime headers not found: ${ONNXRUNTIME_ROOT}/include/onnxruntime_cxx_api.h")
endif()

if(NOT EXISTS "${ONNXRUNTIME_ROOT}/lib/onnxruntime.lib")
    message(FATAL_ERROR "ONNX Runtime library not found: ${ONNXRUNTIME_ROOT}/lib/onnxruntime.lib")
endif()

set(ONNXRUNTIME_INCLUDE "${ONNXRUNTIME_ROOT}/include")
set(ONNXRUNTIME_LIB "${ONNXRUNTIME_ROOT}/lib/onnxruntime.lib")
set(ONNXRUNTIME_BIN "${ONNXRUNTIME_ROOT}/bin")

# --------------------------------------------------
# libheif（HEIC 解码）
#
# Qt 6 官方不带 HEIC 解码器（HEVC 有专利），iPhone 照片又是 HEIC，
# 所以自己集成一份：libheif + libde265，静态链接。
# 只启用了 libde265 一个解码器，不引入 x265 / aom / dav1d。
#
# 注意：这两个库的头文件用 LIBHEIF_STATIC_BUILD / LIBDE265_STATIC_BUILD
# 控制导出宏（不定义会变成 __declspec(dllimport)，静态链接时符号解析失败）。
# --------------------------------------------------

set(HEIF_ROOT "${MEDIAHUB_SOURCE_ROOT}/third_party/libheif")

if(EXISTS "${HEIF_ROOT}/include/libheif/heif.h" AND EXISTS "${HEIF_ROOT}/lib/heif.lib")
    set(MEDIAHUB_HAVE_HEIC ON)
    message(STATUS "MediaHub/Enhancement: 启用 HEIC 支持（${HEIF_ROOT}）")
else()
    set(MEDIAHUB_HAVE_HEIC OFF)
    message(STATUS "MediaHub/Enhancement: 未找到 libheif，禁用 HEIC 支持")
endif()

set(MEDIAHUB_HEIF_INCLUDE "${HEIF_ROOT}/include")
set(MEDIAHUB_HEIF_LIBS "${HEIF_ROOT}/lib/heif.lib" "${HEIF_ROOT}/lib/libde265.lib")

set(MEDIAHUB_MODEL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Models")
set(MEDIAHUB_MODEL_FILE "${MEDIAHUB_MODEL_DIR}/RealESRGAN_x4plus.onnx")

add_library(MediaHubEnhancement STATIC
    Core/EnhancementLog.h
    Core/EnhancementLog.cpp
    Core/IInferenceBackend.h
    Core/EnhancementEngine.h
    Core/EnhancementEngine.cpp

    Backend/OrtSessionSupport.h
    Backend/OrtSessionSupport.cpp
    Backend/CpuBackend.h
    Backend/CpuBackend.cpp
    Backend/DirectMLBackend.h
    Backend/DirectMLBackend.cpp

    Image/ImageEnhancer.h
    Image/ImageEnhancer.cpp
    Image/HeicLoader.h
    Image/HeicLoader.cpp

    Models/ModelCatalog.h
    Models/ModelCatalog.cpp

    Offline/FfmpegLocator.h
    Offline/FfmpegLocator.cpp
    Offline/FfmpegEncoders.h
    Offline/FfmpegEncoders.cpp
    Offline/VideoProbe.h
    Offline/VideoProbe.cpp
    Offline/OfflineVideoEnhancer.h
    Offline/OfflineVideoEnhancer.cpp
)

target_include_directories(MediaHubEnhancement PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${ONNXRUNTIME_INCLUDE}"
)

# DirectML 后端需要 DirectML.h（Windows SDK 自带的 um 目录）与 d3d12/dxgi。
# 编译期用 SDK 的 DirectML.h；链接期用 DirectML.lib（SDK 里只有 import 库），
# 运行时由部署的 DirectML.dll 或系统自带的 C:\Windows\System32\directml.dll 提供。
target_link_libraries(MediaHubEnhancement PUBLIC
    Qt6::Gui
    "${ONNXRUNTIME_LIB}"
    dxgi
    d3d12
    directml
)

# HEIC 解码依赖
#
# third_party 里的 heif.lib / libde265.lib 是预编译的 Release 版（/MD、
# ITERATOR_DEBUG_LEVEL=0）。Debug 配置是 /MDd、ITERATOR_DEBUG_LEVEL=2，
# 链接上去必然 LNK2038「不匹配」（VS 里整屏 197 个链接错误就是这个）。
# 所以按配置区分：Release 用 HEIC，Debug 关掉——Debug 少了 HEIC 解码，
# 但能编能跑能挂调试器，比链接不上强。
if(MEDIAHUB_HAVE_HEIC)
    target_include_directories(MediaHubEnhancement PUBLIC "${MEDIAHUB_HEIF_INCLUDE}")
    # 一个一个挂：写成 "$<$<...>:a,b>" 在 ninja 下会被当成一条带逗号的路径
    # （实测报 FindFirstFileExA(.../heif.lib,.../lib) 文件名语法错误）。
    foreach(_heif_lib IN LISTS MEDIAHUB_HEIF_LIBS)
        target_link_libraries(MediaHubEnhancement PUBLIC "$<$<NOT:$<CONFIG:Debug>>:${_heif_lib}>")
    endforeach()
    target_compile_definitions(MediaHubEnhancement PUBLIC
        "$<$<NOT:$<CONFIG:Debug>>:MEDIAHUB_HAVE_HEIC=1>"
        "$<$<CONFIG:Debug>:MEDIAHUB_HAVE_HEIC=0>"
        "$<$<NOT:$<CONFIG:Debug>>:LIBHEIF_STATIC_BUILD>"
        "$<$<NOT:$<CONFIG:Debug>>:LIBDE265_STATIC_BUILD>"
    )
else()
    target_compile_definitions(MediaHubEnhancement PUBLIC MEDIAHUB_HAVE_HEIC=0)
endif()

if(MSVC)
    target_compile_options(MediaHubEnhancement PRIVATE
        /W4
        /utf-8
        /permissive-
    )
    target_compile_definitions(MediaHubEnhancement PUBLIC
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
endif()

# --------------------------------------------------
# 图片增强测试程序
# --------------------------------------------------

qt_add_executable(MediaHubImageTest
    Image/ImageEnhancementTest.cpp
)

# HEIC 解码的独立验证程序（不影响主程序）
qt_add_executable(MediaHubHeicTest
    Image/HeicTest.cpp
)

# 格式识别验证程序：确认「只看内容不看扩展名」的覆盖面
qt_add_executable(MediaHubFormatTest
    Image/FormatDetectTest.cpp
)

target_link_libraries(MediaHubImageTest PRIVATE
    Qt6::Gui
    MediaHubEnhancement
)

target_link_libraries(MediaHubHeicTest PRIVATE
    Qt6::Gui
    MediaHubEnhancement
)

target_link_libraries(MediaHubFormatTest PRIVATE
    Qt6::Gui
    Qt6::Core
    MediaHubEnhancement
)

if(MSVC)
    target_compile_options(MediaHubImageTest PRIVATE
        /utf-8
        /permissive-
    )
    target_compile_options(MediaHubHeicTest PRIVATE
        /utf-8
        /permissive-
    )
    target_compile_options(MediaHubFormatTest PRIVATE
        /utf-8
        /permissive-
    )
endif()

set_target_properties(MediaHubImageTest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/MediaHub"
)

set_target_properties(MediaHubHeicTest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/MediaHub"
)

set_target_properties(MediaHubFormatTest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/MediaHub"
)

# 测试程序和主程序部署同一套运行时依赖
if(COMMAND MediaHub_deploy_runtime)
    MediaHub_deploy_runtime(MediaHubImageTest)
    MediaHub_deploy_runtime(MediaHubHeicTest)
    MediaHub_deploy_runtime(MediaHubFormatTest)
endif()

# --------------------------------------------------
# 离线视频增强测试程序
# --------------------------------------------------

qt_add_executable(MediaHubVideoTest
    Offline/OfflineVideoTest.cpp
)

target_link_libraries(MediaHubVideoTest PRIVATE
    Qt6::Gui
    Qt6::Core
    MediaHubEnhancement
)

if(MSVC)
    target_compile_options(MediaHubVideoTest PRIVATE
        /utf-8
        /permissive-
    )
endif()

set_target_properties(MediaHubVideoTest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/MediaHub"
)

if(COMMAND MediaHub_deploy_runtime)
    MediaHub_deploy_runtime(MediaHubVideoTest)
endif()
