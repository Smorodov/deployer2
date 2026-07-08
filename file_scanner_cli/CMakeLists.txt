cmake_minimum_required(VERSION 3.10)
project(FileScanner CXX)

option(BUILD_TESTS "Build tests" ON)

include(FetchContent)

FetchContent_Declare(
    wildcards
    GIT_REPOSITORY https://github.com/zemasoft/wildcards.git
    GIT_TAG master
)

FetchContent_MakeAvailable(wildcards)

if(WILDCARDS_CXX_STANDARD EQUAL 17)
    message(STATUS "Wildcards: C++17")
elseif(WILDCARDS_CXX_STANDARD EQUAL 14)
    message(STATUS "Wildcards: C++14")
elseif(WILDCARDS_CXX_STANDARD EQUAL 11)
    message(STATUS "Wildcards: C++11")
else()
    set(WILDCARDS_CXX_STANDARD 11)
    message(STATUS "Wildcards: C++11 (default)")
endif()

set(WILDCARDS_INCLUDE_DIR ${wildcards_SOURCE_DIR}/include)

# ОСНОВНАЯ ПРОГРАММА
add_executable(filescanner
    src/main.cpp
    src/filescanner.cpp
    src/cli_parser.cpp
    src/output_formatter.cpp
)

set_target_properties(filescanner
    PROPERTIES
      CXX_STANDARD 17
      CXX_STANDARD_REQUIRED ON
      CXX_EXTENSIONS OFF
)

target_include_directories(filescanner PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${WILDCARDS_INCLUDE_DIR}
)

if(CMAKE_CXX_COMPILER_ID MATCHES "^GNU")
    target_compile_options(filescanner PRIVATE
        -Wall -Wextra -Wpedantic
    )
endif()

if(WIN32)
    target_link_libraries(filescanner PRIVATE shlwapi)
endif()

# ТЕСТЫ
if(BUILD_TESTS)
    enable_testing()
    
    add_executable(test_scanner
        test/test_scanner.cpp
        src/filescanner.cpp
        src/cli_parser.cpp
        src/output_formatter.cpp
    )
    
    set_target_properties(test_scanner
        PROPERTIES
          CXX_STANDARD 17
          CXX_STANDARD_REQUIRED ON
          CXX_EXTENSIONS OFF
    )
    
    target_include_directories(test_scanner PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${WILDCARDS_INCLUDE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/test
    )
    
    if(CMAKE_CXX_COMPILER_ID MATCHES "^GNU")
        target_compile_options(test_scanner PRIVATE
            -Wall -Wextra -Wpedantic
        )
    endif()
    
    add_test(NAME ScannerTests COMMAND test_scanner)
    
    add_executable(test_path_matcher
        test/test_path_matcher.cpp
        src/filescanner.cpp
    )
    
    set_target_properties(test_path_matcher
        PROPERTIES
          CXX_STANDARD 17
          CXX_STANDARD_REQUIRED ON
          CXX_EXTENSIONS OFF
    )
    
    target_include_directories(test_path_matcher PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${WILDCARDS_INCLUDE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/test
    )
    
    if(CMAKE_CXX_COMPILER_ID MATCHES "^GNU")
        target_compile_options(test_path_matcher PRIVATE
            -Wall -Wextra -Wpedantic
        )
    endif()
    
    add_test(NAME PathMatcherTests COMMAND test_path_matcher)
    
    add_executable(test_exclude_filter
        test/test_exclude_filter.cpp
        src/filescanner.cpp
    )
    
    set_target_properties(test_exclude_filter
        PROPERTIES
          CXX_STANDARD 17
          CXX_STANDARD_REQUIRED ON
          CXX_EXTENSIONS OFF
    )
    
    target_include_directories(test_exclude_filter PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${WILDCARDS_INCLUDE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/test
    )
    
    if(CMAKE_CXX_COMPILER_ID MATCHES "^GNU")
        target_compile_options(test_exclude_filter PRIVATE
            -Wall -Wextra -Wpedantic
        )
    endif()
    
    add_test(NAME ExcludeFilterTests COMMAND test_exclude_filter)
endif()

install(TARGETS filescanner DESTINATION bin)