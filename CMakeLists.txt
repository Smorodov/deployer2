cmake_minimum_required(VERSION 4.0)
project(Deployer)

# Настройка политик для совместимости с CMake 4.0
if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.0)
    cmake_policy(VERSION 3.5...4.0)
else()
    cmake_policy(VERSION 3.5)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MINGW)
    set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
endif()

include(FetchContent)

# ============================================================
# 1. JSON библиотека (nlohmann/json) — MASTER ВЕТКА
# ============================================================
FetchContent_Declare(
    json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        master   # самая свежая версия
)

FetchContent_MakeAvailable(json)

# ============================================================
# 2. FileScanner с wildcards
# ============================================================
FetchContent_Declare(
    wildcards
    GIT_REPOSITORY https://github.com/zemasoft/wildcards.git
    GIT_TAG        master
)

FetchContent_MakeAvailable(wildcards)

# Проверка наличия filesystem
include(CheckCXXSourceCompiles)

check_cxx_source_compiles(
"
#include <filesystem>
int main() {
    std::filesystem::path p(\"test\");
    return 0;
}
"
HAVE_FILESYSTEM
)

if(HAVE_FILESYSTEM)
    add_executable(deployer deployer.cpp)
    add_executable(dpl_creator dpl_creator.cpp)
    
    target_include_directories(deployer PRIVATE "diff-match-patch-cpp-stl")
    
    target_include_directories(dpl_creator PRIVATE
        ${json_SOURCE_DIR}/include                       # nlohmann/json
        ${wildcards_SOURCE_DIR}/include                  # wildcards
        ${CMAKE_CURRENT_SOURCE_DIR}/file_scanner_cli/include  # FileScanner
    )
    
    target_sources(dpl_creator PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/file_scanner_cli/src/filescanner.cpp
    )
    
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_link_libraries(deployer PRIVATE stdc++fs)
        target_link_libraries(dpl_creator PRIVATE stdc++fs)
        target_compile_options(deployer PRIVATE -std=c++17)
        target_compile_options(dpl_creator PRIVATE -std=c++17)
    endif()
    
    message(STATUS "✓ std::filesystem найден")
else()
    message(STATUS "Пробуем альтернативный подход для MinGW...")
    
    add_executable(deployer deployer.cpp)
    add_executable(dpl_creator dpl_creator.cpp)
    
    target_include_directories(dpl_creator PRIVATE
        ${json_SOURCE_DIR}/include
        ${wildcards_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/file_scanner_cli/include
    )
    
    target_sources(dpl_creator PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/file_scanner_cli/src/filescanner.cpp
    )
    
    if(MINGW)
        target_link_libraries(deployer PRIVATE stdc++fs)
        target_link_libraries(dpl_creator PRIVATE stdc++fs)
        target_compile_options(deployer PRIVATE -std=c++17)
        target_compile_options(dpl_creator PRIVATE -std=c++17)
        message(STATUS "⚠ Принудительно включаем std::filesystem для MinGW")
    else()
        message(FATAL_ERROR "std::filesystem не поддерживается компилятором")
    endif()
endif()

install(TARGETS deployer dpl_creator RUNTIME DESTINATION bin)

message(STATUS "Компилятор: ${CMAKE_CXX_COMPILER_ID}")
message(STATUS "Версия: ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "Режим: ${CMAKE_BUILD_TYPE}")