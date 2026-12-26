cmake_minimum_required(VERSION 3.21)

project(LabBeamCapture VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
qt_standard_project_setup()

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
    src/logging.h
    src/logging.cpp
)

target_include_directories(LabBeamCapture PRIVATE src)

target_link_libraries(LabBeamCapture PRIVATE
    Qt6::Widgets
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

# Stage 1B will add FFmpeg (libavformat/libavcodec/libavutil/libswscale/libswresample).
# Keep this file free of hard-coded machine paths: Qt Creator supplies Qt's kit,
# and scripts/build-capture.ps1 supplies the local Qt/MinGW/Ninja paths.
