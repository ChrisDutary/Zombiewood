cmake_minimum_required(VERSION 3.25)
project(zombiewood VERSION 0.3.1 LANGUAGES C CXX)
if(APPLE)
  enable_language(OBJCXX)  # frontend de macOS: AVFoundation (videos) y AppKit (dialogo de archivos)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# __FILE__ (tambien el de las dependencias de FetchContent) sin la ruta absoluta de quien compila: acaba en los binarios.
if(MSVC)
  file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}/" _zw_trim_bin)
  file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}/" _zw_trim_src)
  add_compile_options("/d1trimfile:${_zw_trim_bin}" "/d1trimfile:${_zw_trim_src}")
else()
  add_compile_options("-fmacro-prefix-map=${CMAKE_BINARY_DIR}/=" "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")
endif()

include(CTest)
include(ZwDependencies)

if(MSVC)
  add_compile_options(/W3 /utf-8 /permissive- /Zc:__cplusplus)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
else()
  # Linux (GCC/Clang): el frame pointer se conserva para que el informe de cierre (backtrace) sea util.
  add_compile_options(-Wall -Wno-unused-function -Wno-unused-variable -Wno-sign-compare -fno-omit-frame-pointer)
endif()

add_subdirectory(src)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
