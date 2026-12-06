######
# Qt6 frontend for gerbv.
# Replaces the former GTK2 application; links the same core library.

find_package(Qt6 REQUIRED COMPONENTS Widgets PrintSupport)

add_executable(gerbv-qt)
set_target_properties(gerbv-qt PROPERTIES
                      OUTPUT_NAME gerbv-qt
                      AUTOMOC ON)

target_sources(gerbv-qt PRIVATE
               main.cpp
               AnalyzeDialog.cpp AnalyzeDialog.h
               BoardView.cpp BoardView.h
               Export.cpp Export.h
               FormatDialog.cpp FormatDialog.h
               ExportDialog.cpp ExportDialog.h
               LayerList.cpp LayerList.h
               LogHub.cpp LogHub.h
               MainWindow.cpp MainWindow.h
               MessagesPane.cpp MessagesPane.h
               ObjectReport.cpp ObjectReport.h
               RulerWidget.cpp RulerWidget.h
               Units.h)

target_include_directories(gerbv-qt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_compile_definitions(gerbv-qt PRIVATE GERBV_VERSION_STRING="${PROJECT_VERSION}")

target_sources(gerbv-qt PRIVATE
               ${CMAKE_CURRENT_SOURCE_DIR}/../src/project.c
               ${CMAKE_CURRENT_SOURCE_DIR}/../src/lrealpath.c)

target_link_libraries(gerbv-qt PRIVATE
                      Qt6::Widgets
                      Qt6::PrintSupport
                      gerbv-shared
                      tinyscheme
                      gettext_support
                      compilation-flags
                      config)

if(APPLE)
    set_target_properties(gerbv-qt PROPERTIES
                          INSTALL_RPATH "${CMAKE_INSTALL_FULL_LIBDIR}")
endif()

install(TARGETS gerbv-qt)