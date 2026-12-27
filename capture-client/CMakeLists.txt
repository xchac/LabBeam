cmake_minimum_required(VERSION 3.21)

project(LabBeamCapture VERSION 0.4.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

enable_testing()

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Multimedia)
find_package(Threads REQUIRED)
qt_standard_project_setup()

# ---------------------------------------------------------------------------
# FFmpeg 开发文件（共享构建：include/、lib/、bin/）。
# 查找顺序：
#   1. -DFFMPEG_ROOT=... 或环境变量 FFMPEG_ROOT；
#   2. PATH 上的 ffmpeg.exe（推导其安装根目录）；
#   3. Gyan FFmpeg 的 WinGet 包目录（本机 Qt Creator 环境可能不继承 shell PATH）。
# 需要时用 -DFFMPEG_ROOT=<路径> 覆盖。
# ---------------------------------------------------------------------------
set(FFMPEG_ROOT "" CACHE PATH "Root of an FFmpeg shared build (include/, lib/, bin/)")

if(NOT FFMPEG_ROOT AND DEFINED ENV{FFMPEG_ROOT} AND NOT "$ENV{FFMPEG_ROOT}" STREQUAL "")
    set(FFMPEG_ROOT "$ENV{FFMPEG_ROOT}")
endif()

if(NOT FFMPEG_ROOT OR NOT EXISTS "${FFMPEG_ROOT}/include/libavcodec/avcodec.h")
    find_program(FFMPEG_EXECUTABLE NAMES ffmpeg ffmpeg.exe)
    if(FFMPEG_EXECUTABLE)
        get_filename_component(_ffmpeg_bin "${FFMPEG_EXECUTABLE}" DIRECTORY)
        get_filename_component(_ffmpeg_root_from_path "${_ffmpeg_bin}" DIRECTORY)
        if(EXISTS "${_ffmpeg_root_from_path}/include/libavcodec/avcodec.h")
            set(FFMPEG_ROOT "${_ffmpeg_root_from_path}")
        endif()
    endif()
endif()

if(NOT FFMPEG_ROOT OR NOT EXISTS "${FFMPEG_ROOT}/include/libavcodec/avcodec.h")
    file(GLOB _ffmpeg_winget_candidates
        "$ENV{LOCALAPPDATA}/Microsoft/WinGet/Packages/Gyan.FFmpeg.Shared_*/ffmpeg-*/bin/ffmpeg.exe")
    if(_ffmpeg_winget_candidates)
        list(SORT _ffmpeg_winget_candidates)
        list(GET _ffmpeg_winget_candidates -1 _ffmpeg_candidate_exe)
        get_filename_component(_ffmpeg_candidate_bin "${_ffmpeg_candidate_exe}" DIRECTORY)
        get_filename_component(_ffmpeg_candidate_root "${_ffmpeg_candidate_bin}" DIRECTORY)
        if(EXISTS "${_ffmpeg_candidate_root}/include/libavcodec/avcodec.h")
            set(FFMPEG_ROOT "${_ffmpeg_candidate_root}")
        endif()
    endif()
endif()

if(NOT FFMPEG_ROOT OR NOT EXISTS "${FFMPEG_ROOT}/include/libavcodec/avcodec.h")
    message(FATAL_ERROR "FFmpeg development files not found. Set -DFFMPEG_ROOT=<path with include/, lib/, bin/> (or FFMPEG_ROOT env var).")
endif()

message(STATUS "FFmpeg root: ${FFMPEG_ROOT}")
set(FFMPEG_INCLUDE_DIR "${FFMPEG_ROOT}/include")
set(FFMPEG_LIBRARY_DIR "${FFMPEG_ROOT}/lib")

foreach(_ffmpeg_component avformat avcodec avutil swscale)
    if(MSVC)
        set(_ffmpeg_lib_names "${_ffmpeg_component}.lib")
    else()
        set(_ffmpeg_lib_names "lib${_ffmpeg_component}.dll.a" "${_ffmpeg_component}.lib")
    endif()
    find_file(FFMPEG_${_ffmpeg_component}_LIBRARY
        NAMES ${_ffmpeg_lib_names}
        PATHS "${FFMPEG_LIBRARY_DIR}"
        NO_DEFAULT_PATH)
    if(NOT FFMPEG_${_ffmpeg_component}_LIBRARY)
        message(FATAL_ERROR "FFmpeg library not found: ${_ffmpeg_component} in ${FFMPEG_LIBRARY_DIR}")
    endif()
    message(STATUS "FFmpeg ${_ffmpeg_component}: ${FFMPEG_${_ffmpeg_component}_LIBRARY}")

    add_library(FFmpeg::${_ffmpeg_component} UNKNOWN IMPORTED)
    set_target_properties(FFmpeg::${_ffmpeg_component} PROPERTIES
        IMPORTED_LOCATION "${FFMPEG_${_ffmpeg_component}_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}")
endforeach()

# 界面组件（主题、火花线指标卡、卡片选择器等）集中放在 src/ui/ 下，
# 便于界面演进时不改动采集/编码管线文件。头文件一并加入目标，供 AUTOMOC 处理 Q_OBJECT。
file(GLOB LABBEAM_UI_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/*.h")
list(SORT LABBEAM_UI_SOURCES)

qt_add_executable(LabBeamCapture WIN32
    src/main.cpp
    src/mainwindow.h
    src/mainwindow.cpp
    src/previewwidget.h
    src/previewwidget.cpp
    src/regionselector.h
    src/regionselector.cpp
    src/screencapturer.h
    src/screencapturer.cpp
    src/latestframeslot.h
    src/capturetypes.h
    src/framehub.h
    src/boundedqueue.h
    src/timelineclock.h
    src/audiocapture.h
    src/audiocapture.cpp
    src/mediapipeline.h
    src/mediapipeline.cpp
    src/headlessrunner.h
    src/headlessrunner.cpp
    src/logging.h
    src/logging.cpp
    src/logtail.h
    src/logtail.cpp
    src/outputhistory.h
    src/outputhistory.cpp
    ${LABBEAM_UI_SOURCES}
)

target_include_directories(LabBeamCapture PRIVATE src src/ui)

target_link_libraries(LabBeamCapture PRIVATE
    Qt6::Widgets
    Qt6::Multimedia
    FFmpeg::avformat
    FFmpeg::avcodec
    FFmpeg::avutil
    FFmpeg::swscale
    gdi32
    user32
    dwmapi
)

target_compile_definitions(LabBeamCapture PRIVATE
    LABBEAM_VERSION="${PROJECT_VERSION}"
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

if(MSVC)
    target_compile_options(LabBeamCapture PRIVATE /utf-8 /W4)
else()
    target_compile_options(LabBeamCapture PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Qt 6.11 MinGW 套件自身也带一个 avcodec-61.dll（Qt Multimedia 的 FFmpeg，缺 libx264）。
# Windows 会优先从可执行文件所在目录加载 DLL，因此把完整的 Gyan FFmpeg 运行时
# 复制到 exe 旁边，Qt Creator 运行与打包运行都不会误加载 Qt 自带的 avcodec。
file(GLOB _ffmpeg_runtime_dlls
    "${FFMPEG_ROOT}/bin/avcodec-*.dll"
    "${FFMPEG_ROOT}/bin/avformat-*.dll"
    "${FFMPEG_ROOT}/bin/avutil-*.dll"
    "${FFMPEG_ROOT}/bin/swscale-*.dll"
    "${FFMPEG_ROOT}/bin/swresample-*.dll")
if(NOT _ffmpeg_runtime_dlls)
    message(FATAL_ERROR "FFmpeg runtime DLLs not found under ${FFMPEG_ROOT}/bin")
endif()
add_custom_command(TARGET LabBeamCapture POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_ffmpeg_runtime_dlls} "$<TARGET_FILE_DIR:LabBeamCapture>"
    COMMENT "Copying FFmpeg runtime DLLs next to LabBeamCapture.exe")

# 队列/PTS 逻辑的无依赖单元测试。运行：
#   ctest --test-dir capture-client/build --output-on-failure
add_executable(labbeam_core_tests
    tests/test_core.cpp
    src/boundedqueue.h
    src/timelineclock.h
)
target_include_directories(labbeam_core_tests PRIVATE src)
target_link_libraries(labbeam_core_tests PRIVATE Threads::Threads)
if(MSVC)
    target_compile_options(labbeam_core_tests PRIVATE /utf-8 /W4)
else()
    target_compile_options(labbeam_core_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME core_tests COMMAND labbeam_core_tests)

# 界面指标目录 / 1 Hz 历史追踪 / 卡片选择持久化单元测试，仅依赖 QtCore。
add_executable(labbeam_ui_logic_tests
    tests/test_metrics.cpp
    src/ui/metrics.cpp
    src/ui/metrics.h
)
target_include_directories(labbeam_ui_logic_tests PRIVATE src src/ui)
target_link_libraries(labbeam_ui_logic_tests PRIVATE Qt6::Core)
if(MSVC)
    target_compile_options(labbeam_ui_logic_tests PRIVATE /utf-8 /W4)
else()
    target_compile_options(labbeam_ui_logic_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME ui_logic_tests COMMAND labbeam_ui_logic_tests)

# 阶段 1D 数据层单元测试：日志解析/尾随 + 输出历史 JSON 持久化，仅依赖 QtCore。
add_executable(labbeam_state_tests
    tests/test_state.cpp
    src/logtail.cpp
    src/logtail.h
    src/outputhistory.cpp
    src/outputhistory.h
)
target_include_directories(labbeam_state_tests PRIVATE src)
target_link_libraries(labbeam_state_tests PRIVATE Qt6::Core)
if(MSVC)
    target_compile_options(labbeam_state_tests PRIVATE /utf-8 /W4)
else()
    target_compile_options(labbeam_state_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME state_tests COMMAND labbeam_state_tests)
