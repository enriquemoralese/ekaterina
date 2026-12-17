cmake_minimum_required(VERSION 3.24)

set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

project(Ekaterina VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(EKATERINA_JUCE_VERSION "8.0.18")
if(NOT EXISTS "${CMAKE_SOURCE_DIR}/external/JUCE/CMakeLists.txt")
    message(FATAL_ERROR "Falta JUCE: git clone --depth 1 --branch 8.0.18-security https://github.com/juce-framework/JUCE.git external/JUCE")
endif()
file(STRINGS "${CMAKE_SOURCE_DIR}/external/JUCE/CMakeLists.txt" EKATERINA_LINEA_JUCE REGEX "^project\\(JUCE VERSION")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" EKATERINA_JUCE_ENCONTRADA "${EKATERINA_LINEA_JUCE}")
if(NOT EKATERINA_JUCE_ENCONTRADA VERSION_EQUAL EKATERINA_JUCE_VERSION)
    message(FATAL_ERROR "JUCE ${EKATERINA_JUCE_ENCONTRADA} no es la versión fijada ${EKATERINA_JUCE_VERSION}")
endif()
add_subdirectory(external/JUCE)

set(EKATERINA_AVISOS -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion -Wno-float-conversion -Wno-implicit-int-float-conversion -Werror)

add_library(ekaterina_motor STATIC
    engine/Motor.cpp)
target_include_directories(ekaterina_motor PUBLIC engine)
target_compile_options(ekaterina_motor PRIVATE ${EKATERINA_AVISOS})

add_library(ekaterina_carga INTERFACE)
target_sources(ekaterina_carga INTERFACE ${CMAKE_SOURCE_DIR}/engine/carga/Cargador.cpp)
target_link_libraries(ekaterina_carga INTERFACE ekaterina_motor juce::juce_audio_formats juce::juce_cryptography)

add_subdirectory(plugin)
add_subdirectory(render)
add_subdirectory(tools/captura)

enable_testing()
add_subdirectory(tests/motor)
