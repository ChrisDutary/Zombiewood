# Codigo comun + una implementacion por plataforma de platform.h (dialogos, informe de cierre, icono/cursor
# incrustados) y de video.h (Media Foundation en Windows, AVFoundation en macOS; FFmpeg en Linux).
add_library(zw_frontend STATIC window.cpp game.cpp input.cpp png.cpp
                               settings.cpp setup.cpp menu.cpp saves.cpp cursor.cpp i18n.cpp hud.cpp online_ui.cpp pad_nav.cpp update_check.cpp)
target_compile_definitions(zw_frontend PUBLIC ZW_VERSION="${PROJECT_VERSION}")
target_link_libraries(zw_frontend PUBLIC zw_core zw_imgui zw_installer zw_hle_libc SDL2::SDL2
                                  PRIVATE zw_loader zw_cpu zw_hle_gles zw_hle_audio zw_jni zw_gles)
target_include_directories(zw_frontend PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
# Issue #11: navegacion espacial de los menus con mando (solo cabecera, sin SDL ni datos del juego).
if(BUILD_TESTING)
  add_executable(zw_test_frontend_nav ${PROJECT_SOURCE_DIR}/tests/frontend/test_nav.cpp)
  target_include_directories(zw_test_frontend_nav PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
  add_test(NAME frontend_nav COMMAND zw_test_frontend_nav)
  # Issue #19: migracion del mapa de controles (Mapper::Effective; enlaza el frontend por input.cpp).
  add_executable(zw_test_frontend_input ${PROJECT_SOURCE_DIR}/tests/frontend/test_input.cpp)
  target_link_libraries(zw_test_frontend_input PRIVATE zw_frontend)
  add_test(NAME frontend_input COMMAND zw_test_frontend_input)
endif()
if(WIN32)
  target_sources(zw_frontend PRIVATE video.cpp platform_win.cpp)
  # mf*: videos; comdlg32: dialogo de abrir archivo; dbghelp: informe de cierre inesperado (MiniDumpWriteDump);
  # winhttp: aviso de version nueva (en Linux se usa el curl/wget del sistema, sin dependencias de build).
  target_link_libraries(zw_frontend PRIVATE mfplat mfreadwrite mfuuid ole32 comdlg32 dbghelp winhttp)
else()
  if(APPLE)
    target_sources(zw_frontend PRIVATE video_mac.mm platform_mac.cpp dialog_mac.mm)
    set_source_files_properties(video_mac.mm dialog_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(zw_frontend PRIVATE "-framework AppKit" "-framework AVFoundation" "-framework CoreMedia"
                                              "-framework CoreVideo" "-framework CoreFoundation"
                                              "-framework UniformTypeIdentifiers")
  else()
    target_sources(zw_frontend PRIVATE video_linux.cpp platform_linux.cpp)
    # Videos con FFmpeg (libavformat/libavcodec/libswscale/libswresample) via pkg-config. ZW_FFMPEG_ROOT = prefijo de
    # tools/build-ffmpeg-linux.sh (compilacion LGPL minima, la que llevan los paquetes); sin el, el FFmpeg del
    # sistema (libavformat-dev...). Sin ninguno, los videos se saltan, salvo con ZW_REQUIRE_VIDEO=ON (paquetes).
    set(ZW_FFMPEG_ROOT "" CACHE PATH "Prefijo de tools/build-ffmpeg-linux.sh (vacio = FFmpeg del sistema)")
    option(ZW_REQUIRE_VIDEO "Fallar si no se encuentra FFmpeg (videos en Linux)" OFF)
    find_package(PkgConfig)
    if(ZW_FFMPEG_ROOT)
      set(ENV{PKG_CONFIG_PATH} "${ZW_FFMPEG_ROOT}/lib/pkgconfig")
      set(ENV{PKG_CONFIG_LIBDIR} "${ZW_FFMPEG_ROOT}/lib/pkgconfig")  # nunca mezclar con el FFmpeg del sistema
    endif()
    if(PkgConfig_FOUND)
      pkg_check_modules(ZW_FFMPEG IMPORTED_TARGET libavformat libavcodec libavutil libswscale libswresample)
    endif()
    if(ZW_FFMPEG_FOUND)
      target_link_libraries(zw_frontend PRIVATE PkgConfig::ZW_FFMPEG)
      target_compile_definitions(zw_frontend PRIVATE ZW_HAVE_FFMPEG=1)
      message(STATUS "Videos: FFmpeg ${ZW_FFMPEG_libavcodec_VERSION} (libavcodec) en ${ZW_FFMPEG_libavcodec_LIBDIR}")
    elseif(ZW_REQUIRE_VIDEO)
      message(FATAL_ERROR "No se encuentra FFmpeg (ZW_REQUIRE_VIDEO=ON). Ejecuta tools/build-ffmpeg-linux.sh y pasa "
                          "-DZW_FFMPEG_ROOT=<prefijo>, o instala libavformat-dev libavcodec-dev libswscale-dev "
                          "libswresample-dev")
    else()
      target_compile_definitions(zw_frontend PRIVATE ZW_HAVE_FFMPEG=0)
      message(WARNING "Sin FFmpeg: los videos del juego se saltaran (ver docs/BUILD.md, Linux)")
    endif()
  endif()
  target_link_libraries(zw_frontend PRIVATE ${CMAKE_DL_LIBS})

  # Icono y cursor (arte opcional, no versionado) incrustados como datos: lo que en Windows hacen los .rc.
  # zw_embed los convierte en build a un .cpp y escribe ademas el PNG del icono para el AppImage.
  find_package(ZLIB REQUIRED)
  add_executable(zw_embed ${PROJECT_SOURCE_DIR}/tools/embed/zw_embed.cpp)
  target_link_libraries(zw_embed PRIVATE ZLIB::ZLIB)
  set(_zw_ico "${PROJECT_SOURCE_DIR}/resources/zombiewood.ico")
  set(_zw_cur "${PROJECT_SOURCE_DIR}/resources/zombiewood_cursor.bin")
  set(_zw_embed_deps "")
  foreach(_v _zw_ico _zw_cur)
    if(EXISTS "${${_v}}")
      list(APPEND _zw_embed_deps "${${_v}}")
      message(STATUS "Arte incrustado: ${${_v}}")
    else()
      message(STATUS "Sin ${${_v}} (opcional; ver README): se usa el valor por defecto")
      set(${_v} "-")
    endif()
  endforeach()
  set(_zw_embed_cpp "${CMAKE_CURRENT_BINARY_DIR}/zw_embedded.cpp")
  set(ZW_ICON_PNG "${CMAKE_CURRENT_BINARY_DIR}/zombiewood.png" CACHE INTERNAL "Icono PNG para el AppImage")
  add_custom_command(OUTPUT "${_zw_embed_cpp}" "${ZW_ICON_PNG}"
    COMMAND zw_embed "${_zw_cur}" "${_zw_ico}" "${_zw_embed_cpp}" "${ZW_ICON_PNG}"
    DEPENDS zw_embed ${_zw_embed_deps}
    COMMENT "Incrustando icono y cursor (zw_embed)")
  target_sources(zw_frontend PRIVATE "${_zw_embed_cpp}")
endif()

add_executable(zombiewood main.cpp)
# App de ventana (sin consola): SDL2main aporta WinMain y llama a main(). Ver platform_win.cpp (AttachConsole).
set_target_properties(zombiewood PROPERTIES WIN32_EXECUTABLE TRUE)
if(NOT WIN32)
  # Exportar los simbolos del ejecutable: backtrace_symbols() del informe de cierre los necesita.
  target_link_options(zombiewood PRIVATE -rdynamic)
  # Paquete .tar.gz: las bibliotecas empaquetadas (SDL2...) van en lib/ junto al binario. En el AppImage
  # linuxdeploy reescribe el RUNPATH a $ORIGIN/../lib.
  if(APPLE)
    # macOS: Zombiewood.app. ANGLE (libEGL/libGLESv2) va en Contents/Frameworks (abajo); SDL lo carga con dlopen
    # (platform_mac.cpp le da la ruta). El icono se genera siempre desde el PNG de zw_embed: el del arte opcional
    # resources/zombiewood.ico si existe, si no uno generico. Firma: tools/package-macos.sh.
    set(_zw_icns "${CMAKE_CURRENT_BINARY_DIR}/Zombiewood.icns")
    set(_zw_iconset "${CMAKE_CURRENT_BINARY_DIR}/Zombiewood.iconset")
    add_custom_command(OUTPUT "${_zw_icns}"
      COMMAND ${CMAKE_COMMAND} -E rm -rf "${_zw_iconset}"
      COMMAND ${CMAKE_COMMAND} -E make_directory "${_zw_iconset}"
      COMMAND sips -z 16 16 "${ZW_ICON_PNG}" --out "${_zw_iconset}/icon_16x16.png" > /dev/null
      COMMAND sips -z 32 32 "${ZW_ICON_PNG}" --out "${_zw_iconset}/icon_16x16@2x.png" > /dev/null
      COMMAND sips -z 32 32 "${ZW_ICON_PNG}" --out "${_zw_iconset}/icon_32x32.png" > /dev/null
      COMMAND sips -z 64 64 "${ZW_ICON_PNG}" --out "${_zw_iconset}/icon_32x32@2x.png" > /dev/null
      COMMAND sips -z 128 128 "${ZW_ICON_PNG}" --out "${_zw_iconset}/icon_128x128.png" > /dev/null
      COMMAND sips -z 256 256 "${ZW_ICON_PNG}" --out "${_zw_iconset}/icon_128x128@2x.png" > /dev/null
      COMMAND sips -z 256 256 "${ZW_ICON_PNG}" --out "${_zw_iconset}/icon_256x256.png" > /dev/null
      COMMAND iconutil -c icns "${_zw_iconset}" -o "${_zw_icns}"
      DEPENDS "${ZW_ICON_PNG}"
      COMMENT "Generando Zombiewood.icns")
    target_sources(zombiewood PRIVATE "${_zw_icns}")
    set_source_files_properties("${_zw_icns}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(zombiewood PROPERTIES
      MACOSX_BUNDLE TRUE
      OUTPUT_NAME Zombiewood
      MACOSX_BUNDLE_INFO_PLIST "${PROJECT_SOURCE_DIR}/cmake/macos/Info.plist.in"
      # Solo este rpath (sin las rutas absolutas de vcpkg que CMake anade en build): el binario no debe llevar la
      # ruta de quien compila, y el .app tiene que funcionar movido a cualquier carpeta.
      BUILD_WITH_INSTALL_RPATH TRUE
      INSTALL_RPATH "@executable_path/../Frameworks")
    add_custom_command(TARGET zombiewood POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/tools/package/gamecontrollerdb-macos.txt"
              "$<TARGET_BUNDLE_CONTENT_DIR:zombiewood>/Resources/gamecontrollerdb.txt"
      COMMENT "Copiando gamecontrollerdb.txt (entradas de macOS) al bundle")
  else()
    set_target_properties(zombiewood PROPERTIES BUILD_RPATH "\$ORIGIN/lib")
    if(ZW_FFMPEG_ROOT AND ZW_FFMPEG_FOUND)
      # FFmpeg propio: sus .so (con el nombre del SONAME) se copian a lib/ junto al binario y el RUNPATH es solo
      # $ORIGIN/lib, asi el binario no lleva la ruta del prefijo de quien compila y funciona igual en el build y en el
      # tar.gz. linuxdeploy los encuentra ahi para el AppImage.
      set_target_properties(zombiewood PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "\$ORIGIN/lib")
      file(GLOB _zw_ff_libs "${ZW_FFMPEG_ROOT}/lib/lib*.so.[0-9]" "${ZW_FFMPEG_ROOT}/lib/lib*.so.[0-9][0-9]")
      if(NOT _zw_ff_libs)
        message(FATAL_ERROR "No hay bibliotecas de FFmpeg en ${ZW_FFMPEG_ROOT}/lib")
      endif()
      add_custom_command(TARGET zombiewood POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:zombiewood>/lib"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_zw_ff_libs} "$<TARGET_FILE_DIR:zombiewood>/lib"
        COMMENT "Copiando FFmpeg (ZW_FFMPEG_ROOT) a lib/ junto al binario")
    endif()
  endif()
  # Release empaquetado (tools/package-linux.sh): libstdc++/libgcc estaticos, para depender solo de glibc.
  option(ZW_STATIC_CXX_RUNTIME "Enlazar libstdc++ y libgcc estaticamente (paquetes de release)" OFF)
  if(ZW_STATIC_CXX_RUNTIME)
    target_link_options(zombiewood PRIVATE -static-libstdc++ -static-libgcc)
  endif()
endif()

# Icono del exe: solo si el usuario genero resources/zombiewood.ico (tools/make_icon.ps1); no se versiona.
set(ZW_ICON "${PROJECT_SOURCE_DIR}/resources/zombiewood.ico")
if(WIN32 AND EXISTS "${ZW_ICON}")
  target_sources(zombiewood PRIVATE "${PROJECT_SOURCE_DIR}/resources/zombiewood.rc")
  set_property(SOURCE "${PROJECT_SOURCE_DIR}/resources/zombiewood.rc" APPEND PROPERTY OBJECT_DEPENDS "${ZW_ICON}")
  message(STATUS "Icono de la app: ${ZW_ICON}")
else()
  message(STATUS "Sin icono de la app (genera resources/zombiewood.ico con tools/make_icon.ps1)")
endif()

# Cursor zombi (v0.2.0): solo si existe resources/zombiewood_cursor.bin (tools/make_cursor.ps1); no se versiona.
# Sin el, el juego usa el cursor normal de Windows.
set(ZW_CURSOR "${PROJECT_SOURCE_DIR}/resources/zombiewood_cursor.bin")
if(WIN32 AND EXISTS "${ZW_CURSOR}")
  target_sources(zombiewood PRIVATE "${PROJECT_SOURCE_DIR}/resources/cursor.rc")
  set_property(SOURCE "${PROJECT_SOURCE_DIR}/resources/cursor.rc" APPEND PROPERTY OBJECT_DEPENDS "${ZW_CURSOR}")
  message(STATUS "Cursor del juego: ${ZW_CURSOR}")
else()
  message(STATUS "Sin cursor del juego (genera resources/zombiewood_cursor.bin con tools/make_cursor.ps1)")
endif()
target_link_libraries(zombiewood PRIVATE zw_frontend zw_loader zw_cpu zw_hle_libc zw_hle_gles zw_hle_audio zw_jni zw_gles)
if(TARGET SDL2::SDL2main)
  target_link_libraries(zombiewood PRIVATE SDL2::SDL2main)
endif()

if(NOT WIN32 AND NOT APPLE)
  return()  # lo que sigue (copiar las bibliotecas de ANGLE) es solo para Windows y macOS
endif()

# ANGLE: copiar libEGL / libGLESv2 (.dll en Windows, .dylib en macOS) junto al exe (cargados en runtime por SDL como
# driver GLES).
foreach(_t libEGL libGLESv2)
  set(_loc "")
  foreach(_prop IMPORTED_LOCATION_RELEASE IMPORTED_LOCATION_DEBUG IMPORTED_LOCATION)
    if(NOT _loc)
      get_target_property(_loc unofficial::angle::${_t} ${_prop})
    endif()
  endforeach()
  if(NOT _loc)
    message(FATAL_ERROR "No se encontro la DLL de unofficial::angle::${_t}")
  endif()
  list(APPEND ZW_ANGLE_DLLS "${_loc}")
endforeach()
# El ANGLE de vcpkg importa z.dll (zlib release) tambien en debug.
list(GET ZW_ANGLE_DLLS 0 _first)
get_filename_component(_angle_bin "${_first}" DIRECTORY)
if(WIN32 AND EXISTS "${_angle_bin}/z.dll")
  list(APPEND ZW_ANGLE_DLLS "${_angle_bin}/z.dll")
endif()
message(STATUS "ANGLE DLLs: ${ZW_ANGLE_DLLS}")
if(APPLE)
  set(_zw_angle_dest "$<TARGET_BUNDLE_CONTENT_DIR:zombiewood>/Frameworks")
else()
  set(_zw_angle_dest "$<TARGET_FILE_DIR:zombiewood>")
endif()
add_custom_command(TARGET zombiewood POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${_zw_angle_dest}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ZW_ANGLE_DLLS} "${_zw_angle_dest}"
  COMMENT "Copiando ANGLE (libEGL/libGLESv2) junto al exe (macOS: Contents/Frameworks)")
