
######
# Building the library, installed as libgerbv.
# The naming convention is to avoid name clashing in targets

add_library(gerbv-lib INTERFACE)
target_sources(gerbv-lib INTERFACE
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
                tooltable.cpp)
target_link_libraries(gerbv-lib INTERFACE compilation-flags config gettext_support)

# DXF support, always using the bundled one
target_sources(gerbv-lib INTERFACE export-dxf.cpp)

# We must include dxflib_bundle in respective actual library,
# probably because it is an OBJECT that actually get compiled/linked
# in there and not when in an INTERFACE library
#target_link_libraries(gerbv INTERFACE dxflib_bundled)

##
## Lets build the shared version, aka libgerbv.so
add_library(gerbv-shared SHARED)
target_link_libraries(gerbv-shared PRIVATE gerbv-lib dxflib_bundled)

set_target_properties(gerbv-shared PROPERTIES
                   VERSION 1.11.0
                   SOVERSION 1
                   PUBLIC_HEADER gerbv.h
                   OUTPUT_NAME gerbv)

install(TARGETS gerbv-shared
        PUBLIC_HEADER
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${CMAKE_PROJECT_NAME})

##
## Lets build the static version of libgerbv, aka libgerbv.a
add_library(gerbv-static STATIC)
target_link_libraries(gerbv-static PRIVATE gerbv-lib dxflib_bundled)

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
