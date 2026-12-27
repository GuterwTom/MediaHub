# 自检测试：只覆盖不依赖窗口和 GPU 的纯逻辑。
# 构建产物在 out\build\ninja-rel\tests\MediaHubTests.exe，直接运行，退出码 0 表示全过。

add_executable(MediaHubTests
    tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/../Storage/ShortcutRegistry.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Storage/ShortcutRegistry.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../Storage/ResumeStore.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Storage/ResumeStore.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../Realtime/ViewportMap.h
)

target_include_directories(MediaHubTests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${MEDIAHUB_SOURCE_ROOT}/third_party/WebView2/build/native/include
)

target_link_libraries(MediaHubTests PRIVATE
    Qt6::Widgets
)

if(MSVC)
    target_compile_options(MediaHubTests PRIVATE
        /W4
        /utf-8
        /permissive-
    )
    target_compile_definitions(MediaHubTests PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
endif()
