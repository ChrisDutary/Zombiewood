cmake_minimum_required(VERSION 3.25)
project(zombiewood VERSION 0.4.0 LANGUAGES C CXX)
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
if(APPLE)
  # macOS: las fuentes de FetchContent pueden venir de fuera del build dir (FETCHCONTENT_SOURCE_DIR_<DEP>, p. ej. sin
  # red); su ruta tambien se recorta, y -ffile-prefix-map cubre ademas la informacion de depuracion.
  add_compile_options("-ffile-prefix-map=${CMAKE_BINARY_DIR}/=" "-ffile-prefix-map=${CMAKE_SOURCE_DIR}/=")
  get_cmake_property(_zw_cache_vars CACHE_VARIABLES)
  foreach(_zw_var IN LISTS _zw_cache_vars)
    if(_zw_var MATCHES "^FETCHCONTENT_SOURCE_DIR_(.+)$" AND IS_ABSOLUTE "${${_zw_var}}")
      string(TOLOWER "${CMAKE_MATCH_1}" _zw_dep)
      get_filename_component(_zw_dir "${${_zw_var}}" REALPATH)
      add_compile_options("-ffile-prefix-map=${${_zw_var}}/=_deps/${_zw_dep}-src/"
                          "-ffile-prefix-map=${_zw_dir}/=_deps/${_zw_dep}-src/")
    endif()
  endforeach()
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
