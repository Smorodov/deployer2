cmake_minimum_required(VERSION 3.16)
project(Deployer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DEPLOYER_BUILD_TESTS "Build project-owned tests" ON)
option(DEPLOYER_BUILD_BENCHMARKS "Build separate performance benchmarks" OFF)

add_library(deployer_core STATIC deployer_core.cpp fuzzy_matcher.cpp fuzzy_utf8.cpp fuzzy_stream_matcher.cpp fuzzy_disk_interval_index.cpp fuzzy_selected_match_store.cpp)
target_include_directories(deployer_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

add_executable(deployer deployer.cpp)
target_link_libraries(deployer PRIVATE deployer_core)

add_executable(dpl_creator
    dpl_creator.cpp
    file_scanner_cli/src/filescanner.cpp
)
target_include_directories(dpl_creator PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/file_scanner_cli/include"
)

install(TARGETS deployer dpl_creator RUNTIME DESTINATION bin)
message(STATUS "Deployer dependencies: C++17 standard library only")

if(DEPLOYER_BUILD_TESTS)
    enable_testing()
    find_package(Threads REQUIRED)

    add_executable(compare_files tests/compare_files.cpp)
    add_executable(test_file_operations tests/test_file_operations.cpp)
    target_link_libraries(test_file_operations PRIVATE deployer_core Threads::Threads)
    add_executable(test_config_json tests/test_config_json.cpp)
    target_include_directories(test_config_json PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(patch_stage11_tests tests/test_patch_stage11.cpp tests/fuzzy_reference_matcher.cpp)
    target_link_libraries(patch_stage11_tests PRIVATE deployer_core)
    add_executable(parser_paths_stage12_tests tests/test_stage12_parser_paths.cpp)
    target_link_libraries(parser_paths_stage12_tests PRIVATE deployer_core)
    add_executable(file_reading_stage13_tests tests/test_stage13_file_reading.cpp)
    target_link_libraries(file_reading_stage13_tests PRIVATE deployer_core)
    add_executable(patch_stage23_tests tests/test_patch_stage23.cpp)
    target_link_libraries(patch_stage23_tests PRIVATE deployer_core)
    add_executable(exact_stream_matcher_stage24_tests tests/test_exact_stream_matcher.cpp)
    add_executable(fuzzy_candidate_sorter_stage30_tests tests/test_fuzzy_candidate_sorter.cpp)
    target_link_libraries(fuzzy_candidate_sorter_stage30_tests PRIVATE deployer_core)
    add_executable(fuzzy_stream_matcher_stage31_tests tests/test_fuzzy_stream_matcher.cpp tests/fuzzy_reference_matcher.cpp)
    target_link_libraries(fuzzy_stream_matcher_stage31_tests PRIVATE deployer_core)
    add_executable(fuzzy_disk_interval_index_stage32_tests tests/test_fuzzy_disk_interval_index.cpp)
    target_link_libraries(fuzzy_disk_interval_index_stage32_tests PRIVATE deployer_core)
    add_executable(fuzzy_selected_match_store_stage33_tests tests/test_fuzzy_selected_match_store.cpp)
    target_link_libraries(fuzzy_selected_match_store_stage33_tests PRIVATE deployer_core)
    target_include_directories(exact_stream_matcher_stage24_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

    foreach(test_name IN ITEMS test_path_matcher test_exclude_filter test_scanner)
        add_executable(${test_name}
            file_scanner_cli/test/${test_name}.cpp
            file_scanner_cli/src/filescanner.cpp
            file_scanner_cli/src/output_formatter.cpp
            file_scanner_cli/src/cli_parser.cpp
        )
        target_include_directories(${test_name} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/file_scanner_cli/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/file_scanner_cli/test"
        )
        add_test(NAME ${test_name} COMMAND ${test_name})
    endforeach()

    add_executable(filescanner_stage10_tests
        file_scanner_cli/test/test_stage10_filescanner.cpp
        file_scanner_cli/src/filescanner.cpp
    )
    target_include_directories(filescanner_stage10_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/file_scanner_cli/include"
    )

    foreach(test_target IN ITEMS test_file_operations test_config_json patch_stage11_tests
                                 parser_paths_stage12_tests file_reading_stage13_tests
                                 patch_stage23_tests exact_stream_matcher_stage24_tests fuzzy_candidate_sorter_stage30_tests fuzzy_stream_matcher_stage31_tests fuzzy_disk_interval_index_stage32_tests fuzzy_selected_match_store_stage33_tests filescanner_stage10_tests)
        add_test(NAME ${test_target} COMMAND ${test_target})
    endforeach()

    if(WIN32)
        # Use PowerShell as the CTest entry point and start the batch suite as
        # a child process. This avoids fragile nested cmd.exe /c quoting.
        add_test(NAME integration_regression
            COMMAND powershell.exe -NoLogo -NoProfile -NonInteractive
                -ExecutionPolicy Bypass
                -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_all_tests_ctest.ps1")
    else()
        add_test(NAME integration_regression
            COMMAND ${CMAKE_COMMAND} -E env
                "DEPLOYER_BIN=$<TARGET_FILE:deployer>"
                "COMPARE_BIN=$<TARGET_FILE:compare_files>"
                bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_all_tests.sh")
    endif()
    set_tests_properties(integration_regression PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        TIMEOUT 180
    )

    add_test(NAME dpl_creator_regression
        COMMAND ${CMAKE_COMMAND}
            "-DDPL_CREATOR=$<TARGET_FILE:dpl_creator>"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/dpl_creator_regression"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_dpl_creator.cmake")
    set_tests_properties(dpl_creator_regression PROPERTIES TIMEOUT 60)
endif()

if(DEPLOYER_BUILD_BENCHMARKS)
    add_executable(filescanner_benchmark
        benchmarks/filescanner_benchmark.cpp
        file_scanner_cli/src/filescanner.cpp
    )
    target_include_directories(filescanner_benchmark PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/file_scanner_cli/include"
    )
    add_executable(patch_search_benchmark benchmarks/patch_search_benchmark.cpp tests/fuzzy_reference_matcher.cpp)
    target_link_libraries(patch_search_benchmark PRIVATE deployer_core)
endif()
