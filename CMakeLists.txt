cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project(CardboardVRTheater VERSION 1.0.0)

add_library(${PROJECT_NAME} SHARED
    src/main.cpp
    src/sensors.cpp
    src/gaze_input.cpp
    src/stereo_renderer.cpp
)

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "GEODE_SDK environment variable is not set")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)

target_link_libraries(${PROJECT_NAME} android log)
setup_geode_mod(${PROJECT_NAME})
