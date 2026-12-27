cmake_minimum_required(VERSION 3.21)

project(MediaHub VERSION 1.0 LANGUAGES CXX)

# --------------------------------------------------
# C++17
# --------------------------------------------------

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# --------------------------------------------------
# 本机开发环境路径（不再写死在 CMakeLists 里）
#
# 优先级（从高到低）：
#   1. 命令行 -D 传入
#   2. 环境变量 MEDIAHUB_QT_ROOT / MEDIAHUB_QT_BIN / MEDIAHUB_NINJA / MEDIAHUB_MSVC_COMPILER
#   3. 本文件同目录下的 developer.paths.cmake（由开发者自己维护，不随源码分发）
#   4. 常见安装位置的自动探测
#
# 注意：这里不能用 `set(... CACHE ... "")` 先占位再让配置文件覆盖——
# CACHE 变量一旦存在于缓存中，后续 set(... CACHE ...) 不会改写它。
# 因此先收集候选值到普通变量，最后统一写回 cache。
# --------------------------------------------------

# 先取命令行已经传进来的值（如果用户在 VS 的 CMake 设置里填过）
set(_mh_cmd_qt_root      "${MEDIAHUB_QT_ROOT}")
set(_mh_cmd_qt_bin       "${MEDIAHUB_QT_BIN}")
set(_mh_cmd_ninja        "${MEDIAHUB_NINJA}")
set(_mh_cmd_msvc         "${MEDIAHUB_MSVC_COMPILER}")

# 再从 developer.paths.cmake 读（用普通 set，不写 cache）
set(_mh_file_qt_root "")
set(_mh_file_qt_bin  "")
set(_mh_file_ninja   "")
set(_mh_file_msvc    "")

set(_mh_paths_file "${CMAKE_CURRENT_LIST_DIR}/developer.paths.cmake")
if(EXISTS "${_mh_paths_file}")
    include("${_mh_paths_file}")
    set(_mh_file_qt_root "${MEDIAHUB_QT_ROOT}")
    set(_mh_file_qt_bin  "${MEDIAHUB_QT_BIN}")
    set(_mh_file_ninja   "${MEDIAHUB_NINJA}")
    set(_mh_file_msvc    "${MEDIAHUB_MSVC_COMPILER}")
endif()

# 环境变量作为补充
set(_mh_env_qt_root "$ENV{MEDIAHUB_QT_ROOT}")
set(_mh_env_qt_bin  "$ENV{MEDIAHUB_QT_BIN}")
set(_mh_env_ninja   "$ENV{MEDIAHUB_NINJA}")
set(_mh_env_msvc    "$ENV{MEDIAHUB_MSVC_COMPILER}")

# 按优先级挑第一个非空值
macro(_mh_pick out)
    set(${out} "")
    foreach(_cand ${ARGN})
        if("${${out}}" STREQUAL "" AND NOT "${_cand}" STREQUAL "")
            set(${out} "${_cand}")
        endif()
    endforeach()
endmacro()

_mh_pick(_qt_root "${_mh_cmd_qt_root}" "${_mh_file_qt_root}" "${_mh_env_qt_root}")
_mh_pick(_qt_bin  "${_mh_cmd_qt_bin}"  "${_mh_file_qt_bin}"  "${_mh_env_qt_bin}")
_mh_pick(_ninja   "${_mh_cmd_ninja}"   "${_mh_file_ninja}"   "${_mh_env_ninja}")
_mh_pick(_msvc    "${_mh_cmd_msvc}"    "${_mh_file_msvc}"    "${_mh_env_msvc}")

# 仍未找到 Qt 时自动探测常见安装位置
if(_qt_root STREQUAL "")
    set(_qt_candidates
        "D:/QTcreator/6.12.0/msvc2022_64"
        "C:/Qt/6.12.0/msvc2022_64"
        "D:/Qt/6.12.0/msvc2022_64"
        "C:/Qt/6.9.0/msvc2022_64"
        "D:/Qt/6.9.0/msvc2022_64"
    )
    foreach(_cand IN LISTS _qt_candidates)
        if(EXISTS "${_cand}/lib/cmake/Qt6/Qt6Config.cmake")
            set(_qt_root "${_cand}")
            message(STATUS "MediaHub: 自动探测到 Qt6 -> ${_qt_root}")
            break()
        endif()
    endforeach()
endif()

if(_qt_root STREQUAL "")
    message(FATAL_ERROR
        "找不到 Qt 6。请任选一种方式指定：\n"
        "  1. 在仓库根目录新建 developer.paths.cmake，写入：\n"
        "       set(MEDIAHUB_QT_ROOT \"D:/QTcreator/6.12.0/msvc2022_64\")\n"
        "  2. 配置时传 -DMEDIAHUB_QT_ROOT=D:/QTcreator/6.12.0/msvc2022_64\n"
        "  3. 设置环境变量 MEDIAHUB_QT_ROOT")
endif()

if(_qt_bin STREQUAL "")
    set(_qt_bin "${_qt_root}/bin")
endif()

# 统一写回 cache，供后续与子目录使用
set(MEDIAHUB_QT_ROOT       "${_qt_root}" CACHE PATH   "Qt 6 安装目录（msvc 版本）" FORCE)
set(MEDIAHUB_QT_BIN        "${_qt_bin}"  CACHE PATH   "Qt 6 bin 目录" FORCE)
set(MEDIAHUB_NINJA         "${_ninja}"   CACHE FILEPATH "Ninja 可执行文件，留空则从 PATH 查找" FORCE)
set(MEDIAHUB_MSVC_COMPILER "${_msvc}"    CACHE FILEPATH "指定 cl.exe 完整路径，留空则由 CMake 自动探测" FORCE)

list(PREPEND CMAKE_PREFIX_PATH "${MEDIAHUB_QT_ROOT}")

message(STATUS "MediaHub: CMAKE_PREFIX_PATH = ${CMAKE_PREFIX_PATH}")

# --------------------------------------------------
# 加载内层项目
# --------------------------------------------------

add_subdirectory(MediaHub)
