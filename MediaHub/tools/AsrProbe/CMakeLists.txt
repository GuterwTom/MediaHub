# MediaHubAsr：实时字幕原型（WASAPI 环回 + sherpa-onnx 流式识别）
# 只是量数据用的控制台程序，不进 MediaHub 主程序。

set(_sherpa "${MEDIAHUB_SOURCE_ROOT}/third_party/sherpa-onnx")

if(NOT EXISTS "${_sherpa}/bin/sherpa-onnx-c-api.lib")
    message(FATAL_ERROR "找不到 sherpa-onnx 导入库，检查 third_party/sherpa-onnx")
endif()

add_executable(MediaHubAsr main.cpp)

# 必须单独放一个子目录：主程序目录里已经有一个 1.24 版的 onnxruntime.dll（Real-ESRGAN 用），
# sherpa 要的是 1.28，同名 DLL 放在一起会被 Windows 按基名复用到错的那份上
# （实测报错："requested API version [28] is not available ... ORT 1.24.4" 然后直接崩）。
set_target_properties(MediaHubAsr PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/asr"
)

target_include_directories(MediaHubAsr PRIVATE
    "${_sherpa}/include"
)

target_link_libraries(MediaHubAsr PRIVATE
    "${_sherpa}/bin/sherpa-onnx-c-api.lib"
    ole32
    propsys
    mmdevapi
)

if(MSVC)
    target_compile_features(MediaHubAsr PRIVATE cxx_std_20)
    target_compile_options(MediaHubAsr PRIVATE /W3 /utf-8 /permissive-)
    target_compile_definitions(MediaHubAsr PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

# 运行库跟着 exe 走；ORT 用的是 sherpa 自带那份（与主程序的 1.24 不同版本，必须隔离）
add_custom_command(TARGET MediaHubAsr POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${_sherpa}/bin"
        "$<TARGET_FILE_DIR:MediaHubAsr>"
    COMMENT "部署 sherpa-onnx 运行库"
    VERBATIM
)

# 主程序找助手的位置是 <MediaHub.exe 所在目录>/asr/MediaHubAsr.exe
# （见 MpvPlayerWindow::resDirCandidates("asr/MediaHubAsr.exe")）。
# 只把产物放在 ${CMAKE_BINARY_DIR}/asr 是不够的：父目录不同，运行时会出现
# "找不到语音助手"、实时字幕点了没反应，打包时也很容易漏掉这个 exe。
# 这里补一次复制，保证 build 完直接能用；打包时整份 asr 目录跟着 exe 走。
add_custom_command(TARGET MediaHubAsr POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:MediaHub>/asr"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "$<TARGET_FILE_DIR:MediaHubAsr>"
        "$<TARGET_FILE_DIR:MediaHub>/asr"
    COMMENT "复制语音助手到 MediaHub/asr（含 sherpa 运行库）"
    VERBATIM
)