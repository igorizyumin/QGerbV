
######
# Building the library, installed as libgerbv.
# The naming convention is to avoid name clashing in targets

# The core library sources are compiled exactly once into this object
# library; both the shared and the static variant below link its objects.
add_library(gerbv-lib OBJECT)
target_sources(gerbv-lib PRIVATE
                amacro.cpp amacro.h
                csv.cpp csv.h csv_defines.h
                draw.cpp draw.h
                drill.cpp drill.h
                drill_stats.cpp drill_stats.h
                export-drill.cpp
                export-geda-pcb.cpp
                export-image.cpp
                export-svg.cpp export-svg.h
                export-isel-drill.cpp
                export-rs274x.cpp
                gerb_file.cpp gerb_file.h
                gerb_image.cpp gerb_image.h
                gerb_stats.cpp gerb_stats.h
                gerber.cpp gerber.h
                gerbv.cpp gerbv.h
                gerbv_log.cpp gerbv_log.h
                pick-and-place.cpp pick-and-place.h
                selection.cpp selection.h
                tooltable.cpp
                # DXF support, always using the bundled one
                export-dxf.cpp)
# gerbv.h includes cairo.h, so the cairo include directory (via
# compilation-flags) is part of the public interface; config,
# gettext_support and the bundled dxflib are implementation details of
# the compiled objects only.
target_include_directories(gerbv-lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gerbv-lib PUBLIC compilation-flags)
target_link_libraries(gerbv-lib PRIVATE config gettext_support dxflib_bundled)
# The objects are linked into the shared library, so they must be PIC.
set_target_properties(gerbv-lib PROPERTIES POSITION_INDEPENDENT_CODE ON)

##
## Lets build the shared version, aka libgerbv.so
add_library(gerbv-shared SHARED)
target_link_libraries(gerbv-shared PUBLIC gerbv-lib)
target_link_libraries(gerbv-shared PRIVATE dxflib_bundled)

# Public headers of the installed library. gerbv.h includes gerbv_log.h,
# so both must be installed for consumers of libgerbv.pc to compile.
target_sources(gerbv-shared PUBLIC
               FILE_SET cxx_headers
               TYPE HEADERS
               BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
               FILES gerbv.h gerbv_log.h)

set_target_properties(gerbv-shared PROPERTIES
                   VERSION 1.11.0
                   SOVERSION 1
                   OUTPUT_NAME gerbv)

install(TARGETS gerbv-shared
        FILE_SET cxx_headers
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${CMAKE_PROJECT_NAME})

##
## Lets build the static version of libgerbv, aka libgerbv.a
add_library(gerbv-static STATIC)
target_link_libraries(gerbv-static PUBLIC gerbv-lib)
target_link_libraries(gerbv-static PRIVATE dxflib_bundled)

set_target_properties(gerbv-static PROPERTIES
                   OUTPUT_NAME gerbv)

install(TARGETS gerbv-static)

set(prefix ${CMAKE_INSTALL_PREFIX})
set(exec_prefix "\$\{prefix\}")
set(libdir "\$\{prefix\}/${CMAKE_INSTALL_LIBDIR}")
set(includedir "\$\{prefix\}/${CMAKE_INSTALL_INCLUDEDIR}")
set(PACKAGE ${PROJECT_NAME})
configure_file(libgerbv.pc.in libgerbv.pc @ONLY)

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/libgerbv.pc
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
