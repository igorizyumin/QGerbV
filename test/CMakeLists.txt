# The top level unconditionally calls enable_testing() + add_subdirectory(test);
# honour an explicit -DBUILD_TESTING=OFF and skip the test targets (including
# the Qt6 lookup below) entirely.  BUILD_TESTING is normally undefined here
# (the parent never includes CTest), in which case the tests build as before.
if(DEFINED BUILD_TESTING AND NOT BUILD_TESTING)
    return()
endif()

find_program(BASH_PROGRAM bash REQUIRED)

# Run the file-based tests from a build-side directory so their generated
# artifacts (outputs/, mismatch/ and the files produced by the "!" entries
# of tests.list) never land in the source tree.
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test)

add_test(
    NAME gerbv_regression_tests
    COMMAND ${BASH_PROGRAM} ${CMAKE_CURRENT_SOURCE_DIR}/run_tests.sh
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/test
)

find_package(Qt6 COMPONENTS Core REQUIRED)

# Round-trip of the JSON project format (save -> reload -> compare).
add_executable(test_projectfile test_projectfile.cpp
              ${CMAKE_CURRENT_SOURCE_DIR}/../qt/ProjectFile.cpp)
target_include_directories(test_projectfile PRIVATE
              ${CMAKE_CURRENT_SOURCE_DIR}/../qt)
target_link_libraries(test_projectfile PRIVATE Qt6::Core gerbv-shared
                      compilation-flags config)
add_test(NAME project_file_roundtrip
         COMMAND test_projectfile ${CMAKE_CURRENT_SOURCE_DIR}/inputs)

# Byte-exact goldens for the non-PNG export formats.
add_test(NAME export_goldens
         COMMAND ${BASH_PROGRAM} ${CMAKE_CURRENT_SOURCE_DIR}/run_export_tests.sh
         WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/test)

# No-crash regression fixtures for the file-triggerable memory-safety bugs
# fixed in the 2026-12 code review (test/safety.list).
add_test(NAME safety_tests
         COMMAND ${BASH_PROGRAM} ${CMAKE_CURRENT_SOURCE_DIR}/run_safety_tests.sh
         WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/test)

foreach(_test gerbv_regression_tests project_file_roundtrip export_goldens safety_tests)
    set_tests_properties(${_test} PROPERTIES
        ENVIRONMENT "GERBV=$<TARGET_FILE:QGerbV>")
    if(WIN32)
        set_tests_properties(${_test} PROPERTIES
            ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:gerbv-shared>")
    else()
        set_tests_properties(${_test} PROPERTIES
            ENVIRONMENT_MODIFICATION
            "LD_LIBRARY_PATH=path_list_prepend:$<TARGET_FILE_DIR:gerbv-shared>")
    endif()
endforeach()
