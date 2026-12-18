# Triplet de vcpkg usado por los presets de macOS (VCPKG_OVERLAY_TRIPLETS): el arm64-osx oficial (bibliotecas
# estaticas), salvo ANGLE, que SDL2 carga en runtime como driver GLES/EGL (libEGL.dylib / libGLESv2.dylib).
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
if(PORT STREQUAL "angle")
  set(VCPKG_LIBRARY_LINKAGE dynamic)
endif()
set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES arm64)
set(VCPKG_OSX_DEPLOYMENT_TARGET 13.3)  # std::format con coma flotante (to_chars) exige 13.3

# __FILE__ relativo a buildtrees/: que la ruta (y el usuario) de quien compila no acabe en los binarios.
if(DEFINED BUILDTREES_DIR AND NOT BUILDTREES_DIR MATCHES " ")
  string(REGEX REPLACE "/+$" "" _zw_buildtrees "${BUILDTREES_DIR}")
  set(VCPKG_C_FLAGS "-ffile-prefix-map=${_zw_buildtrees}/=")
  set(VCPKG_CXX_FLAGS "${VCPKG_C_FLAGS}")
endif()
