cmake_minimum_required(VERSION 3.21)

project(LabBeamCapture VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

enable_testing()

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
find_package(Threads REQUIRED)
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

# Dependency-free tests for the queue/PTS primitives. Run:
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
