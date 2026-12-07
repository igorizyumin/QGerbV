
set(GETTEXT_DOMAIN "gerbv")
set(GETTEXT_TARGET "gerbv-translations")
set(GETTEXT_OUTPUT_DIR "locale")
set(GETTEXT_LANGUAGES "ja" "ru")
get_filename_component(GERBV_BINARY_DIR "${CMAKE_BINARY_DIR}" ABSOLUTE)

set(GETTEXT_SOURCES
     ${GERBV_BINARY_DIR}/config/authors.c
     ${GERBV_BINARY_DIR}/config/bugs.c
     ../src/csv.cpp
     ../src/draw.cpp
     ../src/drill.cpp
     ../src/drill_stats.cpp
     ../src/export-drill.cpp
     ../src/export-image.cpp
     ../src/export-isel-drill.cpp
     ../src/export-rs274x.cpp
     ../src/gerb_file.cpp
     ../src/gerb_image.cpp
     ../src/gerb_stats.cpp
     ../src/gerber.cpp
     ../src/gerbv.cpp
     ../src/pick-and-place.cpp
     ../src/tooltable.cpp
    )

# When we run the CMake gettext script it assumes the .po files are located at
# a certain places. So we copy the translations into the correct places
# with correct names.
# The advantage is that the translations does not get marked updated when
# doing the processing. And it is a more shallow directory structure that
# clearly signals what languages they are a translation of.
# The current CMake script used for gettext processing creates files and
# directories in the source tree which is less than optimal.
file(MAKE_DIRECTORY "locale/po/ru")
file(MAKE_DIRECTORY "locale/po/ja")
file(COPY_FILE ja.po locale/po/ja/gerbv.po)
file(COPY_FILE ru.po locale/po/ru/gerbv.po)

include(Gettext_helpers)

configure_gettext(
 DOMAIN ${GETTEXT_DOMAIN}
 TARGET_NAME ${GETTEXT_TARGET}
 SOURCES ${GETTEXT_SOURCES}
 POTFILE_DESTINATION ${GETTEXT_OUTPUT_DIR} # Relative to CURRENT_SOURCE
 XGETTEXT_ARGS
  "--keyword=_"
  "--add-comments=TRANSLATORS:"
  "--package-name=${PROJECT_NAME}"
  "--package-version=${PROJECT_VERSION}"
  "--msgid-bugs-address=spe-ciellt@github.com"
  "--copyright-holder=erri120"
  "--from-code=utf-8"
 LANGUAGES ${GETTEXT_LANGUAGES}
 BUILD_DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/${GETTEXT_OUTPUT_DIR}
 ALL
)
add_dependencies(${GETTEXT_TARGET} generated)
foreach(lang IN LISTS GETTEXT_LANGUAGES)
    add_dependencies(${GETTEXT_TARGET}-${lang} generated)
endforeach()

install(DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/${GETTEXT_OUTPUT_DIR}/ TYPE LOCALE)

# gettext https://erri120.github.io/posts/2022-05-05/
