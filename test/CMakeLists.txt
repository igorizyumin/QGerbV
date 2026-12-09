find_program(BASH_PROGRAM bash REQUIRED)

add_test(
    NAME gerbv_regression_tests
    COMMAND ${BASH_PROGRAM} ${CMAKE_CURRENT_SOURCE_DIR}/run_tests.sh
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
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
         WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

foreach(_test gerbv_regression_tests project_file_roundtrip export_goldens)
    set_tests_properties(${_test} PROPERTIES
        ENVIRONMENT "GERBV=$<TARGET_FILE:gerbv-qt>")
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
