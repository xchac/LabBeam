cmake_minimum_required(VERSION 3.21)

project(LabBeamCapture VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

enable_testing()

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Multimedia)
find_package(Threads REQUIRED)
qt_standard_project_setup()

# ---------------------------------------------------------------------------
# FFmpeg development files (shared build: include/, lib/, bin/).
# Resolution order:
#   1. -DFFMPEG_ROOT=... or the FFMPEG_ROOT environment variable;
#   2. ffmpeg.exe on PATH (derive its installation root);
#   3. Gyan FFmpeg WinGet package (this machine's Qt Creator environment may
#      not inherit the shell PATH).
# Override with -DFFMPEG_ROOT=<path> if needed.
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

# UI components (theme, sparkline cards, picker, etc.) live under src/ui/ so
# the UI layer can evolve without touching the capture/encode pipeline files.
# Headers are included too so AUTOMOC picks up Q_OBJECT classes.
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

# The Qt 6.11 MinGW kit also ships an avcodec-61.dll (Qt Multimedia's FFmpeg,
# without libx264). Windows resolves DLLs from the executable directory before
# PATH, so put the full Gyan FFmpeg runtime next to the exe for both Qt Creator
# runs and packaged runs. This avoids accidentally loading Qt's avcodec.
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

# Small dependency-free tests for queue/PTS logic. Run:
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
