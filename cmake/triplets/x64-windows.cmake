# Triplet de vcpkg usado por los presets de Windows (VCPKG_OVERLAY_TRIPLETS): el x64-windows oficial, mas lo justo para
# que SDL2, ANGLE y zlib no lleven dentro la ruta de vcpkg (y con ella el usuario de Windows) de quien compila.
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE dynamic)
set(VCPKG_PROVIDED_FORTRAN ON)

# En la DLL, solo el nombre del PDB (por defecto, su ruta absoluta).
set(VCPKG_LINKER_FLAGS " /PDBALTPATH:%_PDB%")

# __FILE__ relativo a buildtrees/. Sin efecto si la ruta tiene espacios (vcpkg tampoco los recomienda).
if(DEFINED BUILDTREES_DIR AND NOT BUILDTREES_DIR MATCHES " ")
  # Sin "\" final: escaparia el separador de la lista de opciones con que vcpkg llama a CMake.
  string(REGEX REPLACE "[/\\]+$" "" _zw_buildtrees "${BUILDTREES_DIR}")
  file(TO_NATIVE_PATH "${_zw_buildtrees}" _zw_buildtrees)
  set(VCPKG_C_FLAGS " /d1trimfile:${_zw_buildtrees}")
  set(VCPKG_CXX_FLAGS "${VCPKG_C_FLAGS}")
endif()
