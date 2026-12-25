cmake_minimum_required(VERSION 3.24)

set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

project(Ekaterina VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(EKATERINA_JUCE_VERSION "8.0.18")
if(NOT EXISTS "${CMAKE_SOURCE_DIR}/external/JUCE/CMakeLists.txt")
    message(FATAL_ERROR "JUCE missing: git clone --depth 1 --branch 8.0.18-security https://github.com/juce-framework/JUCE.git external/JUCE")
endif()
file(STRINGS "${CMAKE_SOURCE_DIR}/external/JUCE/CMakeLists.txt" EKATERINA_JUCE_LINE REGEX "^project\\(JUCE VERSION")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" EKATERINA_JUCE_FOUND "${EKATERINA_JUCE_LINE}")
if(NOT EKATERINA_JUCE_FOUND VERSION_EQUAL EKATERINA_JUCE_VERSION)
    message(FATAL_ERROR "JUCE ${EKATERINA_JUCE_FOUND} is not the pinned version ${EKATERINA_JUCE_VERSION}")
endif()
add_subdirectory(external/JUCE)

set(EKATERINA_WARNINGS -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion -Wno-float-conversion -Wno-implicit-int-float-conversion -Werror)

add_library(ekaterina_engine STATIC
    engine/Engine.cpp
    engine/Modulator.cpp
    engine/Convolver.cpp
    engine/Reverb.cpp
    engine/Synth.cpp
    engine/Wavetable.cpp
    engine/Vocal.cpp)
target_include_directories(ekaterina_engine PUBLIC engine)
target_link_libraries(ekaterina_engine PUBLIC "-framework Accelerate")
target_compile_options(ekaterina_engine PRIVATE ${EKATERINA_WARNINGS} -O3)

add_library(ekaterina_loading INTERFACE)
target_sources(ekaterina_loading INTERFACE ${CMAKE_SOURCE_DIR}/engine/loading/SampleLoader.cpp ${CMAKE_SOURCE_DIR}/engine/loading/VocalLoader.cpp)
target_link_libraries(ekaterina_loading INTERFACE ekaterina_engine juce::juce_audio_formats juce::juce_cryptography)

add_subdirectory(plugin)
add_subdirectory(render)
add_subdirectory(tools/capture)

enable_testing()
add_subdirectory(tests/engine)
add_subdirectory(tests/plugin)
